// Port 6 GPS: listen only (no TX pin is ever attached). Latitude and longitude
// are never parsed or printed. A sentence counts only if its checksum matches.
#include <HardwareSerial.h>
static const int PINS[] = {40, 38};
static const long BAUDS[] = {9600, 115200, 38400, 4800};
static const int PPS = 6;
static HardwareSerial gps(1);
static int pin = -1; static long baud = 0;
static uint32_t bytes = 0, good = 0, bad = 0, lastGood = 0;
static String utc, date, rmc = "none", fixq = "none", used = "none", ant = "not reported", talk;
static int inView[6], best[6]; static const char *SYS[6] = {"GP", "GL", "GA", "GB", "BD", "GQ"};
static volatile uint32_t ppsN = 0, ppsLast = 0, ppsGap = 0;
static void IRAM_ATTR onPps() { uint32_t t = micros(); ppsGap = t - ppsLast; ppsLast = t; ppsN++; }
static String field(const String &s, int n) {
  int a = 0; while (n--) { a = s.indexOf(',', a); if (a < 0) return ""; a++; }
  int b = s.indexOf(',', a); return b < 0 ? s.substring(a) : s.substring(a, b);
}
static void sentence(const String &s) {           // between $ and *, checksum already ok
  String t = s.substring(2, 5);
  if (talk.indexOf(s.substring(0, 5)) < 0 && talk.length() < 90) talk += (talk.length() ? " " : "") + s.substring(0, 5);
  if (t == "RMC") { utc = field(s, 1); rmc = field(s, 2); date = field(s, 9); }
  else if (t == "GGA") { fixq = field(s, 6); used = field(s, 7); }
  else if (t == "TXT") { int p = s.indexOf("ANT"); if (p >= 0) ant = s.substring(p); }
  else if (t == "GSV") for (int k = 0; k < 6; k++) if (s.startsWith(SYS[k])) {
    if (field(s, 2) == "1") best[k] = 0;
    inView[k] = field(s, 3).toInt();
    for (int i = 7; i <= 19; i += 4) best[k] = max(best[k], (int)field(s, i).toInt());
  }
}
static void feed() {
  static String buf;
  while (gps.available()) {
    char c = gps.read(); bytes++;
    if (c == '$') buf = "";
    else if (c == '\n' || c == '\r') {
      int st = buf.indexOf('*');
      if (st > 5) {
        uint8_t x = 0; for (int i = 0; i < st; i++) x ^= buf[i];
        if (x == strtol(buf.substring(st + 1).c_str(), nullptr, 16)) { good++; lastGood = millis(); sentence(buf.substring(0, st)); } else bad++;
      }
      buf = "";
    } else if (buf.length() < 120) buf += c;
  }
}
static void run(uint32_t ms) { uint32_t t = millis(); while (millis() - t < ms) { feed(); delay(2); } }
static void hunt() {
  for (int p : PINS) for (long b : BAUDS) {
    gps.end(); gps.setRxBufferSize(1024); gps.begin(b, SERIAL_8N1, p, -1);
    bytes = good = bad = 0; run(1600);
    Serial.printf("{\"try_pin\":%d,\"baud\":%ld,\"bytes\":%lu,\"good\":%lu,\"bad\":%lu}\n", p, b, (unsigned long)bytes, (unsigned long)good, (unsigned long)bad);
    if (good >= 2) { pin = p; baud = b; return; }
  }
}
void setup() { Serial.begin(115200); delay(2500); pinMode(PPS, INPUT_PULLDOWN); attachInterrupt(PPS, onPps, RISING); }
void loop() {
  if (pin < 0) { hunt(); return; }
  run(2000);
  uint32_t age = millis() - lastGood;
  Serial.printf("{\"up_s\":%lu,\"gps\":\"%s\",\"pin\":%d,\"baud\":%ld,\"good\":%lu,\"bad\":%lu,\"rmc\":\"%s\",\"fixq\":\"%s\",\"used\":\"%s\",\"utc\":\"%s\",\"date\":\"%s\",\"ant\":\"%s\",\"view\":{",
    (unsigned long)(millis() / 1000), age < 3000 ? "ok" : "stale", pin, baud, (unsigned long)good, (unsigned long)bad, rmc.c_str(), fixq.c_str(), used.c_str(), utc.c_str(), date.c_str(), ant.c_str());
  bool first = true;
  for (int k = 0; k < 6; k++) if (inView[k] || best[k]) { Serial.printf("%s\"%s\":[%d,%d]", first ? "" : ",", SYS[k], inView[k], best[k]); first = false; }
  Serial.printf("},\"pps_n\":%lu,\"pps_gap_us\":%lu,\"types\":\"%s\"}\n", (unsigned long)ppsN, (unsigned long)ppsGap, talk.c_str());
}
