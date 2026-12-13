// S541 round Q (Filip, 2026-12-13): the Map follows the GPS on the move, and the FIRST tap after
// moving is not lost.
// C++: the redraw decision (movement threshold, per-mode rates, fix lost/found, gesture hold), the
// drawn-view tap aim (a marker hit at its DRAWN position after the model moved), the redraws per
// minute at walking/driving speed on z13/z15/z17, and a source scan that proves the Map really uses
// both helpers (tap() answers the drawn aim, drawAnimFrame does not recentre, pump() carries g_drag).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <fstream>
#include <sstream>
#include <string>

#include "ui/map_chrome.h"
#include "ui/map_follow.h"

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

using om::ui::SelfPx;
using om::ui::SelfRedraw;

static const char* redrawName(SelfRedraw r) {
  return r == SelfRedraw::Follow ? "Follow" : (r == SelfRedraw::Marker ? "Marker" : "None");
}
static const char* hitName(om::ui::MapHitKind k) {
  switch (k) {
    case om::ui::MapHitKind::Marker: return "Marker";
    case om::ui::MapHitKind::Map: return "Map";
    case om::ui::MapHitKind::Callout: return "Callout";
    default: return "other";
  }
}

static std::string readFile(const char* p) {
  std::ifstream f(p);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static size_t findAfter(const std::string& s, const std::string& from, size_t start = 0) {
  const size_t a = s.find(from, start);
  return a == std::string::npos ? std::string::npos : a + from.size();
}

// A 60 s simulation: the fix moves at `mps` along x at zoom `z`, every 10 ms one decision. Counts
// the self redraws the rule makes per minute, exactly as the device's pump() would ask.
static int redrawsPerMinute(int z, double mps, bool follow) {
  const double lat = 46.0569;   // Ljubljana, the map pack's own centre
  const double mPerPx = 156543.03392 * cos(lat * M_PI / 180.0) / (double)(1UL << z);
  const double pxPerS = mps / mPerPx;
  SelfPx drawn;
  drawn.x = 0;
  drawn.y = 120;
  drawn.valid = true;
  uint32_t lastRedraw = 1000;   // the Map's entry frame
  int n = 0;
  for (uint32_t t = 1000; t <= 61000; t += 10) {
    SelfPx cur = drawn;
    cur.x = (int)lround((double)(t - 1000) * pxPerS / 1000.0);
    cur.valid = true;
    const SelfRedraw d = om::ui::selfRedrawDue(drawn, cur, t, lastRedraw, 0, follow);
    if (d != SelfRedraw::None) {
      ++n;
      drawn = cur;
      lastRedraw = t;
    }
  }
  return n;
}

int main() {
  const SelfPx at100{100, 100, true, false};

  // Moved < 3 px: nothing. >= 3 px: a redraw. (2 px diagonal is 2.8 px, still under.)
  {
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{102, 100, true, false}, 5000, 1000, 0, true) ==
          SelfRedraw::None);
    const SelfRedraw near = om::ui::selfRedrawDue(at100, SelfPx{102, 102, true, false}, 5000, 1000,
                                                  0, true);
    if (near != SelfRedraw::None) {
      printf("FAIL %s:%d  moved 2.83 px: got %s, want None\n", __FILE__, __LINE__,
             redrawName(near));
      ++g_fail;
    }
    const SelfRedraw far = om::ui::selfRedrawDue(at100, SelfPx{103, 100, true, false}, 5000, 1000, 0,
                                                 true);
    if (far != SelfRedraw::Follow) {
      printf("FAIL %s:%d  moved 3 px: got %s, want Follow\n", __FILE__, __LINE__,
             redrawName(far));
      ++g_fail;
    }
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{100, 97, true, false}, 5000, 1000, 0, false) ==
          SelfRedraw::Marker);
  }

  // Per-mode rate: follow 1000 ms, marker 500 ms. The boundary itself is allowed.
  {
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{110, 100, true, false}, 1999, 1000, 0, true) ==
          SelfRedraw::None);
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{110, 100, true, false}, 2000, 1000, 0, true) ==
          SelfRedraw::Follow);
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{110, 100, true, false}, 1499, 1000, 0, false) ==
          SelfRedraw::None);
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{110, 100, true, false}, 1500, 1000, 0, false) ==
          SelfRedraw::Marker);
    // Nothing drawn yet (last = 0): the first fix is not delayed by a rate.
    CHECK(om::ui::selfRedrawDue(SelfPx{}, SelfPx{10, 10, true, false}, 1, 0, 0, true) ==
          SelfRedraw::Follow);
  }

  // Fix lost and found: a validity change is a redraw reason even with no pixel movement.
  {
    CHECK(om::ui::selfRedrawDue(at100, SelfPx{100, 100, false, false}, 5000, 1000, 0, true) ==
          SelfRedraw::Follow);
    CHECK(om::ui::selfRedrawDue(SelfPx{100, 100, false, false}, at100, 5000, 1000, 0, false) ==
          SelfRedraw::Marker);
    CHECK(om::ui::selfRedrawDue(SelfPx{}, SelfPx{}, 5000, 1000, 0, true) == SelfRedraw::None);
    // GPS <-> Fixed pin: the marker changes look, so redraw.
    SelfPx fixed = at100;
    fixed.fixed = true;
    CHECK(om::ui::selfRedrawDue(at100, fixed, 5000, 1000, 0, true) == SelfRedraw::Follow);
  }

  // Gesture hold: no auto recentre during a drag or within 3 s of the last pan/zoom sample.
  {
    const SelfPx far200{200, 100, true, false};
    CHECK(om::ui::selfRedrawDue(at100, far200, 10000, 1000, 10000, true) == SelfRedraw::None);
    CHECK(om::ui::selfRedrawDue(at100, far200, 12999, 1000, 10000, true) == SelfRedraw::None);
    CHECK(om::ui::selfRedrawDue(at100, far200, 13000, 1000, 10000, true) == SelfRedraw::Follow);
    // Follow off is suppressed by a gesture too: the drag's own 60 ms draw is painting.
    CHECK(om::ui::selfRedrawDue(at100, far200, 12999, 1000, 10000, false) == SelfRedraw::None);
  }

  // Q2: the finger answers the DRAWN marker, not the model's new position.
  {
    const om::ui::MapChrome c = om::ui::mapChromeFor(om::ui::l2(), false, false, false);
    om::ui::MapMarker drawn[1];
    drawn[0].x = 100;
    drawn[0].y = 100;
    drawn[0].name = "RPTR-A";
    om::ui::MapMarker model[1];
    model[0].x = 120;
    model[0].y = 100;
    model[0].name = "RPTR-A";
    const om::ui::MapHit oldSpot =
        om::ui::mapTapHitAt(c, drawn, 1, model, 1, 100, 100);
    if (oldSpot.kind != om::ui::MapHitKind::Marker) {
      printf("FAIL %s:%d  RPTR dot at its DRAWN position: got %s, want Marker\n", __FILE__,
             __LINE__, hitName(oldSpot.kind));
      ++g_fail;
    }
    CHECK(oldSpot.marker == 0);
    // The model's moved position is NOT what the finger on the glass hits.
    const om::ui::MapHit newSpot =
        om::ui::mapTapHitAt(c, drawn, 1, model, 1, 120, 100);
    if (newSpot.kind == om::ui::MapHitKind::Marker) {
      printf("FAIL %s:%d  model's moved position: got Marker, want not Marker\n", __FILE__,
             __LINE__);
      ++g_fail;
    }
    // Cold start (no frame pushed yet): the model is the only answer.
    const om::ui::MapHit cold = om::ui::mapTapHitAt(c, nullptr, 0, model, 1, 120, 100);
    CHECK(cold.kind == om::ui::MapHitKind::Marker);
  }

  // Q3: redraws per minute from px per metre at z13/z15/z17, walking and driving.
  {
    printf("px/m and redraws per minute (60 s), follow on / follow off:\n");
    const int zooms[3] = {13, 15, 17};
    const double speeds[2] = {1.5, 25.0};
    for (int i = 0; i < 3; ++i) {
      const double mPerPx =
          156543.03392 * cos(46.0569 * M_PI / 180.0) / (double)(1UL << zooms[i]);
      const double pxPerM = 1.0 / mPerPx;
      for (int s = 0; s < 2; ++s) {
        const int followOn = redrawsPerMinute(zooms[i], speeds[s], true);
        const int followOff = redrawsPerMinute(zooms[i], speeds[s], false);
        printf("  z%d  %.1f m/s  %.4f px/m  follow %3d/min  no-follow %3d/min\n", zooms[i],
               speeds[s], pxPerM, followOn, followOff);
        CHECK(followOn <= 61);    // the 1 s follow floor
        CHECK(followOff <= 121);  // the 500 ms marker floor
        // Walking at the widest zoom must not become a redraw storm.
        if (s == 0 && zooms[i] == 13) CHECK(followOn <= 5);
      }
    }
  }

  // Wiring: the device code uses these helpers, not a second copy of the rule.
  {
    const std::string tab = readFile("../../src/screens/map_tab.cpp");
    const std::string mainc = readFile("../../src/main.cpp");
    CHECK(!tab.empty());
    CHECK(tab.find("ui::mapTapHitAt(") != std::string::npos);
    CHECK(tab.find("aimAt(s_drawnFrame)") != std::string::npos);
    CHECK(tab.find("s_aimFrame.markers[hit.marker]") != std::string::npos);
    CHECK(tab.find("bool selfPump()") != std::string::npos);
    CHECK(tab.find("drew = selfPump()") != std::string::npos);
    CHECK(tab.find("if (drew) return;") != std::string::npos);
    // drawAnimFrame must not recentre any more (the follow recentre belongs to selfPump).
    const size_t a = findAfter(tab, "void drawAnimFrame() {");
    CHECK(a != std::string::npos);
    const size_t b = tab.find("\n}\n", a);
    CHECK(b != std::string::npos);
    const std::string body = tab.substr(a, b - a);
    CHECK(body.find("mapSetView") == std::string::npos);
    CHECK(body.find("noteDrawn(v, true)") != std::string::npos);
    // The shell hands the drag flag to the pump.
    CHECK(mainc.find("om::map_tab::pump(g_tab == 2 && !g_settings, uiDrawOk, g_tab == 2 && g_drag)") !=
          std::string::npos);
  }

  if (g_fail == 0) printf("S541 round Q: follow-on-move rule, drawn-view tap aim, redraw rates ok\n");
  return g_fail == 0 ? 0 : 1;
}
