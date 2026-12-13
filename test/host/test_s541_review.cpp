// S541 review (Claude): two defects found in rounds A and B, each with a guard.
// 1. pathClipSegment: a pinned path is projected through the current view, so zoomed in on a long
//    route a point lies far past int16 and past blendLine()'s one-step-per-pixel loop. Lines are
//    clipped to the screen first; marks off the screen are skipped; projected points stay 32-bit.
// 2. RPTR "Advert now": an advert's answer must be matched by its command name BEFORE the Apply
//    branch, or an advert answered during an Apply is counted as an Apply write.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <fstream>
#include <sstream>

#include "ui/path_window.h"

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

static std::string readFile(const char* p) {
  std::ifstream f(p);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

int main() {
  using om::ui::pathClipSegment;
  // Inside: unchanged.
  {
    int32_t x0 = 10, y0 = 20, x1 = 300, y1 = 200;
    CHECK(pathClipSegment(x0, y0, x1, y1, -8, -8, 328, 248));
    CHECK(x0 == 10 && y0 == 20 && x1 == 300 && y1 == 200);
  }
  // A zoomed-in long route: one end on screen, the other 400,000 px away. Clipped to the margin,
  // on the same line (slope kept), so blendLine walks at most a screen's worth of steps.
  {
    int32_t x0 = 160, y0 = 120, x1 = 400160, y1 = 120 + 100000;
    CHECK(pathClipSegment(x0, y0, x1, y1, -8, -8, 328, 248));
    CHECK(x0 == 160 && y0 == 120);
    CHECK(x1 == 328);                                   // ends on the right margin
    CHECK(y1 >= 120 && y1 <= 170);                      // slope 0.25: ~42 px down
    CHECK(abs(x1 - x0) < 400 && abs(y1 - y0) < 400);
  }
  // Both ends off screen, the line crossing it: both clipped onto the margins.
  {
    int32_t x0 = -100000, y0 = 120, x1 = 100000, y1 = 120;
    CHECK(pathClipSegment(x0, y0, x1, y1, -8, -8, 328, 248));
    CHECK(x0 == -8 && x1 == 328 && y0 == 120 && y1 == 120);
  }
  // Both ends off screen on one side: nothing drawn.
  {
    int32_t x0 = 500, y0 = 10, x1 = 90000, y1 = 30000;
    CHECK(!pathClipSegment(x0, y0, x1, y1, -8, -8, 328, 248));
  }
  // A vertical segment left of the screen: nothing drawn (the parallel case).
  {
    int32_t x0 = -50, y0 = -9000, x1 = -50, y1 = 9000;
    CHECK(!pathClipSegment(x0, y0, x1, y1, -8, -8, 328, 248));
  }
  // The pinned point type and the projection keep 32-bit coordinates (no int16 wrap).
  {
    const std::string h = readFile("../../src/ui/screen_map.h");
    CHECK(h.find("struct MapPinnedPoint {\n  int32_t x = 0;") != std::string::npos);
    const std::string m = readFile("../../src/screens/map_tab.cpp");
    CHECK(m.find("q.x = (int32_t)x;") != std::string::npos);
    CHECK(m.find("q.x = (int16_t)x;") == std::string::npos);
    const std::string d = readFile("../../src/ui/screen_map.cpp");
    const size_t fn = d.find("void drawPinnedPathLines(");
    CHECK(fn != std::string::npos);
    const size_t clip = d.find("pathClipSegment(", fn);
    const size_t draw = d.find("blendLine(", fn);
    CHECK(clip != std::string::npos && draw != std::string::npos && clip < draw);
  }
  // The advert answer is matched before the Apply branch (S541 round E: the clock line shares the
  // write branch, so the anchor is the clock alternative that opens it).
  {
    const std::string r = readFile("../../src/screens/rptr_tab.cpp");
    const size_t fn = r.find("static void rptrTakeReply(");
    const size_t adv = r.find("if (advIdx >= 0) {", fn);
    const size_t apply = r.find("kind == kRptrOutClock) && g_rptrApplyPending &&", fn);
    CHECK(fn != std::string::npos && adv != std::string::npos && apply != std::string::npos);
    CHECK(adv < apply);
  }
  // Filip on the glass: "I only saw a 'circled' sender on the map, no path". The hop lookup must
  // search ALL contacts (meshRepeaterByHash), never the Map's 32-row marker snapshot.
  {
    const std::string m = readFile("../../src/screens/map_tab.cpp");
    const size_t fn = m.find("bool pathHopLookup(");
    const size_t end = m.find("\n}\n", fn);
    CHECK(fn != std::string::npos && end != std::string::npos);
    const std::string body = m.substr(fn, end - fn);
    CHECK(body.find("meshRepeaterByHash(") != std::string::npos);
    CHECK(body.find("s_contacts.") == std::string::npos);   // a use, not the comment naming it
    const std::string h = readFile("../../src/mesh_link.h");
    CHECK(h.find("bool meshRepeaterByHash(") != std::string::npos);
  }
  // "make the path thicker and different colour than traces"
  {
    const std::string t = readFile("../../src/ui/theme.h");
    const size_t pc = t.find("kPinnedPath     = rgb565(0x");
    const size_t tc = t.find("kTraceTail = rgb565(0x");
    CHECK(pc != std::string::npos && tc != std::string::npos);
    if (pc != std::string::npos && tc != std::string::npos) {
      CHECK(t.substr(pc + 27, 6) != t.substr(tc + 22, 6));
    }
    const std::string d = readFile("../../src/ui/screen_map.cpp");
    const size_t w = d.find("constexpr int kPinnedPathLineW = ");
    CHECK(w != std::string::npos && atoi(d.c_str() + w + 33) >= 5);
    const size_t fn = d.find("void drawPinnedPathLines(");
    CHECK(d.find("kPinnedPath, 255", fn) != std::string::npos);
    CHECK(d.substr(fn, 1200).find(", kAcc, 255") == std::string::npos);
  }
  if (g_fail) {
    printf("s541 review: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("s541 review: path clip, 32-bit pinned points, advert answer before Apply ok\n");
  return 0;
}
