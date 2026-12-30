#!/usr/bin/env python3
"""Fetch the readings the board kept while no computer was listening.

    python3 get_saved.py /dev/serial/by-id/<name> <out file>
    python3 get_saved.py /dev/serial/by-id/<name> <out file> --then-clear

    python3 get_saved.py /dev/serial/by-id/<name> <out file> --erase-unknown

Adds one line per reading to the out file: {"saved": {...}, "crc": "..."}, as the board sent
it. Run it again later and it fetches only what is new. Nothing on the board changes, except
with --then-clear: that erases the board's copy, only after every reading arrived whole and
is on the disk. --erase-unknown is for a board that says "not_ours": that part of its flash
holds something that is not our readings, and the board saves nothing until it is erased. Stop log_board.py first: one program at a time can read the port.
Exit 0 = everything the board has is in the file, 1 = refused, 2 = not complete, or UNKNOWN.
"""
import json
import os
import select
import sys
import time

from read_board import InUse, damage, open_port, refusal

QUIET = 20.0  # seconds without any line before we give up


def held(path: str) -> int:
    """The highest reading number in the file; 0 = none. A damaged line in it raises ValueError."""
    top = 0
    if os.path.exists(path):
        with open(path) as f:
            for n, text in enumerate(f, 1):
                why = damage(text.strip())
                if why:
                    raise ValueError(f"{path} line {n}: {why}")
                top = max(top, json.loads(text)["saved"]["n"])
    return top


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
    with open(path, "a") as f:
        f.write("".join(t + "\n" for t in got))
        f.flush()
        os.fsync(f.fileno())


def clear(fd: int, newest: int) -> str:
    """The board's answer to CLEARSAVED; empty = none came."""
    os.write(fd, f"\nCLEARSAVED {newest}\n".encode())
    for text in lines(fd, 60.0):
        if text.startswith('{"clearsaved":'):
            return text.removeprefix('{"clearsaved":"').removesuffix('"}')
    return ""


def turn(fd: int, path: str, after: int, flags: set) -> int:
    """One fetch, and the clear if it was asked for. 3 = a new reading came in between: again."""
    got, end, _ = fetch(fd, after)
    if end is None:
        print(f"NOT COMPLETE: the board stopped sending after {len(got)} readings; nothing was written. Try again")
        return 2
    if end["newest"] < after:
        print(f"REFUSED: the file goes up to number {after}, the board only to {end['newest']}: another board, or it was erased. Use a new file")
        return 1
    print(f"{len(got)} of {end['sent']} new readings arrived; the board's newest is number {end['newest']}, its store says {end['st']}")
    for k, says in (("damaged", "places on the board damaged, for example by a power cut"), ("other_version", "readings from another firmware version, not read"), ("unread", "places the board could not read")):
        if end[k]:
            print(f"{end[k]} {says}")
    if len(got) != end["sent"]:
        print("NOT COMPLETE: some were damaged on the way; nothing was written. Try again")
        return 2
    if got:
        add(path, got)
    unknown = end["st"] == "not_ours"
    if unknown and "--erase-unknown" not in flags:
        print("The board saves NOTHING: that part of its flash holds something else. --erase-unknown erases it, for good")
        return 2
    if not unknown and "--then-clear" not in flags:  # --erase-unknown never touches readings
        return 0
    if end["other_version"] or end["unread"]:
        print("NOT CLEARED: the board holds readings that are not in the file")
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
            after = held(path)
            if fd is None:
                fd = open_port(port)
            rc = turn(fd, path, after, flags)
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
