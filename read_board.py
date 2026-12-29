#!/usr/bin/env python3
"""Read lines from a bench board for a few seconds, then stop.

    python3 read_board.py /dev/serial/by-id/<name> [seconds]

Only a by-id port whose serial is on ~/.config/watchkeeper/boards is opened, and only by
one of these tools at a time: two readers would each get about half the lines.
Exit 0 = lines were read, 1 = refused, 2 = UNKNOWN (no line, or port trouble).
"""
import fcntl
import json
import os
import re
import select
import sys
import termios
import time
import tty
import zlib

BY_ID = "/dev/serial/by-id/"
BOARDS = os.path.expanduser("~/.config/watchkeeper/boards")


class InUse(OSError):
    """Another program holds the port."""


def damage(text: str) -> str:
    """What is wrong with a data line; empty = it arrived as the board sent it.

    Being valid JSON is not enough: a line that lost its middle can still parse, with the
    start of one value run into the end of another. So the last field is a CRC-32 of all
    the text before it.
    """
    body, mark, crc = text.rpartition(',"crc":"')
    try:
        json.loads(text)
    except ValueError:
        return "not JSON"
    if not mark:
        return "no checksum (cut off, or firmware before v0.5)"
    return "" if crc == f'{zlib.crc32(body.encode()):08x}"}}' else "checksum does not match"


def refusal(port: str) -> str:
    """Why this port must not be opened; empty = it may be."""
    if not os.path.exists(BOARDS):
        return f"list your board's USB serial number in {BOARDS} first (see README)"
    with open(BOARDS) as f:
        listed = {s.split("#", 1)[0].strip().upper() for s in f} - {""}
    m = re.fullmatch(r".*_([^_/]+)-if\d+(?:-port\d+)?", port)
    if not port.startswith(BY_ID) or not m or m.group(1).upper() not in listed:
        return f"{port} is not a by-id port on the list in {BOARDS}"
    return ""


def open_port(port: str) -> int:
    """Open the port, raw and locked. The lock goes when the port is closed."""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise InUse(f"{port} is in use by another program") from None
        tty.setraw(fd)
    except BaseException:
        os.close(fd)
        raise
    return fd


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    port = sys.argv[1]
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
    why = refusal(port)
    if why:
        print(f"REFUSED: {why}", file=sys.stderr)
        return 1

    end = time.monotonic() + seconds
    buf, lines, trouble = b"", 0, ""
    fd, opened = None, False
    while time.monotonic() < end:
        try:
            if fd is None:
                fd, opened = open_port(port), True
            if not select.select([fd], [], [], 0.25)[0]:
                continue
            chunk = os.read(fd, 4096)
            if not chunk:
                raise OSError("port closed (board reset?)")
            buf += chunk
        except InUse as e:
            if opened:  # it was ours; another program took it while the board reset
                trouble = str(e)
                time.sleep(0.2)
                continue
            print(f"REFUSED: {e}", file=sys.stderr)
            return 1
        except (OSError, termios.error) as e:  # a resetting board drops off USB
            trouble = str(e)
            if fd is not None:
                os.close(fd)
                fd = None
            time.sleep(0.2)
            continue
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            print(line.decode("utf-8", "replace").rstrip("\r"), flush=True)
            lines += 1
    if fd is not None:
        os.close(fd)
    if trouble:
        print(f"note: port trouble during the read: {trouble}", file=sys.stderr)
    if not lines:
        print("UNKNOWN: no line arrived before the deadline", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
