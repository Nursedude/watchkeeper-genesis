"""Every line on stdin must be strict JSON with all its blocks."""
import json
import sys

BLOCKS = {"v", "schema", "seq", "up_ms", "reset", "gps", "time", "env", "power", "rtc", "ui"}
n = 0
for text in sys.stdin:
    if set(json.loads(text)) != BLOCKS:
        sys.exit(f"blocks differ: {text}")
    n += 1
if not n:
    sys.exit("no lines to check")
print(f"{n} lines are valid JSON")
