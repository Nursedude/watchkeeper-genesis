// Draws every page in every state with the firmware's own ui.h, into one picture (PPM on
// stdout), and fails if any text runs past the right or bottom edge.
#include "Arduino.h"
#include "../sketches/watchkeeper/ui.h"
#include <vector>
struct Check : GFXcanvas16 {
  bool over = false; Check() : GFXcanvas16(160, 80) {}
  void drawPixel(int16_t x, int16_t y, uint16_t c) override { if (x < 0 || y < 0 || x >= 160 || y >= 80) over = true; GFXcanvas16::drawPixel(x, y, c); }
  // GFX drops a wholly off-screen letter before drawing it, so watch the cursor too
  size_t write(uint8_t ch) override { if (ch != ' ' && (cursor_x + 5 * textsize_x > 160 || cursor_y + 7 * textsize_y > 80)) over = true; return GFXcanvas16::write(ch); }
};
int main() {
  View ok; ok.time = ok.gps = ok.env = ok.pwr = ok.rtc = ok.pps = "ok"; strcpy(ok.clock, "00:12:34"); strcpy(ok.date, "2026-12-27"); strcpy(ok.rtcClock, "00:12:37");
  ok.fix = true; ok.seen = 23; ok.used = 14; ok.c = 17.9; ok.rh = 67; ok.v = 5.02; ok.a = 1.234; ok.rtcSet = ok.rtcBatt = true; ok.diffKnown = true; ok.diff = 3; ok.upMs = 283000000; ok.turns = -128; ok.presses = 17; ok.version = "0.6"; ok.why = "power on"; ok.cell = 4.05; ok.cellSt = "ok"; ok.host = true; ok.awayN = 2; ok.awayS = 373; ok.awayLow = 3.85;
  ok.store = "ok"; ok.storeN = 48960; ok.version = "0.7";
  View warn = ok; warn.storeLost = 12; warn.time = "no_fix"; warn.fix = false; warn.used = 0; warn.pwr = "no_supply"; warn.v = 0.9; warn.a = 0; warn.pps = "missing"; warn.rtc = "not_set"; warn.rtcSet = false; warn.env = "stale"; warn.c = -12.5; warn.rh = 100; warn.diffKnown = false; warn.why = "brownout"; warn.whyBad = true; warn.cellSt = "unsure"; warn.host = false; warn.cell = 3.9;
  View old = ok; old.time = old.gps = old.env = old.pwr = old.rtc = old.pps = "stale"; old.diffKnown = false; old.a = -3.2; old.v = 26;  old.used = -1; old.why = "power glitch"; old.whyBad = true; old.host = false; old.alone = true; old.cell = 3.31; old.cellSt = "low"; old.awayN = 2; old.awayS = 86399; old.awayLow = 3.31;
  old.store = "not_ours"; View none; none.version = "0.7"; none.cell = 4.06; none.host = true;
  View low = ok; low.cell = 3.21; low.cellSt = "low"; low.host = false; low.alone = true; low.pwr = "low"; low.v = 2.41; low.a = 0.5; low.rtcLow = true;
  low.storeN = 16777215; low.storeLost = 4294967295u;
  View over = ok; over.pwr = "over_range"; over.v = 26; over.over = true; over.cell = 4.62; over.cellSt = "high";
  View oldOver = old; oldOver.over = true;
  // the first four go in the picture; the rest are only checked for size
  std::vector<View> col = {ok, warn, old, none, low, over, oldOver}; const char *name[] = {"ok", "warn", "stale", "missing", "low", "over", "stale + over"};
  const int Z = 2, W = 4 * 168, H = PAGES * 88; std::vector<uint16_t> img(W * H, 0x2104); int bad = 0;
  for (int c = 0; c < (int)col.size(); c++) for (int p = 0; p < PAGES; p++) {
    Check g; draw(g, (Page)p, col[c]);
    if (g.over) { bad++; fprintf(stderr, "OFF THE EDGE: %s / %s\n", PAGE_NAME[p], name[c]); }
    if (c < 4) for (int y = 0; y < 80; y++) for (int x = 0; x < 160; x++) img[(p * 88 + 4 + y) * W + c * 168 + 4 + x] = g.getBuffer()[y * 160 + x];
  }
  printf("P6\n%d %d\n255\n", W * Z, H * Z);
  for (int y = 0; y < H * Z; y++) for (int x = 0; x < W * Z; x++) { uint16_t v = img[y / Z * W + x / Z]; putchar((v >> 11) * 255 / 31); putchar((v >> 5 & 63) * 255 / 63); putchar((v & 31) * 255 / 31); }
  fprintf(stderr, "%d of %d pages run off the edge\n", bad, PAGES * (int)col.size()); return bad != 0;
}
