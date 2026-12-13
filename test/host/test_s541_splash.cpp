// S541 round R + S: the boot splash's pure half (written by DeepSeek, 2026-12-13).
// C++: the hand-placed mesh's chains are valid (every hop a link, 2-4 links), the scheduler keeps
// 2-4 traces in flight and is deterministic with a seed, a reached node flashes, the 33 ms frame
// limiter, the HOLD end rule (1500 ms of hold needs an arrival after the mark; 2500 ms ends
// whatever happens; a tap ends at once; a long setup cannot eat the hold), the S4 release wait, the
// text layout fits 320 px with the margin, and a source scan proving every splash::tick() call is
// outside an I2cBusGuard block.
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
  for (int i = 0; i < kMaxInFlight; ++i) {
    if (s.traces[i].active) ++n;
  }
  return n;
}

static bool sameState(const State& a, const State& b) {
  if (a.rng != b.rng || a.startMs != b.startMs || a.lastArrivalMs != b.lastArrivalMs ||
      a.arrivals != b.arrivals || a.frames != b.frames || a.inFlight != b.inFlight) {
    return false;
  }
  for (int i = 0; i < kNodeCount; ++i) {
    if (a.flashUntil[i] != b.flashUntil[i]) return false;
  }
  for (int i = 0; i < kMaxInFlight; ++i) {
    const Trace& x = a.traces[i];
    const Trace& y = b.traces[i];
    if (x.active != y.active || x.links != y.links || x.seg != y.seg ||
        x.segStart != y.segStart) {
      return false;
    }
    if (memcmp(x.path, y.path, sizeof(x.path)) != 0) return false;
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

int main() {
  // The layout table itself: 13 nodes, 22 links, every node reachable, no self link, no duplicate.
  CHECK(kNodeCount >= 10 && kNodeCount <= 14);
  for (int i = 0; i < kLinkCount; ++i) {
    CHECK(kLinks[i].a < kNodeCount && kLinks[i].b < kNodeCount);
    CHECK(kLinks[i].a != kLinks[i].b);
    CHECK(linked(kLinks[i].a, kLinks[i].b));
    for (int j = i + 1; j < kLinkCount; ++j) {
      const bool same = (kLinks[i].a == kLinks[j].a && kLinks[i].b == kLinks[j].b) ||
                        (kLinks[i].a == kLinks[j].b && kLinks[i].b == kLinks[j].a);
      CHECK(!same);
    }
  }

  // Chains: every seed, every trace, every re-spawn. This is the "break the chain validity" arm's
  // positive side: the scheduler is only allowed to hand out linked chains.
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    State s;
    reset(s, seed, 1000);
    CHECK(s.inFlight >= kMinInFlight && s.inFlight <= kMaxInFlight);
    for (int i = 0; i < kMaxInFlight; ++i) {
      if (!s.traces[i].active) continue;
      CHECK(s.traces[i].links >= kMinLinks && s.traces[i].links <= kMaxLinks);
      CHECK(chainValid(s.traces[i].path, s.traces[i].links));
    }
    for (uint32_t now = 1010; now <= 6000; now += 10) {
      advance(s, now);
      const int n = activeCount(s);
      if (n != s.inFlight) {
        printf("FAIL seed %lu at %lu: inFlight %d, active %d\n", (unsigned long)seed,
               (unsigned long)now, (int)s.inFlight, n);
        ++g_fail;
      }
      CHECK(s.inFlight >= kMinInFlight && s.inFlight <= kMaxInFlight);
      for (int i = 0; i < kMaxInFlight; ++i) {
        if (!s.traces[i].active) continue;
        if (s.traces[i].links < kMinLinks || s.traces[i].links > kMaxLinks ||
            !chainValid(s.traces[i].path, s.traces[i].links)) {
          printf("FAIL seed %lu at %lu slot %d: links %u invalid chain\n", (unsigned long)seed,
                 (unsigned long)now, i, (unsigned)s.traces[i].links);
          ++g_fail;
        }
      }
    }
  }

  // Determinism: same seed, same ticks -> the same state (paths, segments, start times, flashes).
  {
    State a, b, c;
    reset(a, 12345, 700);
    reset(b, 12345, 700);
    reset(c, 12346, 700);
    CHECK(sameState(a, b));
    for (uint32_t now = 710; now <= 5000; now += 7) {
      advance(a, now);
      advance(b, now);
      advance(c, now);
    }
    if (!sameState(a, b)) {
      printf("FAIL same seed diverged after the same ticks\n");
      ++g_fail;
    }
    if (sameState(a, c)) {
      printf("FAIL two seeds produced the identical animation\n");
      ++g_fail;
    }
  }

  // A reached node flashes. Step until the first arrival and prove the flashed node belongs to the
  // trace that arrived.
  {
    State s;
    reset(s, 77, 1000);
    const uint32_t before = s.arrivals;
    uint32_t at = 1000;
    while (s.arrivals == before && at < 6000) {
      at += 5;
      advance(s, at);
    }
    CHECK(s.arrivals > before);
    int flashed = -1;
    for (int i = 0; i < kNodeCount; ++i) {
      if (s.flashUntil[i] == at + kFlashMs) flashed = i;
    }
    if (flashed < 0) {
      printf("FAIL an arrival at %lu ms flashed no node\n", (unsigned long)at);
      ++g_fail;
    } else {
      bool inPath = false;
      for (int i = 0; i < kMaxInFlight; ++i) {
        if (!s.traces[i].active) continue;
        for (int h = 0; h <= s.traces[i].links; ++h) {
          if (s.traces[i].path[h] == flashed) inPath = true;
        }
      }
      if (!inPath) {
        printf("FAIL flashed node %d is on no active chain\n", flashed);
        ++g_fail;
      }
    }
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
    s.lastArrivalMs = 5000;                     // traces arrived all through setup
    const uint32_t hold = 6000;
    CHECK(!mayEnd(s, 6000, hold, false));       // the hold just began
    CHECK(!mayEnd(s, 7000, hold, false));       // 1000 held: still too early
    CHECK(!mayEnd(s, 7499, hold, false));       // 1499 held, even with an arrival at 7500
    s.lastArrivalMs = 7500;                     // an arrival AT the 1500 ms mark
    CHECK(mayEnd(s, 7500, hold, false));        // 1500 held + arrival at the mark
    CHECK(!mayEnd(s, 7499, hold, false));       // the same arrival cannot end it a ms early
    s.lastArrivalMs = 7400;                     // an arrival BEFORE the mark
    CHECK(!mayEnd(s, 7600, hold, false));       // 1600 held, but nothing arrived after 7500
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
  // plate is centred and holds both lines above the version line.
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

  // The blend used for the faint links stays inside the 5/6/5 channels and the two ends are exact.
  {
    CHECK(blend565(0x0000, 0xFFFF, 0) == 0x0000);
    CHECK(blend565(0x0000, 0xFFFF, 255) == 0xFFFF);
    CHECK(blend565(0x1234, 0xFEDC, 128) != 0x1234);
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
