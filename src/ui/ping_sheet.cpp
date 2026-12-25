// SPDX-License-Identifier: MIT
// S556: the Ping result sheet and the shared RPTR password field's pixels.
#include "ui/ping_sheet.h"

#include <stdio.h>
#include <string.h>

#include "ui/chat_layout.h"
#include "ui/keyboard_draw.h"
#include "ui/layout.h"
#include "ui/ping_layout.h"
#include "ui/scroll_indicator.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace om {
namespace ui {

// S556: the repeater Ping result sheet. Same bottom-sheet look as the node menu/trace sheet, with
// the model's rows and the one tappable Password row (first with its prompt when the login got no
// answer, quiet at the end otherwise, never prominent for a rate-limited result).
void drawPingSheet(lgfx::LovyanGFX* d, const NodesView& v) {
  if (v.ping == nullptr) return;
  const rptr::PingResult& r = *v.ping;
  const PingSheetLayout g = pingSheetLayoutFor(l2(), r);
  d->fillRoundRect(g.panel.x, g.panel.y, g.panel.w, (int16_t)(g.panel.h + kSheetRadius),
                   kSheetRadius, kSheet);
  d->drawFastHLine(g.panel.x, g.panel.y, g.panel.w, kLine);
  drawTextEllipsis(d, FontRole::SansBody, kInk, kSheet, g.head.x, g.head.y + kSheetLine1Cy, g.head.w,
                   r.name[0] ? r.name : "Ping");
  char sub[48];
  if (r.cancelled) snprintf(sub, sizeof(sub), "Ping \xC2\xB7 cancelled");
  else if (r.active) snprintf(sub, sizeof(sub), "Ping \xC2\xB7 %s", r.stepText);
  else snprintf(sub, sizeof(sub), "Ping");
  drawTextEllipsis(d, FontRole::MonoMeta, kDim, kSheet, g.head.x, g.head.y + kSheetLine2Cy, g.head.w,
                   sub);
  d->drawFastHLine(g.head.x, g.head.bottom() - 1, g.head.w, kLine);

  d->setClipRect(g.body.x, g.body.y, g.body.w, g.body.h);
  int top = (int)g.body.y - v.pingScroll;
  for (int i = 0; i < g.totalRows; ++i) {
    const int h = pingSheetRowHeight(r, i);
    rptr::PingSheetRow row;
    if (!rptr::pingSheetLineAt(r, i, &row)) break;
    const Rect rr{(int16_t)kPingSheetRowPadX, (int16_t)top,
                  (int16_t)(g.panel.w - 2 * kPingSheetRowPadX), (int16_t)h};
    if (rr.overlaps(g.body)) {
      const bool prominentPw = row.passwordAction && g.passwordProminent && i == g.passwordRow;
      if (prominentPw) {
        // Two lines: the action and the prompt sentence.
        drawTextLeft(d, FontRole::SansBody, kAcc, kSheet, rr.x, rr.y + 10, row.label);
        drawTextRight(d, FontRole::MonoMeta, kAcc, kSheet, rr.right(), rr.y + 10, "Enter >");
        drawTextEllipsis(d, FontRole::MonoMeta, kDim, kSheet, rr.x, rr.y + 23, rr.w, row.value);
      } else {
        const int cy = rr.y + rr.h / 2;
        const uint16_t labelInk = row.passwordAction ? kAcc : (row.dim ? kDim : kInk);
        if (row.label[0]) {
          drawTextEllipsis(d, FontRole::SansBody, labelInk, kSheet, rr.x, cy,
                           rr.w - (row.value[0] ? 104 : 0), row.label);
        }
        if (row.value[0]) {
          const uint16_t valueInk = row.passwordAction ? kAcc : (row.dim ? kDim : kInk);
          if (!row.label[0]) {
            drawTextEllipsis(d, FontRole::MonoMeta, valueInk, kSheet, rr.x, cy, rr.w, row.value);
          } else {
            const int avail = rr.w - 100;
            if (textWidth(d, FontRole::MonoMeta, row.value) <= avail) {
              drawTextRight(d, FontRole::MonoMeta, valueInk, kSheet, rr.right(), cy, row.value);
            } else {
              drawTextEllipsis(d, FontRole::MonoMeta, valueInk, kSheet, rr.x + 100, cy, avail,
                               row.value);
            }
          }
        }
      }
      d->drawFastHLine(rr.x, rr.bottom() - 1, rr.w, kRowLine);
    }
    top += h;
  }
  d->clearClipRect();
  if (g.maxScroll > 0) {
    drawScrollIndicator(d, scrollIndicatorFor(g.body, g.contentH, g.body.h, v.pingScroll,
                                             g.maxScroll, false));
  }
}

// S556: the shared RPTR password field (same KeyboardField::RptrPassword keys and dot draft as the
// RPTR tab's password sheet), drawn over the Ping sheet. The commit key says Ping.
void drawPingPwSheet(lgfx::LovyanGFX* d, const NodesView& v) {
  const KeyboardField field = KeyboardField::RptrPassword;
  const ChatLayout g = chatLayoutFor(l2(), true, false, v.pingPwNums, false, field);
  d->fillRoundRect(g.sheet.x, g.sheet.y, g.sheet.w, g.sheet.h + kOskRadius, kOskRadius, kSheet);
  d->drawFastHLine(g.sheet.x, g.sheet.y, g.sheet.w, kLine);
  drawTextEllipsis(d, FontRole::MonoMeta, kDimmer, kSheet, 12, g.sheet.y + 8, g.sheet.w - 24,
                   "repeater password (never logged)");
  d->fillRoundRect(g.draft.x, g.draft.y, g.draft.w, g.draft.h, kKeyRadius, kCodeBg);
  d->drawRoundRect(g.draft.x, g.draft.y, g.draft.w, g.draft.h, kKeyRadius, kAcc);
  const int cy = g.draft.y + g.draft.h / 2;
  const int cap = (g.draft.w - 2 * kFieldPadX - 40) / 6;
  int n = v.pingPwLen;
  if (n > cap) n = cap;
  if (n == 0) {
    drawTextLeft(d, FontRole::MonoMeta, kDimmer, kCodeBg, g.draft.x + kFieldPadX, cy, "(password)");
  } else {
    for (int i = 0; i < n; ++i) {
      d->fillCircle((int16_t)(g.draft.x + kFieldPadX + 3 + i * 6), (int16_t)cy, 2, kInk);
    }
  }
  char used[16];
  snprintf(used, sizeof(used), "%d/%d", v.pingPwLen, keyboardMaxBytes(field));
  drawTextRight(d, FontRole::MonoMeta, kDimmer, kCodeBg, g.draft.right() - kFieldPadX, cy, used);
  for (int r = 0; r < 4; ++r) {
    KeyDef defs[10];
    const int cnt = keyRow(v.pingPwNums, r, defs, field);
    for (int c = 0; c < cnt && c < g.keyCount[r]; ++c) {
      if (defs[c].kind == KeyKind::Send) snprintf(defs[c].label, sizeof(defs[c].label), "Ping");
      drawKeyCap(d, g.keys[r][c], defs[c], v.pingPwShift, v.pingPwCaps);
    }
  }
}


}  // namespace ui
}  // namespace om
