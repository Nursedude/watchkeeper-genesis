#!/usr/bin/env python3
"""Log a bench board next to this Pi's clock.   log_board.py <by-id port> <seconds> <out file> [flush seconds]

Each line: {"pi": <UTC when the line arrived>, "ntp": "yes|no|unknown", "board": {...}}.
A line that arrived damaged is kept as text in "unparsed", with "why", never as "board".
"mono" is the Pi's monotonic clock, so a stepped Pi clock shows up. Written once a
minute to spare the SD card (or every [flush seconds]); SIGTERM writes what is held. read_board.py does the port checks and the reconnects.
"""
import datetime as dt
import json
import os
import signal
import subprocess
import sys
import time

from read_board import damage


def ntp() -> str:
    try:
        r = subprocess.run(["timedatectl", "show", "-p", "NTPSynchronized", "--value"],
                           capture_output=True, text=True, timeout=10)
        return r.stdout.strip() or "unknown"
    except (OSError, subprocess.TimeoutExpired):
        return "unknown"


def entry(line: str) -> dict:
    """What the log keeps of one line: "board" if it arrived as sent, else its text and why not."""
    text = line.strip()
    why = damage(text)
    if not why:
        return {"board": json.loads(text)}
    return {"unparsed": text[:4000], "why": why}


def main() -> int:
    port, seconds, out = sys.argv[1:4]
    every = float(sys.argv[4]) if len(sys.argv) > 4 else 60.0
    reader = os.path.join(os.path.dirname(os.path.abspath(__file__)), "read_board.py")
    p = subprocess.Popen([sys.executable, reader, port, seconds], stdout=subprocess.PIPE, text=True)
    signal.signal(signal.SIGTERM, lambda *_: p.terminate())  # reader ends, loop drains, file closes
    state, checked, flushed = ntp(), time.monotonic(), time.monotonic()
    with open(out, "a", buffering=1 << 20) as f:
        for line in p.stdout:
            now, mono = dt.datetime.now(dt.timezone.utc), time.monotonic()
            rec = {"pi": now.isoformat(timespec="milliseconds"), "mono": round(mono, 3), "ntp": state}
            rec.update(entry(line))
            f.write(json.dumps(rec, separators=(",", ":")) + "\n")
            if mono - checked > 60:
                state, checked = ntp(), mono
            if mono - flushed > every:
                f.flush()
                flushed = mono
    return p.wait()


if __name__ == "__main__":
    sys.exit(main())
