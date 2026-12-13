// SPDX-License-Identifier: MIT
// S541 round T: the boot splash's pure half. The picture is DEEP SPACE MESH.
//
// A fixed night sky (#0a1020) with 50 stars: 40 one-pixel stars and 10 brighter 2x2 stars, nine of
// which are "nodes". Every star twinkles on its own slow sine (period 1.5-4 s, brightness 25-100 %).
// A shooting star crosses from one node to ANOTHER: a bright white-cyan head with an ~80 px tail,
// ~120 px/s, at most two in the air. When it lands, that node gives a warm-amber ring pulse
// (radius 3 -> 16 px, fading over 600 ms). The arrival also feeds the old end rule.
//
// Everything a host test can prove lives here, without Arduino or LovyanGFX:
//   * the node table (9 nodes, none under the text plate) and the starfield builder (same seed ->
//     same sky; the layout seed is fixed at boot, so every boot has the same stars),
//   * twinkle brightness (a sine, always inside [25 %, 100 %]),
//   * the deterministic shooting-star scheduler (max 2 in the air, one node to another, a new one
//     250-600 ms after a landing), its speed and its 8-step fading trail,
//   * the arrival ring (radius/opacity monotonic, 600 ms),
//   * the 33 ms frame limiter,
//   * the HOLD end rule (>= 1500 ms of HOLD AND an arrival after that, <= 2500 ms, a tap ends it at
//     once) and the release wait that keeps the ending finger off the first screen,
//   * the text layout and its conservative width table (both strings fit 320 px with a margin).
//
// The drawing half is ui/boot_splash.cpp.
#pragma once

#include <stdint.h>
#include <string.h>

namespace om {
namespace ui {
namespace splash {

// --------------------------------------------------------------------------------------------- timing
constexpr uint32_t kFrameMs = 33;           // one splash frame at ~30 fps
// S541 round S: the hold after setup() owns its own clock. setup() can take seconds, so the old
// "shown since the first frame" rule could be over before the hold began and the picture ended at
// once. The hold now guarantees kMinAnimMs of animation counted from the moment the hold starts,
// ends at the first arrival after that mark, and never runs past kMaxHoldMs.
constexpr uint32_t kMinAnimMs = 1500;       // the shortest the hold animates
constexpr uint32_t kMaxHoldMs = 2500;       // the hold's hard end
constexpr uint32_t kReleaseWaitMs = 1000;   // a touch that ends the splash waits for its release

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

// --------------------------------------------------------------------------------------------- geometry
struct Node {
  int16_t x;
  int16_t y;
};

struct Rect {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
};

inline bool pointInRect(int16_t x, int16_t y, const Rect& r) {
  return x >= r.x && x < (int16_t)(r.x + r.w) && y >= r.y && y < (int16_t)(r.y + r.h);
}

inline int32_t orient(const Node& a, const Node& b, const Node& c) {
  return (int32_t)(b.x - a.x) * (int32_t)(c.y - a.y) -
         (int32_t)(b.y - a.y) * (int32_t)(c.x - a.x);
}

inline bool segmentsCross(const Node& a, const Node& b, const Node& c, const Node& d) {
  const int32_t d1 = orient(a, b, c);
  const int32_t d2 = orient(a, b, d);
  const int32_t d3 = orient(c, d, a);
  const int32_t d4 = orient(c, d, b);
  return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) &&
         ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}

inline bool segmentHitsRect(const Node& a, const Node& b, const Rect& r) {
  if (pointInRect(a.x, a.y, r) || pointInRect(b.x, b.y, r)) return true;
  const Node tl{r.x, r.y};
  const Node tr{(int16_t)(r.x + r.w), r.y};
  const Node bl{r.x, (int16_t)(r.y + r.h)};
  const Node br{(int16_t)(r.x + r.w), (int16_t)(r.y + r.h)};
  return segmentsCross(a, b, tl, tr) || segmentsCross(a, b, tr, br) ||
         segmentsCross(a, b, br, bl) || segmentsCross(a, b, bl, tl);
}

// The plate is checked with the CONSERVATIVE text width, so a font or string change cannot move a
// node under the real plate later. The conservative plate contains the measured one.
constexpr int16_t kPlateGuardW = (int16_t)(conservativeWidth(kSubChars, kSubMaxAdvance) +
                                           2 * kPlatePadX);
constexpr int16_t kPlateGuardH = (int16_t)(kTitleLineH + kTitleGap + kSubLineH + 2 * kPlatePadY);
constexpr Rect kPlateGuard{(int16_t)((kScreenW - kPlateGuardW) / 2),
                           (int16_t)(116 - kPlateGuardH / 2), kPlateGuardW, kPlateGuardH};
constexpr Rect kTrailGuard{(int16_t)(kPlateGuard.x - 4), (int16_t)(kPlateGuard.y - 4),
                           (int16_t)(kPlateGuard.w + 8), (int16_t)(kPlateGuard.h + 8)};

// --------------------------------------------------------------------------------------------- nodes
// 9 nodes, hand-placed: spread over the panel and NONE inside kPlateGuard. They are the brighter
// stars a shooting star can leave from or land on.
inline constexpr Node kNodes[] = {
    {26, 34},   {92, 22},   {168, 30},  {238, 26},  {298, 44},
    {24, 120},  {296, 120}, {58, 196},  {262, 200},
};
inline constexpr int kNodeCount = (int)(sizeof(kNodes) / sizeof(kNodes[0]));

// --------------------------------------------------------------------------------------------- stars
constexpr int kStarCount = 50;              // ~50 stars
constexpr int kSmallStarCount = 40;         // 1 px dots
constexpr int kBrightStarCount = 10;        // 2x2 stars (9 nodes + 1 spare bright star)
constexpr uint32_t kStarfieldSeed = 0x541B7E11u;   // FIXED: the same sky every boot
constexpr uint32_t kSkySeedFallback = 0x9E3779B9u;

struct Star {
  int16_t x = 0;
  int16_t y = 0;
  uint8_t bright = 1;        // 1 = 1 px dot, 2 = 2x2
  uint8_t node = 0xFF;       // node index 0..8, or 0xFF for a plain star
  uint16_t periodMs = 1500;  // twinkle period, 1500..4000
  uint16_t phaseMs = 0;      // own phase, < periodMs
};

struct Starfield {
  Star stars[kStarCount];
};

// A 64-step sine, 0 at 0, +255 at quarter, -255 at three quarters. The twinkle is this table, so
// there is no float and no per-frame allocation.
inline constexpr int16_t kSin64[64] = {
    0,    25,   50,   74,   98,   120,  142,  162,  180,  197,  212,  225,  236,  244,  250,  254,
    255,  254,  250,  244,  236,  225,  212,  197,  180,  162,  142,  120,  98,   74,   50,   25,
    0,    -25,  -50,  -74,  -98,  -120, -142, -162, -180, -197, -212, -225, -236, -244, -250, -254,
    -255, -254, -250, -244, -236, -225, -212, -197, -180, -162, -142, -120, -98,  -74,  -50,  -25,
};

inline uint32_t nextRand(uint32_t& s) {
  // xorshift32: cheap, deterministic, and never zero for a non-zero seed.
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

inline bool starNear(const Starfield& f, int count, int16_t x, int16_t y, int16_t minDist) {
  for (int i = 0; i < count; ++i) {
    const int16_t dx = (int16_t)(f.stars[i].x - x);
    const int16_t dy = (int16_t)(f.stars[i].y - y);
    if ((int32_t)dx * dx + (int32_t)dy * dy < (int32_t)minDist * minDist) return true;
  }
  return false;
}

// Same seed -> the same 50 stars, positions and twinkle phases. The first nine are the fixed nodes.
inline void buildStarfield(Starfield& f, uint32_t seed) {
  uint32_t rng = seed == 0 ? kSkySeedFallback : seed;
  for (int i = 0; i < kStarCount; ++i) f.stars[i] = Star{};

  int i = 0;
  for (; i < kNodeCount; ++i) {
    Star& st = f.stars[i];
    st.x = kNodes[i].x;
    st.y = kNodes[i].y;
    st.bright = 2;
    st.node = (uint8_t)i;
    st.periodMs = (uint16_t)(1500 + nextRand(rng) % 2501u);
    st.phaseMs = (uint16_t)(nextRand(rng) % st.periodMs);
  }
  // The one bright star that is not a node. It may sit anywhere; only NODES must avoid the plate.
  for (; i < kNodeCount + 1; ++i) {
    Star& st = f.stars[i];
    for (int attempt = 0; attempt < 8; ++attempt) {
      st.x = (int16_t)(nextRand(rng) % (uint32_t)kScreenW);
      st.y = (int16_t)(nextRand(rng) % (uint32_t)kScreenH);
      if (!starNear(f, i, st.x, st.y, 10)) break;
    }
    st.bright = 2;
    st.node = 0xFF;
    st.periodMs = (uint16_t)(1500 + nextRand(rng) % 2501u);
    st.phaseMs = (uint16_t)(nextRand(rng) % st.periodMs);
  }
  // The 40 one-pixel stars.
  for (; i < kStarCount; ++i) {
    Star& st = f.stars[i];
    for (int attempt = 0; attempt < 8; ++attempt) {
      st.x = (int16_t)(nextRand(rng) % (uint32_t)kScreenW);
      st.y = (int16_t)(nextRand(rng) % (uint32_t)kScreenH);
      if (!starNear(f, i, st.x, st.y, 6)) break;
    }
    st.bright = 1;
    st.node = 0xFF;
    st.periodMs = (uint16_t)(1500 + nextRand(rng) % 2501u);
    st.phaseMs = (uint16_t)(nextRand(rng) % st.periodMs);
  }
}

// 64..255 = 25 %..100 % of white. The phase makes each star its own slow sine.
inline uint8_t starBrightness(const Star& st, uint32_t nowMs) {
  const uint32_t period = st.periodMs == 0 ? 1u : st.periodMs;
  const uint32_t t = (uint32_t)(nowMs + st.phaseMs) % period;
  const uint32_t idx = (t * 64u) / period;
  const int32_t s = kSin64[idx & 63u];
  return (uint8_t)(64u + (uint32_t)((s + 255) * 191 / 510));
}

// --------------------------------------------------------------------------------------------- shots
constexpr int kMaxShots = 2;                 // at most two in the air
constexpr uint32_t kShotSpeedPxS = 120;      // ~120 px/s on screen
constexpr uint32_t kShotGapMinMs = 250;      // a new one 250-600 ms after a landing
constexpr uint32_t kShotGapMaxMs = 600;
constexpr int16_t kTrailLenPx = 80;          // ~70-90 px long
constexpr int kTrailSegs = 8;                // drawn as 8 fading segments
constexpr int16_t kHeadCoreR = 2;            // white-cyan head, 2-3 px
constexpr int16_t kHeadGlowR = 3;

constexpr int kMaxRings = 4;
constexpr uint32_t kRingMs = 600;            // ring life
constexpr int16_t kRingStartR = 3;
constexpr int16_t kRingEndR = 16;

struct Shot {
  bool active = false;
  uint8_t from = 0;
  uint8_t to = 0;
  uint32_t startMs = 0;
  uint32_t durMs = 0;
};

struct Ring {
  bool active = false;
  uint8_t node = 0;
  uint32_t startMs = 0;
};

struct State {
  uint32_t rng = 0;
  uint32_t startMs = 0;               // when the first frame was drawn
  uint32_t lastArrivalMs = 0;
  uint32_t arrivals = 0;
  uint32_t frames = 0;
  uint32_t nextSpawnMs = 0;
  uint8_t inFlight = 0;
  Starfield sky;
  Shot shots[kMaxShots];
  Ring rings[kMaxRings];
};

// Integer square root, only used when a shot is born (not per frame).
inline uint32_t isqrt32(uint32_t v) {
  uint32_t r = 0;
  uint32_t bit = 1u << 30;
  while (bit > v) bit >>= 2;
  while (bit != 0) {
    if (v >= r + bit) {
      v -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  return r;
}

inline uint32_t nodeDistance(const Node& a, const Node& b) {
  const int32_t dx = (int32_t)b.x - a.x;
  const int32_t dy = (int32_t)b.y - a.y;
  return isqrt32((uint32_t)(dx * dx + dy * dy));
}

inline uint32_t shotGapMs(uint32_t& rng) {
  return kShotGapMinMs + nextRand(rng) % (kShotGapMaxMs - kShotGapMinMs + 1);
}

// A pair is valid when it is two DIFFERENT nodes and the straight path stays out of the plate (a
// margin wider than the plate), so no shooting star crosses the text.
inline bool shotPairOk(int a, int b) {
  if (a < 0 || b < 0 || a >= kNodeCount || b >= kNodeCount || a == b) return false;
  return !segmentHitsRect(kNodes[a], kNodes[b], kTrailGuard);
}

inline bool pickShotPair(uint32_t& rng, uint8_t& from, uint8_t& to) {
  for (int attempt = 0; attempt < 64; ++attempt) {
    const int a = (int)(nextRand(rng) % (uint32_t)kNodeCount);
    const int b = (int)(nextRand(rng) % (uint32_t)kNodeCount);
    if (shotPairOk(a, b)) {
      from = (uint8_t)a;
      to = (uint8_t)b;
      return true;
    }
  }
  // Deterministic fallback: the first valid pair in table order.
  for (int a = 0; a < kNodeCount; ++a) {
    for (int b = 0; b < kNodeCount; ++b) {
      if (shotPairOk(a, b)) {
        from = (uint8_t)a;
        to = (uint8_t)b;
        return true;
      }
    }
  }
  return false;
}

inline void spawnShot(State& s, uint32_t now, int slot) {
  Shot& t = s.shots[slot];
  t = Shot{};
  uint8_t from = 0;
  uint8_t to = 0;
  if (!pickShotPair(s.rng, from, to)) return;
  t.active = true;
  t.from = from;
  t.to = to;
  t.startMs = now;
  const uint32_t dist = nodeDistance(kNodes[from], kNodes[to]);
  t.durMs = dist * 1000u / kShotSpeedPxS;
  if (t.durMs == 0) t.durMs = 1;
  ++s.inFlight;
}

inline uint32_t shotEndMs(const Shot& t) { return t.startMs + t.durMs; }

inline Node shotPoint(const Shot& t, uint32_t atMs) {
  const Node& a = kNodes[t.from];
  const Node& b = kNodes[t.to];
  if (t.durMs == 0) return a;
  if ((int32_t)(atMs - t.startMs) < 0) return a;
  uint32_t elapsed = (uint32_t)(atMs - t.startMs);
  if (elapsed > t.durMs) elapsed = t.durMs;
  Node p;
  p.x = (int16_t)((int32_t)a.x + ((int32_t)b.x - a.x) * (int32_t)elapsed / (int32_t)t.durMs);
  p.y = (int16_t)((int32_t)a.y + ((int32_t)b.y - a.y) * (int32_t)elapsed / (int32_t)t.durMs);
  return p;
}

// Trail segment i = 0 is the faintest/farthest, i = 7 the brightest/thickest next to the head.
inline uint8_t trailAlpha(int i) {
  static constexpr uint8_t kAlpha[kTrailSegs] = {24, 48, 74, 102, 134, 170, 210, 248};
  return kAlpha[i < 0 ? 0 : (i >= kTrailSegs ? kTrailSegs - 1 : i)];
}

// Segment width in 1/256 px (strictly increasing). The renderer turns it into 1-3 px lines plus
// extra parallel lines; the pure value is what the host test checks.
inline uint16_t trailWidthQ8(int i) {
  static constexpr uint16_t kWidth[kTrailSegs] = {128, 224, 320, 416, 512, 608, 704, 800};
  return kWidth[i < 0 ? 0 : (i >= kTrailSegs ? kTrailSegs - 1 : i)];
}

inline uint8_t trailExtraLines(int i) {
  const int idx = i < 0 ? 0 : (i >= kTrailSegs ? kTrailSegs - 1 : i);
  return (uint8_t)(idx / 3);
}

inline void startRing(State& s, uint8_t node, uint32_t atMs) {
  int slot = -1;
  for (int i = 0; i < kMaxRings; ++i) {
    if (!s.rings[i].active) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    slot = 0;
    for (int i = 1; i < kMaxRings; ++i) {
      if ((int32_t)(s.rings[i].startMs - s.rings[slot].startMs) < 0) slot = i;
    }
  }
  Ring& r = s.rings[slot];
  r.active = true;
  r.node = node;
  r.startMs = atMs;
}

inline bool ringActive(const Ring& r, uint32_t now) {
  return r.active && (uint32_t)(now - r.startMs) < kRingMs;
}

inline int16_t ringRadius(const Ring& r, uint32_t now) {
  uint32_t t = (int32_t)(now - r.startMs) < 0 ? 0 : (uint32_t)(now - r.startMs);
  if (t > kRingMs) t = kRingMs;
  return (int16_t)(kRingStartR + (int32_t)(kRingEndR - kRingStartR) * (int32_t)t /
                                      (int32_t)kRingMs);
}

inline uint8_t ringOpacity(const Ring& r, uint32_t now) {
  uint32_t t = (int32_t)(now - r.startMs) < 0 ? 0 : (uint32_t)(now - r.startMs);
  if (t >= kRingMs) return 0;
  return (uint8_t)(255u - 255u * t / kRingMs);
}

inline void reset(State& s, uint32_t seed, uint32_t now) {
  s = State{};
  s.rng = seed == 0 ? 0x9E3779B9u : seed;
  s.startMs = now;
  s.lastArrivalMs = 0;
  buildStarfield(s.sky, kStarfieldSeed);   // fixed seed: the star layout is the same every boot
  spawnShot(s, now, 0);
  s.nextSpawnMs = now + shotGapMs(s.rng);  // the second star is staggered, not in lockstep
}

// Advance one scheduler step at `now`. Pure: no drawing, no millis(). The caller ticks this before
// drawing a frame (or on every pass; it is cheap and idempotent between events).
inline void advance(State& s, uint32_t now) {
  // Landings first. A long pass can pass more than one end, so the loop handles it; each landing
  // signals the end rule, starts the node's amber ring, and schedules the next launch.
  for (int i = 0; i < kMaxShots; ++i) {
    Shot& t = s.shots[i];
    if (!t.active) continue;
    if ((int32_t)(now - shotEndMs(t)) < 0) continue;
    const uint32_t land = shotEndMs(t);
    t.active = false;
    if (s.inFlight > 0) --s.inFlight;
    s.lastArrivalMs = land;
    ++s.arrivals;
    startRing(s, t.to, land);
    s.nextSpawnMs = land + shotGapMs(s.rng);
  }

  // Keep the sky alive: spawn only when a slot is free and the gap has passed. The inFlight guard
  // is the one rule that makes "at most 2" true no matter what a caller seeds by hand.
  if (s.inFlight < kMaxShots && (int32_t)(now - s.nextSpawnMs) >= 0) {
    int slot = -1;
    for (int i = 0; i < kMaxShots; ++i) {
      if (!s.shots[i].active) {
        slot = i;
        break;
      }
    }
    if (slot >= 0) {
      spawnShot(s, now, slot);
      s.nextSpawnMs = now + shotGapMs(s.rng);
    }
  }
}

// --------------------------------------------------------------------------------------------- end
// The splash may end when a tap/key arrived, or when the HOLD has run >= kMinAnimMs AND a shooting
// star landed after that mark, or at kMaxHoldMs whatever the animation is doing. `holdStartMs` is
// the moment the shell entered its post-setup hold, never the first frame: setup() can take seconds.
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

// A cheap blend used for the dim stars, the trail and the ring. Plain integer math, no floating
// point: `a` is the coverage of `fg` over `bg`, 0..255.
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
