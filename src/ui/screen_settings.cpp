// SPDX-License-Identifier: MIT
// Settings screen drawing. One frame, one set of rectangles (ui/settings_layout.h).
#include "ui/screen_settings.h"

#include <stdio.h>
#include <string.h>

#include "board.h"
#include "../fonts.h"   // om::useAppFont: the old screens' 12 px default after the frame closes
#include "ui/keyboard_draw.h"   // the chat sheet's key caps and accent bubble (EST-352)
#include "ui/text_wrap.h"

namespace om {
namespace ui {

KeyboardField settingsEditorField(SettingsEditor e) {
  switch (e) {
    case SettingsEditor::Base64: return KeyboardField::Base64Key;
    case SettingsEditor::WifiPass: return KeyboardField::WifiPassword;
    case SettingsEditor::Region: return KeyboardField::RptrRegion;   // S509: one region-name rule
    default: return KeyboardField::NodeName;
  }
}

namespace {

// ---------------------------------------------------------------------------------------- drawing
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

void drawChevron(lgfx::LovyanGFX* d, int right, int cy, uint16_t col) {
  // Two 1 px lines, 4 px each: no glyph, so no missing-glyph box at any face.
  d->drawLine((int16_t)(right - 4), (int16_t)(cy - 3), (int16_t)right, (int16_t)cy, col);
  d->drawLine((int16_t)right, (int16_t)cy, (int16_t)(right - 4), (int16_t)(cy + 3), col);
}

// EST-354: the lock mark on a secured network row. Drawn as vectors (the faces carry no padlock
// glyph): a 7 x 5 body with a three-line shackle above it, one pixel wide.
void drawLock(lgfx::LovyanGFX* d, int right, int cy, uint16_t col) {
  const int x = right - 7;
  d->drawRoundRect((int16_t)x, (int16_t)cy, 7, 5, 1, col);
  d->drawLine((int16_t)(x + 2), (int16_t)cy, (int16_t)(x + 2), (int16_t)(cy - 2), col);
  d->drawLine((int16_t)(x + 2), (int16_t)(cy - 2), (int16_t)(x + 4), (int16_t)(cy - 2), col);
  d->drawLine((int16_t)(x + 4), (int16_t)(cy - 2), (int16_t)(x + 4), (int16_t)cy, col);
}

// The chat selector's chevron: down closed, up open. The same two 4 px lines the Chat tab's header
// draws, so the Settings selector looks exactly like the one it reuses.
void drawSelectorChevron(lgfx::LovyanGFX* d, int x, int cy, uint16_t col, bool up) {
  if (up) {
    d->drawLine((int16_t)x, (int16_t)(cy + 2), (int16_t)(x + 3), (int16_t)(cy - 2), col);
    d->drawLine((int16_t)(x + 3), (int16_t)(cy - 2), (int16_t)(x + 6), (int16_t)(cy + 2), col);
  } else {
    d->drawLine((int16_t)x, (int16_t)(cy - 2), (int16_t)(x + 3), (int16_t)(cy + 2), col);
    d->drawLine((int16_t)(x + 3), (int16_t)(cy + 2), (int16_t)(x + 6), (int16_t)(cy - 2), col);
  }
}

void drawBackKey(lgfx::LovyanGFX* d, const Rect& r) {
  d->fillRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, kPanel2);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, kLine);
  const int cy = r.y + r.h / 2;
  d->drawLine((int16_t)(r.x + 7), (int16_t)(cy - 3), (int16_t)(r.x + 4), (int16_t)cy, kAcc);
  d->drawLine((int16_t)(r.x + 4), (int16_t)cy, (int16_t)(r.x + 7), (int16_t)(cy + 3), kAcc);
  drawTextLeft(d, FontRole::SansTab, kDim, kPanel2, r.x + 12, cy + 1, "Back");
}

// EST-363: the title row's commit action, drawn like the keyboard's OK key (gold when there is
// something to commit, dim when there is not). It sits outside the scrolling body, so it is always
// on the glass no matter where the list has been dragged to.
void drawTitleAction(lgfx::LovyanGFX* d, const Rect& r, const char* label, bool on) {
  if (r.empty() || label == nullptr || label[0] == 0) return;
  d->fillRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, on ? kSelBg2 : kPanel2);
  d->drawRoundRect(r.x, r.y, r.w, r.h, kRadiusSm, on ? kAcc : kLine);
  setRole(d, FontRole::SansTab);
  d->setTextDatum(lgfx::textdatum_t::middle_center);
  d->setTextColor(on ? kAccInk : kDimmer, on ? kSelBg2 : kPanel2);
  d->drawString(label, r.x + r.w / 2, r.y + r.h / 2 + 1);
}

void drawTabRow(lgfx::LovyanGFX* d, const SettingsLayout& L, SettingsTab active) {
  if (L.tabrow.empty()) return;
  d->fillRect(L.tabrow.x, L.tabrow.y, L.tabrow.w, L.tabrow.h, kBar);
  d->drawFastHLine(L.tabrow.x, L.tabrow.bottom() - 1, L.tabrow.w, kLine);
  for (int i = 0; i < kSettingsTabCount; ++i) {
    const Rect& r = L.tabs[i];
    const bool on = ((int)active == i);
    if (on) d->fillRect(r.x, r.y, r.w, r.h, kSelBg);
    const int cy = r.y + r.h / 2 - 1;
    setRole(d, FontRole::MonoMeta);
    d->setTextDatum(lgfx::textdatum_t::middle_center);
    d->setTextColor(on ? kAcc : kDimmer, on ? kSelBg : kBar);
    d->drawString(settingsTabLabel((SettingsTab)i), r.x + r.w / 2, cy);
    // The selected tab's gold underline, at the floor of the row like the bottom tab bar's line.
    if (on) d->fillRect(r.x, r.bottom() - 2, r.w, 2, kAcc);
  }
}

void drawTitleRow(lgfx::LovyanGFX* d, const SettingsLayout& L, const SettingsView& v) {
  drawBackKey(d, L.backButton);
  // The title's room ends where the action key starts (EST-363), so a long page name is ellipsised
  // rather than drawn under the key.
  const int16_t titleRight = L.titleAction.empty() ? (int16_t)L.title.right()
                                                   : (int16_t)(L.titleAction.x - 6);
  drawTextEllipsis(d, FontRole::SansTitle, kInk, kScreen,
                   L.backButton.right() + 8, L.title.y + L.title.h / 2 + 1,
                   (int16_t)(titleRight - L.backButton.right() - 8), v.title ? v.title : "");
  drawTitleAction(d, L.titleAction, v.titleAction, v.titleActionOn);
  d->drawFastHLine(L.title.x, L.title.bottom() - 1, L.title.w, kLine);
}

int measureBody(void* ctx, const char* text, int len) {
  return measureText((lgfx::LovyanGFX*)ctx, FontRole::SansBody, text, len);
}

void drawWarn(lgfx::LovyanGFX* d, const Rect& r, const char* text) {
  // EST-400: the plate was left-flush (r.x) with a width already inset on both sides, so it was
  // inset on the right only and the text's right edge fell one pixel past its background. Every other
  // row insets from r.x + kSetPadX; so does this one now, and the text keeps its 6 px inner pad.
  const Rect plate{(int16_t)(r.x + kSetPadX), (int16_t)(r.y + 3),
                   (int16_t)(r.w - 2 * kSetPadX), (int16_t)(r.h - 6)};
  d->fillRoundRect(plate.x, plate.y, plate.w, plate.h, kRadius, kWarnBg);
  d->drawRoundRect(plate.x, plate.y, plate.w, plate.h, kRadius, kWarnLine);
  const int x = plate.x + 6;
  const int w = plate.w - 12;
  WrapLine lines[3];
  const int n = wrapText(text ? text : "", measureBody, d, w, w, lines, 3);
  char buf[96];
  for (int i = 0; i < n; ++i) {
    if (lines[i].len <= 0) continue;
    int len = lines[i].len;
    if (len > (int)sizeof(buf) - 1) len = (int)sizeof(buf) - 1;
    memcpy(buf, text + lines[i].start, (size_t)len);
    buf[len] = 0;
    drawTextLeft(d, FontRole::SansBody, kWarnInk, kWarnBg, x, r.y + 9 + i * 11, buf);
  }
}

void drawRow(lgfx::LovyanGFX* d, const SettingRow& row, const Rect& r) {
  const int cy = r.y + r.h / 2;
  const int labelX = r.x + kSetPadX;
  const bool lineBelow = row.kind != SetRowKind::Section && row.kind != SetRowKind::Warn &&
                         row.kind != SetRowKind::Button;

  switch (row.kind) {
    case SetRowKind::Section:
      setRole(d, FontRole::MonoMeta);
      d->setTextDatum(lgfx::textdatum_t::middle_left);
      d->setTextColor(kDimmer, kScreen);
      d->drawString(row.label, labelX, r.y + r.h - 4);
      return;
    case SetRowKind::Warn:
      drawWarn(d, r, row.label);
      return;
    case SetRowKind::Note:
      drawTextEllipsis(d, FontRole::SansBody, kDim, kScreen, labelX, cy, r.w - 2 * kSetPadX,
                       row.label);
      if (lineBelow) d->drawFastHLine(r.x, r.bottom() - 1, r.w, kRowLine);
      return;
    case SetRowKind::Selector: {
      // EST-350: a section header that is the chat selector. Same shape as the Chat tab's header
      // (mono label, the name in ink, a chevron after it), gold and lifted while the list is open.
      // `on` is the dropdown's open state.
      const uint16_t bg = row.on ? kSelBg : kScreen;
      if (row.on) d->fillRect(r.x, r.y, r.w, r.h, bg);
      setRole(d, FontRole::MonoMeta);
      d->setTextDatum(lgfx::textdatum_t::middle_left);
      d->setTextColor(kDim, bg);
      d->drawString(row.label, labelX, cy);
      const int labelW = textWidth(d, FontRole::MonoMeta, row.label);
      const int nameX = labelX + labelW + kSelGap;
      const int room = r.right() - kSetPadX - 8 - nameX;
      drawTextEllipsis(d, FontRole::SansBody, row.on ? kAccInk : kInk, bg, nameX, cy, room,
                       row.value);
      const int nameW = textWidth(d, FontRole::SansBody, row.value);
      int chevX = nameX + (nameW > room ? room : nameW) + kHeadChevronGap;
      const int chevMax = r.right() - kSetPadX - 8;
      if (chevX > chevMax) chevX = chevMax;
      drawSelectorChevron(d, chevX, cy, kDim, row.on);
      break;
    }
    case SetRowKind::Button: {
      const Rect b{(int16_t)(r.x + kSetPadX), (int16_t)(r.y + 3), (int16_t)(r.w - 2 * kSetPadX),
                   (int16_t)(r.h - 6)};
      const uint16_t bg = row.danger ? kDangerBg : kPanel2;
      const uint16_t edge = row.danger ? kDangerLine : kLine;
      d->fillRoundRect(b.x, b.y, b.w, b.h, kRadius, bg);
      d->drawRoundRect(b.x, b.y, b.w, b.h, kRadius, edge);
      setRole(d, FontRole::SansBody);
      d->setTextDatum(lgfx::textdatum_t::middle_center);
      d->setTextColor(row.danger ? kDangerInk : kInk, bg);
      d->drawString(row.label, b.x + b.w / 2, b.y + b.h / 2);
      if (row.value[0]) {
        drawTextRight(d, FontRole::MonoMeta, row.danger ? kDangerInk : kDim, bg, b.right() - 8,
                      b.y + b.h / 2, row.value);
      }
      return;
    }
    case SetRowKind::Stepper: {
      const Rect minus = settingsStepMinusRect(r);
      const Rect plus = settingsStepPlusRect(r);
      drawKeyBox(d, minus, kKeyBg, kKeyLine, "", kInk);
      drawKeyBox(d, plus, kKeyBg, kKeyLine, "", kInk);
      const int mcy = minus.y + minus.h / 2;
      d->fillRect(minus.x + 5, mcy, minus.w - 10, 1, kInk);
      d->fillRect(plus.x + 5, mcy, plus.w - 10, 1, kInk);
      d->fillRect(plus.x + plus.w / 2, plus.y + 5, 1, plus.h - 10, kInk);
      setRole(d, FontRole::SansBody);
      d->setTextDatum(lgfx::textdatum_t::middle_left);
      d->setTextColor(kInk, kScreen);
      // EST-400: the label stops before the minus key (it used to run under it).
      drawTextEllipsis(d, FontRole::SansBody, kInk, kScreen, labelX, cy,
                       settingsStepperLabelW(r), row.label);
      const Rect val = settingsStepValueRect(r);
      drawTextRight(d, FontRole::MonoMeta, kInk, kScreen, val.right(), cy, row.value);
      break;
    }
    case SetRowKind::Toggle: {
      // S542 X1: ONE on/off switch look for every Settings Toggle row: a pill at the right of the
      // row. ON is a green pill with dark ON; OFF is a dim neutral pill with the kLine edge. The
      // label still stops before the pill (EST-400), measured from the pill's width.
      const int valueW = kTogglePillW;
      drawTextEllipsis(d, FontRole::SansBody, kInk, kScreen, labelX, cy,
                       settingsToggleLabelW(r, valueW), row.label);
      const Rect pill{(int16_t)(r.right() - kSetPadX - kTogglePillW),
                      (int16_t)(cy - kTogglePillH / 2), kTogglePillW, kTogglePillH};
      const uint16_t fill = row.on ? kGreen : kPanel2;
      const uint16_t edge = row.on ? kGreen : kLine;
      const uint16_t ink = row.on ? kBg : kDimmer;
      d->fillRoundRect(pill.x, pill.y, pill.w, pill.h, kTogglePillH / 2, fill);
      d->drawRoundRect(pill.x, pill.y, pill.w, pill.h, kTogglePillH / 2, edge);
      setRole(d, FontRole::MonoMeta);
      d->setTextDatum(lgfx::textdatum_t::middle_center);
      d->setTextColor(ink, fill);
      d->drawString(row.on ? "ON" : "OFF", pill.x + pill.w / 2, pill.y + pill.h / 2);
      break;
    }
    case SetRowKind::Check: {
      // The dim value can be a list of short event tags (EST-361), so reserve its measured width
      // before clipping the name; long tag lists must never push the name off the row.
      const int valueW = row.value[0] ? measureText(d, FontRole::MonoMeta, row.value,
                                                    (int)strlen(row.value))
                                      : 0;
      int labelW = r.w - 2 * kSetPadX - valueW - 20;
      if (labelW < 40) labelW = 40;
      drawTextEllipsis(d, FontRole::SansBody, kInk, kScreen, labelX, cy, labelW, row.label);
      drawTextRight(d, FontRole::MonoMeta, kDim, kScreen, r.right() - kSetPadX - 14, cy,
                    row.value);
      if (row.on) {
        d->fillSmoothCircle((int16_t)(r.right() - kSetPadX - 3), (int16_t)cy, 3, kGreen);
      }
      break;
    }
    case SetRowKind::Chevron: {
      // `on` is the secured flag on a scanned network row (EST-354): a lock sits between the value
      // (RSSI) and the chevron. Other chevron rows leave it false.
      const int right = (int)(r.right() - kSetPadX);
      drawChevron(d, right, cy, kDimmer);
      int valueRight = right - 12;
      if (row.on) {
        drawLock(d, valueRight, cy + 1, kDimmer);
        valueRight -= 11;
      }
      drawTextEllipsis(d, FontRole::SansBody, kInk, kScreen, labelX, cy,
                       r.w - 2 * kSetPadX - (row.on ? 112 : 100), row.label);
      if (row.value[0]) {
        drawTextRight(d, FontRole::MonoMeta, kDim, kScreen, valueRight, cy, row.value);
      }
      break;
    }
    case SetRowKind::Value:
    default: {
      drawTextEllipsis(d, FontRole::SansBody, kInk, kScreen, labelX, cy,
                       r.w - 2 * kSetPadX - 12, row.label);
      if (row.value[0]) {
        drawTextRight(d, FontRole::MonoMeta, kDim, kScreen, r.right() - kSetPadX, cy, row.value);
      }
      break;
    }
  }
  if (lineBelow) d->drawFastHLine(r.x, r.bottom() - 1, r.w, kRowLine);
}

// EST-352: the editor IS the chat keyboard sheet. chatLayoutFor() hands out the sheet, the draft
// line and the four key rows; keyRow() gives that field's keys; drawKeyCap() draws them; settings
// never holds a key coordinate of its own. The old 4x10 letter grid and 5x13 base64 grid are gone.
void drawEditor(lgfx::LovyanGFX* d, const SettingsLayout& L, const SettingsView& v) {
  const KeyboardField field = settingsEditorField(v.editor);
  const ChatLayout g = chatLayoutFor(l2(), true, false, v.editNums, false, field);
  const char* hint = field == KeyboardField::Base64Key
                         ? "Channel key, base64, 24 characters"
                         : (field == KeyboardField::WifiPassword
                                ? "Wi-Fi password, 63 characters, dots"
                                : (field == KeyboardField::RptrRegion
                                       ? "Region, #tag characters, 30 maximum"
                                       : "Name, MeshCore characters, 31 maximum"));
  drawTextLeft(d, FontRole::MonoMeta, kDimmer, kScreen, kSetPadX, L.body.y + 10, hint);

  d->fillRoundRect(g.sheet.x, g.sheet.y, g.sheet.w, g.sheet.h + kOskRadius, kOskRadius, kSheet);
  d->drawFastHLine(g.sheet.x, g.sheet.y, g.sheet.w, kLine);

  d->fillRoundRect(g.draft.x, g.draft.y, g.draft.w, g.draft.h, kKeyRadius, kCodeBg);
  d->drawRoundRect(g.draft.x, g.draft.y, g.draft.w, g.draft.h, kKeyRadius, kAcc);
  const bool empty = v.editText == nullptr || v.editText[0] == 0;
  const bool secret = v.editor == SettingsEditor::WifiPass && !v.editReveal;
  if (empty) {
    drawTextLeft(d, FontRole::MonoMeta, kDimmer, kCodeBg, g.draft.x + kFieldPadX,
                 g.draft.y + g.draft.h / 2, "(type on the keys below)");
  } else if (secret) {
    // Never draw the passphrase back after entry: one dot per byte, capped to the field's width.
    // The string is ASCII by the field's own filter, so a byte is one character.
    const int cap = (g.draft.w - 2 * kFieldPadX - 40) / 6;
    int n = (int)strlen(v.editText);
    if (n > cap) n = cap;
    const int dy = g.draft.y + g.draft.h / 2;
    for (int i = 0; i < n; ++i) {
      d->fillCircle((int16_t)(g.draft.x + kFieldPadX + 3 + i * 6), (int16_t)dy, 2, kInk);
    }
  } else {
    drawTextEllipsis(d, FontRole::MonoMeta, kInk, kCodeBg, g.draft.x + kFieldPadX,
                     g.draft.y + g.draft.h / 2, g.draft.w - 2 * kFieldPadX - 34, v.editText);
  }
  char used[16];
  const int maxBytes = keyboardMaxBytes(field);
  snprintf(used, sizeof(used), "%d/%d", (int)strlen(v.editText ? v.editText : ""), maxBytes);
  drawTextRight(d, FontRole::MonoMeta, kDimmer, kCodeBg, g.draft.right() - kFieldPadX,
                g.draft.y + g.draft.h / 2, used);

  for (int r = 0; r < 4; ++r) {
    KeyDef defs[10];
    const int n = keyRow(v.editNums, r, defs, field);
    for (int c = 0; c < n && c < g.keyCount[r]; ++c) {
      if (defs[c].kind == KeyKind::Send) {
        snprintf(defs[c].label, sizeof(defs[c].label), "%s", v.okLabel ? v.okLabel : "OK");
      } else if (defs[c].kind == KeyKind::Reveal) {
        snprintf(defs[c].label, sizeof(defs[c].label), "%s", v.editReveal ? "hide" : "show");
      }
      drawKeyCap(d, g.keys[r][c], defs[c], v.editShift, v.editCaps);
    }
  }

  if (v.accentCp != 0 && v.accentRow >= 0 && v.accentRow <= 3 && v.accentCol >= 0 &&
      v.accentCol < g.keyCount[v.accentRow]) {
    drawAccentBubble(d, g.keys[v.accentRow][v.accentCol], v.accentCp);
  }
}

// S542 X1: the confirmation pop-up's drawing moved to the neutral ui/confirm_sheet.cpp, which the
// shell draws as a frame overlay over EVERY screen. Settings keeps its own drawing below.

// EST-392: the Position row's choice. The same panel the chat selector drops (kPanel, a kLine edge,
// a kSelBg highlight) with one plain row per option: the name on the left, the short description in
// dim mono on the right, the Check row's green dot on the source in use. Every rectangle comes from
// settings_layout.h, so this drawing and the hit test cannot drift apart.
void drawPositionChoice(lgfx::LovyanGFX* d, const SettingsChoiceLayout& c, bool fixedNow) {
  if (c.panel.empty()) return;
  d->fillRect(c.panel.x, c.panel.y, c.panel.w, c.panel.h, kPanel);
  d->drawRect(c.panel.x, c.panel.y, c.panel.w, c.panel.h, kLine);
  for (int i = 0; i < kPosChoiceCount; ++i) {
    const Rect& r = c.option[i];
    const bool on = (i == kPosOptionFixed) == fixedNow;
    const uint16_t bg = on ? kSelBg : kPanel;
    if (on) d->fillRect(r.x, r.y, r.w, r.h, bg);
    const int cy = r.y + r.h / 2;
    drawTextEllipsis(d, FontRole::SansBody, on ? kAccInk : kInk, bg, r.x + kSetPadX, cy,
                     r.w - 2 * kSetPadX - 20, posOptionLabel(i));
    drawTextRight(d, FontRole::MonoMeta, kDim, bg, r.right() - kSetPadX - 14, cy,
                  posOptionDesc(i));
    if (on) d->fillSmoothCircle((int16_t)(r.right() - kSetPadX - 3), (int16_t)cy, 3, kGreen);
    if (i + 1 < kPosChoiceCount) d->drawFastHLine(r.x, r.bottom() - 1, r.w, kRowLine);
  }
}

}  // namespace

void settingsScreenDraw(const SettingsView& v) {
  if (!omFrameBegin()) {
    omFrameEnd();
    return;
  }
  lgfx::LovyanGFX* d = om_display();
  if (!d) {
    omFrameEnd();
    return;
  }

  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage,
                                             v.selector, v.titleAction[0] != 0);
  d->fillScreen(kScreen);
  drawTabRow(d, L, v.tab);
  drawTitleRow(d, L, v);

  if (v.editor != SettingsEditor::None) {
    drawEditor(d, L, v);
  } else if (v.rows != nullptr && v.rowCount > 0) {
    d->setClipRect(L.body.x, L.body.y, L.body.w, L.body.h);
    for (int i = 0; i < v.rowCount; ++i) {
      if (settingsRowVisible(L, v.rows, v.rowCount, i, v.scroll).empty()) continue;
      drawRow(d, v.rows[i], settingsRowRect(L, v.rows, v.rowCount, i, v.scroll));
    }
    d->clearClipRect();
    // EST-350: the dropdown over the rows under it, drawn with the Chat tab's own selector drawing
    // (ui/chat_selector.cpp) and the three rectangles the hit test uses.
    if (v.selector) drawChatSelector(d, v.sel, L.selPanel, L.selList, L.selManage);
    // EST-392: the Position row's choice, over the rows under it and inside the body only, from the
    // same rectangles settingsPositionChoiceHit() reads.
    if (v.posChoice) {
      d->setClipRect(L.body.x, L.body.y, L.body.w, L.body.h);
      drawPositionChoice(d, settingsPositionChoiceFor(L, v.rows, v.rowCount, v.posChoiceRow,
                                                      v.scroll),
                         v.posFixed);
      d->clearClipRect();
    }
  } else {
    drawEmptyState(d, L.body, "No settings here", "Nothing on this tab yet.");
  }

  drawStatusBar(d, l2(), v.status);

  // S542 X1: the app-wide confirm sheet is drawn AFTER every screen as a frame overlay
  // (main.cpp's drawFrameOverlays -> ui/confirm_sheet.cpp), so it covers the status bar too and
  // every screen shares one implementation.

  // The old direct-draw screens share the panel and set their own font; leave them the default.
  om::useAppFont(d);
  omFrameEnd();
}

int settingsTabHit(const SettingsView& v, int x, int y) {
  if (v.subPage) return -1;
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, false);
  return settingsTabAtIn(L, x, y);
}

bool settingsBackHit(const SettingsView& v, int x, int y) {
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage,
                                             false, v.titleAction[0] != 0);
  return L.backTap.contains(x, y);
}

// EST-363: the title row's commit action. Back is on the left of the same row and the action on the
// right, so the two rectangles are disjoint and one tap can only be one of them. S542 X3 (R5): when
// the action is dim (titleActionOn false) it is no hit rectangle at all, so nothing is pressed.
bool settingsTitleActionHit(const SettingsView& v, int x, int y) {
  if (v.titleAction[0] == 0 || !v.titleActionOn) return false;
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage,
                                             false, true);
  return settingsTitleActionHitIn(L, x, y);
}

// S542 X3 (R5): only an ACTING row answers the tap. Value / Note / Section / Warn rows and a
// Stepper's middle plate return -1 (no hit rectangle); a Stepper's -/+ keys return the row so
// settingsStepperHit() can name the direction.
int settingsRowHit(const SettingsView& v, int x, int y) {
  if (v.editor != SettingsEditor::None || v.rows == nullptr || v.rowCount <= 0) return -1;
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage);
  const int i = settingsRowAtIn(L, v.rows, v.rowCount, x, y, v.scroll);
  if (i < 0) return -1;
  if (v.rows[i].kind == SetRowKind::Stepper) {
    const Rect full = settingsRowRect(L, v.rows, v.rowCount, i, v.scroll);
    return settingsStepperPart(full, x, y) != 0 ? i : -1;
  }
  return settingsRowTappable(v.rows[i].kind) ? i : -1;
}

int settingsStepperHit(const SettingsView& v, int x, int y) {
  const int i = settingsRowHit(v, x, y);
  if (i < 0 || v.rows[i].kind != SetRowKind::Stepper) return 0;
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage);
  return settingsStepperPart(settingsRowRect(L, v.rows, v.rowCount, i, v.scroll), x, y);
}

SettingsKeyHit settingsEditorKeyAt(const SettingsView& v, int x, int y) {
  SettingsKeyHit out;
  if (v.editor == SettingsEditor::None) return out;
  const KeyboardField field = settingsEditorField(v.editor);
  const ChatLayout g = chatLayoutFor(l2(), true, false, v.editNums, false, field);
  // EST-400: the one key hit test (ui/keys.cpp), the same one the RPTR sheet asks.
  return editorKeyAt(g, field, v.editNums, v.editShift, x, y);
}

SelectorPress settingsSelectorPress(const SettingsView& v, int x, int y) {
  SelectorPress none;
  none.kind = SelectorHitKind::Close;   // a press with no dropdown open is not ours
  if (!v.selector) return none;
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage,
                                             v.selector, v.titleAction[0] != 0);
  // S542 X3 (R11): the Manage footer's hit rect is its expanded selManageTap (kTapMin).
  return selectorPress(v.sel, L.selPanel, L.selList, L.selManageTap, x, y);
}

// EST-392: the Position choice's rectangles, from the page the drawing used (same body, same row
// rectangle, same scroll). Closed (or no rows) answers an empty layout, so nothing can be hit.
SettingsChoiceLayout settingsPositionChoice(const SettingsView& v) {
  if (!v.posChoice || v.rows == nullptr || v.rowCount <= 0) return SettingsChoiceLayout{};
  const SettingsLayout L = settingsLayoutFor((int16_t)l2().width, (int16_t)l2().height, v.subPage);
  return settingsPositionChoiceFor(L, v.rows, v.rowCount, v.posChoiceRow, v.scroll);
}

int settingsPositionChoiceHit(const SettingsView& v, int x, int y) {
  return settingsChoiceOptionAt(settingsPositionChoice(v), x, y);
}

}  // namespace ui
}  // namespace om
