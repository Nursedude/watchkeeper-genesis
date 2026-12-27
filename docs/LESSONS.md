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

- Ours runs **1.0 to 1.3 seconds a day fast** (about 11 to 15 ppm), measured over 3 days.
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
