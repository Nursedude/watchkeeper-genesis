// How a reading earns its state. No hardware in here: host_preview/test.cpp runs this same
// file on a computer with a made-up clock and made-up sensor values.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool isOk(const char *s) { return !strcmp(s, "ok"); }
static bool isGone(const char *s) { return !strcmp(s, "missing"); }

// When did this last give a good answer? Times are 64-bit milliseconds since the start: a
// 32-bit counter starts again after 49.7 days, and a dead sensor would read "ok" once more.
struct Track {
  int64_t at = 0; bool ever = false;
  void hit(int64_t now) { at = now; ever = true; }
  const char *st(int64_t now, int64_t okMs, int64_t goneMs) const {
    if (!ever) return "missing";
    int64_t a = now - at;
    return a <= okMs ? "ok" : a <= goneMs ? "stale" : "missing";
  }
  const char *age(int64_t now, char *o, size_t n) const {   // for the data line; null = never answered
    if (ever) snprintf(o, n, "%lld", (long long)(now > at ? now - at : 0)); else snprintf(o, n, "null");
    return o;
  }
};

// INA219. Under 3 V is "no_supply" (nothing wired: the input floats near 0.9 V) until a supply
// has shown itself, by 3 V or by a current. After that it is "low": a failing supply is not an
// unplugged one. The memory starts again when the board does. At the end of its range the
// chip's number stops growing, so that is "over_range" and the amps are not known. (The chip's
// own overflow flag cannot say this: it covers calculations this firmware never switches on.)
struct Power {
  float v = 0, a = 0; bool over = false, supply = false;
  // false = the chip cannot mean this (its volts end at 32), so it does not count as an answer
  bool read(uint16_t busReg, int16_t shuntReg, float ohm) {
    if ((busReg >> 3) > 8000) return false;
    v = (busReg >> 3) * 0.004f; a = shuntReg * 0.00001f / ohm;
    over = shuntReg >= 32000 || shuntReg <= -32000;
    if (v >= 3.0f || shuntReg >= 100 || shuntReg <= -100) supply = true;   // 100 = 10 mA at 0.1 ohm
    return true;
  }
  const char *st(const char *base) const {
    return !isOk(base) ? base : over ? "over_range" : v >= 3.0f ? "ok" : supply ? "low" : "no_supply";
  }
};

// Satellites in view, per system (GPS, BeiDou...). One that goes quiet for 7 s while another
// still reports is dropped. If all go quiet the last count holds, and countKnown() decides.
struct Sats {
  int n[6] = {0}; int64_t at[6] = {0}, last = 0;
  void hit(int k, int count, int64_t now) { n[k] = count; at[k] = last = now; }
  int seen() const { int s = 0; for (int k = 0; k < 6; k++) if (last - at[k] <= 7000) s += n[k]; return s; }
};

static const char *rtcState(const char *base, bool set) { return isOk(base) && !set ? "not_set" : base; }

// A satellite count travels under the GPS state. While that says ok, the count has to be fresh
// itself; while it says stale, an old count may stand. Otherwise the count is not known.
static bool countKnown(const char *gps, const char *count) {
  return isOk(gps) ? isOk(count) : !isGone(gps) && !isGone(count);
}

// The board's own battery line, for a single LiPo cell. With USB in and no cell fitted the
// charger drives that line by itself, at a voltage that looks healthy: 3.98 to 4.14 V, "ok" in
// every report of our first test. But it climbs and then drops about 0.1 V, again every 5 to
// 8 s. A cell holds it still. So: three sudden drops in 30 s, above 3.8 V = no cell. One drop can be a plug
// going in or out, and then, or just after the start, the answer is "unsure" for 15 s.
// Measured on one board with one cell. Another charger may behave differently.
struct Cell {
  float v = 0; int64_t start = -1, fall[3] = {-100000, -100000, -100000};   // the last three drops, newest first
  void hit(float now, int64_t t) {
    if (start < 0) start = t; else if (v - now >= 0.0595f) { fall[2] = fall[1]; fall[1] = fall[0]; fall[0] = t; }
    v = now;
  }
  const char *st(int64_t t) const {
    if (start < 0 || v < 2.5f) return "none";
    if (v < 3.4f) return "low";                              // before the drops: a tired cell sags, and must say so
    if (v >= 3.8f && t - fall[2] <= 30000) return "none";    // our charger alone never went under 3.98 V
    if (v > 4.4f) return "high";
    return t - start < 15000 || t - fall[0] < 15000 ? "unsure" : "ok";
  }
};

// The knob gives two signal edges per click (counted on ours: at four, it took two clicks to
// turn one page). Edges that do not make a whole click yet are kept for the next look.
static const int KNOB_EDGES = 2;
struct Knob {
  int32_t used = 0;
  int clicks(int32_t edges) { int d = (edges - used) / KNOB_EDGES; used += d * KNOB_EDGES; return d; }
};

// Seconds as at most six letters: 45s, 6m14s, 12h34m, 3d04h.
static const char *span(long s, char *o, size_t n) {
  if (s < 60) snprintf(o, n, "%lds", s); else if (s < 3600) snprintf(o, n, "%ldm%02lds", s / 60, s % 60);
  else if (s < 86400) snprintf(o, n, "%ldh%02ldm", s / 3600, s / 60 % 60); else snprintf(o, n, "%ldd%02ldh", s / 86400, s / 3600 % 24);
  return o;
}

// How long the board ran with no computer on its USB, and the lowest the battery line went.
// Kept in memory and sent once a computer is back; a restart forgets it. A gap under 3 s is
// not counted: the USB check can miss a beat on a healthy cable.
struct Away {
  uint32_t n = 0; bool out = false, counted = false; int64_t from = 0, ms = 0; float low = 0, lowNow = 0;
  void tick(bool host, int64_t now, float v) {
    if (host) { out = false; return; }
    if (!out) { out = true; counted = false; from = now; lowNow = v; }
    if (v < lowNow) lowNow = v;
    if (now - from < 3000) return;
    if (!counted) { counted = true; n++; }
    ms = now - from; low = lowNow;
  }
};
