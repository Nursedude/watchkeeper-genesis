// The screen, drawn into memory first so it never flickers. No hardware in here:
// host_preview/ builds this same file on the Pi and saves every page as a picture.
// Colour rule: a value has its page's colour only when its state is ok.
// Yellow = old or not confirmed. Red = missing. No page colour is near yellow or red.
#pragma once
#include <Adafruit_GFX.h>

enum Page { HOME, TIME, SATS, CLIMATE, POWER, CLOCK, BOARD, PAGES };
static const char *const PAGE_NAME[PAGES] = {"HOME", "TIME (HST)", "GPS", "CLIMATE", "POWER", "RTC CLOCK", "BOARD"};
static const uint16_t WHITE = 0xFFFF, BLACK = 0, GREY = 0x8410, DIM = 0x4208, GREEN = 0x07E0, YELLOW = 0xFFE0, RED = 0xF800;
static const uint16_t PAGE_COL[PAGES] = {WHITE, WHITE, 0x5D9F, 0x07FF, 0xFB9F, 0xB4BF, 0xBDF7};

struct View {
  const char *time = "missing", *gps = "missing", *env = "missing", *pwr = "missing", *rtc = "missing", *pps = "missing";
  char clock[9] = "", date[16] = "";               // HST, from the GPS
  bool fix = false; int seen = -1, used = -1;      // -1 = not known
  uint32_t bad = 0, pulses = 0;
  float c = 0, rh = 0, v = 0, a = 0; bool overflow = false;
  bool rtcSet = false, rtcBatt = false, rtcLow = false; char rtcClock[9] = "";
  bool diffKnown = false; long diff = 0;           // RTC minus GPS, whole seconds
  uint32_t upS = 0; long turns = 0; uint32_t presses = 0; const char *version = "";
  const char *why = "unknown"; bool whyBad = false; // what caused the last restart
};

static bool isOk(const char *s) { return s[0] == 'o'; }
static bool isGone(const char *s) { return s[0] == 'm'; }
static uint16_t stateCol(const char *s) { return isOk(s) ? GREEN : isGone(s) ? RED : YELLOW; }
static uint16_t valueCol(const char *s, Page p) { return isOk(s) ? PAGE_COL[p] : stateCol(s); }

static void put(GFXcanvas16 &g, int x, int y, int size, uint16_t col, const char *s) {
  g.setTextSize(size); g.setTextColor(col); g.setCursor(x, y); g.print(s);
}
static void num(char *o, size_t n, int v) { if (v < 0) snprintf(o, n, "?"); else snprintf(o, n, "%d", v); }

static void homeRow(GFXcanvas16 &g, int n, const char *st, Page p, const char *s) {
  g.fillRect(0, n * 16 + 1, 4, 14, stateCol(st));
  put(g, 6, n * 16, 2, valueCol(st, p), s);
}

static void draw(GFXcanvas16 &g, Page p, const View &w) {
  char t[24], u[8], n[8];
  g.setTextWrap(false); g.fillScreen(BLACK);
  num(u, sizeof u, w.used); num(n, sizeof n, w.seen);

  if (p == HOME) {
    homeRow(g, 0, w.time, TIME, isGone(w.time) ? "--:--:-- HST" : (snprintf(t, sizeof t, "%s HST", w.clock), t));
    if (isGone(w.env)) snprintf(t, sizeof t, "TEMP missing"); else snprintf(t, sizeof t, "%.1fC %.0f%%", w.c, w.rh);
    homeRow(g, 1, w.env, CLIMATE, t);
    if (isGone(w.pwr)) snprintf(t, sizeof t, "PWR missing"); else if (w.pwr[0] == 'n') snprintf(t, sizeof t, "PWR no supply"); else if (fabsf(w.a) < 1) snprintf(t, sizeof t, "%.2fV %.0fmA", w.v, w.a * 1000); else snprintf(t, sizeof t, "%.2fV %.1fA", w.v, w.a);
    homeRow(g, 2, w.pwr, POWER, t);
    if (isGone(w.gps)) snprintf(t, sizeof t, "GPS missing"); else if (w.fix) snprintf(t, sizeof t, "GPS fix %s/%s", u, n); else snprintf(t, sizeof t, "GPS sees %s", n);
    homeRow(g, 3, isOk(w.gps) && !w.fix ? "no_fix" : w.gps, SATS, t);
    if (isGone(w.rtc)) snprintf(t, sizeof t, "RTC missing"); else if (!w.rtcSet) snprintf(t, sizeof t, "RTC not set"); else snprintf(t, sizeof t, "RTC %s", w.rtcClock);
    homeRow(g, 4, isOk(w.rtc) && !w.rtcSet ? "not_set" : w.rtc, CLOCK, t);
    return;
  }

  // title bar in the page's colour, with one dot per page
  g.fillRect(0, 0, 160, 13, PAGE_COL[p]); put(g, 3, 3, 1, BLACK, PAGE_NAME[p]);
  for (int i = 0; i < PAGES; i++) { int x = 157 - (PAGES - i) * 8; if (i == p) g.fillRect(x, 4, 6, 6, BLACK); else g.drawRect(x, 4, 6, 6, DIM); }

  const char *st = p == TIME ? w.time : p == SATS ? w.gps : p == CLIMATE ? w.env : p == POWER ? w.pwr : p == CLOCK ? w.rtc : "ok";
  uint16_t col = valueCol(st, p);
  if (isGone(st)) { put(g, 20, 32, 3, RED, "MISSING"); put(g, 6, 66, 1, GREY, "no answer from the module"); return; }

  switch (p) {
    case TIME:
      put(g, 8, 18, 3, col, w.clock); put(g, 20, 46, 2, col, w.date);
      put(g, 6, 68, 1, stateCol(st), isOk(st) ? "GPS time, confirmed" : st[0] == 's' ? "OLD: GPS went quiet" : "NOT confirmed: no fix"); break;
    case SATS:
      put(g, 6, 16, 2, !isOk(st) || !w.fix ? YELLOW : GREEN, !isOk(st) ? "OLD DATA" : w.fix ? "FIX" : "NO FIX");
      snprintf(t, sizeof t, "using %s", u); put(g, 6, 32, 2, col, t);
      snprintf(t, sizeof t, "sees  %s", n); put(g, 6, 48, 2, col, t);
      put(g, 6, 64, 2, stateCol(w.pps), isOk(w.pps) ? "pulse ok" : "no pulse"); break;
    case CLIMATE:
      snprintf(t, sizeof t, "%.1f C", w.c); put(g, 8, 18, 3, col, t);
      snprintf(t, sizeof t, "%.0f F  %.0f%%", w.c * 9 / 5 + 32, w.rh); put(g, 8, 46, 2, col, t);
      put(g, 6, 68, 1, stateCol(st), isOk(st) ? "sensor ok" : "OLD reading"); break;
    case POWER:
      snprintf(t, sizeof t, "%.2f V", w.v); put(g, 8, 18, 3, col, t);
      if (st[0] == 'n') put(g, 8, 46, 2, YELLOW, "no supply"); else { snprintf(t, sizeof t, "%.0f mA", w.a * 1000); put(g, 8, 46, 2, col, t); }
      put(g, 6, 68, 1, w.overflow ? RED : isOk(st) ? GREY : YELLOW, w.overflow ? "OVER RANGE" : st[0] == 's' ? "OLD reading" : st[0] == 'n' ? "chip answers, not wired?" : "mA assumes 0.1 ohm"); break;
    case CLOCK:
      if (!w.rtcSet) { put(g, 8, 18, 3, YELLOW, "NOT SET"); put(g, 6, 68, 1, YELLOW, "the clock stopped"); break; }
      put(g, 8, 18, 3, col, w.rtcClock);
      if (w.diffKnown) snprintf(t, sizeof t, "vs GPS %+lds", w.diff); else snprintf(t, sizeof t, "vs GPS ?");
      put(g, 8, 46, 2, !w.diffKnown || labs(w.diff) > 1 ? YELLOW : col, t);
      put(g, 6, 68, 1, !isOk(st) || !w.rtcBatt || w.rtcLow ? YELLOW : GREEN, !isOk(st) ? "OLD reading" : !w.rtcBatt ? "battery backup OFF" : w.rtcLow ? "battery LOW" : "battery ok"); break;
    default:
      { char l[40]; snprintf(l, sizeof l, "v%s  knob %ld  press %lu", w.version, w.turns, (unsigned long)w.presses); put(g, 6, 17, 1, GREY, l); }
      snprintf(t, sizeof t, "up %lud %02lu:%02lu", (unsigned long)(w.upS / 86400), (unsigned long)(w.upS / 3600 % 24), (unsigned long)(w.upS / 60 % 60)); put(g, 6, 28, 2, col, t);
      put(g, 6, 48, 1, GREY, "last restart:");
      put(g, 6, 60, 2, w.whyBad || w.why[0] == 'u' && w.why[1] == 'n' ? YELLOW : col, w.why);
  }
}
