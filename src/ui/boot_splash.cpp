// SPDX-License-Identifier: MIT
// S541 round R: the boot splash's pixels.
//
// What is drawn (320x240, landscape, the app's dark theme):
//   * the fixed mesh: 13 node dots and 22 thin faint links (splash_logic.h's hand-placed map),
//   * 2-4 traces, each a bright fuchsia dot with a short fading tail along a 2-4 link chain; the
//     chain itself is a faint line so the path reads, and the node a trace reaches flashes,
//   * a dark rounded plate with "OM Lite" (font18, accent gold) and "DON'T PANIC" (font12,
//     kAccInk) in front, and the build version dim at the bottom.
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

// The one input the splash takes: any touch (a tap, or a finger already down when the first frame
// appears) ends it. The shell's hold loop also checks the Wake button and the Grove keyboard.
void pollTouch() {
  uint16_t x = 0;
  uint16_t y = 0;
  if (om::omTouch(x, y)) s_tapped = true;
}

void drawText(lgfx::LovyanGFX* d, const TextLayout& layout) {
  // The plate: opaque, so the moving mesh can never make the two lines hard to read.
  d->fillRoundRect(layout.plateX, layout.plateY, layout.plateW, layout.plateH, 8,
                   kScreen);
  d->drawRoundRect(layout.plateX, layout.plateY, layout.plateW, layout.plateH, 8, kLine);

  d->setTextDatum(lgfx::textdatum_t::top_center);
  d->setFont(&om::font18);
  d->setTextColor(kAcc);
  d->drawString("OM Lite", layout.titleX, layout.titleY);

  d->setFont(&om::font12);
  d->setTextColor(kAccInk);
  d->drawString("DON'T PANIC", layout.subX, layout.subY);

  char version[40];
  snprintf(version, sizeof(version), "v%s", OM_BUILD_ID);
  d->setTextDatum(lgfx::textdatum_t::bottom_center);
  d->setTextColor(kDimmer);
  d->drawString(version, (int16_t)(kScreenW / 2), layout.versionY);
  om::useAppFont(d);   // leave the surface as every screen expects to find it
}

void drawFrame(uint32_t now) {
  const uint32_t startUs = micros();
  om::omFrameBegin();
  lgfx::LovyanGFX* d = om::om_display();
  if (d != nullptr) {
    d->fillScreen(kBg);

    // Thin faint links. kLine is already the app's separator grey; one blend keeps the mesh behind
    // the traces without competing with them.
    const uint16_t linkInk = blend565(kBg, kLine, 170);
    for (int i = 0; i < kLinkCount; ++i) {
      const Node& a = kNodes[kLinks[i].a];
      const Node& b = kNodes[kLinks[i].b];
      d->drawLine(a.x, a.y, b.x, b.y, linkInk);
    }

    // Each trace's own chain, a little more present than the background mesh.
    const uint16_t chainInk = blend565(kBg, kTraceLine, 70);
    for (int i = 0; i < kMaxInFlight; ++i) {
      const Trace& t = s_state.traces[i];
      if (!t.active) continue;
      for (int hop = 0; hop < t.links; ++hop) {
        const Node& a = kNodes[t.path[hop]];
        const Node& b = kNodes[t.path[hop + 1]];
        d->drawLine(a.x, a.y, b.x, b.y, chainInk);
      }
    }

    // Repeater dots: a dim green body with one brighter pixel, small enough to stay a background.
    const uint16_t nodeInk = blend565(kBg, kGreen, 115);
    const uint16_t nodeCore = blend565(kBg, kGreen, 180);
    for (int i = 0; i < kNodeCount; ++i) {
      d->fillCircle(kNodes[i].x, kNodes[i].y, 2, nodeInk);
      d->drawPixel(kNodes[i].x, kNodes[i].y, nodeCore);
    }

    // The traces: tail first (the newer samples on top), then the bright head with a dark edge.
    const uint16_t tailInk[4] = {
        blend565(kBg, kTraceDot, 150),
        blend565(kBg, kTraceDot, 105),
        blend565(kBg, kTraceDot, 65),
        blend565(kBg, kTraceDot, 32),
    };
    for (int i = 0; i < kMaxInFlight; ++i) {
      const Trace& t = s_state.traces[i];
      if (!t.active) continue;
      for (int k = 3; k >= 0; --k) {
        const Node p = tracePoint(t, now - (uint32_t)(k * 30));
        d->fillCircle(p.x, p.y, k == 0 ? 2 : 1, tailInk[k]);
      }
      const Node head = tracePoint(t, now);
      d->fillCircle(head.x, head.y, 3, kTraceDotOutline);
      d->fillCircle(head.x, head.y, 2, kTraceDot);
    }

    // A reached node flashes: a filled fuchsia dot and one faint ring, for kFlashMs.
    for (int i = 0; i < kNodeCount; ++i) {
      if ((int32_t)(s_state.flashUntil[i] - now) <= 0) continue;
      d->fillCircle(kNodes[i].x, kNodes[i].y, 4, kTraceDot);
      d->drawCircle(kNodes[i].x, kNodes[i].y, 7,
                    blend565(kBg, kTraceRing, 110));
    }

    // The text. Widths come from the fonts that are actually set, so a face change moves the plate.
    d->setFont(&om::font18);
    const int16_t titleW = (int16_t)d->textWidth("OM Lite");
    d->setFont(&om::font12);
    const int16_t subW = (int16_t)d->textWidth("DON'T PANIC");
    drawText(d, textLayout(titleW, kTitleLineH, subW, kSubLineH));
  }
  om::omFrameEnd();
  const uint32_t us = micros() - startUs;
  if (us > s_worstUs) s_worstUs = us;
  ++s_state.frames;
}

}  // namespace

void begin(uint32_t nowMs) {
  // A real seed: two clocks and a multiply, so every boot's traces differ, while a fixed seed still
  // replays the same animation in the host test.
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
