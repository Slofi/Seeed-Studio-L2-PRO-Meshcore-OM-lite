// SPDX-License-Identifier: MIT
// S541 round Q: the pure part of the Map's follow-on-move rule and of the drawn-view tap aim.
#include "ui/map_follow.h"

namespace om {
namespace ui {

SelfRedraw selfRedrawDue(const SelfPx& drawn, const SelfPx& cur, uint32_t nowMs,
                         uint32_t lastRedrawMs, uint32_t lastGestureMs, bool follow) {
  // A drag/pan/zoom owns the view while it runs and for 3 s after its last sample. The drag's own
  // ~60 ms draw keeps the glass current, so skipping here never freezes the map.
  if (lastGestureMs != 0 && (uint32_t)(nowMs - lastGestureMs) < kGestureHoldMs) return SelfRedraw::None;

  // The fix appeared, disappeared or changed source: that is a visible change even with no pixel
  // movement (the gold pin vs the white dot, or the marker leaving the glass).
  bool due = (cur.valid != drawn.valid) || (cur.valid && drawn.valid && cur.fixed != drawn.fixed);
  if (!due && cur.valid && drawn.valid) {
    const int dx = cur.x - drawn.x;
    const int dy = cur.y - drawn.y;
    due = dx * dx + dy * dy >= kSelfMovePx * kSelfMovePx;
  }
  if (!due) return SelfRedraw::None;

  // Per-mode rate. 0 means "nothing drawn yet" (the Map's first frame), never a 1970 timestamp.
  const uint32_t minGap = follow ? kFollowMinMs : kSelfMinMs;
  if (lastRedrawMs != 0 && (uint32_t)(nowMs - lastRedrawMs) < minGap) return SelfRedraw::None;
  return follow ? SelfRedraw::Follow : SelfRedraw::Marker;
}

MapHit mapTapHitAt(const MapChrome& c, const MapMarker* drawn, int drawnCount,
                   const MapMarker* model, int modelCount, int x, int y) {
  // Q2: the glass wins. `drawn` is non-null once this Map entry has pushed a frame, even when it
  // carries no markers (then the answer is "map/callout", never a model marker that moved under
  // the finger). The model is only the cold-start fallback before the first push.
  if (drawn != nullptr) return mapHitAt(c, drawn, drawnCount, x, y);
  if (model != nullptr) return mapHitAt(c, model, modelCount, x, y);
  return MapHit{};
}

}  // namespace ui
}  // namespace om
