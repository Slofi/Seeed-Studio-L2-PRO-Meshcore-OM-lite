// SPDX-License-Identifier: MIT
// S541 round R: the boot splash's pure half.
//
// The picture is a small, hand-placed mesh of repeaters: a fixed node layout (the same every boot,
// so it reads as a map and not as noise), thin links between neighbours, and 2-4 traces travelling
// along a chain of 2-4 links. A trace is a bright dot with a short fading tail; the node it reaches
// flashes for a moment and the trace continues, and a new trace starts when one arrives.
//
// Everything a host test can prove lives here, without Arduino or LovyanGFX:
//   * the node/link table and the chain builder (every hop is a real link),
//   * the deterministic scheduler (same seed -> same animation; 2-4 always in flight),
//   * the 33 ms frame limiter,
//   * the hold end rule (>= 1500 ms of HOLD AND a trace arrived after that, <= 2500 ms, a tap ends
//     it at once) and the release wait that keeps the ending finger off the first screen,
//   * the text layout and its conservative width table (both strings fit 320 px with a margin).
//
// The drawing half is ui/boot_splash.cpp.
#pragma once

#include <stdint.h>
#include <string.h>

namespace om {
namespace ui {
namespace splash {

// --------------------------------------------------------------------------------------------- mesh
struct Node {
  int16_t x;
  int16_t y;
};

// 13 nodes, spread over the 320x240 panel. Hand-placed: the eye should read "repeaters on a map",
// not a random scatter, and the same layout must come back on every boot.
inline constexpr Node kNodes[] = {
    {28, 40},   {82, 28},   {146, 46},  {214, 30},  {284, 56},
    {44, 98},   {110, 84},  {178, 104}, {246, 86},  {300, 122},
    {70, 158},  {150, 174}, {236, 164},
};
inline constexpr int kNodeCount = (int)(sizeof(kNodes) / sizeof(kNodes[0]));

struct Link {
  uint8_t a;
  uint8_t b;
};

// 22 links. Each node has at least two neighbours, so a chain never dead-ends on its first hop.
inline constexpr Link kLinks[] = {
    {0, 1},   {0, 5},   {1, 2},   {1, 6},   {2, 3},   {2, 6},   {2, 7},
    {3, 4},   {3, 8},   {4, 8},   {4, 9},   {5, 6},   {5, 10},  {6, 7},
    {6, 10},  {7, 8},   {7, 11},  {8, 9},   {8, 12},  {9, 12},  {10, 11},
    {11, 12},
};
inline constexpr int kLinkCount = (int)(sizeof(kLinks) / sizeof(kLinks[0]));

// True when the two node indices are joined by one of the links. This is the ONE validity rule the
// scheduler and the host test share.
inline bool linked(int a, int b) {
  for (int i = 0; i < kLinkCount; ++i) {
    if ((kLinks[i].a == a && kLinks[i].b == b) || (kLinks[i].a == b && kLinks[i].b == a)) {
      return true;
    }
  }
  return false;
}

// The chain a trace follows: `links` hops, `links + 1` nodes, every consecutive pair linked.
inline bool chainValid(const uint8_t* path, int links) {
  if (path == nullptr || links < 1) return false;
  for (int i = 0; i < links; ++i) {
    if (path[i] >= kNodeCount || path[i + 1] >= kNodeCount) return false;
    if (!linked(path[i], path[i + 1])) return false;
  }
  return true;
}

// --------------------------------------------------------------------------------------------- timing
constexpr uint32_t kFrameMs = 33;           // one splash frame at ~30 fps
// S541 round S: the hold after setup() owns its own clock. setup() can take seconds, so the old
// "shown since the first frame" rule could be over before the hold began and the picture ended at
// once. The hold now guarantees kMinAnimMs of animation counted from the moment the hold starts,
// ends at the first trace arrival after that mark, and never runs past kMaxHoldMs.
constexpr uint32_t kMinAnimMs = 1500;       // the shortest the hold animates
constexpr uint32_t kMaxHoldMs = 2500;       // the hold's hard end
constexpr uint32_t kReleaseWaitMs = 1000;   // a touch that ends the splash waits for its release
constexpr uint32_t kSegMs = 420;            // one link's travel time
constexpr uint32_t kFlashMs = 170;          // how long a reached node stays lit
constexpr int kMinInFlight = 2;             // the ticket's 2-4
constexpr int kMaxInFlight = 4;
constexpr int kMaxLinks = 4;                // a chain is 2-4 links
constexpr int kMinLinks = 2;
constexpr int kMaxPathNodes = kMaxLinks + 1;

// The one frame-rate limiter. `last` is updated only when a frame is due. A first call with
// last = 0 at now = 0 is due (nothing has been drawn yet).
inline bool frameDue(uint32_t now, uint32_t& last) {
  if (last == 0 && now == 0) {
    last = now;
    return true;
  }
  if ((uint32_t)(now - last) < kFrameMs) return false;
  last = now;
  return true;
}

// Uptime wraps at 49.7 days; every comparison here is subtraction, so a wrap is harmless.

// --------------------------------------------------------------------------------------------- traces
struct Trace {
  bool active = false;
  uint8_t path[kMaxPathNodes] = {};   // node indices, oldest first
  uint8_t links = 0;                  // 2..4
  uint8_t seg = 0;                    // the link being travelled
  uint32_t segStart = 0;              // millis() when this link's travel began
};

struct State {
  uint32_t rng = 0;
  uint32_t startMs = 0;               // when the first frame was drawn
  uint32_t lastArrivalMs = 0;
  uint32_t arrivals = 0;
  uint32_t frames = 0;
  uint8_t inFlight = 0;
  Trace traces[kMaxInFlight];
  uint32_t flashUntil[kNodeCount] = {};
};

inline uint32_t nextRand(uint32_t& s) {
  // xorshift32: cheap, deterministic, and never zero for a non-zero seed.
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

// Build one valid chain of `links` (2..4) hops, starting anywhere. No immediate backtrack, which
// keeps the dot moving instead of bouncing between two nodes. Returns false only if the table is
// broken (each node has >= 2 neighbours, so the real table always succeeds).
inline bool buildChain(uint32_t& rng, uint8_t* path, uint8_t& links) {
  const int want = kMinLinks + (int)(nextRand(rng) % (uint32_t)(kMaxLinks - kMinLinks + 1));
  for (int attempt = 0; attempt < 8; ++attempt) {
    path[0] = (uint8_t)(nextRand(rng) % (uint32_t)kNodeCount);
    bool ok = true;
    for (int hop = 1; hop <= want; ++hop) {
      uint8_t candidates[kNodeCount];
      int count = 0;
      for (int i = 0; i < kLinkCount; ++i) {
        const int other = kLinks[i].a == path[hop - 1] ? kLinks[i].b
                         : kLinks[i].b == path[hop - 1] ? kLinks[i].a : -1;
        if (other < 0) continue;
        if (hop > 1 && other == path[hop - 2]) continue;   // no immediate backtrack
        if (other < 0 || other >= kNodeCount) continue;
        bool seen = false;
        for (int j = 0; j < count; ++j) {
          if (candidates[j] == (uint8_t)other) seen = true;
        }
        if (!seen) candidates[count++] = (uint8_t)other;
      }
      if (count == 0) {
        ok = false;
        break;
      }
      path[hop] = candidates[nextRand(rng) % (uint32_t)count];
    }
    if (ok) {
      links = (uint8_t)want;
      return true;
    }
  }
  return false;
}

inline void spawnTrace(State& s, uint32_t now, int slot) {
  Trace& t = s.traces[slot];
  t = Trace{};
  if (!buildChain(s.rng, t.path, t.links)) return;
  t.active = true;
  t.seg = 0;
  // Stagger the first three traces so they do not travel in lockstep and their arrivals are spread.
  // The offset is still deterministic from the seed.
  t.segStart = now - (nextRand(s.rng) % kSegMs);
  ++s.inFlight;
}

inline void reset(State& s, uint32_t seed, uint32_t now) {
  s = State{};
  s.rng = seed == 0 ? 0x9E3779B9u : seed;
  s.startMs = now;
  s.lastArrivalMs = 0;
  for (int i = 0; i < kMaxInFlight; ++i) s.traces[i].active = false;
  for (int i = 0; i < 3; ++i) spawnTrace(s, now, i);   // always inside 2..4
}

// Advance one scheduler step at `now`. Pure: no drawing, no millis(). The caller ticks this before
// drawing a frame (or on every pass; it is cheap and idempotent between segment boundaries).
inline void advance(State& s, uint32_t now) {
  // Arrivals first: a trace that crossed a segment boundary flashes the node it reached and, on its
  // last hop, ends. A long pass can cross more than one boundary, so this is a loop.
  for (int i = 0; i < kMaxInFlight; ++i) {
    Trace& t = s.traces[i];
    if (!t.active) continue;
    while (t.active && (uint32_t)(now - t.segStart) >= kSegMs) {
      t.segStart += kSegMs;
      const uint8_t reached = t.path[t.seg + 1];
      if (reached < kNodeCount) s.flashUntil[reached] = now + kFlashMs;
      s.lastArrivalMs = now;
      ++s.arrivals;
      ++t.seg;
      if (t.seg >= t.links) {
        t.active = false;
        if (s.inFlight > 0) --s.inFlight;
      }
    }
  }

  // Keep 2-4 in flight. The slots are filled oldest-gap-first (any free slot is fine; the order is
  // deterministic because the loop is).
  for (int i = 0; i < kMaxInFlight && s.inFlight < kMinInFlight; ++i) {
    if (s.traces[i].active) continue;
    spawnTrace(s, now, i);
  }
  // The table can never produce more than kMaxInFlight; the guard is for a future caller that
  // seeds a state by hand.
  while (s.inFlight > kMaxInFlight) {
    for (int i = 0; i < kMaxInFlight; ++i) {
      if (s.traces[i].active) {
        s.traces[i].active = false;
        --s.inFlight;
        break;
      }
    }
  }
}

// The trace's dot at `atMs`. Before the chain starts it sits on the first node; at the end it sits
// on the last one, so a tail sample can never fall outside the chain.
inline Node tracePoint(const Trace& t, uint32_t atMs) {
  if (t.links == 0) return kNodes[0];
  uint32_t base = t.segStart - (uint32_t)t.seg * kSegMs;
  if ((int32_t)(atMs - base) < 0) return kNodes[t.path[0]];   // a tail sample before the start
  uint32_t elapsed = (uint32_t)(atMs - base);
  uint32_t seg = elapsed / kSegMs;
  if (seg >= t.links) seg = (uint32_t)t.links - 1;
  uint32_t within = elapsed - seg * kSegMs;
  if (within > kSegMs) within = kSegMs;
  const Node& a = kNodes[t.path[seg]];
  const Node& b = kNodes[t.path[seg + 1]];
  Node p;
  p.x = (int16_t)((int32_t)a.x + ((int32_t)b.x - a.x) * (int32_t)within / (int32_t)kSegMs);
  p.y = (int16_t)((int32_t)a.y + ((int32_t)b.y - a.y) * (int32_t)within / (int32_t)kSegMs);
  return p;
}

// --------------------------------------------------------------------------------------------- end
// The splash may end when a tap/key arrived, or when the HOLD has run >= kMinAnimMs AND a trace
// arrived after that mark, or at kMaxHoldMs whatever the animation is doing. `holdStartMs` is the
// moment the shell entered its post-setup hold, never the first frame: setup() can take seconds.
inline bool mayEnd(const State& s, uint32_t now, uint32_t holdStartMs, bool tapped) {
  if (tapped) return true;
  const uint32_t held = (uint32_t)(now - holdStartMs);
  if (held >= kMaxHoldMs) return true;
  if (held < kMinAnimMs) return false;
  return (int32_t)(s.lastArrivalMs - (uint32_t)(holdStartMs + kMinAnimMs)) >= 0;
}

// S4: a touch that ended the splash may still be on the glass (or its DOWN may still be queued for
// the first screen). The shell holds the hand-over until the release, or kReleaseWaitMs if the
// panel never reports one. Pure so the host test can prove both halves.
inline bool releaseWaitDone(uint32_t now, uint32_t waitStartMs, bool stillDown) {
  if (!stillDown) return true;
  return (uint32_t)(now - waitStartMs) >= kReleaseWaitMs;
}

// --------------------------------------------------------------------------------------------- text
// The two strings and the conservative advances. The measured DejaVu Sans advances are title
// "OM Lite" = 69 px (font18) and "DON'T PANIC" = 77 px (font12); the table here uses the widest
// glyph in each face (18 and 12), so a future glyph or a different string cannot silently overflow.
constexpr int16_t kTitleChars = 7;          // "OM Lite"
constexpr int16_t kSubChars = 11;           // "DON'T PANIC"
constexpr int16_t kTitleMaxAdvance = 18;    // font18's widest (W, m, @)
constexpr int16_t kSubMaxAdvance = 12;      // font12's widest
constexpr int16_t kTitleLineH = 22;
constexpr int16_t kSubLineH = 15;
constexpr int16_t kEdgeMargin = 24;         // both strings keep this much air at 320 px
constexpr int16_t kPlatePadX = 14;
constexpr int16_t kPlatePadY = 8;
constexpr int16_t kTitleGap = 6;
constexpr int16_t kScreenW = 320;
constexpr int16_t kScreenH = 240;

constexpr int16_t conservativeWidth(int16_t chars, int16_t advance) {
  return (int16_t)(chars * advance);
}

struct TextLayout {
  int16_t plateX;
  int16_t plateY;
  int16_t plateW;
  int16_t plateH;
  int16_t titleX;
  int16_t titleY;
  int16_t subX;
  int16_t subY;
  int16_t versionY;
  bool fits;
};

inline TextLayout textLayout(int16_t titleW, int16_t titleH, int16_t subW, int16_t subH) {
  TextLayout out{};
  const int16_t inner = titleW > subW ? titleW : subW;
  out.plateW = (int16_t)(inner + 2 * kPlatePadX);
  out.plateH = (int16_t)(titleH + kTitleGap + subH + 2 * kPlatePadY);
  const int16_t centreY = 116;
  out.plateX = (int16_t)((kScreenW - out.plateW) / 2);
  out.plateY = (int16_t)(centreY - out.plateH / 2);
  out.titleX = (int16_t)(kScreenW / 2);
  out.titleY = (int16_t)(out.plateY + kPlatePadY);
  out.subX = (int16_t)(kScreenW / 2);
  out.subY = (int16_t)(out.titleY + titleH + kTitleGap);
  out.versionY = (int16_t)(kScreenH - 6);   // bottom_center datum
  out.fits = titleW <= (int16_t)(kScreenW - 2 * kEdgeMargin) &&
             subW <= (int16_t)(kScreenW - 2 * kEdgeMargin) &&
             out.plateX >= kEdgeMargin && out.plateY >= 0 &&
             (int16_t)(out.plateX + out.plateW) <= (int16_t)(kScreenW - kEdgeMargin) &&
             (int16_t)(out.plateY + out.plateH) < out.versionY;
  return out;
}

// A cheap blend used for the faint links, the tail and the dim node dots. Plain integer math, no
// floating point: `a` is the coverage of `fg` over `bg`, 0..255.
inline uint16_t blend565(uint16_t bg, uint16_t fg, uint8_t a) {
  const uint32_t br = (bg >> 11) & 0x1F, bgc = (bg >> 5) & 0x3F, bb = bg & 0x1F;
  const uint32_t fr = (fg >> 11) & 0x1F, fgc = (fg >> 5) & 0x3F, fb = fg & 0x1F;
  const uint32_t r = (br * (255u - a) + fr * a + 127u) / 255u;
  const uint32_t g = (bgc * (255u - a) + fgc * a + 127u) / 255u;
  const uint32_t b = (bb * (255u - a) + fb * a + 127u) / 255u;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

}  // namespace splash
}  // namespace ui
}  // namespace om
