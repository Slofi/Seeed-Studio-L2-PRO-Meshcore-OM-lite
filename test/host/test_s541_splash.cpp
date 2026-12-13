// S541 rounds R + S + T: the boot splash's pure half (written by DeepSeek, 2026-12-13).
// C++: the 9 fixed nodes are spread and never under the text plate; the starfield is identical for
// the same seed (and the boot layout seed is fixed); twinkle brightness stays in [64, 255]; the
// shooting-star scheduler keeps at most 2 in the air, always node -> another node, outside the
// text plate, at ~120 px/s, with a 250-600 ms gap after a landing; a landing signals an arrival and
// starts a ring; the ring grows from 3 to 16 px and fades monotonically; the 8 trail segments are
// strictly brighter and thicker toward the head; the 33 ms frame limiter, the HOLD end rule, the S4
// release wait, the text layout, a source scan for the old splash colours, and a source check that
// every splash::tick() call is outside an I2cBusGuard block.
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <string>
#include <vector>

#include "ui/splash_logic.h"

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

using namespace om::ui::splash;

static int activeCount(const State& s) {
  int n = 0;
  for (int i = 0; i < kMaxShots; ++i) {
    if (s.shots[i].active) ++n;
  }
  return n;
}

static bool sameState(const State& a, const State& b) {
  if (a.rng != b.rng || a.startMs != b.startMs || a.lastArrivalMs != b.lastArrivalMs ||
      a.arrivals != b.arrivals || a.frames != b.frames || a.nextSpawnMs != b.nextSpawnMs ||
      a.inFlight != b.inFlight) {
    return false;
  }
  if (memcmp(&a.sky, &b.sky, sizeof(Starfield)) != 0) return false;
  for (int i = 0; i < kMaxShots; ++i) {
    const Shot& x = a.shots[i];
    const Shot& y = b.shots[i];
    if (x.active != y.active || x.from != y.from || x.to != y.to || x.startMs != y.startMs ||
        x.durMs != y.durMs) {
      return false;
    }
  }
  for (int i = 0; i < kMaxRings; ++i) {
    const Ring& x = a.rings[i];
    const Ring& y = b.rings[i];
    if (x.active != y.active || x.node != y.node || x.startMs != y.startMs) return false;
  }
  return true;
}

// S541 S2 source check: every splash::tick() call in the files this round wired must be outside an
// I2cBusGuard block. The scan tracks brace depth, drops a guard when its block closes, and fails a
// tick while a guard is live. It is a source check, not a proof of the binary: it catches the one
// mistake that matters (adding a tick inside the I2C mutex section).
static int scanTickLockSafety(const char* path) {
  std::ifstream in(path);
  if (!in) {
    printf("FAIL source check: cannot open %s\n", path);
    return 1;
  }
  std::vector<int> guards;
  int depth = 0;
  int lineNo = 0;
  int fails = 0;
  std::string raw;
  while (std::getline(in, raw)) {
    ++lineNo;
    const size_t comment = raw.find("//");
    std::string line = comment == std::string::npos ? raw : raw.substr(0, comment);
    for (size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '{') {
        ++depth;
      } else if (line[i] == '}') {
        --depth;
        while (!guards.empty() && depth < guards.back()) guards.pop_back();
      }
    }
    if (line.find("I2cBusGuard") != std::string::npos) guards.push_back(depth);
    if (line.find("splash::tick()") != std::string::npos && !guards.empty()) {
      printf("FAIL %s:%d splash::tick() inside an I2cBusGuard block\n", path, lineNo);
      ++fails;
    }
  }
  return fails;
}

// S541 T: the splash files must hold no colour from the old trace palette. The scan is a source
// scan (the strings never reach the binary); it covers the ticket's hex values, the theme tokens the
// old round referenced, and any name carrying purple/violet.
static int scanForbiddenColours(const char* path) {
  static const char* kBad[] = {
      "0xa855f7", "0x8b5cf6", "0x7c3aed", "0xc026d3", "kaccent2",
      "ktraceline", "ktracedot", "ktracering", "purple", "violet",
  };
  std::ifstream in(path);
  if (!in) {
    printf("FAIL source check: cannot open %s\n", path);
    return 1;
  }
  int lineNo = 0;
  int fails = 0;
  std::string raw;
  while (std::getline(in, raw)) {
    ++lineNo;
    std::string lower = raw;
    for (char& c : lower) c = (char)tolower((unsigned char)c);
    for (const char* bad : kBad) {
      if (lower.find(bad) != std::string::npos) {
        printf("FAIL %s:%d forbidden splash colour token \"%s\"\n", path, lineNo, bad);
        ++fails;
      }
    }
  }
  return fails;
}

int main() {
  // The node table: 9 nodes, all on screen, distinct, spread, and NONE inside the conservative text
  // plate. The guard uses the widest glyph of each face, so the real plate is contained in it.
  {
    CHECK(kNodeCount == 9);
    for (int i = 0; i < kNodeCount; ++i) {
      CHECK(kNodes[i].x >= 0 && kNodes[i].x < kScreenW);
      CHECK(kNodes[i].y >= 0 && kNodes[i].y < kScreenH);
      if (pointInRect(kNodes[i].x, kNodes[i].y, kPlateGuard)) {
        printf("FAIL node %d at (%d,%d) is under the text plate guard\n", i, (int)kNodes[i].x,
               (int)kNodes[i].y);
        ++g_fail;
      }
      for (int j = i + 1; j < kNodeCount; ++j) {
        const int32_t dx = (int32_t)kNodes[i].x - kNodes[j].x;
        const int32_t dy = (int32_t)kNodes[i].y - kNodes[j].y;
        if (dx * dx + dy * dy < 40 * 40) {
          printf("FAIL nodes %d and %d are closer than 40 px\n", i, j);
          ++g_fail;
        }
      }
    }
    // The plate guard really is the conservative layout: its width/height match textLayout().
    const TextLayout bound = textLayout(conservativeWidth(kTitleChars, kTitleMaxAdvance),
                                        kTitleLineH, conservativeWidth(kSubChars, kSubMaxAdvance),
                                        kSubLineH);
    CHECK(bound.fits);
    CHECK(kPlateGuard.x == bound.plateX && kPlateGuard.y == bound.plateY);
    CHECK(kPlateGuard.w == bound.plateW && kPlateGuard.h == bound.plateH);
  }

  // The starfield: exactly 50 stars, 40 small + 10 bright, the first nine are the nodes. The same
  // seed gives the same sky, a different seed gives a different one, and reset() always uses the
  // FIXED layout seed (so every boot has the same stars while the shots still vary).
  {
    Starfield a, b, c;
    buildStarfield(a, 12345);
    buildStarfield(b, 12345);
    buildStarfield(c, 12346);
    CHECK(memcmp(&a, &b, sizeof(Starfield)) == 0);
    CHECK(memcmp(&a, &c, sizeof(Starfield)) != 0);

    int small = 0;
    int bright = 0;
    int nodes = 0;
    for (int i = 0; i < kStarCount; ++i) {
      if (a.stars[i].bright == 2) {
        ++bright;
      } else if (a.stars[i].bright == 1) {
        ++small;
      } else {
        printf("FAIL star %d has bright %u\n", i, (unsigned)a.stars[i].bright);
        ++g_fail;
      }
      if (a.stars[i].node < kNodeCount) {
        ++nodes;
        CHECK(a.stars[i].x == kNodes[a.stars[i].node].x);
        CHECK(a.stars[i].y == kNodes[a.stars[i].node].y);
        CHECK(a.stars[i].bright == 2);
      }
    }
    CHECK(small == kSmallStarCount);
    CHECK(bright == kBrightStarCount);
    CHECK(nodes == kNodeCount);
    CHECK(kStarCount == 50);

    State s1, s2;
    reset(s1, 111, 1000);
    reset(s2, 222, 1000);
    CHECK(memcmp(&s1.sky, &s2.sky, sizeof(Starfield)) == 0);   // the sky is boot-identical
    CHECK(!sameState(s1, s2));                                  // the shots are not
  }

  // Twinkle: every star's brightness stays in [25 %, 100 %] of white (64..255) at every sampled
  // millisecond, and every star actually reaches both ends of its own sine. Periods are 1.5-4 s and
  // the phases differ, so the field does not pulse in lockstep.
  {
    Starfield f;
    buildStarfield(f, 9876);
    for (int i = 0; i < kStarCount; ++i) {
      const Star& st = f.stars[i];
      CHECK(st.periodMs >= 1500 && st.periodMs <= 4000);
      CHECK(st.phaseMs < st.periodMs);
      uint8_t lo = 255;
      uint8_t hi = 0;
      for (uint32_t t = 0; t <= 4000; t += 7) {
        const int b = starBrightness(st, t);
        if (b < lo) lo = (uint8_t)b;
        if (b > hi) hi = (uint8_t)b;
        if (b < 64 || b > 255) {
          printf("FAIL star %d brightness %d at %lu ms\n", i, b, (unsigned long)t);
          ++g_fail;
        }
      }
      CHECK(lo <= 66);
      CHECK(hi >= 253);
      if (i > 0) CHECK(st.phaseMs != f.stars[0].phaseMs || st.periodMs != f.stars[0].periodMs);
    }
  }

  // Shooting stars: every seed, every step. At most two, always one node to ANOTHER, always clear of
  // the text plate, always at the speed the ticket names. inFlight always matches the slots.
  {
    CHECK(kMaxShots == 2);
    uint32_t gapRng = 7;
    for (int i = 0; i < 500; ++i) {
      const uint32_t gap = shotGapMs(gapRng);
      CHECK(gap >= kShotGapMinMs && gap <= kShotGapMaxMs);
    }
    for (uint32_t seed = 1; seed <= 200; ++seed) {
      State s;
      reset(s, seed, 1000);
      CHECK(s.inFlight >= 1 && s.inFlight <= kMaxShots);
      CHECK(activeCount(s) == s.inFlight);
      for (uint32_t now = 1000; now <= 20000; now += 10) {
        const uint32_t arrivalsBefore = s.arrivals;
        advance(s, now);
        const int n = activeCount(s);
        if (n != s.inFlight) {
          printf("FAIL seed %lu at %lu: inFlight %d, active %d\n", (unsigned long)seed,
                 (unsigned long)now, (int)s.inFlight, n);
          ++g_fail;
        }
        if (s.inFlight > kMaxShots) {
          printf("FAIL seed %lu at %lu: %d shots in the air\n", (unsigned long)seed,
                 (unsigned long)now, (int)s.inFlight);
          ++g_fail;
        }
        if (s.arrivals > arrivalsBefore &&
            (s.lastArrivalMs > now || (uint32_t)(now - s.lastArrivalMs) > 10u)) {
          printf("FAIL seed %lu: arrival in step ending %lu but lastArrival %lu\n",
                 (unsigned long)seed, (unsigned long)now, (unsigned long)s.lastArrivalMs);
          ++g_fail;
        }
        for (int i = 0; i < kMaxShots; ++i) {
          const Shot& t = s.shots[i];
          if (!t.active) continue;
          if (t.from >= kNodeCount || t.to >= kNodeCount || t.from == t.to) {
            printf("FAIL seed %lu at %lu: shot %d %u -> %u\n", (unsigned long)seed,
                   (unsigned long)now, i, (unsigned)t.from, (unsigned)t.to);
            ++g_fail;
            continue;
          }
          if (!shotPairOk(t.from, t.to)) {
            printf("FAIL seed %lu at %lu: shot %d crosses the text plate\n", (unsigned long)seed,
                   (unsigned long)now, i);
            ++g_fail;
          }
          const uint32_t want = nodeDistance(kNodes[t.from], kNodes[t.to]) * 1000u / kShotSpeedPxS;
          if (t.durMs != (want == 0 ? 1u : want)) {
            printf("FAIL seed %lu at %lu: shot %d dur %lu, want %lu\n", (unsigned long)seed,
                   (unsigned long)now, i, (unsigned long)t.durMs, (unsigned long)want);
            ++g_fail;
          }
        }
      }
    }
  }

  // Determinism: the same seed and ticks replay the same sky, shots and rings.
  {
    State a, b, c;
    reset(a, 12345, 700);
    reset(b, 12345, 700);
    reset(c, 12346, 700);
    CHECK(sameState(a, b));
    for (uint32_t now = 710; now <= 12000; now += 7) {
      advance(a, now);
      advance(b, now);
      advance(c, now);
    }
    if (!sameState(a, b)) {
      printf("FAIL same seed diverged after the same ticks\n");
      ++g_fail;
    }
    if (sameState(a, c)) {
      printf("FAIL two seeds produced the identical shooting-star animation\n");
      ++g_fail;
    }
  }

  // A landing: the arrival counter and lastArrivalMs move, and a ring starts on the node it reached.
  {
    State s;
    reset(s, 77, 1000);
    s.inFlight = 0;
    for (int i = 0; i < kMaxShots; ++i) s.shots[i] = Shot{};
    for (int i = 0; i < kMaxRings; ++i) s.rings[i] = Ring{};
    s.nextSpawnMs = 100000;
    Shot& t = s.shots[0];
    t.active = true;
    t.from = 0;
    t.to = 3;
    t.startMs = 1000;
    t.durMs = nodeDistance(kNodes[t.from], kNodes[t.to]) * 1000u / kShotSpeedPxS;
    s.inFlight = 1;
    const uint32_t end = shotEndMs(t);
    const uint32_t before = s.arrivals;
    advance(s, end - 1);
    CHECK(s.arrivals == before);
    advance(s, end);
    CHECK(s.arrivals == before + 1);
    CHECK(s.lastArrivalMs == end);
    bool ring = false;
    for (int i = 0; i < kMaxRings; ++i) {
      if (s.rings[i].active && s.rings[i].node == t.to && s.rings[i].startMs == end) ring = true;
    }
    if (!ring) {
      printf("FAIL a landing did not start a ring on the reached node\n");
      ++g_fail;
    }
  }

  // The ring: radius 3 -> 16 growing, opacity 255 -> 0 fading, both monotonic, over 600 ms.
  {
    Ring r;
    r.active = true;
    r.node = 0;
    r.startMs = 1000;
    int16_t lastR = -1;
    int lastA = 256;
    for (uint32_t now = 1000; now <= 1599; now += 10) {
      const int16_t radius = ringRadius(r, now);
      const uint8_t alpha = ringOpacity(r, now);
      CHECK(radius >= 3 && radius <= kRingEndR);
      CHECK(radius >= lastR);
      CHECK((int)alpha <= lastA);
      lastR = radius;
      lastA = alpha;
    }
    CHECK(ringRadius(r, 1000) == 3);
    CHECK(ringRadius(r, 1600) == 16);
    CHECK(ringOpacity(r, 1600) == 0);
    CHECK(!ringActive(r, 1600));
    CHECK(ringActive(r, 1599));
  }

  // The trail: 8 segments, strictly brighter and thicker toward the head, ~80 px long.
  {
    CHECK(kTrailSegs == 8);
    CHECK(kTrailLenPx >= 70 && kTrailLenPx <= 90);
    for (int i = 1; i < kTrailSegs; ++i) {
      if (!(trailAlpha(i) > trailAlpha(i - 1))) {
        printf("FAIL trail alpha not strictly increasing at %d\n", i);
        ++g_fail;
      }
      if (!(trailWidthQ8(i) > trailWidthQ8(i - 1))) {
        printf("FAIL trail width not strictly increasing at %d\n", i);
        ++g_fail;
      }
      if (trailExtraLines(i) < trailExtraLines(i - 1)) {
        printf("FAIL trail raster thickness decreases at %d\n", i);
        ++g_fail;
      }
    }
    CHECK(trailAlpha(0) < trailAlpha(kTrailSegs - 1));
  }

  // A shooting star's path: starts on its from node, ends exactly on its to node.
  {
    Shot t;
    t.active = true;
    t.from = 1;
    t.to = 7;
    t.startMs = 500;
    t.durMs = nodeDistance(kNodes[1], kNodes[7]) * 1000u / kShotSpeedPxS;
    const Node start = shotPoint(t, 500);
    const Node end = shotPoint(t, shotEndMs(t));
    CHECK(start.x == kNodes[1].x && start.y == kNodes[1].y);
    CHECK(end.x == kNodes[7].x && end.y == kNodes[7].y);
  }

  // The 33 ms limiter, including the uptime wrap.
  {
    uint32_t last = 0;
    CHECK(frameDue(0, last));
    CHECK(!frameDue(10, last));
    CHECK(!frameDue(32, last));
    CHECK(frameDue(33, last));
    CHECK(!frameDue(65, last));
    CHECK(frameDue(66, last));
    last = 0xFFFFFFF0u;
    CHECK(!frameDue(0x10u, last));
    CHECK(frameDue(0x11u, last));
  }

  // S541 S end rule. The clock is the HOLD's, not the first frame's. First frame at 1000 ms, hold
  // starts after a deliberately long setup at 6000 ms.
  {
    State s;
    reset(s, 5, 1000);
    s.lastArrivalMs = 5000;                     // shots landed all through setup
    const uint32_t hold = 6000;
    CHECK(!mayEnd(s, 6000, hold, false));       // the hold just began
    CHECK(!mayEnd(s, 7000, hold, false));       // 1000 held: still too early
    CHECK(!mayEnd(s, 7499, hold, false));       // 1499 held, even with an arrival at 7500
    s.lastArrivalMs = 7500;                     // a landing AT the 1500 ms mark
    CHECK(mayEnd(s, 7500, hold, false));        // 1500 held + arrival at the mark
    CHECK(!mayEnd(s, 7499, hold, false));       // the same arrival cannot end it a ms early
    s.lastArrivalMs = 7400;                     // a landing BEFORE the mark
    CHECK(!mayEnd(s, 7600, hold, false));       // 1600 held, but nothing landed after 7500
    State t;
    reset(t, 5, 1000);
    t.lastArrivalMs = 5000;
    CHECK(!mayEnd(t, 8499, hold, false));       // 2499 held, no arrival after the mark
    CHECK(mayEnd(t, 8500, hold, false));        // the hard 2500 ms hold cap
    CHECK(mayEnd(t, 6000, hold, true));         // a tap ends it at once, even at the hold start
    // The "long setup still animates" arm: the OLD shown-from-first-frame rule ends this at 6000
    // (shown 5000 >= 3000). The new rule must say no, and only allow an end after the mark.
    CHECK(!mayEnd(s, 6000, hold, false));
  }

  // S541 S4: the release wait. A held touch never hands over early; the 1000 ms timeout releases;
  // a real release releases at once. Subtraction makes an uptime wrap harmless.
  {
    CHECK(!releaseWaitDone(1000, 1000, true));   // just ended, finger still down
    CHECK(!releaseWaitDone(1999, 1000, true));   // 999 ms held: not delivered
    CHECK(releaseWaitDone(2000, 1000, true));    // 1000 ms: the timeout releases
    CHECK(releaseWaitDone(1001, 1000, false));   // the finger lifted at once
    const uint32_t start = 0xFFFFFF00u;
    CHECK(!releaseWaitDone(0x200u, start, true));   // wrapped: 0x300 = 768 ms, still held
    CHECK(releaseWaitDone(0x500u, start, true));    // wrapped: 0x600 = 1536 ms, timeout
  }

  // Text layout: the conservative table (widest glyph) and the measured advances both fit; the
  // plate is centred and holds both lines above the version line. The layout itself is unchanged
  // from round R: only the plate's colour and the subtitle's colour changed.
  {
    const int16_t titleBound = conservativeWidth(kTitleChars, kTitleMaxAdvance);
    const int16_t subBound = conservativeWidth(kSubChars, kSubMaxAdvance);
    const TextLayout bound = textLayout(titleBound, kTitleLineH, subBound, kSubLineH);
    if (!bound.fits) {
      printf("FAIL conservative text does not fit: title %d, sub %d, plate %d\n", (int)titleBound,
             (int)subBound, (int)bound.plateW);
      ++g_fail;
    }
    CHECK(bound.plateX == (kScreenW - bound.plateW) / 2);
    CHECK(bound.titleX == kScreenW / 2 && bound.subX == kScreenW / 2);
    CHECK(bound.plateX >= kEdgeMargin);
    CHECK(bound.plateX + bound.plateW <= kScreenW - kEdgeMargin);
    CHECK(bound.plateY + bound.plateH < bound.versionY);

    // The real font advances (parsed from font_om18.cpp / font_om12.cpp): "OM Lite" = 69 px,
    // "DON'T PANIC" = 77 px.
    const TextLayout real = textLayout(69, kTitleLineH, 77, kSubLineH);
    CHECK(real.fits);
    CHECK(69 <= kScreenW - 2 * kEdgeMargin);
    CHECK(77 <= kScreenW - 2 * kEdgeMargin);
    CHECK(real.plateY >= 0 && real.plateY + real.plateH < real.versionY);
  }

  // The blend used for the dim stars, trail and ring stays inside the 5/6/5 channels and the two
  // ends are exact.
  {
    CHECK(blend565(0x0000, 0xFFFF, 0) == 0x0000);
    CHECK(blend565(0x0000, 0xFFFF, 255) == 0xFFFF);
    CHECK(blend565(0x1234, 0xFEDC, 128) != 0x1234);
  }

  // Frame budget: the worst-case compose is one fillScreen, two plate draws, 50 stars + 9 node
  // halos, two shots at 8 segments x 3 raster lines + a 2-circle head, four 2-px rings and three
  // strings. The cap is the round-T budget (the old picture measured ~19 ms); this checks the call
  // count, not the glass.
  {
    const int maxDraws = 1 /*fillScreen*/ + 2 /*plate fill + edge*/ + kStarCount + kNodeCount +
                         2 * (kTrailSegs * 3 + 2) /*two shots, worst thickness*/ +
                         kMaxRings * 2 /*2-px rings*/ + 3 /*three strings*/;
    printf("splash frame budget: %d draw calls worst case\n", maxDraws);
    CHECK(maxDraws <= 140);
  }

  // S541 T: no old splash colour token may survive in the two files that draw the sky.
  {
    const char* files[] = {"../../src/ui/boot_splash.cpp", "../../src/ui/splash_logic.h"};
    for (const char* f : files) g_fail += scanForbiddenColours(f);
  }

  // S541 S2: the files that carry the new ticks. None of them uses I2cBusGuard today; the scan
  // proves that stays true, and would fail the line if a tick were moved into a guard block.
  {
    const char* files[] = {
        "../../src/main.cpp",
        "../../src/map.cpp",
        "../../src/mesh_link.cpp",
        "../../src/history/history_log.h",
    };
    for (const char* f : files) g_fail += scanTickLockSafety(f);
  }

  if (g_fail == 0) printf("s541 splash: all checks passed\n");
  return g_fail == 0 ? 0 : 1;
}
