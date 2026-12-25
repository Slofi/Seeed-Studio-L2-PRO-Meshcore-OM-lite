// SPDX-License-Identifier: MIT
// S556: the Ping result sheet's geometry (plain C++, host-tested). One bottom sheet in the app's
// existing sheet style: a header, a scrollable body of label/value rows, and the tappable Password
// row from rptr_ping's model. The password keyboard is the shared RPTR password field
// (KeyboardField::RptrPassword) drawn over this sheet by the Nodes screen.
#pragma once

#include <stdint.h>

#include "layout.h"
#include "rptr_ping.h"
#include "theme.h"

namespace om {
namespace ui {

constexpr int16_t kPingSheetRowH          = 21;
constexpr int16_t kPingPasswordRowH       = 32;   // two lines: "Password" + the prompt sentence
constexpr int16_t kPingSheetHeadH         = 34;   // same as the Nodes sheet header
constexpr int16_t kPingSheetPadY          = 6;
constexpr int16_t kPingSheetPadX          = 10;
constexpr int16_t kPingSheetMaxH          = 204;  // fits below the 22 px status bar on the 240 px glass
constexpr int16_t kPingSheetRowPadX       = 7;
constexpr int16_t kPingSheetValueGap      = 6;

inline int16_t pingSheetRowHeight(const rptr::PingResult& r, int index) {
  if (index == rptr::pingPasswordRowIndex(r) && rptr::pingPasswordProminent(r)) return kPingPasswordRowH;
  return kPingSheetRowH;
}

struct PingSheetLayout {
  Rect panel;
  Rect head;
  Rect body;
  int totalRows = 0;
  int contentH = 0;
  int maxScroll = 0;
  int passwordRow = -1;
  bool passwordProminent = false;
};

inline PingSheetLayout pingSheetLayoutFor(const Layout& L, const rptr::PingResult& r) {
  PingSheetLayout g;
  g.totalRows = rptr::pingSheetLineCount(r);
  g.passwordRow = rptr::pingPasswordRowIndex(r);
  g.passwordProminent = rptr::pingPasswordProminent(r);
  int content = 0;
  for (int i = 0; i < g.totalRows; ++i) content += pingSheetRowHeight(r, i);
  g.contentH = content;
  const int desired = kPingSheetHeadH + 2 * kPingSheetPadY + content;
  const int16_t h = (int16_t)(desired > kPingSheetMaxH ? kPingSheetMaxH : desired);
  g.panel = Rect{0, (int16_t)(L.height - h), L.width, h};
  g.head = Rect{kPingSheetPadX, (int16_t)(g.panel.y + kPingSheetPadY),
                (int16_t)(L.width - 2 * kPingSheetPadX), kPingSheetHeadH};
  const int16_t bodyTop = (int16_t)(g.panel.y + kPingSheetPadY + kPingSheetHeadH);
  const int16_t bodyH = (int16_t)(g.panel.bottom() - kPingSheetPadY - bodyTop);
  const int16_t bh = bodyH > 0 ? (int16_t)bodyH : (int16_t)0;
  g.body = Rect{0, bodyTop, L.width, bh};
  g.maxScroll = g.contentH > g.body.h ? g.contentH - g.body.h : 0;
  return g;
}

inline Rect pingSheetRowRect(const PingSheetLayout& g, const rptr::PingResult& r, int index,
                             int scroll) {
  int y = (int)g.body.y - scroll;
  for (int i = 0; i < index; ++i) y += pingSheetRowHeight(r, i);
  const int h = pingSheetRowHeight(r, index);
  return Rect{(int16_t)kPingSheetRowPadX, (int16_t)y,
              (int16_t)(g.panel.w - 2 * kPingSheetRowPadX), (int16_t)h};
}

// The row under (x, y) that is visible inside the body, or -1.
inline int pingSheetRowAt(const PingSheetLayout& g, const rptr::PingResult& r, int x, int y,
                          int scroll) {
  if (!g.body.contains(x, y)) return -1;
  int top = (int)g.body.y - scroll;
  for (int i = 0; i < g.totalRows; ++i) {
    const int h = pingSheetRowHeight(r, i);
    const Rect row{(int16_t)kPingSheetRowPadX, (int16_t)top, (int16_t)(g.panel.w - 2 * kPingSheetRowPadX),
                   (int16_t)h};
    if (row.contains(x, y)) return i;
    top += h;
  }
  return -1;
}

inline int pingSheetScrollClamp(int scroll, int maxScroll) {
  if (scroll < 0) return 0;
  if (scroll > maxScroll) return maxScroll;
  return scroll;
}

}  // namespace ui
}  // namespace om
