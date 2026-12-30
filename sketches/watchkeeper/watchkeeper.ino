// Watchkeeper v0.7 (Genesis One). Switches no power. It saves one reading a minute in its own flash
// (store.h; "STORE" over USB says how that goes). It writes to one other chip, the RTC,
// and only when told to over USB: "SETRTC 2026-12-24T03:05:00" (UTC; see set_rtc.py).
// One JSON line per second over USB, and the same values on the screen.
// Every reading is "ok", "stale" (last good value is old) or "missing" (null: no
// value is ever invented). Time can also be "no_fix", the clock "not_set", and power "no_supply",
// "low" or "over_range"; the battery "none", "unsure", "low" or "high": see readings.h. "age_ms" is how old a reading is. The knob changes the view, never a setting. Position is never parsed, printed or shown.
#include <Wire.h>
#include <SPI.h>
#include <HardwareSerial.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_partition.h>
#include "store.h"

#define VERSION "0.7-dev"

// as fitted 2026-12-23; encoder 12-27
static const int KNOB_SW = 1, KNOB_A = 14, KNOB_B = 41;    // port 1 (order from upstream's Mini variant)
static const int LCD_CS = 5, LCD_RST = 18, LCD_DC = 21;   // port 5
static const int GPS_RX = 40, PPS = 6;                    // port 6
static const int DHT = 16;                                // port 3 IO1
static const uint8_t INA = 0x40, RTC = 0x68;              // ports 4 and 7
static const float SHUNT_OHM = 0.1f;                      // from Axiometa's product page; not measured

static Adafruit_ST7735 lcd(&SPI, LCD_CS, LCD_DC, LCD_RST);
static HardwareSerial gps(1);

static int64_t now64() { return esp_timer_get_time() / 1000; }   // ms since start; never wraps
static bool gone(const char *s) { return isGone(s); }
static GFXcanvas16 canvas(160, 80);

// ---- GPS ----
static Track tGps, tGga, tGsv; static String utc, date, rmc, used; static Sats sats; static uint32_t badSum = 0;
static const char *SYS[6] = {"GP", "GL", "GA", "GB", "BD", "GQ"};
static volatile uint32_t ppsN = 0, ppsAt = 0;
// One pulse a second is real. Edges closer than 0.5 s are plug contact or noise: not counted.
static void IRAM_ATTR onPps() { uint32_t t = millis(); if (t - ppsAt >= 500) { ppsN = ppsN + 1; ppsAt = t; } }
static int64_t rawAt = 0; static uint32_t rawN = 0, reopens = 0;                     // every byte received, good or not; times the port was reopened
static void gpsOpen() { gps.setRxBufferSize(4096); gps.begin(115200, SERIAL_8N1, GPS_RX, -1); }
static String field(const String &s, int n) {
  int a = 0; while (n--) { a = s.indexOf(',', a); if (a < 0) return ""; a++; }
  int b = s.indexOf(',', a); return b < 0 ? s.substring(a) : s.substring(a, b);
}
static void gpsFeed() {
  static String buf;
  while (gps.available()) {
    char c = gps.read(); rawN++; rawAt = now64();
    if (c == '$') buf = "";
    else if (c == '\n' || c == '\r') {
      int st = buf.indexOf('*');
      if (st > 5) {
        uint8_t x = 0; for (int i = 0; i < st; i++) x ^= buf[i];
        if (x != strtol(buf.substring(st + 1).c_str(), nullptr, 16)) badSum++;
        else {
          String s = buf.substring(0, st), t = s.substring(2, 5);
          if (t == "RMC") { tGps.hit(now64()); utc = field(s, 1); rmc = field(s, 2); date = field(s, 9); }
          else if (t == "GGA") { tGga.hit(now64()); used = field(s, 7); }
          else if (t == "GSV") { for (int k = 0; k < 6; k++) if (s.startsWith(SYS[k])) { tGsv.hit(now64()); sats.hit(k, field(s, 3).toInt(), now64()); } }
        }
      }
      buf = "";
    } else if (buf.length() < 120) buf += c;
  }
}

// ---- temperature / humidity: DHT11 frame, checksum required ----
static Track tEnv; static float degC, rh;
static bool envRead() {
  uint8_t d[5] = {0};
  digitalWrite(DHT, HIGH); pinMode(DHT, OUTPUT_OPEN_DRAIN);
  digitalWrite(DHT, LOW); delay(20); digitalWrite(DHT, HIGH);
  pinMode(DHT, INPUT_PULLUP);
  if (!pulseInLong(DHT, HIGH, 1000)) return false;
  for (int n = 0; n < 40; n++) { unsigned long w = pulseInLong(DHT, HIGH, 300); if (!w) return false; d[n / 8] = (d[n / 8] << 1) | (w > 45); }
  if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4] || !(d[0] | d[1] | d[2] | d[3])) return false;
  float r = d[0] + d[1] / 10.0f, t = d[2] + (d[3] & 0x7F) / 10.0f; if (d[3] & 0x80) t = -t;
  if (r > 100 || t < -20 || t > 60) return false;          // outside what a DHT11 can report
  rh = r; degC = t; return true;
}

// ---- I2C ----
static bool reg(uint8_t a, uint8_t rg, uint8_t *r, int n) {
  Wire.beginTransmission(a); Wire.write(rg);
  if (Wire.endTransmission(false) != 0) return false;
  if ((int)Wire.requestFrom(a, (size_t)n) != n) return false;
  for (int i = 0; i < n; i++) r[i] = Wire.read();
  return true;
}
static Track tPwr; static Power pwr;
static void pwrRead() {
  uint8_t s[2], b[2];
  if (!reg(INA, 0x01, s, 2) || !reg(INA, 0x02, b, 2)) return;
  uint16_t bv = ((uint16_t)b[0] << 8) | b[1];
  if (pwr.read(bv, (int16_t)(((uint16_t)s[0] << 8) | s[1]), SHUNT_OHM)) tPwr.hit(now64());
}
// The pin sees half the battery line. Mean of 16: one reading is noisy.
static float cellRead() { uint32_t mv = 0; for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(VBAT_SENSE); return mv / 8000.0f; }
static Away away; static Cell cell;
static Track tRtc; static bool rtcSet = false, rtcBatt = false, rtcLow = false; static char rtcTime[20] = "";
static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static void rtcRead() {
  uint8_t r[10];
  if (!reg(RTC, 0x00, r, 10)) return;
  tRtc.hit(now64());
  rtcSet = !(r[3] & 0x80);                                 // OS flag: the clock stopped at some point
  uint8_t pm = r[2] >> 5; rtcBatt = pm != 7 && pm != 2 && pm != 3 && pm != 6;  // battery switchover enabled?
  rtcLow = r[2] & 0x04;                                    // battery low or absent; only means something with rtcBatt
  snprintf(rtcTime, sizeof rtcTime, "20%02d-%02d-%02dT%02d:%02d:%02d", bcd(r[9]), bcd(r[8] & 0x1F), bcd(r[6] & 0x3F), bcd(r[5] & 0x3F), bcd(r[4] & 0x7F), bcd(r[3] & 0x7F));
}

// Set the RTC, enable its battery switchover, read it back. STOP holds the divider;
// after release the first tick comes ~0.508 s later, and the sender times for that.
static bool wr(uint8_t rg, const uint8_t *d, int n) {
  Wire.beginTransmission(RTC); Wire.write(rg); Wire.write(d, n); return Wire.endTransmission(true) == 0;
}
static uint8_t toBcd(int v) { return (v / 10) << 4 | (v % 10); }
static void setRtc(const char *c) {
  int Y, M, D, h, m, s, used = 0;
  if (sscanf(c, "SETRTC %4d-%2d-%2dT%2d:%2d:%2d%n", &Y, &M, &D, &h, &m, &s, &used) != 6 || c[used] ||
      Y < 2026 || Y > 2099 || M < 1 || M > 12 || D < 1 || D > 31 || h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) {
    Serial.println("{\"setrtc\":\"refused\",\"why\":\"bad format or range\"}"); return;
  }
  static const int T[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int y = Y - (M < 3), wd = (y + y / 4 - y / 100 + y / 400 + T[M - 1] + D) % 7;
  uint8_t stop = 0x20, go = 0x00, pm = 0x00;               // PM 000: battery switchover and low-battery check on
  uint8_t t[7] = {toBcd(s), toBcd(m), toBcd(h), toBcd(D), (uint8_t)wd, toBcd(M), toBcd(Y - 2000)};
  bool ok = wr(0x00, &stop, 1); ok &= wr(0x03, t, 7); ok &= wr(0x02, &pm, 1); ok &= wr(0x00, &go, 1);
  uint8_t b[10]; bool back = reg(RTC, 0x00, b, 10);
  bool same = back && b[0] == 0 && (b[2] & 0xE0) == 0 && b[3] == t[0] && b[4] == t[1] && b[5] == t[2] && b[6] == t[3] && b[8] == t[5] && b[9] == t[6];
  Serial.printf("{\"setrtc\":\"%s\",\"wrote\":%s,\"readback\":%s}\n", ok && same ? "ok" : "FAILED", ok ? "true" : "false", same ? "true" : "false");
}
// ---- readings kept on the board: one a minute, in the part of the flash set aside for files ----
#ifndef SAVE_S
#define SAVE_S 60                                          // a build that measures the flash uses 1
#endif
#ifndef SAVE_ROOM
#define SAVE_ROOM 0xFFFFFFFF                               // and 8192, so that every erase meets written flash
#endif
static Times took;
struct Flash {
  const esp_partition_t *p = nullptr;
  static uint32_t since(int64_t t) { return (uint32_t)(esp_timer_get_time() - t); }
  uint32_t size() { if (!p) p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr); return p ? min(p->size, (uint32_t)SAVE_ROOM) : 0; }
  bool read(uint32_t at, void *o, uint32_t n) { return p && esp_partition_read(p, at, o, n) == ESP_OK; }
  bool write(uint32_t at, const void *b, uint32_t n) { int64_t t = esp_timer_get_time(); bool ok = p && esp_partition_write(p, at, b, n) == ESP_OK; took.write = max(took.write, since(t)); return ok; }
  bool erase(uint32_t at) { int64_t t = esp_timer_get_time(); bool ok = p && esp_partition_erase_range(p, at, SECTOR) == ESP_OK; took.erase = max(took.erase, since(t)); took.erases++; return ok; }
};
static Flash flash; static Ring<Flash> ring(flash); static Turn turn; static Reading pending; static Handover hand;

static void sendLine(char *s, int n);
static void hostFeed() {
  static char b[48]; static size_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { b[n] = 0; if (!strncmp(b, "SETRTC ", 7)) setRtc(b);
      else if (!strncmp(b, "STORE", 5)) { static char o[512]; int k = storeLine(o, sizeof o - 2, ring, turn, took); if (k > 0) sendLine(o, k); }
      else if (!strncmp(b, "SAVED ", 6)) hand.begin(ring, strtoul(b + 6, nullptr, 10));
      else if (!strncmp(b, "CLEARSAVED ", 11)) {             // about 20 s without a live line
        bool yes = clearAsked(b + 11, ring.last), ok = yes && ring.clear(); hand.on = false; if (ok) turn.due = 0;
        static char o[96]; int k = snprintf(o, sizeof o - 2, "{\"clearsaved\":\"%s\"}", ok ? "ok" : yes ? "failed" : "refused"); sendLine(o, k);
      }
      n = 0; }
    else if (n < sizeof b - 1) b[n++] = c;
  }
}

// ---- knob: view only. Quadrature in interrupts, so slow reads never lose a click ----
static volatile int32_t quad = 0; static volatile uint8_t quadLast = 3; static volatile uint32_t presses = 0, pressAt = 0;
static void IRAM_ATTR onKnob() {
  static const DRAM_ATTR int8_t STEP[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t now = (digitalRead(KNOB_A) << 1) | digitalRead(KNOB_B);
  quad = quad + STEP[(quadLast << 2) | now]; quadLast = now;
}
static void IRAM_ATTR onPress() { uint32_t t = millis(); if (t - pressAt > 200 && !digitalRead(KNOB_SW)) presses = presses + 1; pressAt = t; }
static Page page = HOME; static long turns = 0;
static bool knobFeed() {                                   // true = the view changed
  static Knob knob; static uint32_t pressed = 0; bool ch = false;
  int d = knob.clicks(quad);
  if (d) { turns += d; page = (Page)(((page + d) % PAGES + PAGES) % PAGES); ch = true; }
  if (presses != pressed) { pressed = presses; page = HOME; ch = true; }
  return ch;
}

static long epoch(int Y, int M, int D, int h, int m, int s) {   // UTC seconds
  Y -= M <= 2; long era = Y / 400, yoe = Y - era * 400, doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  return (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400L + h * 3600L + m * 60 + s;
}
static void local(long e, char *clk, char *day) {
  time_t t = e + ZONE_S; struct tm q; gmtime_r(&t, &q);
  strftime(clk, 9, "%H:%M:%S", &q); if (day) strftime(day, 16, "%Y-%m-%d", &q);
}

// ---- screen: write only, so the board cannot tell whether it is fitted ----
// Why the board last started, in the chip's own words. The RESET button may also read as
// "power on". Never more than 13 letters: it has to fit the screen.
static const char *resetWhy() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog";
    case ESP_RST_SW: return "software";
    case ESP_RST_USB: return "usb reset";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    default: return "unknown";
  }
}
static bool resetBad(const char *w) { return !strcmp(w, "brownout") || !strcmp(w, "crash") || !strcmp(w, "watchdog") || !strcmp(w, "power glitch"); }

static View view;
static void show() { draw(canvas, page, view); lcd.drawRGBBitmap(0, 0, canvas.getBuffer(), 160, 80); }

// One line, one write. The USB code keeps 256 bytes by default, and when the computer is slow
// to ask for a moment it cuts what does not fit. So: room for three lines, and a line that
// does not fit is skipped, which shows as a gap in "seq". With nobody listening only the
// newest line is kept, so a reader is not handed old ones as new. One line can still arrive
// cut: when a reader stops for many seconds, starts in the middle of one, or when the USB code
// reads "unplugged" for a moment on a good cable. The checksum in the line is there for those.
static const size_t USB_ROOM = 2048;
static void sendLine(char *s, int n) {                     // s has room for two more
  s[n++] = '\r'; s[n++] = '\n';
  if (!Serial.isConnected()) Serial.flush();               // not connected: this empties the buffer
  if (Serial.availableForWrite() >= n) Serial.write((const uint8_t *)s, n);
}

void setup() {
  Serial.setTxBufferSize(USB_ROOM); Serial.begin(115200);
  { int64_t t = esp_timer_get_time(); ring.open(); took.open = Flash::since(t); }
  Wire.begin(SDA, SCL, 100000); Wire.setTimeOut(50);
  gpsOpen();
  pinMode(PPS, INPUT_PULLDOWN); attachInterrupt(PPS, onPps, RISING);
  pinMode(DHT, INPUT_PULLUP);
  SPI.begin(SCK, -1, MOSI, -1);
  lcd.initR(INITR_MINI160x80); lcd.setSPISpeed(8000000);
  lcd.setRotation(1); lcd.setTextWrap(false); lcd.setTextSize(2); lcd.fillScreen(ST77XX_BLACK);
  canvas.fillScreen(BLACK);                                // colour check: each word in its own colour
  put(canvas, 6, 0, 2, RED, "RED"); put(canvas, 6, 16, 2, GREEN, "GREEN"); put(canvas, 6, 32, 2, 0x001F, "BLUE"); put(canvas, 6, 48, 2, YELLOW, "YELLOW"); put(canvas, 6, 64, 2, WHITE, "v" VERSION);
  lcd.drawRGBBitmap(0, 0, canvas.getBuffer(), 160, 80);
  pinMode(KNOB_SW, INPUT_PULLUP); pinMode(KNOB_A, INPUT_PULLUP); pinMode(KNOB_B, INPUT_PULLUP); delay(2);
  quadLast = (digitalRead(KNOB_A) << 1) | digitalRead(KNOB_B);
  attachInterrupt(KNOB_A, onKnob, CHANGE); attachInterrupt(KNOB_B, onKnob, CHANGE); attachInterrupt(KNOB_SW, onPress, FALLING);
  uint32_t t = millis(); while (millis() - t < 4000) { gpsFeed(); delay(2); }
}

void loop() {
  static uint32_t next = millis(), envNext = 0, seq = 0;
  gpsFeed(); hostFeed();
  if (knobFeed()) show();
  if (turn.go(now64(), rawAt)) ring.save(pending);
  if (hand.on) {                                           // saved readings, only while the live line still has room
    static char o[640]; if (away.out && away.counted) hand.on = false; else if (Serial.isConnected() && Serial.availableForWrite() >= 1700) { int k = hand.next(o, sizeof o - 2, ring); if (k > 0) sendLine(o, k); }
  }
  if ((int32_t)(millis() - next) < 0) { delay(2); return; }
  next += 1000; if ((int32_t)(millis() - next) > 0) next = millis() + 1000;
  if ((int32_t)(millis() - envNext) >= 0) { envNext = millis() + 3000; if (envRead()) tEnv.hit(now64()); gpsFeed(); }
  pwrRead(); rtcRead();

  const int64_t T = now64();
  const char *sg = tGps.st(T, 2500, 30000), *se = tEnv.st(T, 7000, 60000), *sp = pwr.st(tPwr.st(T, 2500, 30000)), *sr = rtcState(tRtc.st(T, 2500, 30000), rtcSet);
  static uint32_t ppsSeen = 0; static Track tPps; if (ppsN != ppsSeen) { ppsSeen = ppsN; tPps.hit(T - (uint32_t)(millis() - ppsAt)); }   // when it came, not when we looked
  const char *spp = tPps.st(T, 2500, 30000);
  if (gone(sg)) spp = "missing"; else if (!isOk(sg) && isOk(spp)) spp = "stale";   // no GPS, no trusted pulse
  // GPS missing: reopen our serial port every 20 s. raw_bytes growing only after a reopen = our
  // port was stuck; raw_bytes flat through several reopens = the module is not talking.
  static uint32_t openAt = 0;
  if (!gone(sg)) openAt = millis(); else if (millis() - openAt > 20000) { gps.end(); gpsOpen(); reopens++; openAt = millis(); }
  bool fix = rmc == "A", timed = utc.length() >= 6 && date.length() == 6;
  // time: "ok" only with a fix; "no_fix" = the GPS says a time but has not confirmed it
  const char *stm = gone(sg) || !timed ? "missing" : !isOk(sg) ? "stale" : fix ? "ok" : "no_fix";

  View &w = view;                                          // the screen and the data line both come from this
  w.time = stm; w.gps = sg; w.env = se; w.pwr = sp; w.rtc = sr; w.pps = spp;
  tGps.age(T, w.gpsAge, sizeof w.gpsAge); tPps.age(T, w.ppsAge, sizeof w.ppsAge); tEnv.age(T, w.envAge, sizeof w.envAge);
  tPwr.age(T, w.pwrAge, sizeof w.pwrAge); tRtc.age(T, w.rtcAge, sizeof w.rtcAge); strcpy(w.timeAge, timed ? w.gpsAge : "null");
  w.fix = fix; w.bad = badSum; w.pulses = ppsN; w.raw = rawN; w.reopens = reopens;
  w.seen = countKnown(sg, tGsv.st(T, 7000, 30000)) ? sats.seen() : -1;
  w.used = countKnown(sg, tGga.st(T, 2500, 30000)) && used.length() ? (int)used.toInt() : -1;
  cell.hit(cellRead(), T); w.cell = cell.v; w.cellSt = cell.st(T); w.host = Serial.isPlugged();   // a computer; a plain charger does not count
  away.tick(w.host, T, w.cell); w.awayN = away.n; w.awayS = (long)(away.ms / 1000); w.awayLow = away.low; w.alone = away.out && away.counted;
  w.store = ring.st; w.storeN = ring.last; w.storeLost = ring.lost;
  w.c = degC; w.rh = rh; w.v = pwr.v; w.a = pwr.a; w.over = pwr.over; w.shunt = SHUNT_OHM;
  w.rtcSet = rtcSet; w.rtcBatt = rtcBatt; w.rtcLow = rtcLow; strcpy(w.rtcUtc, rtcTime);
  w.seq = ++seq; w.upMs = T; w.page = (int)page; w.turns = turns; w.presses = presses; w.version = VERSION; w.why = resetWhy(); w.whyBad = resetBad(w.why);
  long g = 0, k = 0;
  if (!gone(stm)) {
    snprintf(w.utc, sizeof w.utc, "20%s-%s-%sT%s:%s:%sZ", date.substring(4, 6).c_str(), date.substring(2, 4).c_str(), date.substring(0, 2).c_str(), utc.substring(0, 2).c_str(), utc.substring(2, 4).c_str(), utc.substring(4).c_str());
    g = epoch(2000 + date.substring(4, 6).toInt(), date.substring(2, 4).toInt(), date.substring(0, 2).toInt(), utc.substring(0, 2).toInt(), utc.substring(2, 4).toInt(), utc.substring(4, 6).toInt()); local(g, w.clock, w.date);
  }
  if (!gone(sr) && rtcSet) { k = epoch(atoi(rtcTime), atoi(rtcTime + 5), atoi(rtcTime + 8), atoi(rtcTime + 11), atoi(rtcTime + 14), atoi(rtcTime + 17)); local(k, w.rtcClock, nullptr); }
  w.diffKnown = isOk(stm) && isOk(sr) && rtcSet; w.diff = k - g;   // can be off by 1 s: the two are read moments apart
  if (turn.have && T >= turn.due) ring.lost++;              // the last one never got its turn
  if (turn.take(T, SAVE_S * 1000LL)) pending = take(w, g, k);
  static char out[1024];
  int len = line(out, sizeof out - 2, w); if (len > 0) sendLine(out, len);
  show();
}
