// S541: Map traces find every known repeater, not only the first 32 contacts.
//
// The animated trace looked its hops up in a table copied from the Map's 32-row marker snapshot.
// On a busy mesh every repeater past row 32 was "unknown" and the line broke there; the pinned
// message path had the same limit and was fixed the same morning (round C, meshRepeaterByHash).
// Now traceHopTableForPath() builds ONE packet's table from its own hops through a lookup that
// searches all contacts. Here the lookup is a fake over 40 repeaters, and the old 32-row way is
// rebuilt next to it to show the difference.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "ui/map_trace.h"

using namespace om::ui;

static int g_fail = 0;
#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);            \
      ++g_fail;                                                              \
    }                                                                        \
  } while (0)

struct Rep {
  uint8_t key[3];
  int32_t lat, lon;
};
static Rep g_reps[40];
static int g_lookups = 0;

static bool fakeLookup(void*, const uint8_t* hash, uint8_t len, TracePathHop* out) {
  ++g_lookups;
  for (const Rep& r : g_reps) {
    if (memcmp(r.key, hash, len) != 0) continue;
    memcpy(out->key, r.key, 3);
    out->keyLen = 3;
    out->hasPos = true;
    out->latE6 = r.lat;
    out->lonE6 = r.lon;
    return true;
  }
  return false;
}

static std::string readFile(const char* p) {
  std::ifstream f(p);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

int main() {
  for (int i = 0; i < 40; ++i) {
    g_reps[i] = {{(uint8_t)(0x10 + i), (uint8_t)(0xA0 + i), 0x55}, 46000000 + i * 1000, 14500000 + i * 1000};
  }
  // A 2-byte path: repeater #35 (past the old 32 rows), then #2.
  const uint8_t path[] = {g_reps[35].key[0], g_reps[35].key[1], g_reps[2].key[0], g_reps[2].key[1]};

  TracePathHop table[kTraceMaxHops];
  const int n = traceHopTableForPath(path, 2, 2, fakeLookup, nullptr, table, kTraceMaxHops);
  CHECK(n == 2);
  CHECK(traceMatchHop(path, 2, table, n) >= 0);        // #35 found
  CHECK(traceMatchHop(path + 2, 2, table, n) >= 0);    // #2 found

  TraceRoute route;
  traceBuildRoute(path, 2, 2, table, n, true, 45900000, 14400000, true, 46100000, 14600000, &route);
  CHECK(route.resolved == 2);
  CHECK(route.count == 4);   // sender, #35, #2, us

  // The old way: the first 32 repeaters only. #35 is missing, the trace loses that hop.
  TracePathHop old[32];
  for (int i = 0; i < 32; ++i) {
    memcpy(old[i].key, g_reps[i].key, 3);
    old[i].keyLen = 3;
    old[i].hasPos = true;
    old[i].latE6 = g_reps[i].lat;
    old[i].lonE6 = g_reps[i].lon;
  }
  TraceRoute oldRoute;
  traceBuildRoute(path, 2, 2, old, 32, true, 45900000, 14400000, true, 46100000, 14600000, &oldRoute);
  CHECK(oldRoute.resolved == 1);   // what the trace used to draw

  // A hash that repeats in the path is looked up once and gets one row.
  const uint8_t rep[] = {g_reps[7].key[0], g_reps[7].key[0], g_reps[7].key[0]};
  g_lookups = 0;
  CHECK(traceHopTableForPath(rep, 1, 3, fakeLookup, nullptr, table, kTraceMaxHops) == 1);
  CHECK(g_lookups == 1);

  // Unknown hashes are skipped; at most kTraceMaxHops hops are looked up (the route draws 8).
  uint8_t many[12];
  for (int i = 0; i < 12; ++i) many[i] = (uint8_t)(0x10 + i);   // 1-byte hashes of #0..#11
  many[3] = 0xEE;                                                // nobody
  g_lookups = 0;
  const int m = traceHopTableForPath(many, 1, 12, fakeLookup, nullptr, table, kTraceMaxHops);
  CHECK(g_lookups == kTraceMaxHops);
  CHECK(m == kTraceMaxHops - 1);
  CHECK(traceHopTableForPath(nullptr, 1, 3, fakeLookup, nullptr, table, kTraceMaxHops) == 0);
  CHECK(traceHopTableForPath(many, 1, 3, nullptr, nullptr, table, kTraceMaxHops) == 0);
  CHECK(traceHopTableForPath(many, 1, 3, fakeLookup, nullptr, table, 1) == 1);   // cap respected

  // The device wiring: traceEnqueue uses the per-packet table, the lookup searches all contacts.
  const std::string m2 = readFile("../../src/screens/map_tab.cpp");
  const size_t enq = m2.find("bool traceEnqueue(");
  CHECK(enq != std::string::npos);
  const std::string enqBody = m2.substr(enq, m2.find("\n}\n", enq) - enq);
  CHECK(enqBody.find("traceHopTableForPath(") != std::string::npos);
  CHECK(enqBody.find("table[32]") == std::string::npos);
  const size_t lk = m2.find("bool traceHopLookup(");
  CHECK(lk != std::string::npos);
  const std::string lkBody = m2.substr(lk, m2.find("\n}\n", lk) - lk);
  CHECK(lkBody.find("meshRepeaterByHash(") != std::string::npos);
  CHECK(lkBody.find("s_contacts.") == std::string::npos);
  CHECK(m2.find("int traceHopTable(") == std::string::npos);   // the 32-row table is gone

  if (g_fail) {
    std::printf("s541 trace hops: %d check(s) failed\n", g_fail);
    return 1;
  }
  std::printf("S541 trace hops: every known repeater resolves (old 32-row table: %d of 2)\n", oldRoute.resolved);
  return 0;
}
