# Watchkeeper

![Four modules feed a Genesis One, which shows one honest screen and sends one line of data a second](docs/watchkeeper.svg)

**A small instrument that never makes a value up.** It runs on an Axiometa Genesis One and
watches time, power and climate. Every reading says **ok**, **stale** (the last good value
is old) or **missing** (no value at all).

**Why it exists.** A Raspberry Pi at a remote radio site can lose its clock, its GPS or its
power supply and carry on looking healthy. Watchkeeper sits beside it and says so. It is
the first step toward a supervisor for [MeshForge](https://github.com/Nursedude/meshforge),
an operations center for radio mesh networks, built by a ham radio operator in Hawaii.

**Where it stands.** A working prototype on a bench. It ran 24 hours without losing one of
86,400 readings. Then we pulled out each sensor module by hand, to see it say "missing" for
real. It has not been in the field, and it has no case yet.

| | |
|---|---|
| Want to build one? | [What is on the board](#what-is-on-the-board), then [Build and flash](#build-and-flash) |
| Working with Genesis boards? | [What we learned on the bench](docs/LESSONS.md) |
| Good with a 3D printer? | [Help us design the case](#help-us-design-the-case) |

## The screens

![Every screen page in four states: ok, warning, stale and missing](docs/screens.png)

*Turn the knob to page through; press it to go home. Columns: all ok, warnings, stale,
missing. A value has its page's colour only while it is ok. Drawn on a computer from the
firmware's own code, with sample values.*

## What is on the board

| Port | Module | How it talks |
|---|---|---|
| 1 | rotary encoder: turn = next page, press = home | button GPIO 1, A 14, B 41 |
| 2 | empty | |
| 3 | temperature and humidity, DHT11 format | single wire, GPIO 16 |
| 4 | power monitor, INA219 | I2C 0x40 (amps assume a 0.1 ohm shunt) |
| 5 | 0.96" screen, ST7735S 160x80 | SPI: CS 5, RST 18, DC 21 |
| 6 | GPS, ATGM336H | serial, 115200 baud, GPIO 40; pulse on GPIO 6 |
| 7 | clock, PCF8523 with battery | I2C 0x68, stored as UTC |
| 8 | empty | |

**Unplug the USB before fitting or pulling a module,** and check which way round it goes.
[What we learned](docs/LESSONS.md) says why.

## One line of output

```json
{"v":"0.4","seq":10,"up_ms":14231,"reset":"usb reset",
 "gps":{"st":"ok","fix":true,"seen":20,"used":12,"bad":0,"pps":13,"pps_st":"ok","raw_bytes":13132,"reopens":0},
 "time":{"st":"ok","utc":"2026-12-27T10:47:53.00Z"},
 "env":{"st":"ok","c":20.2,"rh":63.1},
 "power":{"st":"no_supply","v":0.896,"a":-0.0002,"overflow":false,"shunt_ohm_assumed":0.1},
 "rtc":{"st":"ok","set":true,"battery_on":true,"battery_low":false,"time":"2026-12-27T10:47:53"},
 "ui":{"page":0,"turns":0,"presses":0}}
```

It is one line on the wire; it is broken up here to fit. A missing value is `null`, never 0.
Two states are special: time can be `no_fix`, and power can be `no_supply` (the chip
answers, but nothing is wired to it). `reset` is why the board last started. Position is
never parsed, shown or sent.

## Build and flash

Built with arduino-cli 1.6.0, the esp32 core 3.3.13, Adafruit GFX 2.0.1 and Adafruit
ST7735 and ST7789 Library 1.11.0.

```bash
arduino-cli compile -b esp32:esp32:axiometa_genesis_one sketches/watchkeeper
arduino-cli upload  -b esp32:esp32:axiometa_genesis_one -p /dev/serial/by-id/<your board> sketches/watchkeeper
```

The screen clock is fixed to Hawaii time (UTC-10): see `hst()` in the sketch and the `HST`
labels in `ui.h`.

## The other files

- `sketches/`: `bus_lines` (is something holding the I2C bus?), `i2c_scan`, `gps_listen`, `port3_probe`.
- `read_board.py` reads for a few seconds. `log_board.py` logs next to the computer's clock.
- `set_rtc.py` sets the clock module from a Linux computer that is synced to network time. The firmware never sets it by itself.
- `host_preview/` draws every screen page on a computer, and fails if text runs off the edge.

The Python tools are for Linux. They open only a board whose USB serial number you have
listed, so they never touch the wrong one:

```bash
ls /dev/serial/by-id/                              # ..._debug_unit_AA:BB:CC:DD:EE:FF-if00
mkdir -p ~/.config/watchkeeper
echo "AA:BB:CC:DD:EE:FF" >> ~/.config/watchkeeper/boards
python3 read_board.py /dev/serial/by-id/<your board> 10
```

To draw the screens (`$GFX` is the folder that holds `Adafruit_GFX.cpp`):

```bash
g++ -std=c++17 -w -DARDUINO=10800 -Ihost_preview/shim -I$GFX host_preview/preview.cpp $GFX/Adafruit_GFX.cpp -o preview
./preview > pages.ppm
```

## Help us design the case

There is no enclosure yet, and we would like to hear from anyone who has made one for a
Genesis board. What it has to allow for:

- **GPS antenna:** a clear view of the sky, so nothing metal above it.
- **Temperature sensor:** outside air, away from the board's own heat.
- **Screen and knob:** both on the front, usable without opening the case.
- **USB:** reachable, because modules must only be moved with it unplugged.
- **Clock battery:** replaceable.
- **A spare port or two,** so a module can be added later.

Bench use first; a weatherproof one for a field site would come after that. Ideas,
sketches and "we tried that, it did not work" are all welcome: please open an issue.

## Not done yet

- A case: see above.
- How accurate the GPS pulse is.
- Whether the power monitor's volts and amps are right: not compared with a meter.
- Switching anything. It only watches.

## Licence

[MIT](LICENSE). Not affiliated with Axiometa.
