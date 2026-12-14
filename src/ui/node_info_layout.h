// SPDX-License-Identifier: MIT
// EST-400: the Info page's geometry, plain C++ so test/host can prove it. The page is a header row
// (the one way back), a scrolling body of kNodeInfoRowH rows, and a hint on the screen floor. The old
// page drew the rows from the header with no clip and put the hint at L.height - 10, so a ninth row
// (one field away: hasSnr is false today) ended at 234 on top of the hint's line at 230.
#pragma once

#include <stdint.h>

#include "layout.h"
#include "theme.h"

namespace om {
namespace ui {

constexpr int16_t kNodeInfoRowH = 20;
constexpr int16_t kNodeInfoHintH = 16;   // the floor reserve; no hint text now that Back is visible
constexpr int16_t kNodeInfoHintGap = 2;  // body -> floor reserve, and reserve -> screen floor
constexpr int16_t kNodeInfoBodyGap = 5;  // header -> first row
// S542 X4 (R8): the shared Back key drawn inside the header row, top-left, with the node's name after it.
constexpr int16_t kNodeInfoBackW = 50;
constexpr int16_t kNodeInfoBackH = 18;

struct NodeInfoLayout {
  Rect back;      // the header row: the leave target (whole row, EST-342)
  Rect backKey;   // the shared Back key drawn inside the header row (S542 X4, R8)
  Rect body;      // the rows' viewport: the clip rect and the scroll's limit
  Rect hint;      // the floor reserve above the screen's last rows (no text drawn since X4)
};

constexpr NodeInfoLayout nodeInfoLayoutFor(const Layout& L) {
  NodeInfoLayout g;
  g.back = Rect{L.content.x, L.content.y, L.content.w, kHeadH};
  g.backKey = Rect{(int16_t)(g.back.x + kStatusPadX),
                   (int16_t)(g.back.y + (g.back.h - kNodeInfoBackH) / 2), kNodeInfoBackW,
                   kNodeInfoBackH};
  g.hint = Rect{kRowPadX, (int16_t)(L.height - kNodeInfoHintH - kNodeInfoHintGap),
                (int16_t)(L.width - 2 * kRowPadX), kNodeInfoHintH};
  const int16_t top = (int16_t)(g.back.bottom() + kNodeInfoBodyGap);
  const int16_t room = (int16_t)(g.hint.y - kNodeInfoHintGap - top);
  const int16_t bodyH = room > 0 ? room : 0;
  g.body = Rect{0, top, L.width, bodyH};
  return g;
}

// How far a list of `lineCount` rows can scroll inside this body. Zero when they all fit.
constexpr int nodeInfoMaxScroll(int lineCount, const NodeInfoLayout& g) {
  const int total = lineCount * kNodeInfoRowH;
  return total > g.body.h ? total - (int)g.body.h : 0;
}

// The same fingertip rule as the Nodes list and the Settings pages (kSelGive px of stretch, snapped
// back on release), so the Info page feels like every other list.
// EST-414: the rule itself moved to layout.h (listGiveScroll / listSnapScroll) so there is ONE
// implementation behind every list; these two names stay for the EST-400 callers and their test.
constexpr int nodeInfoDragScroll(int base, int dyUp, int maxScroll) {
  return listGiveScroll(base, dyUp, maxScroll);
}

constexpr int nodeInfoSnapScroll(int v, int maxScroll) {
  return listSnapScroll(v, maxScroll);
}

}  // namespace ui
}  // namespace om
