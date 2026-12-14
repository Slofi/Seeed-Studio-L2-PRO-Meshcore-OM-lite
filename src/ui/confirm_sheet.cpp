// SPDX-License-Identifier: MIT
// S542 X1/X2: THE one confirmation pop-up's drawing (moved from ui/screen_settings.cpp's drawAsk;
// RPTR's own M2 modal was replaced by this sheet in X2). Every screen draws the same sheet through
// the frame overlay; the geometry, the state and the hit test are ui/confirm_sheet.h's.
#include "ui/confirm_sheet.h"

#include <stdio.h>
#include <string.h>

#include "ui/text_wrap.h"
#include "ui/widgets.h"

namespace om {
namespace ui {
namespace {

void drawKeyBox(lgfx::LovyanGFX* d, const Rect& r, uint16_t fill, uint16_t line, const char* text,
                uint16_t ink) {
  d->fillRoundRect(r.x, r.y, r.w, r.h, kKeyRadius, fill);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kKeyRadius, line);
  if (text != nullptr && text[0]) {
    setRole(d, FontRole::SansBody);
    d->setTextDatum(lgfx::textdatum_t::middle_center);
    d->setTextColor(ink, fill);
    d->drawString(text, r.x + r.w / 2, r.y + r.h / 2);
  }
}

int measureBody(void* ctx, const char* text, int len) {
  return measureText((lgfx::LovyanGFX*)ctx, FontRole::SansBody, text, len);
}

}  // namespace

void drawConfirmSheet(lgfx::LovyanGFX* d, const char* text, const char* verb, bool danger) {
  if (d == nullptr) return;
  const ConfirmSheetLayout m = confirmSheetLayoutFor(l2().width, l2().height);
  d->fillRect(0, 0, l2().width, l2().height, kPanel2);
  d->fillRoundRect(m.box.x, m.box.y, m.box.w, m.box.h, kRadius, kPanel);
  // One neutral box edge (R6): the same kLine as every other panel, never the gold accent.
  d->drawRoundRect(m.box.x, m.box.y, m.box.w, m.box.h, kRadius, kLine);

  const char* q = text ? text : "";
  WrapLine lines[3];
  const int n = wrapText(q, measureBody, d, m.text.w, m.text.w, lines, 3);
  // EST-398 #9 / S542 X2: the shared wrapper owns the cut: when the question does not fit the
  // box's rows, the last drawn line says so with an ellipsis instead of stopping silently.
  const bool truncated = wrapConsumed(q, lines, n) < (int)strlen(q);
  char buf[160];
  for (int i = 0; i < n; ++i) {
    int len = lines[i].len;
    if (len < 0) len = 0;
    if (len > (int)sizeof(buf) - 5) len = (int)sizeof(buf) - 5;
    memcpy(buf, q + lines[i].start, (size_t)len);
    buf[len] = 0;
    if (i == n - 1 && truncated) strncat(buf, "...", sizeof(buf) - strlen(buf) - 1);
    drawTextEllipsis(d, FontRole::SansBody, kInk, kPanel, m.text.x, m.text.y + 6 + i * 14,
                     m.text.w, buf);
  }

  const char* label = (verb != nullptr && verb[0]) ? verb : "Apply";
  drawKeyBox(d, m.cancel, kSelBg2, kAcc, "Cancel", kAccInk);
  if (danger) {
    drawKeyBox(d, m.confirm, kDangerBg, kDangerLine, label, kDangerInk);
  } else {
    drawKeyBox(d, m.confirm, kSelBg2, kAcc, label, kAccInk);
  }
}

}  // namespace ui
}  // namespace om
