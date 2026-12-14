// SPDX-License-Identifier: MIT
// EST-400: one copy of the small keys the RPTR page and the map picker draw, and one editor key hit
// test for the Settings and RPTR sheets.
#include "ui/keys.h"

#include "ui/widgets.h"

namespace om {
namespace ui {

void drawSmallKey(lgfx::LovyanGFX* d, const Rect& r, const char* text, bool strong, bool danger) {
  const uint16_t bg = danger ? kDangerBg : (strong ? kSelBg2 : kPanel2);
  const uint16_t line = danger ? kBad : (strong ? kAcc : kLine);
  const uint16_t ink = danger ? kDangerInk : (strong ? kAccInk : kInk);
  d->fillRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, bg);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, line);
  setRole(d, FontRole::MonoMeta);
  d->setTextDatum(lgfx::textdatum_t::middle_center);
  d->setTextColor(ink, bg);
  d->drawString(text, r.x + r.w / 2, r.y + r.h / 2);
}

void drawBackKey(lgfx::LovyanGFX* d, const Rect& r) {
  // S542 X4 (R8): the one Back key — kPanel2 plate, kLine edge, a gold left chevron and the word
  // "Back". Every page (Settings, Nodes Info, RPTR pages and both map pickers) calls this one.
  d->fillRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, kPanel2);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, kLine);
  const int cy = r.y + r.h / 2;
  d->drawLine((int16_t)(r.x + 7), (int16_t)(cy - 3), (int16_t)(r.x + 4), (int16_t)cy, kAcc);
  d->drawLine((int16_t)(r.x + 4), (int16_t)cy, (int16_t)(r.x + 7), (int16_t)(cy + 3), kAcc);
  drawTextLeft(d, FontRole::SansTab, kDim, kPanel2, r.x + 12, cy + 1, kBackLabel);
}

void drawActionKey(lgfx::LovyanGFX* d, const Rect& r, const char* label, bool danger) {
  d->fillRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, danger ? kDangerBg : kSelBg2);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, danger ? kBad : kAcc);
  setRole(d, FontRole::SansBody);
  d->setTextDatum(lgfx::textdatum_t::middle_center);
  d->setTextColor(danger ? kDangerInk : kAccInk, danger ? kDangerBg : kSelBg2);
  d->drawString(label, r.x + r.w / 2, r.y + r.h / 2);
}

EditorKeyHit editorKeyAt(const ChatLayout& g, KeyboardField field, bool nums, bool shift, int x,
                         int y) {
  EditorKeyHit out;
  const KeyHit key = keyAt(g, nums, x, y, field);
  if (key.row < 0) return out;
  KeyDef defs[10];
  const int n = keyRow(nums, key.row, defs, field);
  if (key.col < 0 || key.col >= n) return out;
  out.pressed = true;
  out.kind = defs[key.col].kind;
  out.row = key.row;
  out.col = key.col;
  out.ch = defs[key.col].label[0];
  if (shift && !nums && out.ch >= 'a' && out.ch <= 'z') out.ch = (char)(out.ch - 32);
  return out;
}

}  // namespace ui
}  // namespace om
