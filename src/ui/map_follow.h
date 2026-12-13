// SPDX-License-Identifier: MIT
// S541 round Q (Filip, 2026-12-13): "the map is not refreshing ... my position is not moving".
// The Map tab's own copy of that problem, kept pure so test/host can prove it:
//
//  1. WHEN a new GPS fix must reach the glass (the redraw decision below). The shell owns the
//     timing loop and the drawing; this header owns the rule, so the thresholds cannot drift into
//     two copies. Plain C++ (no Arduino, no LovyanGFX).
//  2. WHICH view a finger is answered against: the frame that is ON the glass, never a view the
//     model has moved to since that frame was pushed. This is Q2 - a tap aims at pixels the user
//     saw, so a marker that moved under the finger between press and release must still open.
#pragma once

#include <stdint.h>

#include "ui/map_chrome.h"

namespace om {
namespace ui {

// Q1's numbers, one home. kSelfMovePx is measured in screen pixels at the CURRENT zoom (a fix
// 3 px from the last drawn one is invisible to the eye; 1-2 px can be GPS jitter).
constexpr int kSelfMovePx = 3;
// Follow mode recentres at most this often; without follow the marker alone may be repainted this
// often on the same tiles. The two rates are the ticket's (Filip, S541 round Q).
constexpr uint32_t kFollowMinMs = 1000;
constexpr uint32_t kSelfMinMs = 500;
// A drag/pan/zoom owns the view for this long after its last sample: an auto recentre inside that
// window would pull the map out from under the finger.
constexpr uint32_t kGestureHoldMs = 3000;

// Our own position as the Map projected it. `valid` false means the fix appeared/disappeared.
// `fixed` is the EST-384 source pin, so switching GPS <-> Fixed is a redraw reason too.
struct SelfPx {
  int x = 0;
  int y = 0;
  bool valid = false;
  bool fixed = false;
};

// Follow = recentre + redraw; Marker = repaint the dot on the same tiles (no decode).
enum class SelfRedraw : uint8_t { None = 0, Follow, Marker };

// Should the Map redraw now?
//   drawn          our self pixel in the frame that is on the glass
//   cur            our self pixel from the fix the shell has now
//   nowMs          millis()
//   lastRedrawMs   when the last SELF redraw happened (0 = never)
//   lastGestureMs  the last drag/pan/zoom sample (0 = never)
//   follow         the user's follow lock (a pan already dropped it; this never changes it)
// A gesture (or its 3 s tail) suppresses the auto redraw entirely: the drag's own 60 ms draw is
// already painting, and a recentre would fight the finger. Rates are per mode, so a walking fix
// cannot repaint faster than the mode allows.
SelfRedraw selfRedrawDue(const SelfPx& drawn, const SelfPx& cur, uint32_t nowMs,
                         uint32_t lastRedrawMs, uint32_t lastGestureMs, bool follow);

// Q2: the hit test answers against the DRAWN marker set when there is one. `drawn` is the last
// frame that was pushed (nullptr before the first frame of this Map entry); `model` is the freshly
// built fallback for that cold start. Keeping the choice here means tap() cannot quietly test the
// model instead - the armed host test fails if it does.
MapHit mapTapHitAt(const MapChrome& c, const MapMarker* drawn, int drawnCount,
                   const MapMarker* model, int modelCount, int x, int y);

}  // namespace ui
}  // namespace om
