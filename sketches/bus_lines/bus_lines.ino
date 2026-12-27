// Why are SDA/SCL low? Inputs only: this sketch never drives a pin.
// Each pin is read three ways: bare, with the chip's weak pull-up (~45k), with
// its weak pull-down. up=1,down=0 -> free (nothing attached, no pull-up)
// up=1,down=1 -> a real pull-up is there (a healthy I2C line)
// up=0,down=0 -> something is holding the line low, harder than 45k
struct P { const char *n; int g; };
static const P pins[] = {
  {"SDA", 47}, {"SCL", 48},
  {"P1_0_ctl", 1}, {"P1_1_ctl", 14}, {"P1_2_ctl", 41}, {"P2_1_ctl", 15}, {"P8_0_ctl", 8},  // empty ports
  {"MOSI", 11}, {"MISO_SCK_a", 12}, {"MISO_SCK_b", 13},
  {"P3_1", 16}, {"P4_1", 17}, {"P6_1", 40}, {"P6_2", 38}, {"P7_0", 7}, {"P7_1", 9}, {"P7_2", 39},
};
static int highs(int g, int mode) {  // of 100 reads, after 5 ms to settle
  pinMode(g, mode); delay(5);
  int h = 0;
  for (int i = 0; i < 100; i++) { h += digitalRead(g); delayMicroseconds(20); }
  return h;
}
void setup() { Serial.begin(115200); delay(500); }
void loop() {
  Serial.printf("{\"up_ms\":%lu", (unsigned long)millis());
  for (auto &p : pins) {
    int b = highs(p.g, INPUT), u = highs(p.g, INPUT_PULLUP), d = highs(p.g, INPUT_PULLDOWN);
    pinMode(p.g, INPUT);
    const char *v = (u > 95 && d < 5) ? "free" : (u > 95 && d > 95) ? "pulled_up" : (u < 5 && d < 5) ? "held_low" : "mixed";
    Serial.printf(",\n  \"%s\":[%d,%d,%d,\"%s\"]", p.n, b, u, d, v);
  }
  Serial.println("}");
  delay(1500);
}
