// Readings kept on the board, so they survive a pulled cable, a crashed computer or a flat
// battery. No hardware in here: host_preview/test_store.cpp runs this file against a made-up
// flash chip that loses power in the middle of its work.
// A saved reading is never changed and never filled in. What was not known is saved as not known.
#pragma once
#include <time.h>
#include "line.h"

// One reading is 32 bytes. These three things may never change, in any version, so that every
// version can tell another version's readings from damage: the size; the first four bytes
// (format, then a running number); the last four (CRC-32 of the 28 before them).
static const uint32_t REC = 32, SECTOR = 4096, PER = SECTOR / REC;   // flash is erased one sector at a time
static const uint8_t FORMAT = 1;                                     // goes up when the fields below change
static const int64_t NK = INT64_MIN;                                 // not known

static const char *const S_BASE[] = {"ok", "stale", "missing"}, *const S_TIME[] = {"ok", "no_fix", "stale", "missing"};
static const char *const S_PWR[] = {"ok", "no_supply", "low", "over_range", "stale", "missing"}, *const S_RTC[] = {"ok", "not_set", "stale", "missing"};
static const char *const S_CELL[] = {"none", "unsure", "low", "ok", "high"}, *const S_FROM[] = {"gps", "clock", "none"};
static const char *const S_WHY[] = {"unknown", "power on", "brownout", "crash", "watchdog", "software", "usb reset", "reset pin", "power glitch"};
template <int N> static int64_t which(const char *const (&t)[N], const char *s) { for (int i = 0; i < N; i++) if (!strcmp(t[i], s)) return i; return -1; }
template <int N> static const char *name(const char *const (&t)[N], int64_t i) { return i >= 0 && i < N ? t[i] : nullptr; }

// Whole numbers in the smallest step the sensors give. NK where a value was not known.
struct Reading {
  int64_t n = 0, start = 0, upS = 0;                 // running number; which start of the board; seconds since that start
  int64_t utc = NK, from = 2;                        // seconds since 1970, and who said so (S_FROM)
  int64_t time = 3, gps = 2, pps = 2, env = 2, pwr = 5, rtc = 3, cell = 0, why = 0, host = 0;
  int64_t fix = NK, seen = NK, used = NK, cellMv = NK, c10 = NK, rh10 = NK, mv = NK, a10k = NK;   // mV, 0.1 C, 0.1 %, mV, 0.1 mA
};

// The one list of fields, used for writing and for reading, so the two cannot disagree.
// must: always known. may: all bits set = not known. The last number is added before saving.
template <class IO> static void fields(IO &io, Reading &r) {
  io.must(r.n, 24); io.must(r.start, 16); io.must(r.upS, 32); io.may(r.utc, 32, 0); io.must(r.from, 2);
  io.must(r.time, 2); io.must(r.gps, 2); io.must(r.pps, 2); io.must(r.env, 2); io.must(r.pwr, 3); io.must(r.rtc, 2); io.must(r.cell, 3); io.must(r.why, 4); io.must(r.host, 1);
  io.may(r.fix, 2, 0); io.may(r.seen, 8, 0); io.may(r.used, 8, 0); io.may(r.cellMv, 13, 0);
  io.may(r.c10, 11, 1000); io.may(r.rh10, 10, 0); io.may(r.mv, 16, 0); io.may(r.a10k, 16, 32000);
}
struct Pack {
  uint8_t *b; int at; bool ok = true;                // ok = false: a value had no room, so nothing may be saved
  void bits(uint64_t v, int n) { while (n--) { if (at >= 224) { ok = false; return; } if (v >> n & 1) b[at / 8] |= 0x80 >> at % 8; at++; } }
  void must(int64_t v, int n) { if (v < 0 || v >= 1LL << n) { ok = false; v = 0; } bits(v, n); }
  void may(int64_t v, int n, int add) { int64_t top = (1LL << n) - 1; if (v == NK) { bits(top, n); return; } v += add; if (v < 0 || v >= top) { ok = false; v = top; } bits(v, n); }
};
struct Unpack {
  const uint8_t *b; int at;
  int64_t bits(int n) { int64_t v = 0; while (n--) { v = v << 1 | (b[at / 8] >> (7 - at % 8) & 1); at++; } return v; }
  void must(int64_t &v, int n) { v = bits(n); }
  void may(int64_t &v, int n, int add) { v = bits(n); v = v == (1LL << n) - 1 ? NK : v - add; }
};

static bool pack(Reading r, uint8_t *b) {
  memset(b, 0, REC); b[0] = FORMAT; Pack p{b, 8}; fields(p, r);
  uint32_t c = crc32((const char *)b, REC - 4); for (int i = 0; i < 4; i++) b[REC - 4 + i] = c >> 8 * i;
  return p.ok;
}
enum Slot { BLANK, GOOD, DAMAGED, OTHER, UNREAD };   // OTHER: whole, but another version's. UNREAD: the flash did not answer
static uint32_t numberOf(const uint8_t *b) { return (uint32_t)b[1] << 16 | b[2] << 8 | b[3]; }
static Slot look(const uint8_t *b) {
  uint32_t i = 0; while (i < REC && b[i] == 0xFF) i++;
  if (i == REC) return BLANK;
  uint32_t c = 0; for (int k = 0; k < 4; k++) c |= (uint32_t)b[REC - 4 + k] << 8 * k;
  return c != crc32((const char *)b, REC - 4) ? DAMAGED : b[0] != FORMAT ? OTHER : GOOD;
}
static Reading unpack(const uint8_t *b) { Reading r; Unpack u{b, 8}; fields(u, r); return r; }

// The same View the screen and the live line come from. The two clocks come as seconds since
// 1970 and count only while their own state is ok: GPS first, then the clock module, else nobody.
static Reading take(const View &w, int64_t gpsUtc, int64_t rtcUtc) {
  Reading r; r.upS = w.upMs / 1000;
  r.time = which(S_TIME, w.time); r.gps = which(S_BASE, w.gps); r.pps = which(S_BASE, w.pps); r.env = which(S_BASE, w.env); r.pwr = which(S_PWR, w.pwr);
  r.rtc = which(S_RTC, w.rtc); r.cell = which(S_CELL, w.cellSt); r.why = which(S_WHY, w.why); if (r.why < 0) r.why = 0; r.host = w.host;
  if (isOk(w.time)) { r.utc = gpsUtc; r.from = 0; } else if (isOk(w.rtc) && w.rtcSet) { r.utc = rtcUtc; r.from = 1; }
  if (!isGone(w.gps)) { r.fix = w.fix; if (w.seen >= 0) r.seen = w.seen; if (w.used >= 0) r.used = w.used; }
  if (!isGone(w.env)) { r.c10 = lroundf(w.c * 10); r.rh10 = lroundf(w.rh * 10); }
  if (!isGone(w.pwr)) { r.mv = lroundf(w.v * 1000); if (!w.over) r.a10k = lroundf(w.a * 10000); }
  r.cellMv = lroundf(w.cell * 1000);
  return r;
}

// The ring. F is the flash: size(), read(at, to, n), write(at, from, n), erase(at) of one sector.
// A sector is erased only when the next reading needs it, so at least size - 1 sector is kept.
template <class F> struct Ring {
  F &f; const char *st = "off";                      // ok, not_ours, failed: only "ok" saves
  uint32_t slots = 0, at = 0, last = 0, start = 1;   // at: where the next reading goes
  uint32_t saved = 0, lost = 0;                      // since this start. lost: readings that could not be saved
  explicit Ring(F &x) : f(x) {}

  // Reads everything once and carries on after the highest number. Writes nothing.
  void open() {
    st = "failed"; slots = f.size() / SECTOR * PER; at = last = 0; start = 1;
    if (slots < 2 * PER) return;
    uint8_t b[PER / 4 * REC]; bool any = false, far = false;
    for (uint32_t s = 0; s < slots; s++) {
      uint32_t i = s % (PER / 4);
      if (!i && !f.read(s * REC, b, sizeof b)) return;
      Slot k = look(b + i * REC);
      if (k != BLANK && s >= PER) far = true;
      if (k != GOOD && k != OTHER) continue;
      uint32_t n = numberOf(b + i * REC); if (any && n < last) continue;
      any = true; last = n; at = (s + 1) % slots;
      start = k == GOOD ? unpack(b + i * REC).start % 65535 + 1 : 1;
    }
    // Something is there, and none of it is a reading. Not ours to erase: it takes a clear().
    // (In the first sector alone it is our own first reading, cut short.)
    st = !any && far ? "not_ours" : "ok";
  }

  bool save(Reading r) {
    uint8_t b[REC], c[REC]; r.n = last + 1; r.start = start;
    if (!isOk(st) || !pack(r, b)) { lost++; return false; }
    for (uint32_t i = 0, tries = 0; i < 2 * PER && tries < 3; i++) {
      uint32_t s = at; at = (at + 1) % slots;
      if (s % PER == 0 && !f.erase(s * REC)) { tries++; continue; }
      if (!f.read(s * REC, c, REC)) { tries++; continue; }
      if (look(c) != BLANK) continue;                // cut short before a restart: leave it, take the next
      if (f.write(s * REC, b, REC) && f.read(s * REC, c, REC) && !memcmp(b, c, REC)) { last = r.n; saved++; return true; }
      tries++;
    }
    lost++; return false;
  }

  // k = 0 is the oldest place, slots - 1 the newest. Never changes anything.
  Slot get(uint32_t k, Reading &r) {
    uint8_t b[REC]; if (k >= slots || !f.read((at + k) % slots * REC, b, REC)) return UNREAD;
    Slot s = look(b); if (s == GOOD) r = unpack(b); return s;
  }

  // Erases everything, but the running number carries on. Only for a person who asked for it. From the end to the front: if the
  // power goes, what is left is still a ring, and the last piece is in the first sector.
  bool clear() {
    if (slots < 2 * PER) return false;
    uint32_t keep = start, number = last;
    for (uint32_t s = slots; s; s -= PER) if (!f.erase((s - PER) * REC)) { st = "failed"; return false; }
    open(); start = keep; last = number; return isOk(st);
  }
};

// When to save. The flash cannot be read while it is written or erased, and the GPS port then
// has room for only 128 bytes, about 11 ms. The GPS talks in one burst a second, so a reading
// waits for the silence after it. If none comes in 5 s it is saved all the same, and counted.
struct Turn {
  int64_t due = 20000, since = 0; bool have = false; uint32_t forced = 0, longest = 0;   // the first one 20 s after the start
  bool take(int64_t now, int64_t every) { if (now < due) return false; due += every; if (due <= now) due = now + every; have = true; since = now; return true; }
  bool go(int64_t now, int64_t lastByte) {
    if (!have) return false;
    bool quiet = now - lastByte >= 60 && now - lastByte < 500;   // over 500 ms: the next burst is near, or there is no GPS
    if (now - lastByte > 2000) quiet = true;                     // no GPS talking at all
    if (!quiet && now - since < 5000) return false;
    if (!quiet) forced++;
    if (now - since > longest) longest = now - since;
    have = false; return true;
  }
};

// The answer to "STORE" over USB: how the saving goes. Longest times in microseconds, since this start.
struct Times { uint32_t open = 0, write = 0, erase = 0, erases = 0; };
template <class F> static int storeLine(char *o, size_t n, const Ring<F> &g, const Turn &t, const Times &m) {
  int k = snprintf(o, n, "{\"store_detail\":{\"st\":\"%s\",\"places\":%lu,\"last\":%lu,\"start\":%lu,\"saved\":%lu,\"lost\":%lu,\"forced\":%lu,\"wait_ms\":%lu,\"open_us\":%lu,\"write_us\":%lu,\"erase_us\":%lu,\"erases\":%lu}",
    g.st, (unsigned long)g.slots, (unsigned long)g.last, (unsigned long)g.start, (unsigned long)g.saved, (unsigned long)g.lost, (unsigned long)t.forced, (unsigned long)t.longest,
    (unsigned long)m.open, (unsigned long)m.write, (unsigned long)m.erase, (unsigned long)m.erases);
  if (k <= 0 || (size_t)k + 20 > n) return -1;
  return k + snprintf(o + k, n - k, ",\"crc\":\"%08lx\"}", (unsigned long)crc32(o, k));
}

// One saved reading as a line. Its own name and its own checksum: it cannot pass for a live one.
static int savedLine(char *o, size_t n, const Reading &r) {
  char utc[28] = "null", from[12] = "null", seen[8] = "null", used[8] = "null", c[12] = "null", rh[12] = "null", v[12] = "null", a[12] = "null", bv[12] = "null";
  if (r.utc != NK) { time_t t = r.utc; struct tm q; gmtime_r(&t, &q); strftime(utc, sizeof utc, "\"%Y-%m-%dT%H:%M:%SZ\"", &q); snprintf(from, sizeof from, "\"%s\"", name(S_FROM, r.from)); }
  if (r.seen != NK) snprintf(seen, sizeof seen, "%d", (int)r.seen);
  if (r.used != NK) snprintf(used, sizeof used, "%d", (int)r.used);
  if (r.c10 != NK) snprintf(c, sizeof c, "%.1f", r.c10 / 10.0);
  if (r.rh10 != NK) snprintf(rh, sizeof rh, "%.1f", r.rh10 / 10.0);
  if (r.mv != NK) snprintf(v, sizeof v, "%.3f", r.mv / 1000.0);
  if (r.a10k != NK) snprintf(a, sizeof a, "%.4f", r.a10k / 10000.0);
  if (r.cellMv != NK) snprintf(bv, sizeof bv, "%.3f", r.cellMv / 1000.0);
  auto w = [](const char *s) { return s ? s : "unknown"; };
  int k = snprintf(o, n, "{\"saved\":{\"n\":%lu,\"start\":%lu,\"up_s\":%lu,\"reset\":\"%s\",\"utc\":%s,\"utc_from\":%s,\"time_st\":\"%s\",\"rtc_st\":\"%s\","
    "\"gps\":{\"st\":\"%s\",\"fix\":%s,\"seen\":%s,\"used\":%s,\"pps_st\":\"%s\"},\"env\":{\"st\":\"%s\",\"c\":%s,\"rh\":%s},\"power\":{\"st\":\"%s\",\"v\":%s,\"a\":%s},\"batt\":{\"st\":\"%s\",\"v\":%s,\"host\":%s}}",
    (unsigned long)r.n, (unsigned long)r.start, (unsigned long)r.upS, w(name(S_WHY, r.why)), utc, from, w(name(S_TIME, r.time)), w(name(S_RTC, r.rtc)),
    w(name(S_BASE, r.gps)), r.fix == NK ? "null" : yn(r.fix), seen, used, w(name(S_BASE, r.pps)), w(name(S_BASE, r.env)), c, rh, w(name(S_PWR, r.pwr)), v, a, w(name(S_CELL, r.cell)), bv, yn(r.host));
  if (k <= 0 || (size_t)k + 20 > n) return -1;
  return k + snprintf(o + k, n - k, ",\"crc\":\"%08lx\"}", (unsigned long)crc32(o, k));
}

// Hands over the readings numbered above "after", oldest first, a line at a time so the live
// line keeps its place. It ends with a count of what was sent and what could not be read.
struct Handover {
  bool on = false; uint32_t k = 0, base = 0, after = 0, newest = 0, sent = 0, damaged = 0, other = 0, unread = 0;
  template <class F> void begin(const Ring<F> &g, uint32_t from) { *this = Handover(); on = true; base = g.at; after = from; newest = g.last; }
  // The next line, or 0 = nothing yet, look again soon. A few places at a time: it must not hold up the rest.
  template <class F> int next(char *o, size_t n, Ring<F> &g) {
    if (!on) return 0;
    for (int i = 0; i < 64 && k < g.slots; i++, k++) {
      uint8_t b[REC]; Slot s = g.f.read((base + k) % g.slots * REC, b, REC) ? look(b) : UNREAD;
      damaged += s == DAMAGED; other += s == OTHER; unread += s == UNREAD;
      if (s != GOOD) continue;
      Reading r = unpack(b); if (r.n <= after || r.n > newest) continue;   // over newest: saved since we began
      k++; int l = savedLine(o, n, r); if (l > 0) sent++; return l > 0 ? l : 0;
    }
    if (k < g.slots) return 0;
    on = false;
    int l = snprintf(o, n, "{\"saved_end\":{\"st\":\"%s\",\"after\":%lu,\"newest\":%lu,\"sent\":%lu,\"damaged\":%lu,\"other_version\":%lu,\"unread\":%lu}", g.st, (unsigned long)after, (unsigned long)newest, (unsigned long)sent, (unsigned long)damaged, (unsigned long)other, (unsigned long)unread);
    return l + snprintf(o + l, n - l, ",\"crc\":\"%08lx\"}", (unsigned long)crc32(o, l));
  }
};

// "CLEARSAVED <number>": the number must be the newest reading's, as STORE gives it. So nobody
// clears by a slip, or clears readings they have not seen.
static bool clearAsked(const char *s, uint32_t last) { char *e; if (*s < '0' || *s > '9') return false; unsigned long n = strtoul(s, &e, 10); while (*e == '\r' || *e == ' ') e++; return !*e && n == last; }
