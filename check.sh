#!/bin/sh
# Every check that needs no board. GFX = the folder that holds Adafruit_GFX.cpp.
#   GFX=~/Arduino/libraries/Adafruit_GFX_Library/src ./check.sh
set -eu
cd "$(dirname "$0")"
: "${GFX:?set GFX to the folder that holds Adafruit_GFX.cpp}"
mkdir -p build/host
for t in test preview; do
  g++ -std=c++17 -w -DARDUINO=10800 -Ihost_preview/shim -I"$GFX" "host_preview/$t.cpp" "$GFX/Adafruit_GFX.cpp" -o "build/host/$t"
done
./build/host/test 2> build/host/lines.txt || { grep -v "^{" build/host/lines.txt; exit 1; }
python3 host_preview/json_lines.py < build/host/lines.txt
./build/host/preview > build/host/pages.ppm
python3 host_preview/test_tools.py
echo "all checks passed"
