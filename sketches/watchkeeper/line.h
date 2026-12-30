// The one line of data a second, built from the same View the screen draws, so the two cannot
// disagree. No hardware in here: host_preview/test.cpp checks it in every state.
// Rule: a value that is not known is null. Never 0, never the last one without its state.
#pragma once
#include "ui.h"

#define SCHEMA 1                     // goes up when a field in the line changes its name or meaning

static const char *yn(bool b) { return b ? "true" : "false"; }

// The usual CRC-32 (zlib, Ethernet). A line that lost its middle on the way can still be valid
// JSON, with the start of one value run into the end of another: v0.5 did that in a test
// ("utc":"2026-12-29T12026-12-29T12:25:52"). The checksum is how a reader can tell.
static uint32_t crc32(const char *s, size_t n) {
  uint32_t c = 0xFFFFFFFF;
  while (n--) { c ^= (uint8_t)*s++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); }
  return ~c;
}

// Returns the length, or -1 if the line did not fit (then nothing must be sent).
static int line(char *o, size_t n, const View &w) {
  char seen[12] = "null", used[12] = "null", utc[36] = "null", c[16] = "null", rh[16] = "null", v[16] = "null", a[16] = "null", rtc[28] = "null";
  if (w.seen >= 0) snprintf(seen, sizeof seen, "%d", w.seen);
  if (w.used >= 0) snprintf(used, sizeof used, "%d", w.used);
  if (!isGone(w.time)) snprintf(utc, sizeof utc, "\"%s\"", w.utc);
  if (!isGone(w.env)) { snprintf(c, sizeof c, "%.1f", w.c); snprintf(rh, sizeof rh, "%.1f", w.rh); }
  if (!isGone(w.pwr)) { snprintf(v, sizeof v, "%.3f", w.v); if (!w.over) snprintf(a, sizeof a, "%.4f", w.a); }
  char as[16] = "null", al[16] = "null";
  if (w.awayN) { snprintf(as, sizeof as, "%ld", w.awayS); snprintf(al, sizeof al, "%.2f", w.awayLow); }
  bool clk = !isGone(w.rtc);
  if (clk && w.rtcSet) snprintf(rtc, sizeof rtc, "\"%s\"", w.rtcUtc);
  int k = snprintf(o, n,
    "{\"v\":\"%s\",\"schema\":%d,\"seq\":%lu,\"up_ms\":%lld,\"reset\":\"%s\","
    "\"gps\":{\"st\":\"%s\",\"age_ms\":%s,\"fix\":%s,\"seen\":%s,\"used\":%s,\"bad\":%lu,\"pps\":%lu,\"pps_st\":\"%s\",\"pps_age_ms\":%s,\"raw_bytes\":%lu,\"reopens\":%lu},"
    "\"time\":{\"st\":\"%s\",\"age_ms\":%s,\"utc\":%s},"
    "\"env\":{\"st\":\"%s\",\"age_ms\":%s,\"c\":%s,\"rh\":%s},"
    "\"power\":{\"st\":\"%s\",\"age_ms\":%s,\"v\":%s,\"a\":%s,\"shunt_ohm\":%.2f},"
    "\"rtc\":{\"st\":\"%s\",\"age_ms\":%s,\"set\":%s,\"battery_on\":%s,\"battery_low\":%s,\"time\":%s},"
    "\"batt\":{\"st\":\"%s\",\"v\":%.2f,\"host\":%s,\"away_n\":%lu,\"away_s\":%s,\"away_min_v\":%s},"
    "\"store\":{\"st\":\"%s\",\"last\":%lu,\"lost\":%lu},"
    "\"ui\":{\"page\":%d,\"turns\":%ld,\"presses\":%lu}",
    w.version, SCHEMA, (unsigned long)w.seq, (long long)w.upMs, w.why,
    w.gps, w.gpsAge, isGone(w.gps) ? "null" : yn(w.fix), seen, used, (unsigned long)w.bad, (unsigned long)w.pulses, w.pps, w.ppsAge, (unsigned long)w.raw, (unsigned long)w.reopens,
    w.time, w.timeAge, utc,
    w.env, w.envAge, c, rh,
    w.pwr, w.pwrAge, v, a, w.shunt,
    w.rtc, w.rtcAge, clk ? yn(w.rtcSet) : "null", clk ? yn(w.rtcBatt) : "null", clk && w.rtcBatt ? yn(w.rtcLow) : "null", rtc,
    w.cellSt, w.cell, yn(w.host), (unsigned long)w.awayN, as, al,
    w.store, (unsigned long)w.storeN, (unsigned long)w.storeLost,
    w.page, w.turns, (unsigned long)w.presses);
  if (k <= 0 || (size_t)k + 20 > n) return -1;
  return k + snprintf(o + k, n - k, ",\"crc\":\"%08lx\"}", (unsigned long)crc32(o, k));   // of all the text before it
}
