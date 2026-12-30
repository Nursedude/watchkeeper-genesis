// The screen, drawn into memory first so it never flickers. No hardware in here:
// host_preview/ builds this same file on the Pi and saves every page as a picture.
// Colour rule: a value has its page's colour only when its state is ok.
// Yellow = old or not confirmed. Red = missing. No page colour is near yellow or red.
#pragma once
#include <Adafruit_GFX.h>
#include "readings.h"

// The time zone of the screen's clock. The data line and the clock module stay in UTC.
#define ZONE "HST"                               // at most 4 letters, to fit the home page
static const long ZONE_S = -10 * 3600L;          // seconds from UTC; no summer time
static_assert(sizeof ZONE <= 5, "ZONE has to fit the screen");

enum Page { HOME, TIME, SATS, CLIMATE, POWER, CLOCK, BOARD, BATT, PAGES };   // BATT last: one click left of HOME
static const char *const PAGE_NAME[PAGES] = {"HOME", "TIME (" ZONE ")", "GPS", "CLIMATE", "EXT POWER", "RTC CLOCK", "BOARD", "BATTERY"};
static const uint16_t WHITE = 0xFFFF, BLACK = 0, GREY = 0xC618, DIM = 0x4208, GREEN = 0x07E0, YELLOW = 0xFFE0, RED = 0xF800;
static const uint16_t PAGE_COL[PAGES] = {WHITE, WHITE, 0x5D9F, 0x07FF, 0xFB9F, 0xB4BF, 0xBDF7, 0x9FF3};

struct View {
  const char *time = "missing", *gps = "missing", *env = "missing", *pwr = "missing", *rtc = "missing", *pps = "missing";
  char clock[9] = "", date[16] = "";               // local time, from the GPS
  bool fix = false; int seen = -1, used = -1;      // -1 = not known
  uint32_t bad = 0, pulses = 0;
  float c = 0, rh = 0, v = 0, a = 0; bool over = false;     // over: past the power chip's range, amps not known
  bool rtcSet = false, rtcBatt = false, rtcLow = false; char rtcClock[9] = "";
  bool diffKnown = false; long diff = 0;           // RTC minus GPS, whole seconds
  char utc[28] = "", rtcUtc[20] = "";              // for the data line, always UTC
  char gpsAge[24] = "null", ppsAge[24] = "null", timeAge[24] = "null", envAge[24] = "null", pwrAge[24] = "null", rtcAge[24] = "null";
  uint32_t seq = 0, raw = 0, reopens = 0; float shunt = 0; int page = 0;
  int64_t upMs = 0; long turns = 0; uint32_t presses = 0; const char *version = "";
  float cell = 0; const char *cellSt = "none"; bool host = false, alone = false; uint32_t awayN = 0; long awayS = 0; float awayLow = 0;   // battery line; time without a computer (alone: still counting)
  const char *store = "off"; uint32_t storeN = 0, storeLost = 0;   // readings kept on the board: state, newest number, not saved since the start
  const char *why = "unknown"; bool whyBad = false; // what caused the last restart
};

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
    homeRow(g, 0, w.time, TIME, isGone(w.time) ? "--:--:-- " ZONE : (snprintf(t, sizeof t, "%s " ZONE, w.clock), t));
    if (isGone(w.env)) snprintf(t, sizeof t, "TEMP missing"); else snprintf(t, sizeof t, "%.1fC %.0f%%", w.c, w.rh);
    homeRow(g, 1, w.env, CLIMATE, t);
    if (isGone(w.pwr)) snprintf(t, sizeof t, "EXT missing"); else if (!strcmp(w.pwr, "no_supply")) snprintf(t, sizeof t, "EXT no supply"); else if (!strcmp(w.pwr, "low")) snprintf(t, sizeof t, "EXT LOW %.1fV", w.v); else if (w.over) snprintf(t, sizeof t, "%.2fV OVER", w.v); else if (fabsf(w.a) < 1) snprintf(t, sizeof t, "%.2fV %.0fmA", w.v, w.a * 1000); else snprintf(t, sizeof t, "%.2fV %.1fA", w.v, w.a);
    homeRow(g, 2, w.pwr, POWER, t);
    if (isGone(w.gps)) snprintf(t, sizeof t, "GPS gone"); else if (w.fix) snprintf(t, sizeof t, "GPS %s/%s", u, n); else snprintf(t, sizeof t, "NO FIX %s", n);
    homeRow(g, 3, isOk(w.gps) && !w.fix ? "no_fix" : w.gps, SATS, t);
    put(g, 126, 48, 2, stateCol(w.rtc), "RTC");            // the clock module: its colour says how it is
    if (!strcmp(w.cellSt, "none")) snprintf(t, sizeof t, "NO BATTERY"); else if (!strcmp(w.cellSt, "unsure")) snprintf(t, sizeof t, "BAT checking"); else if (!isOk(w.cellSt)) snprintf(t, sizeof t, "BAT %s %.*fV", !strcmp(w.cellSt, "low") ? "LOW" : "HIGH", !strcmp(w.cellSt, "low") ? 2 : 1, w.cell); else snprintf(t, sizeof t, "BAT %.2fV%s", w.cell, w.host ? " PC" : "");
    homeRow(g, 4, w.cellSt, BATT, t);
    return;
  }

  // title bar in the page's colour, with one dot per page
  g.fillRect(0, 0, 160, 13, PAGE_COL[p]); put(g, 3, 3, 1, BLACK, PAGE_NAME[p]);
  for (int i = 0; i < PAGES; i++) { int x = 157 - (PAGES - i) * 8; if (i == p) g.fillRect(x, 4, 6, 6, BLACK); else g.drawRect(x, 4, 6, 6, DIM); }

  const char *st = p == TIME ? w.time : p == SATS ? w.gps : p == CLIMATE ? w.env : p == POWER ? w.pwr : p == CLOCK ? w.rtc : p == BATT ? w.cellSt : "ok";
  uint16_t col = valueCol(st, p);
  if (isGone(st)) { put(g, 20, 32, 3, RED, "MISSING"); put(g, 6, 66, 1, GREY, p == TIME && !isGone(w.gps) ? "GPS answers, no time yet" : "no answer from the module"); return; }

  switch (p) {
    case TIME:
      put(g, 8, 18, 3, col, w.clock); put(g, 20, 46, 2, col, w.date);
      put(g, 6, 68, 1, stateCol(st), isOk(st) ? "GPS time, confirmed" : !strcmp(st, "stale") ? "OLD: GPS went quiet" : "NOT confirmed: no fix"); break;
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
      if (!strcmp(st, "no_supply")) put(g, 8, 46, 2, YELLOW, "no supply"); else if (w.over) put(g, 8, 46, 2, YELLOW, "over 3.2 A"); else { snprintf(t, sizeof t, "%.0f mA", w.a * 1000); put(g, 8, 46, 2, col, t); }
      put(g, 6, 68, 1, isOk(st) ? GREY : YELLOW, isOk(st) ? "shunt 0.1 ohm" : !strcmp(st, "stale") ? "OLD reading" : !strcmp(st, "low") ? "failing, or unplugged" : !strcmp(st, "no_supply") ? "chip answers, not wired?" : "too much for the sensor"); break;
    case CLOCK:
      if (!w.rtcSet) { put(g, 8, 18, 3, YELLOW, "NOT SET"); put(g, 6, 68, 1, YELLOW, "the clock stopped"); break; }
      put(g, 8, 18, 3, col, w.rtcClock);
      if (w.diffKnown) snprintf(t, sizeof t, "vs GPS %+lds", w.diff); else snprintf(t, sizeof t, "vs GPS ?");
      put(g, 8, 46, 2, !w.diffKnown || labs(w.diff) > 1 ? YELLOW : col, t);
      put(g, 6, 68, 1, !isOk(st) || !w.rtcBatt || w.rtcLow ? YELLOW : GREEN, !isOk(st) ? "OLD reading" : !w.rtcBatt ? "backup cell OFF" : w.rtcLow ? "backup cell LOW" : "backup cell ok"); break;
    case BATT: {
      char l[40], s[12]; bool none = !strcmp(st, "none");
      if (none) strcpy(t, "NO BATT"); else snprintf(t, sizeof t, "%.2f V", w.cell);
      put(g, 8, 16, 3, col, t);
      if (w.host) strcpy(t, "computer on"); else if (w.alone) snprintf(t, sizeof t, "no PC %s", span(w.awayS, s, sizeof s)); else strcpy(t, "no PC");
      put(g, 8, 40, 2, WHITE, t);
      if (none) snprintf(l, sizeof l, "the line reads %.2f V", w.cell); else strcpy(l, isOk(st) ? "steady: battery is in" : !strcmp(st, "unsure") ? "checking the battery" : !strcmp(st, "low") ? "LOW: charge it" : "TOO HIGH for one cell");
      put(g, 6, 59, 1, isOk(st) ? GREEN : YELLOW, l);
      if (w.awayN) snprintf(l, sizeof l, "alone %s, low %.2fV", span(w.awayS, s, sizeof s), w.awayLow); else strcpy(l, "not run alone yet");
      put(g, 6, 70, 1, GREY, l); break;
    }
    default:
      { char l[40]; snprintf(l, sizeof l, "v%s  knob %ld  press %lu", w.version, w.turns, (unsigned long)w.presses); put(g, 6, 17, 1, GREY, l); }
      snprintf(t, sizeof t, "up %ldd %02ld:%02ld", (long)(w.upMs / 86400000), (long)(w.upMs / 3600000 % 24), (long)(w.upMs / 60000 % 60)); put(g, 6, 28, 2, col, t);
      if (isOk(w.store)) { if (w.storeLost) snprintf(t, sizeof t, "newest %lu, LOST %lu", (unsigned long)w.storeN, (unsigned long)w.storeLost); else snprintf(t, sizeof t, "newest saved: %lu", (unsigned long)w.storeN); }
      else strcpy(t, !strcmp(w.store, "not_ours") ? "NOT SAVING: clear it" : "NOT SAVING: no flash");
      put(g, 6, 45, 1, isOk(w.store) && !w.storeLost ? GREY : YELLOW, t);
      put(g, 6, 55, 1, GREY, "last restart:");
      put(g, 6, 64, 2, w.whyBad || w.why[0] == 'u' && w.why[1] == 'n' ? YELLOW : col, w.why);
  }
}
