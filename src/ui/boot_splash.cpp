// SPDX-License-Identifier: MIT
// S541 round T: the boot splash's pixels. The picture is DEEP SPACE MESH.
//
// What is drawn (320x240, landscape):
//   * a deep night-blue sky (#0a1020, not black) with a fixed 50-star field: 40 one-pixel dots and
//     10 brighter 2x2 stars, each twinkling on its own slow sine (25-100 % white),
//   * nine of the bright stars are nodes (splash_logic.h's hand-placed table); a faint cyan halo
//     makes them read as a mesh without drawing any links,
//   * up to two shooting stars: a white-cyan head with an ~80 px tail of 8 fading, thickening
//     segments (~120 px/s), from one node to another; when one lands, the node gives a warm-amber
//     ring pulse (3 -> 16 px, 600 ms),
//   * a darker navy text plate with "OM Lite" (font18, mint green), "DON'T PANIC" (font12, gold)
//     and the build version dim grey-blue at the bottom. The plate is drawn first and the stars
//     inside it are redrawn at ~35 % brightness, so they read as dimmed, not hidden.
//
// The frame is the app's normal off-screen frame (omFrameBegin/omFrameEnd). During setup the tab
// modules are not up yet, but the frame buffer is (omFrameInit ran right before begin()), so the
// splash uses the same path as every screen: compose, overlay, one sliced push. No heap per frame.
//
// Fonts: both faces are the compiled-in GFX fonts font18/font12 (src/font_om18.cpp, font_om12.cpp),
// which exist before ui::loadFonts() has run, so the first frame and the later frames use the SAME
// text. The anti-aliased VLW faces are not needed, and there is no mid-splash switch.
#include "ui/boot_splash.h"

#include <Arduino.h>
#include <LovyanGFX.hpp>

#include "board.h"
#include "../fonts.h"
#include "om_build.h"
#include "ui/splash_logic.h"
#include "ui/theme.h"

namespace om {
namespace ui {
namespace splash {
namespace {

State s_state;
bool s_live = false;
bool s_finished = false;
bool s_tapped = false;
uint32_t s_lastFrameMs = 0;
uint32_t s_worstUs = 0;

// Stars inside the plate are drawn at this fraction of their twinkle brightness: the plate looks
// translucent without a real alpha channel, and the sky still shows through.
constexpr uint8_t kPlateStarDim = 90;   // 35 % of 255

// The one input the splash takes: any touch (a tap, or a finger already down when the first frame
// appears) ends it. The shell's hold loop also checks the Wake button and the Grove keyboard.
void pollTouch() {
  uint16_t x = 0;
  uint16_t y = 0;
  if (om::omTouch(x, y)) s_tapped = true;
}

int16_t iabs16(int16_t v) { return v < 0 ? (int16_t)-v : v; }

// The plate body is already filled (before the stars); this draws its edge and the two lines.
void drawText(lgfx::LovyanGFX* d, const TextLayout& layout) {
  const uint16_t edge = blend565(kSplashPlate, kLine, 160);
  d->drawRoundRect(layout.plateX, layout.plateY, layout.plateW, layout.plateH, 8, edge);

  d->setTextDatum(lgfx::textdatum_t::top_center);
  d->setFont(&om::font18);
  d->setTextColor(kSplashMint);
  d->drawString("OM Lite", layout.titleX, layout.titleY);

  d->setFont(&om::font12);
  d->setTextColor(kAcc);
  d->drawString("DON'T PANIC", layout.subX, layout.subY);

  char version[40];
  snprintf(version, sizeof(version), "v%s", OM_BUILD_ID);
  d->setTextDatum(lgfx::textdatum_t::bottom_center);
  d->setTextColor(kDimmer);
  d->drawString(version, (int16_t)(kScreenW / 2), layout.versionY);
  om::useAppFont(d);   // leave the surface as every screen expects to find it
}

void drawStars(lgfx::LovyanGFX* d, const Rect& plate, uint32_t now) {
  for (int i = 0; i < kStarCount; ++i) {
    const Star& st = s_state.sky.stars[i];
    const bool underPlate = pointInRect(st.x, st.y, plate);
    const uint8_t bright = starBrightness(st, now);
    const uint8_t alpha = underPlate ? (uint8_t)((uint16_t)bright * kPlateStarDim / 255u) : bright;
    const uint16_t bg = underPlate ? kSplashPlate : kSplashSky;
    const uint16_t ink = blend565(bg, kSplashStar, alpha);
    if (st.bright >= 2) {
      d->fillRect(st.x, st.y, 2, 2, ink);
    } else {
      d->drawPixel(st.x, st.y, ink);
    }
    // The nine nodes get one faint cyan halo; the mesh is in the sky, not drawn over it.
    if (st.node < kNodeCount) {
      d->drawCircle(st.x, st.y, 3, blend565(bg, kSplashTrail, underPlate ? 14 : 38));
    }
  }
}

void drawShot(lgfx::LovyanGFX* d, const Shot& t, uint32_t now) {
  if (!t.active) return;
  if ((int32_t)(now - t.startMs) < 0) return;

  // Boundary points of the eight tail segments: p[0] is the oldest/faintest, p[8] the head.
  Node p[kTrailSegs + 1];
  for (int k = 0; k <= kTrailSegs; ++k) {
    const uint32_t behind = (uint32_t)kTrailLenPx * (uint32_t)(kTrailSegs - k) / kTrailSegs;
    const uint32_t at = now - behind * 1000u / kShotSpeedPxS;
    p[k] = shotPoint(t, at);
  }

  for (int s = 0; s < kTrailSegs; ++s) {
    // Before the launch has travelled a segment's distance its two ends are still the from node;
    // drawing those zero-length segments would stack eight colours into one bright blob.
    if (p[s].x == p[s + 1].x && p[s].y == p[s + 1].y) continue;
    const uint16_t col = blend565(kSplashSky, kSplashTrail, trailAlpha(s));
    const int16_t dx = (int16_t)(p[s + 1].x - p[s].x);
    const int16_t dy = (int16_t)(p[s + 1].y - p[s].y);
    d->drawLine(p[s].x, p[s].y, p[s + 1].x, p[s + 1].y, col);
    // Thicker toward the head: extra parallel 1 px lines. The pure width (trailWidthQ8) is what the
    // host test checks; this is its raster form (1-3 px).
    const int ex = iabs16(dx) >= iabs16(dy) ? 0 : 1;
    const int ey = ex == 0 ? 1 : 0;
    const uint8_t extra = trailExtraLines(s);
    for (uint8_t e = 1; e <= extra; ++e) {
      d->drawLine((int16_t)(p[s].x + ex * e), (int16_t)(p[s].y + ey * e),
                  (int16_t)(p[s + 1].x + ex * e), (int16_t)(p[s + 1].y + ey * e), col);
    }
  }

  const Node head = shotPoint(t, now);
  d->fillCircle(head.x, head.y, kHeadGlowR, kSplashTrail);
  d->fillCircle(head.x, head.y, kHeadCoreR, kSplashStar);
}

void drawRings(lgfx::LovyanGFX* d, uint32_t now) {
  for (int i = 0; i < kMaxRings; ++i) {
    const Ring& r = s_state.rings[i];
    if (!ringActive(r, now)) continue;
    const uint8_t a = ringOpacity(r, now);
    const uint16_t ink = blend565(kSplashSky, kSplashRing, a);
    const int16_t radius = ringRadius(r, now);
    const Node& n = kNodes[r.node];
    d->drawCircle(n.x, n.y, radius, ink);
    if (radius > 4) d->drawCircle(n.x, n.y, (int16_t)(radius - 1), ink);   // ~2 px ring
  }
}

void drawFrame(uint32_t now) {
  const uint32_t startUs = micros();
  om::omFrameBegin();
  lgfx::LovyanGFX* d = om::om_display();
  if (d != nullptr) {
    d->fillScreen(kSplashSky);

    // Widths come from the fonts that are actually set, so a face change moves the plate. The plate
    // is laid out (and filled) BEFORE the stars, so the stars under it can be dimmed over it.
    d->setFont(&om::font18);
    const int16_t titleW = (int16_t)d->textWidth("OM Lite");
    d->setFont(&om::font12);
    const int16_t subW = (int16_t)d->textWidth("DON'T PANIC");
    const TextLayout layout = textLayout(titleW, kTitleLineH, subW, kSubLineH);
    const Rect plate{layout.plateX, layout.plateY, layout.plateW, layout.plateH};
    d->fillRoundRect(layout.plateX, layout.plateY, layout.plateW, layout.plateH, 8,
                     kSplashPlate);

    drawStars(d, plate, now);

    for (int i = 0; i < kMaxShots; ++i) drawShot(d, s_state.shots[i], now);
    drawRings(d, now);
    drawText(d, layout);
  }
  om::omFrameEnd();
  const uint32_t us = micros() - startUs;
  if (us > s_worstUs) s_worstUs = us;
  ++s_state.frames;
}

}  // namespace

void begin(uint32_t nowMs) {
  // A real seed: two clocks and a multiply, so every boot's shooting stars differ, while a fixed
  // seed still replays the same animation in the host test. The STAR LAYOUT ignores this seed and
  // uses kStarfieldSeed, so the sky itself is identical on every boot.
  const uint32_t seed = (uint32_t)micros() ^ (nowMs * 2654435761u) ^ 0xA5C31E27u;
  reset(s_state, seed, nowMs);
  s_live = true;
  s_finished = false;
  s_tapped = false;
  s_worstUs = 0;
  s_lastFrameMs = nowMs;
  drawFrame(nowMs);   // the first frame, immediately
}

void tick() {
  if (!s_live || s_finished) return;
  pollTouch();
  const uint32_t now = millis();
  advance(s_state, now);
  if (!frameDue(now, s_lastFrameMs)) return;
  drawFrame(now);
}

bool done(uint32_t holdStartMs) {
  if (!s_live) return true;
  return mayEnd(s_state, millis(), holdStartMs, s_tapped);
}

void finish(uint32_t holdStartMs) {
  if (!s_live || s_finished) return;
  const uint32_t now = millis();
  const uint32_t shown = (uint32_t)(now - s_state.startMs);
  const uint32_t held = (uint32_t)(now - holdStartMs);
  // Rule 9: numbers only, no names and no positions.
  Serial.printf("[boot] splash %lu frames, worst %lu us, shown %lu ms, held %lu ms\n",
                (unsigned long)s_state.frames, (unsigned long)s_worstUs, (unsigned long)shown,
                (unsigned long)held);
  s_finished = true;
  s_live = false;
}

bool active() { return s_live && !s_finished; }

bool touchEnded() { return s_tapped; }

}  // namespace splash
}  // namespace ui
}  // namespace om
