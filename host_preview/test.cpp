// Runs the firmware's own readings.h with a made-up clock and made-up sensor values.
// Exit 0 = every rule held. Each check is a way an instrument could mislead someone.
#include "Arduino.h"
#include "../sketches/watchkeeper/line.h"
#include <string>
static int bad = 0, all = 0;
static void is(const char *what, const char *got, const char *want) { all++; if (strcmp(got, want)) { bad++; printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got, want); } }
static void eq(const char *what, long got, long want) { all++; if (got != want) { bad++; printf("FAIL %s: got %ld, want %ld\n", what, got, want); } }
static uint16_t bus(float v) { return (uint16_t)((uint16_t)(v / 0.004f + 0.5f) << 3); }   // volts to the INA219's bus register

int main() {
  const int64_t WRAP = 1LL << 32;    // where a 32-bit millisecond counter starts again: 49.7 days
  char b[24];

  Track t; is("never answered", t.st(5000, 2500, 30000), "missing"); is("never answered, age", t.age(5000, b, sizeof b), "null");
  t.hit(1000);
  is("fresh", t.st(3500, 2500, 30000), "ok"); is("just old", t.st(3501, 2500, 30000), "stale");
  is("last stale moment", t.st(31000, 2500, 30000), "stale"); is("gone", t.st(31001, 2500, 30000), "missing");
  is("dead 49.7 days", t.st(1000 + WRAP, 2500, 30000), "missing"); is("dead 49.7 days and 10 s", t.st(11000 + WRAP, 2500, 30000), "missing");
  is("dead 99.4 days", t.st(1500 + 2 * WRAP, 2500, 30000), "missing");
  is("age", t.age(3500, b, sizeof b), "2500"); is("age past 49.7 days", t.age(1000 + WRAP, b, sizeof b), "4294967296");
  Track w; w.hit(WRAP - 500); is("answering across the wrap", w.st(WRAP + 500, 2500, 30000), "ok");

  Power p; p.read(bus(0.9f), -2, 0.1f); is("nothing wired", p.st("ok"), "no_supply");
  p.read(bus(2.41f), 5000, 0.1f); is("2.41 V with 0.5 A, never seen higher", p.st("ok"), "low");
  p.read(bus(2.41f), 0, 0.1f); is("the current stops: still a supply", p.st("ok"), "low");
  p.read(bus(5.0f), 5000, 0.1f); is("5 V", p.st("ok"), "ok"); is("old 5 V", p.st("stale"), "stale"); is("chip gone", p.st("missing"), "missing");
  p.read(bus(2.95f), 0, 0.1f); is("sagged to 2.95 V, no current", p.st("ok"), "low");
  p.read(bus(0.0f), 0, 0.1f); is("supply died", p.st("ok"), "low"); is("supply died, reading old", p.st("stale"), "stale");
  Power q; q.read(bus(5.0f), 31999, 0.1f); is("just inside the range", q.st("ok"), "ok");
  q.read(bus(5.0f), 32000, 0.1f); is("at the limit", q.st("ok"), "over_range");
  q.read(bus(5.0f), -32000, 0.1f); is("at the limit, backwards", q.st("ok"), "over_range");
  q.read(bus(2.0f), 32000, 0.1f); is("short circuit", q.st("ok"), "over_range"); is("over range, reading old", q.st("stale"), "stale"); eq("the amps stay unknown while old", q.over, 1);
  q.read(bus(5.0f), 100, 0.1f); is("back in range", q.st("ok"), "ok"); eq("amps known again", q.over, 0);

  Sats s; s.hit(0, 12, 1000); s.hit(4, 9, 1100); eq("two systems", s.seen(), 21);
  for (int k = 1; k <= 8; k++) s.hit(0, 11, 1000 + k * 1000);
  eq("one system went quiet", s.seen(), 11);
  Sats h; h.hit(0, 12, 1000); h.hit(4, 9, 1100); eq("all quiet: the last count holds, and the GPS state says stale", h.seen(), 21);

  is("clock stopped", rtcState("ok", false), "not_set"); is("clock runs", rtcState("ok", true), "ok");
  is("clock stopped, then silent", rtcState("stale", false), "stale"); is("clock gone", rtcState("missing", false), "missing");


  is("a good read counts", p.read(bus(5.0f), 0, 0.1f) ? "yes" : "no", "yes");
  is("all ones on the bus is not an answer", p.read(0xFFFF, -1, 0.1f) ? "yes" : "no", "no"); eq("and leaves the last volts alone", (long)(p.v + 0.5f), 5);
  t.hit(9000); is("age is never negative", t.age(8999, b, sizeof b), "0");
  eq("GPS ok, count fresh", countKnown("ok", "ok"), 1); eq("GPS ok, count old", countKnown("ok", "stale"), 0); eq("GPS old, count old", countKnown("stale", "stale"), 1);
  eq("GPS old, count gone", countKnown("stale", "missing"), 0); eq("GPS gone", countKnown("missing", "ok"), 0);

  // Recorded on our Genesis One, 2026-12-29 08:41: USB in, NO cell fitted, one value a second.
  static const float EMPTY[] = {4.12f, 4.02f, 4.01f, 4.03f, 4.04f, 4.08f, 4.08f, 4.10f, 4.06f, 3.98f, 3.98f, 4.05f, 4.08f, 4.12f, 3.98f, 4.03f, 4.04f, 4.06f, 4.09f, 4.11f, 4.14f, 3.99f, 4.02f, 4.03f, 4.05f, 4.11f, 4.13f, 4.01f, 4.02f, 4.02f, 4.05f, 4.09f, 4.09f, 4.12f, 3.99f, 4.01f, 4.01f, 4.04f, 4.06f, 4.09f, 4.10f, 3.99f, 4.01f, 4.03f, 4.04f, 4.06f, 4.11f, 4.13f, 3.98f, 4.02f, 4.04f, 4.05f, 4.09f, 4.13f, 3.99f, 4.00f, 4.04f, 4.07f, 4.10f, 4.14f};
  auto held = [](float v, int s) { Cell c; for (int i = 0; i <= s; i++) c.hit(v, i * 1000); return c.st(s * 1000LL); };
  is("nothing on the line", held(0.02f, 60), "none"); is("flat cell", held(3.1f, 60), "low"); is("edge", held(3.4f, 60), "ok"); is("full cell", held(4.2f, 60), "ok"); is("more than one cell can give", held(4.9f, 60), "high");
  is("never read", Cell().st(5000), "none"); is("just started", held(4.0f, 5), "unsure"); is("a flat cell is said at once", held(3.1f, 0), "low");
  { Cell c; int64_t T = 0; int oks = 0, nones = 0, late = 0; for (int r = 0; r < 60; r++) for (float v : EMPTY) { c.hit(v, T); oks += isOk(c.st(T)); bool no = !strcmp(c.st(T), "none"); nones += no; if (T > 25000) late += !no; T += 1000; }
    eq("no cell, an hour of the recording: never ok", oks, 0); eq("and after 25 s always none", late, 0);
    for (int i = 0; i < 60; i++, T += 1000) c.hit(4.0f, T); is("then a cell goes in", c.st(T - 1000), "ok"); }
  { Cell c; int64_t T = 0; for (int i = 0; i < 60; i++, T += 1000) c.hit(4.05f, T);
    c.hit(3.90f, T); is("USB pulled: one drop is not a missing cell", c.st(T), "unsure"); for (int i = 0; i < 16; i++) { T += 1000; c.hit(3.90f, T); } is("and is over in 15 s", c.st(T), "ok");
    int none = 0; for (int i = 0; i < 4 * 3600; i++) { T += 1000; c.hit(3.90f - i * 0.00003f + (i % 3) * 0.02f, T); none += !isOk(c.st(T)); } eq("a cell running down with 0.04 V of noise stays ok", none, 0); }

  // A tired cell sags when the board draws more. Found in review: it must never be called a missing one.
  { auto sag = [](float top, const char *never, const char *want) { Cell c; int wrong = 0, seen = 0; for (int i = 0; i < 600; i++) { c.hit(i % 10 == 9 ? top - 0.07f : top, i * 1000); const char *s = c.st(i * 1000); wrong += !strcmp(s, never); if (i >= 30) seen += !strcmp(s, want); } return wrong ? -wrong : seen; };
    eq("3.30 V, sagging 0.07 V every 10 s: always low", sag(3.30f, "none", "low"), 570); eq("3.42 V, sagging under the limit: never none", sag(3.42f, "none", "ok") >= 0, 1);
    eq("3.70 V, sagging: not sure, never none", sag(3.70f, "none", "unsure"), 570); eq("the same: never ok", sag(3.70f, "ok", "unsure"), 570); }

  Knob k2; eq("no turn", k2.clicks(0), 0); eq("half a click", k2.clicks(1), 0); eq("one click, one page", k2.clicks(2), 1); eq("three fast clicks", k2.clicks(8), 3); eq("back one", k2.clicks(6), -1); eq("half back", k2.clicks(5), 0); eq("and forward again", k2.clicks(6), 0);
  is("45 s", span(45, b, sizeof b), "45s"); is("374 s", span(374, b, sizeof b), "6m14s"); is("an hour", span(3600, b, sizeof b), "1h00m"); is("four days", span(4 * 86400 + 7300, b, sizeof b), "4d02h");
  Away y; y.tick(true, 1000, 4.1f); eq("computer there", y.n, 0);
  y.tick(false, 2000, 4.0f); y.tick(true, 3000, 4.1f); eq("a missed beat is not a gap", y.n, 0); eq("and leaves no time", (long)y.ms, 0);
  y.tick(false, 10000, 4.00f); y.tick(false, 200000, 3.70f); y.tick(false, 309000, 3.85f); y.tick(true, 310000, 4.1f); y.tick(true, 400000, 3.2f);
  eq("one gap", y.n, 1); eq("its length", (long)y.ms, 299000); eq("its lowest volts, in mV", (long)(y.low * 1000 + 0.5f), 3700);
  y.tick(false, 500000, 3.9f); y.tick(true, 501000, 3.9f); eq("a later missed beat keeps the last gap", (long)y.ms, 299000); eq("and its volts", (long)(y.low * 1000 + 0.5f), 3700);
  y.tick(false, 600000, 3.8f); y.tick(false, 603000, 3.8f); eq("second gap", y.n, 2); eq("starts afresh", (long)y.ms, 3000);

  // The data line, in every mix of states. The View is full of old values throughout: none may leak.
  static char o[1024]; int lines = 0;
  auto has = [&](const char *what, const char *part, bool want) { all++; if ((strstr(o, part) != nullptr) != want) { bad++; printf("FAIL %s: %s \"%s\" in %s\n", what, want ? "no" : "there is a", part, o); } };
  const char *const BASE[] = {"ok", "stale", "missing"}, *const TIMES[] = {"ok", "no_fix", "stale", "missing"};
  const char *const PWR[] = {"ok", "no_supply", "low", "over_range", "stale", "missing"}, *const RTCS[] = {"ok", "not_set", "stale", "missing"};
  for (const char *gp : BASE) for (const char *ti : TIMES) for (const char *en : BASE) for (const char *pw : PWR) for (const char *rt : RTCS) for (int m = 0; m < 8; m++) {
    View x; x.version = "0.6"; x.gps = gp; x.time = ti; x.env = en; x.pwr = pw; x.rtc = rt; x.fix = true; x.seen = m & 1 ? 23 : -1; x.used = m & 1 ? 14 : -1;
    x.c = 17.9f; x.rh = 67; x.v = 5.02f; x.a = 1.234f; x.over = !strcmp(pw, "over_range") || (m & 2); strcpy(x.utc, "2026-12-27T10:12:34.00Z"); strcpy(x.rtcUtc, "2026-12-27T10:12:37");
    x.rtcSet = strcmp(rt, "not_set") && !(m & 4); x.rtcBatt = m & 1; x.rtcLow = true; x.shunt = 0.1f;
    if (line(o, sizeof o, x) <= 0) { bad++; printf("FAIL the line did not fit\n"); }
    lines++;
    has("time", "10:12:34", !isGone(ti)); has("temperature", "17.9", !isGone(en)); has("humidity", "67.0", !isGone(en));
    has("volts", "5.020", !isGone(pw)); has("amps", "1.234", !isGone(pw) && !x.over);
    has("clock", "10:12:37", !isGone(rt) && x.rtcSet); has("clock battery", "\"battery_low\":null", isGone(rt) || !x.rtcBatt);
    has("fix", "\"fix\":null", isGone(gp)); has("satellites", "\"seen\":null,\"used\":null", !(m & 1));
    if (m == 3) fprintf(stderr, "%s\n", o);          // check.sh hands these to a real JSON reader
  }
  View full; full.version = "0.6"; full.why = "power glitch"; full.seen = full.used = 999; full.v = 32; full.a = -3.2f; full.c = -20; full.rh = 100; full.rtcSet = full.rtcBatt = true;
  full.seq = full.raw = full.bad = full.pulses = full.reopens = full.presses = 0xFFFFFFFF; full.upMs = 99LL * 365 * 86400000; full.time = full.env = full.pwr = full.rtc = full.gps = full.pps = "over_range";
  for (char *g : {full.gpsAge, full.ppsAge, full.timeAge, full.envAge, full.pwrAge, full.rtcAge}) strcpy(g, "3122064000000");
  is("CRC-32 of 123456789, the published value", crc32("123456789", 9) == 0xCBF43926 ? "yes" : "no", "yes");
  int len = line(o, sizeof o, full); eq("the longest line fits", len > 0, 1); eq("a buffer too small sends nothing", line(o, 100, full), -1);
  printf("%d mixes of states; longest line %d of %d\n", lines, len, (int)sizeof o);
  const char *const WARN[] = {"over_range", "low", "no_supply", "not_set", "no_fix", "stale"};
  for (const char *x : WARN) eq(x, stateCol(x), YELLOW);
  eq("missing is red", stateCol("missing"), RED); eq("ok is green", stateCol("ok"), GREEN);
  printf("%d checks, %d failed\n", all, bad); return bad != 0;
}
