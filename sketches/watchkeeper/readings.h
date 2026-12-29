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
