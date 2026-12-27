// Watchkeeper step 2: I2C scan for the Genesis One.
//
// Read-only on the modules: it never sets the clock, a calibration or a config.
// One JSON line per pass, every 2 s. Two kinds of fact, kept apart:
//   "found"  an address that ACKed. That proves a chip answers, NOT which chip.
//   "id"     what the chip said when asked a question only one family answers.
// A bus fault is reported as a fault, never as "no modules".

#include <Wire.h>

// GPIO 47 / 48, shared by every port. SDA and SCL come from the board's own pin
// map in Espressif's core, and are printed so the log shows what was used.
static const int PIN_SDA = SDA;
static const int PIN_SCL = SCL;

static uint32_t pass_no = 0;

static uint8_t crc8(const uint8_t *d, int n) {  // Sensirion: poly 0x31, init 0xFF
  uint8_t c = 0xFF;
  for (int i = 0; i < n; i++) {
    c ^= d[i];
    for (int b = 0; b < 8; b++) c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x31) : (uint8_t)(c << 1);
  }
  return c;
}

static bool cmd(uint8_t addr, const uint8_t *w, int wn) {
  Wire.beginTransmission(addr);
  Wire.write(w, wn);
  return Wire.endTransmission(true) == 0;
}

static bool rd(uint8_t addr, uint8_t *r, int rn) {
  if ((int)Wire.requestFrom(addr, (size_t)rn) != rn) return false;
  for (int i = 0; i < rn; i++) r[i] = Wire.read();
  return true;
}

static bool reg(uint8_t addr, uint8_t rg, uint8_t *r, int rn) {
  Wire.beginTransmission(addr);
  Wire.write(rg);
  if (Wire.endTransmission(false) != 0) return false;
  return rd(addr, r, rn);
}

// Six bytes = two CRC-guarded words, the Sensirion serial-number shape.
static bool sensirion6(const uint8_t *r) {
  return crc8(r, 2) == r[2] && crc8(r + 3, 2) == r[5];
}

static String identify(uint8_t a) {
  uint8_t r[8];
  char s[96];

  if (a == 0x44 || a == 0x45 || a == 0x46) {
    const uint8_t sht4[] = {0x89};
    if (cmd(a, sht4, 1)) {
      delay(10);
      if (rd(a, r, 6) && sensirion6(r)) return "SHT4x (serial read, CRC ok)";
    }
    const uint8_t sht3[] = {0x37, 0x80};
    if (cmd(a, sht3, 2)) {
      delay(10);
      if (rd(a, r, 6) && sensirion6(r)) return "SHT3x (serial read, CRC ok)";
    }
    return "unknown (not SHT3x or SHT4x)";
  }
  if (a == 0x70) {
    const uint8_t wake[] = {0x35, 0x17}, id[] = {0xEF, 0xC8};
    cmd(a, wake, 2);
    delay(2);
    if (cmd(a, id, 2) && rd(a, r, 3) && crc8(r, 2) == r[2] &&
        ((((uint16_t)r[0] << 8) | r[1]) & 0x083F) == 0x0807)
      return "SHTC3 (id register, CRC ok)";
    return "unknown (not SHTC3)";
  }
  if (a == 0x38) {
    const uint8_t st[] = {0x71};
    if (cmd(a, st, 1) && rd(a, r, 1)) {
      // The AHT family has no id register, so this one stays a "likely".
      snprintf(s, sizeof s, "AHT10/20/21 likely (no id register), status 0x%02X", r[0]);
      return s;
    }
    return "unknown (no AHT status)";
  }
  if (a == 0x76 || a == 0x77) {
    if (reg(a, 0xD0, r, 1)) {
      const char *n = r[0] == 0x60 ? "BME280" : r[0] == 0x58 ? "BMP280" : r[0] == 0x61 ? "BME680" : "unknown";
      snprintf(s, sizeof s, "%s (id 0x%02X)", n, r[0]);
      return s;
    }
    return "unknown (no id)";
  }
  if (a >= 0x40 && a <= 0x4F) {
    if (reg(a, 0x00, r, 2)) {
      uint16_t c = ((uint16_t)r[0] << 8) | r[1];
      // 0x399F is the INA219's power-on config. Si7021 / HTU21 also live at 0x40.
      snprintf(s, sizeof s, c == 0x399F ? "INA219 (power-on config 0x%04X)" : "unknown (reg0 0x%04X, INA219 expects 0x399F)", c);
      return s;
    }
    return "unknown (reg0 unreadable)";
  }
  if (a == 0x68) {
    // Raw registers only. PCF8523 has no id register: 0x03 = seconds with OS
    // ("oscillator stopped") in bit 7, 0x02 = Control_3 with BLF (battery low) in bit 2.
    if (reg(a, 0x00, r, 8)) {
      snprintf(s, sizeof s, "clock-like, regs 00-07 = %02X %02X %02X %02X %02X %02X %02X %02X",
               r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
      return s;
    }
    return "unknown (registers unreadable)";
  }
  return "unknown (no test for this address)";
}

void setup() {
  Serial.begin(115200);
  delay(500);
}

void loop() {
  pass_no++;

  // Line levels before the bus is driven. Both should idle high; a low line is a
  // short, a stuck chip or a missing pull-up, and a scan would then mean nothing.
  Wire.end();
  pinMode(PIN_SDA, INPUT);
  pinMode(PIN_SCL, INPUT);
  delay(2);
  int sda = digitalRead(PIN_SDA), scl = digitalRead(PIN_SCL);

  bool begun = Wire.begin(PIN_SDA, PIN_SCL, 100000);
  Wire.setTimeOut(50);

  uint8_t hits[112];
  int n = 0, nack = 0, err = 0;
  if (begun) {
    for (uint8_t a = 0x08; a <= 0x77; a++) {
      Wire.beginTransmission(a);
      uint8_t e = Wire.endTransmission(true);
      if (e == 0) hits[n++] = a;
      else if (e == 2) nack++;
      else err++;
    }
  }
  const char *bus = !begun ? "begin_failed" : (!sda || !scl) ? "line_low" : err ? "errors" : "ok";

  Serial.printf("{\"scan\":%lu,\"up_ms\":%lu,\"sda\":%d,\"scl\":%d,\"idle\":[%d,%d],\"bus\":\"%s\",\"nack\":%d,\"err\":%d,\"found\":[",
                (unsigned long)pass_no, (unsigned long)millis(), PIN_SDA, PIN_SCL, sda, scl, bus, nack, err);
  for (int i = 0; i < n; i++) {
    String id = identify(hits[i]);
    Serial.printf("%s{\"addr\":\"0x%02X\",\"id\":\"%s\"}", i ? "," : "", hits[i], id.c_str());
  }
  Serial.println("]}");
  delay(2000);
}
