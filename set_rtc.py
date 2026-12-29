#!/usr/bin/env python3
"""Set the bench board's RTC from this computer's clock (UTC).

    python3 set_rtc.py /dev/serial/by-id/<name>

Refuses unless the port is on the board list and free, and this computer says NTP is synchronized.
Exit 0 = the board read the time back correctly, 1 = refused, 2 = failed / no answer.
"""
import datetime as dt
import os
import re
import select
import subprocess
import sys
import time

from read_board import InUse, open_port, refusal


def main() -> int:
    port = sys.argv[1] if len(sys.argv) > 1 else ""
    why = refusal(port)
    if why:
        print(f"REFUSED: {why}")
        return 1
    ntp = subprocess.run(["timedatectl", "show", "-p", "NTPSynchronized", "--value"],
                         capture_output=True, text=True, timeout=10).stdout.strip()
    if ntp != "yes":
        print(f"REFUSED: this computer's clock is not NTP synchronized ({ntp or 'unknown'})")
        return 1
    try:
        fd = open_port(port)
    except InUse as e:
        print(f"REFUSED: {e}")
        return 1
    except OSError as e:
        print(f"FAILED: could not open the port: {e}")
        return 2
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
