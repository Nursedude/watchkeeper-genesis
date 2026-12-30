"""Every line on stdin must be strict JSON, with all its blocks and a checksum that matches."""
import json
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
from read_board import damage  # noqa: E402

BLOCKS = {"v", "schema", "seq", "up_ms", "reset", "gps", "time", "env", "power", "rtc", "batt", "ui", "crc"}
n = 0
for text in sys.stdin:
    if damage(text.strip()):
        sys.exit(f"{damage(text.strip())}: {text}")
    if set(json.loads(text)) not in (BLOCKS, {"store", "crc"}):
        sys.exit(f"blocks differ: {text}")
    n += 1
if not n:
    sys.exit("no lines to check")
print(f"{n} lines are valid JSON, checksums match")
