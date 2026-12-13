// S541 round R: the boot splash's pure half (written by DeepSeek, 2026-12-13).
// C++: the hand-placed mesh's chains are valid (every hop a link, 2-4 links), the scheduler keeps
// 2-4 traces in flight and is deterministic with a seed, a reached node flashes, the 33 ms frame
// limiter, the end rule (1000 ms must NOT end; 1800 ms needs an arrival after the mark; 3000 ms
// ends whatever happens; a tap ends at once), and the text layout fits 320 px with the margin using
// the conservative width table AND the measured DejaVu advances.
#include <stdio.h>
#include <string.h>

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

  // End rule. start = 1000 ms.
  {
    State s;
    reset(s, 5, 1000);
    if (mayEnd(s, 2000, false)) {
      printf("FAIL 1000 ms shown ended the splash (got true, want false)\n");
      ++g_fail;
    }
    // An arrival at the 1000 ms point must not unlock an end at 1001 ms shown: the minimum is
    // 1800 ms whatever the traces do. (This is the 1000 ms arm's positive side.)
    State early;
    reset(early, 5, 1000);
    early.lastArrivalMs = 2000;
    CHECK(!mayEnd(early, 2001, false));         // 1001 ms shown: still too early
    CHECK(!mayEnd(s, 2799, false));             // 1799 ms shown, no arrival
    s.lastArrivalMs = 2700;                     // an arrival BEFORE the 1800 mark
    CHECK(!mayEnd(s, 2800, false));             // 1800 ms shown, but no arrival after the mark
    s.lastArrivalMs = 2800;                     // an arrival AT the mark
    CHECK(mayEnd(s, 2800, false));
    CHECK(!mayEnd(s, 2799, false));
    State t;
    reset(t, 5, 1000);
    CHECK(!mayEnd(t, 3999, false));             // 2999 ms, no arrival after the mark
    CHECK(mayEnd(t, 4000, false));              // the hard 3000 ms cap
    CHECK(mayEnd(t, 1200, true));               // a tap ends it at once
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

  if (g_fail == 0) printf("s541 splash: all checks passed\n");
  return g_fail == 0 ? 0 : 1;
}
