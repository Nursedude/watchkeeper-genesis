# Watchkeeper

![Four modules feed a Genesis One, which shows one honest screen and sends one line of data a second](docs/watchkeeper.svg)

**A small instrument that never makes a value up.** It runs on an Axiometa Genesis One and
watches time, power and climate. Every reading says **ok**, **stale** (the last good value
is old) or **missing** (no value at all).

**Why it exists.** A Raspberry Pi at a remote radio site can lose its clock, its GPS or its
power supply and carry on looking healthy. Watchkeeper sits beside it and says so. It is
the first step toward a supervisor for [MeshForge](https://github.com/Nursedude/meshforge),
an operations center for radio mesh networks, built by a ham radio operator in Hawaii.

**Where it stands.** A working prototype on a bench: one board, one set of modules, one battery.
It has not been in the field, and it has no case yet.

**Not ready to copy yet.** Look around and borrow what is useful. Nobody has built a second one, and
there is no wiring diagram, so please do not rely on this page alone to build yours.

| | |
|---|---|
| Want to build one? | You can, but nobody has yet built it from this page alone. See [What is on the board](#what-is-on-the-board), then [Build and flash](#build-and-flash) |
| Working with Genesis boards? | [What we learned on the bench](docs/LESSONS.md) |
| Something wrong? | [Tell us](https://github.com/Nursedude/watchkeeper-genesis/issues/new?template=problem.yml) |
| Good with a 3D printer? | [Help us design the case](#help-us-design-the-case) |

## What works, and what we have not tried

| Part | Tried on the real board | Not tried yet |
|---|---|---|
| Data line | 24 hours, 86,400 of 86,400 readings (v0.1); 6 hours, 21,600 of 21,600, none damaged (v0.5, and again on v0.6 and v0.7) | a week without a break |
| GPS, clock, climate, power chip | read ok; each one pulled out by hand until it said missing (v0.1 to v0.3). **Plugging the GPS back in with the power on restarted the board once** | pulling them out again on v0.5 or v0.6 |
| Power monitor | the chip answers, and says `no_supply` with nothing connected | **a real supply**, so `low`, `over_range` and the volts and amps themselves |
| Clock module | kept the time with the power off, and matched the GPS to the second (v0.4) | `not_set` since v0.5 |
| Screen and knob | one click turns one page (v0.6) | a second board |
| Saved readings (new in v0.7) | 11 minutes saving every second: no live reading lost, no GPS sentence damaged. 720 saved in a 12 hour run, all equal to the live ones. **The power pulled by hand 19 times while it saved without a pause: no reported reading was lost.** With something else in the flash it saved nothing until told to. A night on battery: one reading a minute for 15 hours, none missing | a cut that leaves a reading half written: none of the 19 did; a week |
| Battery | **15 hours 9 minutes on one 1800 mAh cell, from 4.08 V until it was empty, no restart (v0.7).** `low` came 2 hours 11 minutes before the end. Says `none` with no battery (v0.6 as released) | a full charge, a second battery, the current it draws |

The rules behind every state, and every screen page, are also tested on a computer with each change.
What changed in each version is in the [version history](#version-history).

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
| 4 | power monitor, INA219 | I2C 0x40 (0.1 ohm, 1 % shunt, says the maker) |
| 5 | 0.96" screen, ST7735S 160x80 | SPI: CS 5, RST 18, DC 21 |
| 6 | GPS, ATGM336H | serial, 115200 baud, GPIO 40; pulse on GPIO 6 |
| 7 | clock, PCF8523 with battery | I2C 0x68, stored as UTC |
| 8 | empty | |

**Unplug the USB, and the battery if one is fitted, before fitting or pulling a module.** With a
battery in, pulling the USB does not turn the board off. Check which way round the module goes.
[What we learned](docs/LESSONS.md) says why.

The clock module also needs its battery.

**Without a battery it stops when its USB power stops.** It is powered by the computer it
watches, so if that computer loses power, Watchkeeper goes dark with it. The Genesis One can take a
battery: on one 1800 mAh LiPo cell ours ran for 15 hours 9 minutes with the USB out and did not
restart. From v0.7 it also [keeps its readings](#readings-kept-on-the-board) while no computer is
listening.

**It does not switch itself off on an empty battery.** Ours ran the cell down to 2.3 V, went dark,
and then started again by itself four times in an hour, for a minute or two each time. That is hard
on a battery. Use a cell with its own protection circuit, and plug the USB in when it says `low`.

### What it costs

| Part | Axiometa number | Price seen |
|---|---|---|
| [Genesis One](https://www.axiometa.io/products/axiometa-genesis-gen-1) | AXMT-MTX0010 | $34.49 |
| [GPS, ATGM336H](https://www.axiometa.io/products/gnss-gps-sensor-atgm336h-6n-74), antenna included | AX22-0058 | $20.99 |
| [0.96" screen](https://www.axiometa.io/products/ips-lcd-0-96) | AX22-0034 | $13.49 |
| [Power monitor, INA219](https://www.axiometa.io/products/power-monitor-ina219) | AX22-0048 | $11.99 |
| [Clock, PCF8523](https://www.axiometa.io/products/rtc-pcf8523) | AX22-0051 | $7.49 |
| [Temperature and humidity](https://www.axiometa.io/products/dht11) | AX22-0011 | $7.49 |
| [Rotary encoder](https://www.axiometa.io/products/rotary-encoder) | AX22-0003 | $5.99 |
| **Total** | | **$101.93** |

In US dollars, before shipping and tax, and without the clock's coin cell or a LiPo battery.
**Check before you buy.** These are list prices found by web search on 29 December 2026, not read
live in the shop. The shop's pages did not agree on whether the Genesis One was in stock, and showed the
clock at $5.49 in one place. Memory chips have gone up a lot this year, and boards like this one carry them.

## One line of output

```json
{"v":"0.7","schema":1,"seq":21674,"up_ms":21678674,"reset":"power on",
 "gps":{"st":"ok","age_ms":385,"fix":true,"seen":26,"used":18,"bad":0,"pps":21639,"pps_st":"ok","pps_age_ms":421,"raw_bytes":23121007,"reopens":0},
 "time":{"st":"ok","age_ms":385,"utc":"2027-01-01T23:53:50.00Z"},
 "env":{"st":"ok","age_ms":3,"c":23.1,"rh":61.5},
 "power":{"st":"no_supply","age_ms":2,"v":0.896,"a":0.0002,"shunt_ohm":0.10},
 "rtc":{"st":"ok","age_ms":1,"set":true,"battery_on":true,"battery_low":false,"time":"2027-01-01T23:53:56"},
 "batt":{"st":"ok","v":4.10,"host":true,"away_n":0,"away_s":null,"away_min_v":null},
 "store":{"st":"ok","last":4803,"lost":0},
 "ui":{"page":0,"turns":0,"presses":0},
 "crc":"92b37ff8"}
```

It is one line on the wire; it is broken up here to fit. A missing value is `null`, never 0.
`age_ms` is how long ago that module last gave a good answer; `null` means never since the
start. A satellite count is `null` once it is old, even while the GPS itself answers. `reset` is why the board last started. `schema` goes up when a field changes its name
or meaning. Position is never parsed, shown or sent.

**Check the `crc` before you believe a line.** It is the CRC-32 of all the text before `,"crc"`.
When a reader stops for many seconds, or the USB link looks gone for a moment, a line can arrive
with a piece missing and still be valid JSON. **A line with no `crc` is damaged too,** since the
cut can take it along. `damage()` in `read_board.py` does the check, and `log_board.py` keeps
such a line as text, never as a reading. `seq` shows how many were missed. These tools therefore
do not accept lines from v0.4, which had no `crc`.

Some readings have a state of their own:

| State | Meaning |
|---|---|
| time `no_fix` | the GPS says a time, but has not confirmed it |
| rtc `not_set` | the clock module answers, but it stopped at some point: set it |
| power `no_supply` | the chip answers and sees under 3 V, and has seen no supply since the start: probably not wired |
| power `low` | under 3 V, after a supply was seen or while current flows |
| power `over_range` | at or past 3.2 A, the end of the chip's range: the amps are `null` |

**New in v0.6: the board's own battery.** A `batt` block for a single LiPo cell on the
Genesis One's connector, for example
`"batt":{"st":"ok","v":4.05,"host":true,"away_n":1,"away_s":373,"away_min_v":3.85}`.
`v` is the voltage on the battery line.

| batt | Meaning |
|---|---|
| `ok` | 3.4 to 4.4 V, and steady |
| `unsure` | the first 15 s, or 15 s after a sudden drop, such as the USB being pulled or a tired battery sagging |
| `none` | under 2.5 V, which can also be a battery that is empty, or the line is above 3.8 V and keeps dropping by 0.06 V or more: that is the charger with no battery |
| `low`, `high` | under 3.4 V; over 4.4 V, more than one cell can give |

With USB in and no battery, the charger alone shows a healthy-looking 4 V. The steadiness test
tells the two apart on our board with our cell. **We have tried one board and one cell.**
It can be wrong in two ways we know of. A real battery above 3.8 V that sags 0.06 V three times
in 30 s, or has a loose plug, reads `none`. And when a battery is taken out with the USB in,
`ok` stands until the first drop, 5 to 8 s on our board.
`host` says whether a computer is on the USB; a plain charger does not count as one.
`away_s` is how many seconds the board last ran with no computer, and `away_min_v` the lowest
voltage in that time. A restart forgets both.

**New in v0.7: the `store` block** says whether readings are being kept on the board. `last` is
the number of the newest one, and `lost` how many could not be saved since the start.

| store | Meaning |
|---|---|
| `ok` | one reading a minute is being saved |
| `not_ours` | that part of the flash holds something that is not our readings. Nothing is saved until you clear it, so nothing of yours is overwritten |
| `failed`, `off` | the flash did not work, or was not opened. Nothing is saved |

**Coming from v0.4:** `overflow` is gone and `shunt_ohm_assumed` is now `shunt_ohm`. A stopped
clock was `ok` with no time; it is now `not_set`.

## Readings kept on the board

Once a minute the board saves what it knows in its own flash: the time,
every state and every value, and why and when it last started. That goes on when the computer is
off or the cable is out, for as long as the board has power. It keeps at least the newest 49,024
readings, about 34 days, then writes over the oldest. **Position is never saved.**

To fetch them, stop `log_board.py` first, then:

```bash
python3 get_saved.py /dev/serial/by-id/<your board> saved.jsonl
```

Run it again later and it adds only what is new. It writes nothing unless every reading arrived
whole. One file belongs to one board: if the board's readings are not the ones in the file, it refuses,
and you use a new file. To empty the board afterwards, add `--then-clear`: it fetches everything the
board holds once more, and erases only if every reading is in the file, word for word. About 4,000
readings took 18 seconds to fetch on ours. Clearing takes about 8 seconds. In that time there are no live lines, and some GPS
sentences are cut short, so `bad` goes up.

If `store` says `not_ours`, `--erase-unknown` erases what is there. Be sure you do not want it.

- **Saved times come from the GPS, or from the clock module when the GPS has no time;** `utc_from` says which. With neither, the time is `null`, and the running number still gives the order.
- **A clock drifts.** Ours gains 1.0 to 1.3 seconds a day, so set it now and then. The sample line above shows it 6 seconds ahead of the GPS, about 6 days after it was set.
- **Each reading has its own checksum.** One cut short by a power failure is skipped, never guessed. We tested that with 6,000 pretend power cuts on a computer. We also pulled the power by hand 19 times: nothing was lost, but no cut left a half-written reading, so that case has only met the pretend ones.

## Build and flash

Built with arduino-cli 1.6.0, the esp32 core 3.3.13, Adafruit GFX 2.0.1 and Adafruit
ST7735 and ST7789 Library 1.11.0. To install the last three:

```bash
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.13
arduino-cli lib install "Adafruit GFX Library@2.0.1" "Adafruit ST7735 and ST7789 Library@1.11.0"
```

Then:

```bash
arduino-cli compile -b esp32:esp32:axiometa_genesis_one sketches/watchkeeper
arduino-cli upload  -b esp32:esp32:axiometa_genesis_one -p /dev/serial/by-id/<your board> sketches/watchkeeper
```

The sketch does not need the board's extra memory (PSRAM). With it turned off, `PSRAM=disabled`, ours ran
for 90 seconds with every report whole. The builds we test have it on, as the board comes.

**Set the clock once** after the first flash, or its page says NOT SET. List your board first,
as shown in the next section:

```bash
python3 set_rtc.py /dev/serial/by-id/<your board>
```

**Your time zone:** the screen shows Hawaii time (UTC-10). Change `ZONE` and `ZONE_S` at the
top of `sketches/watchkeeper/ui.h`. There is no summer time. The data line is always UTC.

## The other files

- `sketches/`: `bus_lines` (is something holding the I2C bus?), `i2c_scan`, `gps_listen`, `port3_probe`.
- `read_board.py` reads for a few seconds. `log_board.py` logs next to the computer's clock.
- `get_saved.py` fetches the [readings kept on the board](#readings-kept-on-the-board) (v0.7).
- `set_rtc.py` sets the clock module from a Linux computer that is synced to network time. The firmware never sets it by itself.
- `check.sh` runs every check that needs no board: the rules that decide a state, every screen page, and the Python tools.

The Python tools are for Linux. They open only a board whose USB serial number you have
listed, so they never touch the wrong one, and only one of them can hold the board at a time:

```bash
ls /dev/serial/by-id/                              # ..._debug_unit_AA:BB:CC:DD:EE:FF-if00
mkdir -p ~/.config/watchkeeper
echo "AA:BB:CC:DD:EE:FF" >> ~/.config/watchkeeper/boards
python3 read_board.py /dev/serial/by-id/<your board> 10
```

To run the checks, and draw the screens into `build/host/pages.ppm`:

```bash
GFX=~/Arduino/libraries/Adafruit_GFX_Library/src ./check.sh
```

## Help us design the case

There is no enclosure yet, and we would like to hear from anyone who has made one for a
Genesis board. What it has to allow for:

- **GPS antenna:** a clear view of the sky, so nothing metal above it.
- **Temperature sensor:** outside air, away from the board's own heat.
- **Screen and knob:** both on the front, usable without opening the case.
- **USB and battery plug:** both reachable, because modules must only be moved with both unplugged.
- **Clock battery:** replaceable.
- **A spare port or two,** so a module can be added later.

**To start from:** Axiometa says 3D models of its boards and modules are on its product pages, linked
under [What it costs](#what-it-costs). Someone else is writing a
[case generator for the Genesis Mini](https://github.com/yashs03-hub/axiometa-case). We have used neither yet.

Bench use first; a weatherproof one for a field site would come after that. Ideas,
sketches and "we tried that, it did not work" are all welcome: please open an issue.

## Not done yet

- A case: see above.
- How accurate the GPS pulse is.
- Whether the power monitor's volts and amps are right: not compared with a meter.
- Whether the battery volts, the temperature and the humidity are right: not compared with anything we
  trust. They are steady: within a minute they typically move by 0.04 V with the USB in, 0.1 C and 0.2 %.
  Steady is not the same as correct.
- Switching anything. It only watches.

## Version history

| Version | Made on | What changed |
|---|---|---|
| **0.7** | 2027-01-01 | Saves one reading a minute on the board, so a missing computer or a pulled cable no longer means a gap. `get_saved.py` fetches them. New `store` block. |
| **0.6** | 2026-12-29 | The board's own battery: a `batt` block and a screen page. One knob click now turns one page; it took two. The main page shows the battery, and whether a computer is connected. The power page is now called EXT POWER. |
| **0.5** | 2026-12-29 | Every line ends in a checksum, because a line could lose its middle and still look right. New states `not_set` and `over_range`. Every block has an age, and the line has a `schema` number. A sensor dead for 49 days could read ok for a moment; fixed. Lines from v0.4 are not accepted by the new tools. |
| **0.4** | 2026-12-27 | First public version. The board says why it last restarted. |
| 0.3 | 2026-12-27 | Never says the GPS pulse is ok without a GPS. Opens the GPS port again when the GPS goes quiet. |
| 0.2 | 2026-12-27 | The knob and the coloured pages. Satellite counts are empty, not 0, when the GPS is missing. New state `no_supply`. |
| 0.1 | 2026-12-23 | Five modules on one screen, and one line of data a second. |

Versions 0.1 to 0.3 were never published. The number is on the board's last screen but one, and in
`"v"` on every line.

## Licence

[MIT](LICENSE). Not affiliated with Axiometa.
