#!/usr/bin/env python3
"""Set the bench board's RTC from this Pi's clock (UTC).

    python3 set_rtc.py /dev/serial/by-id/<name>

Refuses unless the port is on the bench list and the Pi says NTP is synchronized.
Exit 0 = the board read the time back correctly, 1 = refused, 2 = failed / no answer.
"""
import datetime as dt
import os
import re
import select
import subprocess
import sys
import time
import tty


def main() -> int:
    port = sys.argv[1] if len(sys.argv) > 1 else ""
    boards = os.path.expanduser("~/.config/watchkeeper/boards")
    if not os.path.exists(boards):
        print(f"REFUSED: list your board's USB serial number in {boards} first (see README)")
        return 1
    with open(boards) as f:
        listed = {s.split("#", 1)[0].strip().upper() for s in f} - {""}
    m = re.fullmatch(r"/dev/serial/by-id/.*_([^_/]+)-if\d+", port)
    if not m or m.group(1).upper() not in listed:
        print("REFUSED: not a by-id port on the bench list")
        return 1
    ntp = subprocess.run(["timedatectl", "show", "-p", "NTPSynchronized", "--value"],
                         capture_output=True, text=True, timeout=10).stdout.strip()
    if ntp != "yes":
        print(f"REFUSED: the Pi's clock is not NTP synchronized ({ntp or 'unknown'})")
        return 1
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    # Send at T + 0.492 s: the chip's first tick is ~0.508 s after release, so T+1 lands on time.
    t = int(time.time()) + 2
    while time.time() < t + 0.492:
        time.sleep(0.001)
    stamp = dt.datetime.fromtimestamp(t, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S")
    os.write(fd, f"\nSETRTC {stamp}\n".encode())
    end, buf = time.monotonic() + 5, b""
    while time.monotonic() < end:
        if select.select([fd], [], [], 0.2)[0]:
            buf += os.read(fd, 4096)
            hit = re.search(rb'\{"setrtc".*?\}', buf)
            if hit:
                print(f"sent {stamp}Z, board says {hit.group().decode()}")
                return 0 if b'"setrtc":"ok"' in hit.group() else 2
    print("UNKNOWN: no answer from the board")
    return 2


if __name__ == "__main__":
    sys.exit(main())
