// Runs the firmware's own store.h against a made-up flash chip that loses power in the middle
// of a write or an erase, thousands of times. Exit 0 = every rule held. Run from the top folder.
// No argument: the rules. A number: 1500 power cuts, different ones for each number.
#include "Arduino.h"
#include "../sketches/watchkeeper/store.h"
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>
static int bad = 0, all = 0;
static void eq(const char *what, long long got, long long want) { all++; if (got != want) { bad++; printf("FAIL %s: got %lld, want %lld\n", what, got, want); } }
static void is(const char *what, const char *got, const char *want) { all++; if (!got || strcmp(got, want)) { bad++; printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got ? got : "(nothing)", want); } }

struct Cut {};                                       // the power went
static std::mt19937 rnd(20261229);
// Like the real part: an erase makes a whole sector 0xFF, a write can only turn ones into zeros.
struct Chip {
  std::vector<uint8_t> m; int cut = -1, misuse = 0, erases = 0; bool dead = false, stuck = false; uint32_t noErase = 1;
  explicit Chip(uint32_t n) : m(n, 0xFF) {}
  uint32_t size() { return m.size(); }
  bool due() { return cut >= 0 && cut-- == 0; }      // cut = how many more writes and erases go well
  bool read(uint32_t a, void *o, uint32_t n) { if (dead || a + n > m.size()) return false; memcpy(o, &m[a], n); return true; }
  bool write(uint32_t a, const void *p, uint32_t n) {
    const uint8_t *s = (const uint8_t *)p; bool c = due(); int how = rnd() % 3; uint32_t stop = rnd() % (n + 1);
    if (dead || a + n > m.size()) return false;
    for (uint32_t i = 0; i < n; i++) {
      if (m[a + i] != 0xFF) misuse++;                // written twice without an erase
      uint8_t keep = !c ? 0 : how == 0 ? rnd() : how == 1 ? (i < stop ? 0 : 0xFF) : (i < stop ? 0 : i == stop ? rnd() : 0xFF);   // bits that did not make it
      m[a + i] &= s[i] | keep; if (stuck) m[a + i] &= ~1;
    }
    if (c) throw Cut();
    return true;
  }
  bool erase(uint32_t a) {
    if (dead || a % SECTOR || a == noErase) return false;
    bool c = due(); int how = rnd() % 3; erases++;
    for (uint32_t i = 0; i < SECTOR; i++) m[a + i] |= !c || (how == 0 && i < SECTOR / 2) ? 0xFF : how == 1 ? rnd() : 0;
    if (c) throw Cut();
    return true;
  }
};
static Reading some(uint32_t i) { Reading r; r.upS = i * 60; r.c10 = 200 + i % 90; r.rh10 = 550; r.env = 0; r.cell = 3; r.cellMv = 3900 - i % 400; r.utc = 1798600000 + i * 60; r.from = 0; return r; }
static bool same(const Reading &a, const Reading &b) { uint8_t x[REC], y[REC]; pack(a, x); pack(b, y); return !memcmp(x, y, REC); }

static int powerCuts() {
  // ---- the power goes, again and again, in the middle of a write or an erase ----
  int cuts = 0, eraseCuts = 0, wrong = 0, gone = 0, order = 0, state = 0, whole = 0, torn = 0;
  for (int round = 0; round < 10; round++) {
    Chip c(4 * SECTOR); std::map<uint32_t, Reading> wrote, sure; uint32_t top = 0, i = 0;   // sure: save() said yes
    for (int life = 0; life < 150; life++) {
      Ring<Chip> g(c); auto before = c.m; g.open(); state += !isOk(g.st) || before != c.m;
      Reading q; int64_t prev = -1; std::map<uint32_t, int> got;
      for (uint32_t k = 0; k < g.slots; k++) { Slot s = g.get(k, q); torn += s == DAMAGED; if (s != GOOD) continue; order += q.n <= prev; prev = q.n; got[q.n] = 1; auto e = wrote.find(q.n); wrong += e == wrote.end() || !same(q, e->second); }
      // Three sectors' worth, less the places lost to cuts, must still be there. Each cut costs at most one place.
      uint32_t kept = 0; for (auto e = sure.rbegin(); e != sure.rend() && kept < 3 * PER - 100; ++e, ++kept) gone += !got.count(e->first);
      if (g.last > top) { whole++; top = g.last; }   // it was cut after the last bit: whole, though nobody was told
      c.cut = rnd() % (life % 3 ? 12 : 140); int er = c.erases;
      try { for (;;) { Reading x = some(++i); x.n = g.last + 1; x.start = g.start; er = c.erases; wrote[x.n] = x; if (g.save(some(i))) { sure[x.n] = x; top = x.n; } else gone++; } } catch (Cut &) { cuts++; if (c.erases > er) eraseCuts++; }
    }
    eq("never written twice", c.misuse, 0);
  }
  eq("a saved reading was lost", gone, 0); eq("a reading came back wrong", wrong, 0); eq("out of order", order, 0); eq("did not open, or opening changed something", state, 0);
  eq("the cuts hit writes", torn > 250, 1); eq("and erases", eraseCuts > 7, 1);
  printf("%d power cuts, %d while a sector was being erased or just after; %d readings were whole though the power went\n", cuts, eraseCuts, whole);
  return bad != 0;
}

int main(int argc, char **argv) {
  if (argc > 1) { rnd.seed(atoi(argv[1])); return powerCuts(); }
  // ---- one reading, there and back ----
  View w; w.time = "ok"; w.gps = "ok"; w.pps = "ok"; w.env = "ok"; w.pwr = "ok"; w.rtc = "ok"; w.rtcSet = true; w.cellSt = "ok"; w.why = "brownout"; w.host = true;
  w.fix = true; w.seen = 23; w.used = 14; w.c = -17.9f; w.rh = 67; w.v = 5.02f; w.a = -1.2345f; w.cell = 3.98f; w.upMs = 90061999;
  uint8_t b[REC];
  auto trip = [&](const View &v) { Reading r = take(v, 1798600000, 1798600007); r.n = 77; r.start = 9; eq("it packs", pack(r, b), 1); eq("and reads as good", look(b), GOOD); return unpack(b); };
  Reading r = trip(w);
  eq("number", r.n, 77); eq("start", r.start, 9); eq("seconds up", r.upS, 90061); eq("time", r.utc, 1798600000); is("from", name(S_FROM, r.from), "gps");
  eq("temperature", r.c10, -179); eq("humidity", r.rh10, 670); eq("volts", r.mv, 5020); eq("amps", r.a10k, -12345); eq("battery", r.cellMv, 3980); is("battery state", name(S_CELL, r.cell), "ok");
  eq("fix", r.fix, 1); eq("seen", r.seen, 23); eq("used", r.used, 14); eq("computer", r.host, 1); is("restart", name(S_WHY, r.why), "brownout");

  // Every mix of states: the state comes back as it was, and a value that was not known stays not known.
  // The View is full of old values throughout: none may leak.
  int mixes = 0;
  for (const char *gp : S_BASE) for (const char *ti : S_TIME) for (const char *en : S_BASE) for (const char *pw : S_PWR) for (const char *rt : S_RTC) for (const char *ce : S_CELL) for (int m = 0; m < 4; m++) {
    View x = w; x.gps = gp; x.pps = gp; x.time = ti; x.env = en; x.pwr = pw; x.rtc = rt; x.cellSt = ce; x.over = !strcmp(pw, "over_range") || m & 1; x.rtcSet = m & 2; if (m & 1) x.seen = x.used = -1;
    Reading q = trip(x); mixes++;
    is("gps", name(S_BASE, q.gps), gp); is("pulse", name(S_BASE, q.pps), gp); is("time", name(S_TIME, q.time), ti); is("env", name(S_BASE, q.env), en); is("power", name(S_PWR, q.pwr), pw); is("clock", name(S_RTC, q.rtc), rt); is("cell", name(S_CELL, q.cell), ce);
    bool g = isOk(ti), k = !g && isOk(rt) && x.rtcSet;
    is("who said the time", name(S_FROM, q.from), g ? "gps" : k ? "clock" : "none"); eq("the time, or not known", q.utc, g ? 1798600000 : k ? 1798600007 : NK);
    eq("temperature or not known", q.c10, isGone(en) ? NK : -179); eq("humidity or not known", q.rh10, isGone(en) ? NK : 670);
    eq("volts or not known", q.mv, isGone(pw) ? NK : 5020); eq("amps or not known", q.a10k, isGone(pw) || x.over ? NK : -12345);
    eq("fix or not known", q.fix, isGone(gp) ? NK : 1); eq("satellites or not known", q.seen, isGone(gp) || m & 1 ? NK : 23); eq("used or not known", q.used, isGone(gp) || m & 1 ? NK : 14);
  }
  { View z = w; z.c = 0; z.v = 0; z.a = 0; z.seen = z.used = 0; z.fix = false; Reading q = trip(z); eq("a real 0 C is 0", q.c10, 0); eq("0 V", q.mv, 0); eq("0 A", q.a10k, 0); eq("0 satellites", q.seen, 0); eq("no fix", q.fix, 0); }
  { View z = w; z.v = 32; z.a = -3.1999f; z.c = 60; z.rh = 100; z.cell = 6.6f; z.seen = 254; z.upMs = 99LL * 365 * 86400000; Reading q = trip(z); eq("32 V", q.mv, 32000); eq("-3.2 A", q.a10k, -31999); eq("60 C", q.c10, 600); eq("100 %", q.rh10, 1000); eq("6.6 V on the battery line", q.cellMv, 6600); eq("99 years up", q.upS, 99LL * 365 * 86400); }
  auto refused = [&](const char *what, void (*f)(View &)) { View z = w; f(z); eq(what, pack(take(z, 1798600000, 0), b), 0); };
  refused("a value with no room is refused, not cut", [](View &z) { z.c = 105; }); refused("255 satellites", [](View &z) { z.seen = 255; }); refused("a state nobody told us about", [](View &z) { z.pwr = "purple"; });
  { std::ifstream f("sketches/watchkeeper/watchkeeper.ino"); std::string s((std::istreambuf_iterator<char>(f)), {}); size_t i = s.find("*resetWhy()"), e = s.find("\n}", i); int words = 0;
    while (i < e && (i = s.find("return \"", i)) < e) { i += 8; std::string t = s.substr(i, s.find('"', i) - i); words++; eq(("we can save the restart cause: " + t).c_str(), which(S_WHY, t.c_str()) >= 0, 1); } eq("restart causes found in the sketch", words > 5, 1); }

  // ---- damage and other versions ----
  pack(some(5), b); int missed = 0;
  for (int i = 0; i < 256; i++) { b[i / 8] ^= 1 << i % 8; missed += look(b) != DAMAGED; b[i / 8] ^= 1 << i % 8; } eq("one wrong bit is always seen", missed, 0);
  { uint8_t z[REC]; memset(z, 0, REC); eq("all zeros is damage", look(z), DAMAGED); memset(z, 0xFF, REC); eq("all ones is blank", look(z), BLANK); }
  auto alien = [&](uint32_t n) { Reading q = some(n); q.n = n; pack(q, b); b[0] = FORMAT + 1; uint32_t c = crc32((char *)b, REC - 4); memcpy(b + REC - 4, &c, 4); };   // whole, from a later version
  { Chip c(4 * SECTOR); alien(41); c.write(0, b, REC); alien(42); c.write(REC, b, REC); Ring<Chip> g(c); g.open(); is("another version's readings are ours to follow", g.st, "ok");
    eq("save after them", g.save(some(1)), 1); eq("the number carries on", g.last, 43); Reading q; int o = 0, k = 0; for (uint32_t i = 0; i < g.slots; i++) { Slot s = g.get(i, q); o += s == OTHER; k += s == GOOD; } eq("they are named, not read", o, 2); eq("ours is read", k, 1); }
  { Chip c(4 * SECTOR); for (uint32_t i = 0; i < c.size(); i += 7) c.m[i] = i; auto before = c.m; Ring<Chip> g(c); g.open(); is("something else lives there", g.st, "not_ours");
    eq("nothing is saved over it", g.save(some(1)), 0); eq("the loss is counted", g.lost, 1); eq("and nothing is changed", before == c.m, 1); eq("until a person clears it", g.clear(), 1); eq("then it saves", g.save(some(1)), 1); }
  { Chip c(4 * SECTOR); c.dead = true; Ring<Chip> g(c); g.open(); is("flash does not answer", g.st, "failed"); eq("no save", g.save(some(1)), 0); Reading q; eq("not the same as empty", g.get(0, q), UNREAD); }
  { Chip c(4 * SECTOR); Ring<Chip> g(c); eq("not opened: no save", g.save(some(1)), 0); g.open(); g.save(some(1)); c.stuck = true; eq("a write that did not take is not called saved", g.save(some(2)), 0); eq("both are counted", g.lost, 2);
    c.stuck = false; eq("the next one is", g.save(some(3)), 1); eq("no number is used twice or skipped", g.last, 2); eq("never written twice", c.misuse, 0); }
  { Chip c(4 * SECTOR); c.noErase = SECTOR; Ring<Chip> g(c); g.open(); int n = 0; for (int i = 0; i < 1000; i++) n += g.save(some(i)); eq("one sector will not erase: at most one reading lost each time round", n >= 996, 1); eq("never written twice", c.misuse, 0); }

  // ---- the ring: order, full, restarts ----
  { const uint32_t SIZE = 0x180000; Chip c(SIZE); Ring<Chip> g(c); g.open(); eq("room for", g.slots, 49152); int fails = 0;
    const uint32_t N = 120000; for (uint32_t i = 1; i <= N; i++) fails += !g.save(some(i)); eq("83 days of saving, all saved", fails, 0); eq("never written twice", c.misuse, 0);
    Ring<Chip> h(c); auto before = c.m; h.open(); eq("found again after a restart", h.last, N); eq("same place", h.at, g.at); eq("the next start", h.start, 2);
    uint32_t good = 0, first = 0, want = 0; int wrong = 0; Reading q; for (uint32_t k = 0; k < h.slots; k++) { Slot s = h.get(k, q); if (s != GOOD) { wrong += s != BLANK; continue; } if (!good) first = want = q.n; Reading e = some(q.n); e.n = q.n; e.start = 1; wrong += q.n != want++ || !same(q, e); good++; }
    eq("oldest to newest, none missing, none changed", wrong, 0); eq("the newest is there", want, N + 1); eq("at least 34 days", good >= 34 * 1440, 1); eq("how far back", N - first + 1, good); eq("opening and reading changed nothing", before == c.m, 1);
    eq("clear", h.clear(), 1); good = 0; for (uint32_t k = 0; k < h.slots; k++) good += h.get(k, q) != BLANK; eq("leaves nothing", good, 0); eq("this start keeps its number", h.start, 2); eq("and the count carries on", h.save(some(1)) && h.last == N + 1, 1); }
  { Chip c(4 * SECTOR); Reading q; for (int s = 1; s <= 3; s++) { Ring<Chip> g(c); g.open(); g.save(some(1)); g.save(some(2)); } Ring<Chip> g(c); g.open(); std::string seen; for (uint32_t k = 0; k < g.slots; k++) if (g.get(k, q) == GOOD) seen += std::to_string(q.start) + ":" + std::to_string(q.upS) + " "; is("each start and its own seconds show", seen.c_str(), "1:60 1:120 2:60 2:120 3:60 3:120 "); }

  // ---- handing over ----
  { static char o[640]; Chip c(4 * SECTOR); Ring<Chip> g(c); g.open(); Handover h; std::string end; std::vector<long> got;
    auto run = [&](uint32_t after, int during) { got.clear(); end = ""; auto was = c.m; h.begin(g, after); for (int i = 0; h.on && i < 5000; i++) { int k = h.next(o, sizeof o, g); if (k > 0) { fprintf(stderr, "%s\n", o); if (strstr(o, "saved_end")) end = o; else got.push_back(atol(strstr(o, "\"n\":") + 4)); } if (during && i % 3 == 0) { g.save(some(900)); during--; } } if (!during) return was == c.m; return false; };
    eq("nothing saved: nothing sent, nothing changed", run(0, 0) && got.empty() && end.find("\"sent\":0") != std::string::npos, 1);
    for (int i = 1; i <= 700; i++) g.save(some(i)); run(0, 0); bool up = true; for (size_t i = 1; i < got.size(); i++) up &= got[i] == got[i - 1] + 1; eq("oldest first, none missing", up, 1); eq("to the newest", got.back(), 700); eq("three sectors at least", got.size() >= 3 * PER, 1);
    eq("from where the reader was", run(690, 0) && got.size() == 10 && got[0] == 691, 1);
    run(0, 200); up = true; for (size_t i = 1; i < got.size(); i++) up &= got[i] > got[i - 1]; eq("saving goes on meanwhile: still in order", up, 1); eq("and it stops where it began", got.back(), 700);
    c.m[g.at * REC - REC + 5] ^= 1; run(0, 0); eq("a damaged one is counted, not sent", end.find("\"damaged\":1") != std::string::npos && got.back() == (long)g.last - 1, 1);
    g.save(take(View(), 0, 0)); h.begin(g, g.last - 1); int k = 0; while (h.on && !(k = h.next(o, sizeof o, g))) {} eq("nothing known: null, never 0", strstr(o, "\"utc\":null,\"utc_from\":null") && strstr(o, "\"c\":null,\"rh\":null") && strstr(o, "\"v\":null,\"a\":null") && strstr(o, "\"fix\":null,\"seen\":null,\"used\":null"), 1);
    Reading full = take(w, 1798600000, 0); full.n = 0xFFFFFF; full.start = 65535; full.upS = 0xFFFFFFFF; full.utc = 0xFFFFFFFE; full.a10k = -31999; full.mv = 32000; full.time = 1; full.pwr = 3; full.why = 8; eq("the longest saved line fits", savedLine(o, sizeof o - 2, full) > 0, 1);
    View v = w; v.a = -1.2345f; Reading r2 = take(v, 1798600000, 0); savedLine(o, sizeof o, r2); eq("values as measured", strstr(o, "\"utc\":\"2026-12-30T03:06:40Z\",\"utc_from\":\"gps\"") && strstr(o, "\"c\":-17.9,\"rh\":67.0") && strstr(o, "\"v\":5.020,\"a\":-1.2345") && strstr(o, "\"v\":3.980"), 1);
    v.cell = 4.1049f; savedLine(o, sizeof o, take(v, 0, 0)); eq("the battery is not rounded twice: the live line says 4.10", strstr(o, "\"v\":4.105,") != nullptr, 1); }
  eq("clear with the right number", clearAsked("700\r", 700), 1); eq("the wrong one", clearAsked("699", 700), 0); eq("none", clearAsked("", 0), 0); eq("words", clearAsked("yes", 0), 0); eq("a minus", clearAsked("-1", 0xFFFFFFFF), 0); eq("more after it", clearAsked("700 7", 700), 0);

  // ---- when to save: a GPS burst of 100 ms at the start of each second, a look every 2 ms ----
  { Turn t; int saves = 0, during = 0, late = 0; int64_t byte = 0; for (int64_t now = 0; now < 3600000; now += 2) { if (now % 1000 < 100) byte = now; if (now % 1000 == 50) t.take(now, 60000); if (t.go(now, byte)) { saves++; during += now % 1000 < 100; late += now % 1000 > 600; } }
    eq("an hour, one a minute, the first at 20 s", saves, 60); eq("never during the burst", during, 0); eq("never near the next one", late, 0); eq("none forced", t.forced, 0); }
  { Turn t; int saves = 0; for (int64_t now = 0; now < 200000; now += 2) { t.take(now, 60000); saves += t.go(now, 0); } eq("no GPS: saved all the same", saves, 3); eq("and not called forced", t.forced, 0); }
  { Turn t; int saves = 0; for (int64_t now = 0; now < 200000; now += 2) { t.take(now, 60000); saves += t.go(now, now); } eq("a GPS that never stops: saved all the same", saves, 3); eq("and counted", t.forced, 3); eq("after 5 s", t.longest, 5000); }
  { Chip c(4 * SECTOR); Ring<Chip> g(c); g.open(); g.save(some(1)); static char o[512]; Turn t; Times m; int k = storeLine(o, sizeof o, g, t, m); eq("the answer fits", k > 0, 1); fprintf(stderr, "%s\n", o); eq("too small a buffer sends nothing", storeLine(o, 60, g, t, m), -1);
    g.saved = g.lost = g.last = g.start = g.slots = t.forced = t.longest = m.open = m.write = m.erase = m.erases = 0xFFFFFFFF; g.st = "not_ours"; eq("so does the longest", storeLine(o, sizeof o, g, t, m) > 0, 1); }

  { int stuckAt = 0; for (int k = 0; k < 4 * 20; k++) { Chip c(4 * SECTOR); { Ring<Chip> g(c); g.open(); for (int i = 0; i < 700; i++) g.save(some(i)); c.cut = k % 4; try { g.clear(); } catch (Cut &) {} } c.cut = -1; Ring<Chip> g(c); g.open(); stuckAt += !isOk(g.st) || !g.save(some(1)); } eq("power lost while clearing: still a ring", stuckAt, 0); }
  printf("%d mixes of states, %d checks, %d failed\n", mixes, all, bad); return bad != 0;
}
