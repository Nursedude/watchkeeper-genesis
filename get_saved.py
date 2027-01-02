#!/usr/bin/env python3
"""Fetch the readings the board kept while no computer was listening.

    python3 get_saved.py /dev/serial/by-id/<name> <out file>
    python3 get_saved.py /dev/serial/by-id/<name> <out file> --then-clear

    python3 get_saved.py /dev/serial/by-id/<name> <out file> --erase-unknown

Adds one line per reading to the out file: {"saved": {...}, "crc": "..."}, as the board sent
it. Run it again later and it fetches only what is new. Nothing on the board changes, except
with --then-clear: that fetches ALL the board holds once more, and erases its copy only if every
reading is in the file on the disk, word for word, and the board says its store is ok. --erase-unknown is for a board that says "not_ours": that part of its flash
holds something that is not our readings, and the board saves nothing until it is erased. Stop log_board.py first: one program at a time can read the port.
A file belongs to one board and one run of numbers. If the board's readings are not the ones in
the file, it is refused: use a new file.
Exit 0 = everything the board has is in the file, 1 = refused, 2 = not complete, or UNKNOWN.
"""
import json
import os
import select
import sys
import time

from read_board import InUse, damage, open_port, refusal

QUIET = 20.0  # seconds without any line before we give up


OVERLAP = 60  # so many readings we already have are fetched again, to see that they are the same ones


def held(path: str) -> dict:
    """The readings in the file, number: text. A damaged line, or one number with two readings, raises ValueError."""
    have = {}
    if os.path.exists(path):
        with open(path) as f:
            for n, text in enumerate(f, 1):
                why = damage(text.strip())
                if why:
                    raise ValueError(f"{path} line {n}: {why}")
                if have.setdefault(json.loads(text)["saved"]["n"], text.strip()) != text.strip():
                    raise ValueError(f"{path} line {n}: another reading with the same number")
    return have


def lines(fd: int, wait: float):
    """Whole lines from the port, until none came for so many seconds."""
    buf, end = b"", time.monotonic() + wait
    while time.monotonic() < end:
        if not select.select([fd], [], [], 0.25)[0]:
            continue
        chunk = os.read(fd, 65536)
        if not chunk:
            raise OSError("port closed (board reset?)")
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            end = time.monotonic() + wait
            yield line.decode("utf-8", "replace").strip()


def fetch(fd: int, after: int, most: float = 1800.0):
    """(readings as text, the board's closing count or None, damaged lines)"""
    got, bad, end = [], 0, time.monotonic() + most
    os.write(fd, f"\nSAVED {after}\n".encode())
    for text in lines(fd, QUIET):
        if time.monotonic() > end:
            break
        if damage(text):
            bad += 1
            continue
        d = json.loads(text)
        if "saved" in d:
            got.append(text)
        elif "saved_end" in d:
            return got, d["saved_end"], bad
    return got, None, bad


def add(path: str, got: list) -> None:
    with open(path, "ab+") as f:
        if f.tell():
            f.seek(-1, os.SEEK_END)
            if f.read(1) != b"\n":        # cut short after its last line: do not join two readings
                f.write(b"\n")
        f.write("".join(t + "\n" for t in got).encode())
        f.flush()
        os.fsync(f.fileno())


def clear(fd: int, newest: int) -> str:
    """The board's answer to CLEARSAVED; empty = none came."""
    os.write(fd, f"\nCLEARSAVED {newest}\n".encode())
    for text in lines(fd, 60.0):
        if text.startswith('{"clearsaved":'):
            return text.removeprefix('{"clearsaved":"').removesuffix('"}')
    return ""


def turn(fd: int, path: str, have: dict, flags: set) -> int:
    """One fetch, and the clear if it was asked for. 3 = a new reading came in between: again."""
    top = max(have, default=0)
    got, end, _ = fetch(fd, 0 if "--then-clear" in flags else max(0, top - OVERLAP))
    if end is None:
        print(f"NOT COMPLETE: the board stopped sending after {len(got)} readings; nothing was written. Try again")
        return 2
    numbers = [json.loads(t)["saved"]["n"] for t in got]
    strange = [n for n, t in zip(numbers, got) if n <= top and have.get(n) != t]
    if strange:
        print(f"REFUSED: the board's reading number {strange[0]} is not the one in the file: another board, or its numbers started again. Nothing was written or erased. Use a new file")
        return 1
    if end["newest"] < top and end["st"] in ("ok", "not_ours"):
        print(f"REFUSED: the file goes up to number {top}, the board only to {end['newest']}: another board, or it was erased. Use a new file")
        return 1
    new = [t for n, t in zip(numbers, got) if n > top]
    print(f"{len(new)} new readings arrived, {len(got) - len(new)} were in the file already; the board's newest is number {end['newest']}, its store says {end['st']}")
    for k, says in (("damaged", "places on the board damaged, for example by a power cut"), ("other_version", "readings from another firmware version, not read"), ("unread", "places the board could not read")):
        if end[k]:
            print(f"{end[k]} {says}")
    if len(got) != end["sent"]:
        print("NOT COMPLETE: some were damaged on the way; nothing was written. Try again")
        return 2
    if new:
        add(path, new)
    if end["st"] not in ("ok", "not_ours"):
        print(f"NOT COMPLETE: the board's store says {end['st']}, so it may hold more than it sent. Nothing was erased. Start the board again, then try again")
        return 2
    unknown = end["st"] == "not_ours"
    if unknown and "--erase-unknown" not in flags:
        print("The board saves NOTHING: that part of its flash holds something else. --erase-unknown erases it, for good")
        return 2
    if not unknown and "--then-clear" not in flags:  # --erase-unknown never touches readings
        return 0
    if end["other_version"] or end["unread"]:
        print("NOT CLEARED: the board holds readings that are not in the file")
        return 2
    if not set(got) <= set(held(path).values()):         # from the disk, not from what we think we wrote
        print("NOT CLEARED: not every reading of the board is in the file")
        return 2
    says = clear(fd, end["newest"])
    print(f"clear: the board says {says or 'nothing: UNKNOWN'}")
    return {"ok": 0, "refused": 3}.get(says, 2)


def main() -> int:
    flags = {a for a in sys.argv[1:] if a in ("--then-clear", "--erase-unknown")}
    args = [a for a in sys.argv[1:] if a not in flags]
    if len(args) != 2:
        print(__doc__)
        return 1
    port, path = args
    why = refusal(port)
    if why:
        print(f"REFUSED: {why}")
        return 1
    fd = None
    try:
        for _ in range(3):  # the board refuses a clear while it holds a reading we have not seen
            have = held(path)
            if fd is None:
                fd = open_port(port)
            rc = turn(fd, path, have, flags)
            if rc != 3:
                return rc
        print("NOT CLEARED: refused three times. The readings are in the file")
        return 2
    except (ValueError, KeyError, TypeError) as e:
        print(f"REFUSED: the out file has something else in it: {e}")
        return 1
    except InUse as e:
        print(f"REFUSED: {e}")
        return 1
    except OSError as e:
        print(f"NOT COMPLETE: {e}")
        return 2
    finally:
        if fd is not None:
            os.close(fd)


if __name__ == "__main__":
    sys.exit(main())
