# What we learned on the bench

One Genesis One, one Genesis Mini and their modules, December 2026. "Seen once" means
exactly that. We have not looked at schematics for any of this.

## Modules and ports

- **Plugging the GPS module in live restarted the board.** It printed `Brownout detector was triggered`. Seen once. Our guess is the module's start-up current. In two earlier tries, a GPS pulled with the board running stayed silent until the board restarted; we do not know why.
- **A module turned the wrong way can block the others.** The power monitor, reversed in port 4, held SDA and SCL low, so no I2C module answered. It worked once turned round. `sketches/bus_lines` shows this without driving a pin.
- **On a Genesis Mini, a LoRa module was not found at first** (`SX126x init result -2` from Meshtastic). Taking it out and fitting it again cured it. Seating or direction; we do not know which.

## GPS (ATGM336H)

- It talks at **115200 baud**, not the usual 9600.
- **The pulse does reach the connector,** on IO0. The first one came 384 s after the first fix, so a short test can miss it.
- **A fix does not promise a pulse.** Over 24 hours it stopped for up to 10 minutes while the module still reported a fix, nearly always with 6 or fewer satellites in use.

## Clock (PCF8523)

- Ours runs **1.0 to 1.3 seconds a day fast** (about 11 to 15 ppm), measured over 3 days. A second, 2-day run agrees.
- **Battery backup is off by default.** Firmware must turn it on. After that it kept time through each time we cut the USB power.
- Eight seconds after one live re-fit it reported that it had stopped. Seen once, cause unknown.

## Temperature and humidity

- Our module is not I2C. It speaks the DHT11 single-wire format on IO1, so an I2C scan will not find it.

## Rotary encoder

- One click is one full cycle (4 edges).

## Meshtastic on the Genesis Mini

- It needs a 2.8 pre-release; 2.7.26 is older than the board's support. We run 2.8.3.
- **The screen cannot be flipped in 2.8.3.** The setting is saved, but `flipScreenVertically()` in `TFTDisplay.cpp` does nothing for this board, and `connect()` always uses rotation 3.
- Setting the region for the first time turns transmit on, even if it was off. That is Meshtastic's design, not the board's. Fit the antenna first.

## USB

- Through one USB hub (VIA VL813), the computer noticed 5 of 6 replugs late, by up to 4 minutes. Straight into the computer, 3 of 3 were on time. That points at our hub, not the board.

## Firmware traps we fell into

- **`millis()` starts again after 49.7 days.** Our v0.4 judged a sensor's age with it, so one that had been dead that long would have read "ok" for 2.5 seconds, with its old value. Found by a test, not on the bench. v0.5 counts in 64 bits (`esp_timer_get_time()`).
- **The INA219's overflow flag does not mean "too many amps"** unless you set its calibration register. It covers the chip's own current and power sums. Read the shunt voltage yourself, and treat plus or minus 32000 as past the end.
- **A failing supply looks like an unplugged one** if all you check is "under 3 V". Remember whether you have seen a supply.
- **Two programs can open the same serial port on Linux,** and each gets about half the lines. A lock (`flock`) stops that between programs that check it.
- **A long line can lose its middle on the way out over USB, and still look right.** The ESP32-S3's USB serial keeps 256 bytes by default. When the computer stopped asking for a second or two, our 650-byte line lost a piece. We saw one damaged line in about 630 on the bench, then caused it at will by freezing the reader. One of those was valid JSON with two times run together: `"utc":"2026-12-29T12026-12-29T12:25:52"`. `Serial.setTxBufferSize(2048)` before `Serial.begin()` and one write per line, sent only if it fits, cured it for stalls of a second or two. For the rest, every line now ends in a checksum.
