// SPDX-License-Identifier: MIT
// S541 round B host test: the Path window, the pinned route and the X.
//
// 1. Rows: the packet's order, resolved names, the hex fallback, "no position" vs "unknown", the
//    singular/plural header, the floor row's two forms, and the copy of the path bytes.
// 2. The pinned route: sender / us present or absent, a gap in the middle, at the start and at the
//    end, 32 hops plus the two ends, and nothing drawable.
// 3. The fit: every point inside the map area with 16 px of air at the chosen zoom, and the clamp at
//    both ends of the Map's own range.
// 4. The X: inside the map area, at least kTapMin through tapRectAround, and clear of every existing
//    Map chrome rectangle in both tab-column states.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui/map_chrome.h"
#include "ui/path_window.h"
#include "ui/press_targets.h"

using namespace om::ui;

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

#define CHECK_INT(got, want)                                                                    \
  do {                                                                                          \
    const long g_ = (long)(got), w_ = (long)(want);                                             \
    if (g_ != w_) {                                                                             \
      printf("FAIL %s:%d  got %ld, want %ld\n", __FILE__, __LINE__, g_, w_);                    \
      ++g_fail;                                                                                 \
    }                                                                                           \
  } while (0)

#define CHECK_STR(got, want)                                                                    \
  do {                                                                                          \
    const char* g_ = (got);                                                                     \
    const char* w_ = (want);                                                                    \
    if (g_ == nullptr || strcmp(g_, w_) != 0) {                                                 \
      printf("FAIL %s:%d  got \"%s\", want \"%s\"\n", __FILE__, __LINE__,                       \
             g_ != nullptr ? g_ : "(null)", w_);                                                \
      ++g_fail;                                                                                 \
    }                                                                                           \
  } while (0)

namespace {

struct FakeHop {
  uint8_t key[2];
  const char* name;
  bool hasPos;
  int32_t latE6;
  int32_t lonE6;
};

FakeHop g_table[40];
int g_tableCount = 0;

bool lookup(void*, const uint8_t* hash, uint8_t len, PathHopContact* out) {
  if (len != 2) return false;
  for (int i = 0; i < g_tableCount; ++i) {
    if (g_table[i].key[0] == hash[0] && g_table[i].key[1] == hash[1]) {
      out->name = g_table[i].name;
      out->hasPos = g_table[i].hasPos;
      out->latE6 = g_table[i].latE6;
      out->lonE6 = g_table[i].lonE6;
      return true;
    }
  }
  return false;
}

void resetTable() {
  g_tableCount = 0;
  memset(g_table, 0, sizeof(g_table));
}

void addFake(uint8_t a, uint8_t b, const char* name, bool hasPos, int32_t latE6, int32_t lonE6) {
  FakeHop& h = g_table[g_tableCount++];
  h.key[0] = a;
  h.key[1] = b;
  h.name = name;
  h.hasPos = hasPos;
  h.latE6 = latE6;
  h.lonE6 = lonE6;
}

PathWindowModel buildOne(const uint8_t* path, uint8_t count, const char* sender,
                         bool senderHasPos, int32_t slat, int32_t slon, bool hasUs, int32_t ulat,
                         int32_t ulon) {
  PathWindowModel m;
  pathWindowBuild(&m, path, 2, count, lookup, nullptr, sender, senderHasPos, slat, slon, hasUs,
                  ulat, ulon);
  return m;
}

void testRows() {
  resetTable();
  addFake(0x11, 0x22, "RPTR-A", true, 46100000, 14500000);
  addFake(0x33, 0x44, "RPTR-B", false, 0, 0);
  const uint8_t path[6] = {0x11, 0x22, 0x33, 0x44, 0xAA, 0xBB};
  PathWindowModel m = buildOne(path, 3, "Ann", true, 46000000, 14400000, true, 46200000, 14600000);

  CHECK_INT(m.hopCount, 3);
  CHECK_INT(m.path[0], 0x11);
  CHECK_INT(m.path[5], 0xBB);
  CHECK_STR(m.hops[0].name, "RPTR-A");
  CHECK(m.hops[0].state == PathHopState::Position);
  CHECK_STR(m.hops[1].name, "RPTR-B");
  CHECK(m.hops[1].state == PathHopState::NoPosition);
  CHECK_STR(m.hops[2].name, "aabb");
  CHECK(m.hops[2].state == PathHopState::Unknown);
  CHECK_STR(pathHopStateText(PathHopState::Position), "");
  CHECK_STR(pathHopStateText(PathHopState::NoPosition), "no position");
  CHECK_STR(pathHopStateText(PathHopState::Unknown), "unknown");

  char head[40];
  char sub[64];
  pathWindowHeadline(m, head, sizeof(head));
  CHECK_STR(head, "Path \xC2\xB7 3 hops");
  pathWindowSubtitle(m, sub, sizeof(sub));
  CHECK_STR(sub, "from Ann");
  CHECK(strstr(head, "\xC2\xB7") != nullptr);

  PathWindowModel one;
  pathWindowBuild(&one, path, 2, 1, lookup, nullptr, "Ann", false, 0, 0, false, 0, 0);
  pathWindowHeadline(one, head, sizeof(head));
  CHECK_STR(head, "Path \xC2\xB7 1 hop");

  // The floor row: a command when two drawable points exist, the reason otherwise.
  CHECK_STR(pathWindowFooterText(m), "Show on map >");
  CHECK(pathWindowFooterEnabled(m));
  PathWindowModel none;
  const uint8_t unknown[2] = {0xAA, 0xBB};
  pathWindowBuild(&none, unknown, 2, 1, lookup, nullptr, "Ann", false, 0, 0, false, 0, 0);
  CHECK(!none.drawable);
  CHECK_STR(pathWindowFooterText(none), "No hop has a known position");
  CHECK(!pathWindowFooterEnabled(none));

  // The bytes are COPIED: changing the caller's array after the build cannot change the window.
  uint8_t live[2] = {0x11, 0x22};
  PathWindowModel copy = buildOne(live, 1, "Ann", false, 0, 0, false, 0, 0);
  live[0] = 0x99;
  CHECK_INT(copy.path[0], 0x11);

  // The layout: a scrolling list of at most kPathVisibleRows rows and a pinned footer.
  const PathWindowLayout g = pathWindowLayout(l2(), 32);
  CHECK_INT(g.visibleRows, kPathVisibleRows);
  CHECK_INT(g.list.h, kPathVisibleRows * kSheetRowH);
  CHECK(g.footer.bottom() <= l2().height);
  CHECK(g.footer.y >= g.list.bottom());
  CHECK(pathWindowMaxScroll(g, 32) > 0);
  CHECK_INT(pathWindowRowAt(g, 0, 32, g.list.x + 2, g.list.y + 2), 0);
  CHECK_INT(pathWindowRowAt(g, 0, 32, g.footer.x + 2, g.footer.y + 2), -1);
}

PinnedPath pinnedFrom(const PathWindowModel& m) {
  PinnedPath p;
  pathPinnedBuild(m, &p);
  return p;
}

void testPinned() {
  resetTable();
  addFake(0x11, 0x22, "VeryLongRepeater", true, 46100000, 14500000);
  addFake(0x33, 0x44, "Beta", true, 46110000, 14510000);
  addFake(0x55, 0x66, "Gamma", true, 46120000, 14520000);
  const uint8_t path[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
  PathWindowModel m = buildOne(path, 3, "Sender", true, 46090000, 14490000, true, 46130000,
                               14530000);
  PinnedPath p = pinnedFrom(m);
  CHECK_INT(p.count, 5);
  CHECK(m.drawable);
  CHECK(p.set);
  CHECK(p.pts[0].kind == (uint8_t)PathPointKind::Sender);
  CHECK(p.pts[1].kind == (uint8_t)PathPointKind::Hop);
  CHECK(p.pts[4].kind == (uint8_t)PathPointKind::Self);
  CHECK_INT(p.gaps, 0);
  CHECK_INT(strlen(p.pts[1].name) <= 10, 1);   // the Map label's ~10 chars
  CHECK_INT(strncmp(p.pts[1].name, "VeryLongRe", 10), 0);

  // Sender absent: every hop and us.
  m = buildOne(path, 3, "Sender", false, 0, 0, true, 46130000, 14530000);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 4);
  CHECK(p.pts[0].kind == (uint8_t)PathPointKind::Hop);
  CHECK(p.pts[3].kind == (uint8_t)PathPointKind::Self);
  CHECK_INT(p.gaps, 0);

  // Us absent: sender and every hop.
  m = buildOne(path, 3, "Sender", true, 46090000, 14490000, false, 0, 0);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 4);
  CHECK(p.pts[3].kind == (uint8_t)PathPointKind::Hop);

  // A gap in the MIDDLE: hop 2 has no position -> no line across it.
  g_table[1].hasPos = false;   // Beta, the second hop in `path`
  g_table[1].latE6 = 0;
  g_table[1].lonE6 = 0;
  m = buildOne(path, 3, "Sender", true, 46090000, 14490000, true, 46130000, 14530000);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 4);   // sender, hop1, hop3, us
  CHECK(!p.gapBefore[0]);
  CHECK(!p.gapBefore[1]);
  CHECK(p.gapBefore[2]);   // hop3 after the unknown hop
  CHECK(!p.gapBefore[3]);
  CHECK_INT(p.gaps, 1);

  // A gap at the START: the first hop is unknown, so sender -> hop2 is not drawn.
  const uint8_t startPath[4] = {0xDE, 0xAD, 0x55, 0x66};
  m = buildOne(startPath, 2, "Sender", true, 46090000, 14490000, true, 46130000, 14530000);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 3);   // sender, hop2, us
  CHECK(!p.gapBefore[0]);
  CHECK(p.gapBefore[1]);
  CHECK_INT(p.gaps, 1);

  // A gap at the END: the last hop is unknown, so hop1 -> us is not drawn.
  const uint8_t endPath[4] = {0x11, 0x22, 0xDE, 0xAD};
  m = buildOne(endPath, 2, "Sender", true, 46090000, 14490000, true, 46130000, 14530000);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 3);   // sender, hop1, us
  CHECK(p.gapBefore[2]);
  CHECK_INT(p.gaps, 1);

  // 32 hops plus the two ends: the store holds all of them (NOT the trace's 8-hop cap).
  resetTable();
  uint8_t wide[64];
  for (int i = 0; i < 32; ++i) {
    wide[i * 2] = (uint8_t)(0x40 + i);
    wide[i * 2 + 1] = 0x01;
    char name[16];
    snprintf(name, sizeof(name), "H%d", i);
    addFake(wide[i * 2], wide[i * 2 + 1], name, true, (int32_t)(46000000 + i * 1000),
            (int32_t)(14500000 + i * 1000));
  }
  m = buildOne(wide, 32, "Sender", true, 45990000, 14490000, true, 46040000, 14540000);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 34);
  CHECK_INT(p.count, kPathPinnedMaxPoints);
  CHECK_INT(p.gaps, 0);

  // Nothing drawable: every hop unknown, no sender position, no us.
  const uint8_t none[4] = {0xDE, 0xAD, 0xBE, 0xEF};
  m = buildOne(none, 2, "Sender", false, 0, 0, false, 0, 0);
  CHECK(!m.drawable);
  p = pinnedFrom(m);
  CHECK_INT(p.count, 0);
  CHECK(!p.set);
}

// The device's projection arithmetic (map.cpp), for checking the fit.
double lonXf(double lon, int z) { return (lon + 180.0) / 360.0 * (double)(1UL << z) * 256.0; }
double latYf(double lat, int z) {
  const double r = lat * M_PI / 180.0;
  const double n = log(tan(r) + 1.0 / cos(r));
  return (1.0 - n / M_PI) / 2.0 * (double)(1UL << z) * 256.0;
}

bool allInside(const PinnedPath& p, const PathFitView& fit, int w, int h, int margin) {
  const double cx = lonXf(fit.lon, fit.zoom);
  const double cy = latYf(fit.lat, fit.zoom);
  for (int i = 0; i < p.count; ++i) {
    const double x = lonXf((double)p.pts[i].lonE6 / 1e6, fit.zoom) - cx + w / 2.0;
    const double y = latYf((double)p.pts[i].latE6 / 1e6, fit.zoom) - cy + h / 2.0;
    if (x < margin - 0.5 || x > w - margin + 0.5 || y < margin - 0.5 || y > h - margin + 0.5) {
      return false;
    }
  }
  return true;
}

void testFit() {
  resetTable();
  addFake(0x11, 0x22, "A", true, 46100000, 14500000);
  addFake(0x33, 0x44, "B", true, 46150000, 14550000);
  addFake(0x55, 0x66, "C", true, 46200000, 14600000);
  const uint8_t path[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
  PathWindowModel m = buildOne(path, 3, "Sender", true, 46050000, 14450000, true, 46250000,
                               14650000);
  PinnedPath p = pinnedFrom(m);
  const PathFitView fit = pathFitView(p, 9, 18, 320, 218, 16);
  CHECK(fit.valid);
  CHECK(fit.zoom >= 9 && fit.zoom <= 18);
  CHECK(allInside(p, fit, 320, 218, 16));

  // One point: the highest zoom (the clamp's top).
  const uint8_t one[2] = {0x11, 0x22};
  m = buildOne(one, 1, "Sender", true, 46100000, 14500000, false, 0, 0);
  p = pinnedFrom(m);
  const PathFitView same = pathFitView(p, 9, 18, 320, 218, 16);
  CHECK_INT(same.zoom, 18);

  // A world-wide span: the lowest zoom (the clamp's bottom), still centred.
  PinnedPath wide;
  wide.set = true;
  wide.count = 4;
  wide.pts[0].latE6 = -80000000;
  wide.pts[0].lonE6 = -179000000;
  wide.pts[1].latE6 = 80000000;
  wide.pts[1].lonE6 = 179000000;
  wide.pts[2].latE6 = -80000000;
  wide.pts[2].lonE6 = 179000000;
  wide.pts[3].latE6 = 80000000;
  wide.pts[3].lonE6 = -179000000;
  const PathFitView world = pathFitView(wide, 9, 18, 320, 218, 16);
  CHECK_INT(world.zoom, 9);
  CHECK(world.valid);
}

bool overlap(const Rect& a, const Rect& b) { return !a.empty() && !b.empty() && a.overlaps(b); }

void testCloseButton() {
  for (int hidden = 0; hidden <= 1; ++hidden) {
    const MapChrome c = mapChromeFor(l2(), false, hidden != 0, true);
    CHECK_INT(c.pathClose.w, 22);
    CHECK_INT(c.pathClose.h, 22);
    CHECK(c.view.contains(c.pathClose.x, c.pathClose.y));
    CHECK(c.view.contains(c.pathClose.right() - 1, c.pathClose.bottom() - 1));
    CHECK(c.pathCloseTap.w >= kTapMin);
    CHECK(c.pathCloseTap.h >= kTapMin);
    CHECK(c.view.contains(c.pathCloseTap.x, c.pathCloseTap.y));
    CHECK(c.view.contains(c.pathCloseTap.right() - 1, c.pathCloseTap.bottom() - 1));
    CHECK(c.pathCloseTap.contains(c.pathClose.x + c.pathClose.w / 2,
                                  c.pathClose.y + c.pathClose.h / 2));

    // Every piece of existing Map chrome, in this tab-column state.
    const Rect others[] = {
        c.status,      c.chip,          c.chipTap,       c.chevron,      c.zoomLabel,
        c.zoomIn,      c.zoomOut,       c.lock,          c.traces,       c.names,
        c.zoomInShown, c.zoomOutShown,  c.zoomInTap,     c.zoomOutTap,   c.lockTap,
        c.tracesTap,   c.namesTap,      c.zoomInShownTap, c.zoomOutShownTap, c.barStrip,
    };
    for (const Rect& r : others) {
      if (overlap(c.pathCloseTap, r)) {
        printf("FAIL %s:%d  the X tap overlaps chrome %d,%d %dx%d (tabsHidden=%d)\n", __FILE__,
               __LINE__, (int)r.x, (int)r.y, (int)r.w, (int)r.h, hidden);
        ++g_fail;
      }
      if (overlap(c.pathClose, r)) {
        printf("FAIL %s:%d  the X overlaps chrome %d,%d %dx%d (tabsHidden=%d)\n", __FILE__, __LINE__,
               (int)r.x, (int)r.y, (int)r.w, (int)r.h, hidden);
        ++g_fail;
      }
    }

    // The hit test and the pressed look are the same rectangle the tap uses (EST-390).
    const int px = c.pathCloseTap.x + c.pathCloseTap.w / 2;
    const int py = c.pathCloseTap.y + c.pathCloseTap.h / 2;
    const MapHit hit = mapHitAt(c, nullptr, 0, px, py);
    CHECK(hit.kind == MapHitKind::PathClose);
    const PressTarget t = pressTargetForMap(c, nullptr, 0, px, py);
    CHECK(t.kind == PressKind::Button);
    CHECK_INT(t.rect.x, c.pathCloseTap.x);
    CHECK_INT(t.rect.y, c.pathCloseTap.y);
    CHECK_INT(t.rect.w, c.pathCloseTap.w);
    CHECK_INT(t.rect.h, c.pathCloseTap.h);
  }

  // No path pinned: no X and no PathClose answer at that point.
  const MapChrome c = mapChromeFor(l2(), false, false, false);
  CHECK(c.pathClose.empty());
  CHECK(c.pathCloseTap.empty());
  CHECK(mapHitAt(c, nullptr, 0, 250, 30).kind != MapHitKind::PathClose);
}

}  // namespace

int main() {
  testRows();
  testPinned();
  testFit();
  testCloseButton();
  if (g_fail == 0) {
    printf("s541 path window: all checks passed\n");
    return 0;
  }
  printf("s541 path window: %d failure(s)\n", g_fail);
  return 1;
}
