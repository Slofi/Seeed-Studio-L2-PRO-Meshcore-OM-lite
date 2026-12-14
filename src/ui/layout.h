// SPDX-License-Identifier: MIT
// OM Lite UI layout: rectangles handed out by splitting the screen, never repeated in a screen.
// The same Rect draws and answers the tap. Plain C++ so test/host can prove the arithmetic.
#pragma once

#include <stdint.h>

#include "theme.h"

namespace om {
namespace ui {

struct Rect {
  int16_t x = 0, y = 0, w = 0, h = 0;

  constexpr int16_t right() const { return (int16_t)(x + w); }
  constexpr int16_t bottom() const { return (int16_t)(y + h); }
  constexpr bool empty() const { return w <= 0 || h <= 0; }

  // Half-open: the top/left edge belongs to the rectangle, the bottom/right edge does not. Row
  // bands share edges, so a pixel on a boundary is in exactly one of them.
  constexpr bool contains(int px, int py) const {
    return px >= x && px < right() && py >= y && py < bottom();
  }

  constexpr bool overlaps(const Rect& o) const {
    return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom();
  }

  constexpr Rect intersect(const Rect& o) const {
    const int16_t nx = x > o.x ? x : o.x;
    const int16_t ny = y > o.y ? y : o.y;
    const int16_t nr = right() < o.right() ? right() : o.right();
    const int16_t nb = bottom() < o.bottom() ? bottom() : o.bottom();
    return Rect{nx, ny, (int16_t)(nr - nx), (int16_t)(nb - ny)};
  }
};

// EST-S517-size: ONE rule for a finger target that is larger than what is drawn. `drawn` stays the
// drawing's rectangle; the returned rect is what the hit test and the pressed tint use. It is at
// least kTapMin in both axes, centred on the drawn control, then shifted inside `bounds` (the
// screen, a row band, a bar) so a control at an edge keeps its margin on the side that has room.
// `limitL`/`limitR`/`limitT`/`limitB` are the neighbours' own drawn edges: the margin stops there,
// so two small keys can each grow to kTapMin and their tap rectangles still never overlap (the host
// test walks every pair). If a limit is closer than kTapMin the target is the room that is left:
// kTapMin is a floor the SCREEN allows, never a right to steal a neighbour's pixels.
constexpr Rect tapRectAround(const Rect& drawn, const Rect& bounds, int16_t limitL = -32768,
                             int16_t limitR = 32767, int16_t limitT = -32768,
                             int16_t limitB = 32767) {
  if (drawn.empty() || bounds.empty()) return Rect{};
  int w = drawn.w < kTapMin ? kTapMin : drawn.w;
  int h = drawn.h < kTapMin ? kTapMin : drawn.h;
  if (w > bounds.w) w = bounds.w;
  if (h > bounds.h) h = bounds.h;
  int x = (int)drawn.x + (drawn.w - w) / 2;
  int y = (int)drawn.y + (drawn.h - h) / 2;
  // Centre first, then move inside the bounds and away from the neighbours. The order matters at a
  // screen edge: a control on the floor shifts up rather than growing past it.
  if (x < bounds.x) x = bounds.x;
  if (x + w > bounds.right()) x = bounds.right() - w;
  if (y < bounds.y) y = bounds.y;
  if (y + h > bounds.bottom()) y = bounds.bottom() - h;
  if (x < limitL) x = limitL;
  if (x + w > limitR) x = limitR - w;
  if (y < limitT) y = limitT;
  if (y + h > limitB) y = limitB - h;
  if (limitR - limitL < w) {
    x = limitL;
    w = limitR - limitL;
  }
  if (limitB - limitT < h) {
    y = limitT;
    h = limitB - limitT;
  }
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  return Rect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}

// S542 X3 (R11): in the chat/Settings dropdown the pinned Manage footer is DRAWN 26 px but its
// tap rect is kTapMin (selManageTap, 4 px taller, reaching up into the list's bottom edge). The
// list rows' hit rectangles stop at manageTap.y so the expanded target never overlaps a row; the
// drawing still clips to the full list (this helper is for the hit test / pressed rect only).
constexpr Rect selListHitRect(const Rect& list, const Rect& manageTap) {
  Rect h = list;
  if (!manageTap.empty() && manageTap.y < h.bottom()) h.h = (int16_t)(manageTap.y - h.y);
  if (h.h < 0) h.h = 0;
  return h;
}

// Touch controllers may report a coordinate on or past the panel edge (the GT911 at the very bottom
// has been seen to report 239 or more after rotation). Clamp into the screen before any hit test, so
// a finger on the last pixel row is still a finger on the bottom key, not "outside".
constexpr void clampTouchToScreen(int& x, int& y, int width, int height) {
  if (width <= 0 || height <= 0) {
    x = 0;
    y = 0;
    return;
  }
  if (x < 0) x = 0;
  else if (x >= width) x = width - 1;
  if (y < 0) y = 0;
  else if (y >= height) y = height - 1;
}

enum class Tab : uint8_t { Nodes = 0, Chat, Map, Rptr, Count };
constexpr int kTabCount = 4;

constexpr const char* tabLabel(Tab t) {
  switch (t) {
    case Tab::Nodes: return "Nodes";
    case Tab::Chat:  return "Chat";
    case Tab::Map:   return "Map";
    case Tab::Rptr:  return "RPTR";
    default:         return "";
  }
}

// One screen split. The fractions are computed from the passed size, not baked in, so a second
// device (800x480, no touch) reuses the same structure.
struct Layout {
  int16_t width = 0;
  int16_t height = 0;
  Rect status;
  Rect content;
  Rect tabbar;

  constexpr Rect tab(Tab t) const {
    const int i = (int)t;
    if (i < 0 || i >= kTabCount) return Rect{};
    const int16_t x0 = (int16_t)(tabbar.x + (tabbar.w * i) / kTabCount);
    const int16_t x1 = (int16_t)(tabbar.x + (tabbar.w * (i + 1)) / kTabCount);
    return Rect{x0, tabbar.y, (int16_t)(x1 - x0), tabbar.h};
  }

  // -1 when the point is not in the tab bar; otherwise the tab index. Uses the same tab() rects.
  constexpr int tabAt(int px, int py) const {
    if (!tabbar.contains(px, py)) return -1;
    for (int i = 0; i < kTabCount; ++i) {
      if (tab((Tab)i).contains(px, py)) return i;
    }
    return -1;
  }

  // The Nodes screen's one-line header above the list, and the list body below it. Both come from
  // the content rectangle, so the screen, the drawing and the tap test can never disagree.
  constexpr Rect listHeader() const {
    return Rect{content.x, content.y, content.w, kNodesHeadH};
  }

  constexpr Rect listBody() const {
    return Rect{content.x, (int16_t)(content.y + kNodesHeadH), content.w,
                (int16_t)(content.h - kNodesHeadH)};
  }

  // The list body as far as it is VISIBLE while a bottom sheet covers it: the body's top down to the
  // sheet's top edge (2026-11-15, seen on the glass: the Nodes search's keyboard was up with no match,
  // and "No matching nodes" was centred in the whole body, so its bottom half sat under the keys).
  constexpr Rect listBodyAbove(int16_t sheetY) const {
    Rect b = listBody();
    if (sheetY < b.bottom()) b.h = (int16_t)(sheetY - b.y);
    if (b.h < 0) b.h = 0;
    return b;
  }

  // The Nodes search's controls, both inside that same header row so the list body never moves when
  // the search opens (2026-11-15, S508). `searchSlot` is the magnifier at the right end and, while
  // searching, the X in the very same pixels: one slot per state, never two overlapping rectangles.
  // `searchField` is the plate the row turns into while searching, stopping short of the slot.
  constexpr Rect searchSlot() const {
    const Rect h = listHeader();
    return Rect{(int16_t)(h.right() - kRowPadX - kNodeSearchSlotW),
                (int16_t)(h.y + (h.h - kNodeSearchSlotH) / 2), kNodeSearchSlotW, kNodeSearchSlotH};
  }

  constexpr Rect searchField() const {
    const Rect h = listHeader();
    const int16_t x = (int16_t)(h.x + kRowPadX);
    return Rect{x, (int16_t)(h.y + (h.h - kNodeSearchFieldH) / 2),
                (int16_t)(searchSlot().x - kNodeSearchGap - x), kNodeSearchFieldH};
  }

  // Full row rectangle in screen coordinates; negative y when scrolled above the list body.
  constexpr Rect row(int index, int scroll) const {
    const Rect body = listBody();
    return Rect{body.x, (int16_t)(body.y + index * kRowH - scroll), body.w, kRowH};
  }

  // The part of the row that is actually on screen. Empty for rows above or below the list.
  constexpr Rect rowVisible(int index, int scroll) const {
    return row(index, scroll).intersect(listBody());
  }

  // -1 when the point hits no row. Only the visible part of a row counts, so a tap under the status
  // bar, on the header or under the tab bar can never select a row hidden behind it.
  constexpr int rowAt(int px, int py, int scroll, int count) const {
    for (int i = 0; i < count; ++i) {
      const Rect v = rowVisible(i, scroll);
      if (!v.empty() && v.contains(px, py)) return i;
    }
    return -1;
  }

  constexpr int maxScroll(int count) const {
    const int total = count * kRowH;
    const int bodyH = listBody().h;
    return total > bodyH ? total - bodyH : 0;
  }

  constexpr int visibleRows() const {
    return (listBody().h + kRowH - 1) / kRowH;
  }

  constexpr Rect gear() const {
    return Rect{(int16_t)(status.right() - kStatusPadX - kGearSize),
                (int16_t)(status.y + (status.h - kGearSize) / 2), kGearSize, kGearSize};
  }

  // EST-S517-size: the gear and the fault mark are DRAWN 13 and 11 px; these are their finger
  // targets. kTapMin wide, and as tall as the status bar itself: the bar is the limit, because a
  // 30 px tall target would reach down into the Nodes header's own search slot (and the bar is the
  // only thing there). The tap is the pressed look, so the plate is 30 x 22, not the 13 px mask.
  constexpr Rect gearTap() const { return tapRectAround(gear(), status); }

  // The radio-fault mark's slot, right after the clock on the left. The clock is always five mono
  // glyphs, so this rectangle is fixed and the same one draws and answers the tap. When there is no
  // fault nothing is drawn there and the tap does nothing.
  constexpr Rect radioFault() const {
    return Rect{(int16_t)(status.x + kStatusPadX + kStatusClockW + kStatusGap),
                (int16_t)(status.y + (status.h - kStatusIconFault) / 2),
                kStatusIconFault, kStatusIconFault};
  }
  constexpr Rect radioFaultTap() const { return tapRectAround(radioFault(), status); }
};

// EST-414: ONE give-and-snap rule for every vertical list. EST-400 wrote it for the Info page
// (nodeInfoDragScroll / nodeInfoSnapScroll) and it had been copied into the chat list, the Settings
// pages and the inline chat drag; all of them now forward here, so "the same give" cannot drift
// between two screens. A drag moves the content with the finger (dyUp is startY - nowY, so a finger
// that went UP grows the scroll) and may stretch kSelGive px past either end; the release snaps it
// back into [0, maxScroll].
constexpr int listGiveScroll(int base, int dyUp, int maxScroll) {
  int next = base + dyUp;
  if (next < -kSelGive) next = -kSelGive;
  if (next > maxScroll + kSelGive) next = maxScroll + kSelGive;
  return next;
}

constexpr int listSnapScroll(int v, int maxScroll) {
  if (v < 0) return 0;
  if (v > maxScroll) return maxScroll;
  return v;
}

// The unread badge's box on a tab: a 13 px circle for one digit, the 19 px pill for two and the 23 px
// one for "99+", its centre at the top-right corner of the tab icon and its top 1 px under the
// selected tab's gold line (theme.h holds the numbers). Drawing and the preview tool use this same
// rectangle. "chars" is the length of the text ui/badge_font.h's badgeText() produced (EST-364).
constexpr Rect countBadgeRect(const Rect& tab, int chars) {
  const int16_t w = chars <= 1 ? kBadgeD : (chars == 2 ? kBadgePillW : kBadgePill3W);
  const int16_t cx = (int16_t)(tab.x + tab.w / 2 + kBadgeCxOfs);
  const int16_t cy = (int16_t)(tab.y + kBadgeTop + kBadgeD / 2);
  return Rect{(int16_t)(cx - w / 2), (int16_t)(cy - kBadgeD / 2), w, kBadgeD};
}

constexpr Layout layoutFor(int w, int h) {
  Layout L;
  L.width = (int16_t)w;
  L.height = (int16_t)h;
  L.status = Rect{0, 0, (int16_t)w, kStatusH};
  L.tabbar = Rect{0, (int16_t)(h - kTabH), (int16_t)w, kTabH};
  L.content = Rect{0, kStatusH, (int16_t)w, (int16_t)(h - kStatusH - kTabH)};
  return L;
}

constexpr Layout kL2 = layoutFor(kScreenW, kScreenH);

inline const Layout& l2() {
  static constexpr Layout L = layoutFor(kScreenW, kScreenH);
  return L;
}

}  // namespace ui
}  // namespace om
