#!/usr/bin/env python3
"""Read lines from a bench board for a few seconds, then stop.

    python3 read_board.py /dev/serial/by-id/<name> [seconds]

Only a by-id port whose serial is on ~/.config/watchkeeper/boards is opened.
Exit 0 = lines were read, 1 = refused, 2 = UNKNOWN (no line, or port trouble).
"""
import os
import re
import select
import sys
import termios
import time
import tty

BY_ID = "/dev/serial/by-id/"
BOARDS = os.path.expanduser("~/.config/watchkeeper/boards")


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    port = sys.argv[1]
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
    if not os.path.exists(BOARDS):
        print(f"REFUSED: list your board's USB serial number in {BOARDS} first (see README)", file=sys.stderr)
        return 1
    with open(BOARDS) as f:
        listed = {s.split("#", 1)[0].strip().upper() for s in f} - {""}
    m = re.fullmatch(r".*_([^_/]+)-if\d+(?:-port\d+)?", port)
    if not port.startswith(BY_ID) or not m or m.group(1).upper() not in listed:
        print(f"REFUSED: {port} is not a by-id port on the bench list", file=sys.stderr)
        return 1

    end = time.monotonic() + seconds
    buf, lines, trouble = b"", 0, ""
    fd = None
    while time.monotonic() < end:
        try:
            if fd is None:
                fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                tty.setraw(fd)
            if not select.select([fd], [], [], 0.25)[0]:
                continue
            chunk = os.read(fd, 4096)
            if not chunk:
                raise OSError("port closed (board reset?)")
            buf += chunk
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
