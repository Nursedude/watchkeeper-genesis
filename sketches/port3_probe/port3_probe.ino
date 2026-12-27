// Is the port 3 temperature module there, but not a plain I2C chip?
// 1) line states of port 3's own pins  2) wake-then-probe for sleeping I2C chips
// 3) the DHT/AM23xx single-wire question on each port 3 pin (open drain: only
//    ever pulls low, never drives high), accepted only if the checksum matches.
#include <Wire.h>
static const int P3[3] = {3, 16, 45};
static int highs(int g, int m) { pinMode(g, m); delay(5); int h = 0; for (int i = 0; i < 100; i++) { h += digitalRead(g); delayMicroseconds(20); } return h; }
static uint8_t probe(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission(true); }
static String dht(int g) {
  uint8_t d[5] = {0};
  pinMode(g, INPUT_PULLUP); delay(2);
  digitalWrite(g, HIGH); pinMode(g, OUTPUT_OPEN_DRAIN);
  digitalWrite(g, LOW); delay(20); digitalWrite(g, HIGH);
  pinMode(g, INPUT_PULLUP);
  if (!pulseInLong(g, HIGH, 1000)) return "no reply";       // the ~80 us "I'm here" pulse
  int n = 0;
  for (; n < 40; n++) { unsigned long w = pulseInLong(g, HIGH, 300); if (!w) break; d[n / 8] = (d[n / 8] << 1) | (w > 45); }
  char s[80];
  bool ok = n == 40 && (uint8_t)(d[0] + d[1] + d[2] + d[3]) == d[4] && (d[0] | d[1] | d[2] | d[3]);
  snprintf(s, sizeof s, "%s bits=%d %02X %02X %02X %02X %02X", ok ? "CHECKSUM OK" : "bad", n, d[0], d[1], d[2], d[3], d[4]);
  return s;
}
void setup() { Serial.begin(115200); delay(1500); Wire.begin(SDA, SCL, 100000); Wire.setTimeOut(50); }
void loop() {
  Serial.printf("{\"up_ms\":%lu,\"p3\":[", (unsigned long)millis());
  for (int i = 0; i < 3; i++) { int b = highs(P3[i], INPUT), u = highs(P3[i], INPUT_PULLUP), d = highs(P3[i], INPUT_PULLDOWN); pinMode(P3[i], INPUT); Serial.printf("%s[%d,%d,%d]", i ? "," : "", b, u, d); }
  Wire.beginTransmission(0x70); Wire.write(0x35); Wire.write(0x17); int w = Wire.endTransmission(true); delay(1);
  int shtc3 = probe(0x70);
  probe(0x5C); delay(2); int am = probe(0x5C);
  Serial.printf("],\"shtc3_wake\":%d,\"shtc3\":%d,\"am2320\":%d,\"ina219_ctl\":%d,\"wire1\":[", w, shtc3, am, probe(0x40));
  for (int i = 0; i < 3; i++) Serial.printf("%s\"%s\"", i ? "," : "", dht(P3[i]).c_str());
  Serial.println("]}");
  delay(2500);
}
