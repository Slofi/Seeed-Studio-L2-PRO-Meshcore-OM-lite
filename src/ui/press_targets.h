// SPDX-License-Identifier: MIT
// EST-390: where the pressed look goes, screen by screen, as the SAME answer the hit test gives.
//
// Every function here asks the screen's existing hit test first and then returns the rectangle that
// hit test just used. That is the ticket's rule ("draw the pressed look on EXACTLY the rect the hit
// test uses") expressed in code: there is no second set of coordinates to drift, and a host test can
// walk a grid of points over every screen and prove the rectangle contains the point and matches the
// layout's own rect.
//
// Plain C++ (no LovyanGFX, no Arduino), so test/host compiles it with the system g++.
//
// What is deliberately NOT a target: a pan surface (the map canvas, a message band's empty part), the
// status bar's inert cells, and every "close/consume" area (a sheet header, a tap away). Those are
// consumed presses or plain surfaces, and a consumed tap must show no pressed look at all.
#pragma once

#include <stdint.h>

#include "chat_layout.h"
#include "confirm_sheet.h"
#include "layout.h"
#include "map_chrome.h"
#include "message_sheet.h"
#include "node_menu.h"
#include "path_window.h"
#include "press.h"
#include "rptr_layout.h"
#include "settings_layout.h"

namespace om {
namespace ui {

// The bottom tab bar, the gear and the radio-fault mark: the shell's own chrome on every screen.
inline PressTarget pressTargetForChrome(const Layout& L, int x, int y) {
  PressTarget t;
  const int tab = L.tabAt(x, y);
  if (tab >= 0) {
    t.kind = PressKind::Tab;
    t.rect = L.tab((Tab)tab);
    return t;
  }
  if (L.gearTap().contains(x, y)) {
    t.kind = PressKind::Button;
    t.rect = L.gearTap();
    return t;
  }
  if (L.radioFaultTap().contains(x, y)) {
    t.kind = PressKind::Button;
    t.rect = L.radioFaultTap();
    return t;
  }
  return t;
}

// One visible row of the Nodes list, the same visible slice rowAt() tests.
inline PressTarget pressTargetForNodesRow(const Layout& L, int scroll, int count, int x, int y) {
  PressTarget t;
  const int row = L.rowAt(x, y, scroll, count);
  if (row < 0) return t;
  t.kind = PressKind::Row;
  t.rect = L.rowVisible(row, scroll);
  return t;
}

// One row of a Nodes long-press sheet (the action menu and the trace hops share the layout).
// S542 X3 (R7): `danger` is the row's own flag (Remove contact), so its pressed look is the danger
// tint rather than gold. Trace rows answer nodeSheetRowAt() == -1, so they are never targets (R5).
inline PressTarget pressTargetForNodeSheetRow(const NodeSheetLayout& g, int x, int y,
                                             bool danger = false) {
  PressTarget t;
  const int row = nodeSheetRowAt(g, x, y);
  if (row < 0 || row >= g.rowCount) return t;
  t.kind = PressKind::Row;
  t.rect = g.rows[row];
  t.danger = danger;
  return t;
}

// The shared chat/Settings dropdown: a chat row, or the pinned Manage row. A section label, a pad or
// anything outside the panel is a CLOSE (consumed), so it is not a target.
// S542 X3 (R11): callers pass the Manage footer's expanded kTapMin rect (selManageTap) as `manage`.
// The list hit area stops at manage.y (selListHitRect) and each row's pressed rect is clipped to
// that same hit area, so the expanded footer never overlaps a row and a partially scrolled row's
// pressed rect is exactly its visible slice (R7).
inline PressTarget pressTargetForSelectorRow(const Rect& list, int channelCount, int dmCount,
                                             int scroll, const Rect& manage, int x, int y) {
  PressTarget t;
  if (!manage.empty() && manage.contains(x, y)) {
    t.kind = PressKind::Row;
    t.rect = manage;
    return t;
  }
  const Rect hitList = selListHitRect(list, manage);
  if (hitList.empty() || !hitList.contains(x, y)) return t;
  const int i = selRowAt(hitList, channelCount, dmCount, scroll, y);
  if (i < 0) return t;
  t.kind = PressKind::Row;
  const Rect row{list.x, (int16_t)selRowTop(list, channelCount, dmCount, i, scroll), list.w,
                 kSelRowH};
  t.rect = row.intersect(hitList);
  return t;
}

// One key of the shared keyboard sheet. The pressed fill is keyHit (the tap target: the outer keys
// reach the screen edges), the bubble is centred on the DRAWN key, and the bubble's limit is the
// draft line, so it can never cover the text being typed.
inline PressTarget pressTargetForKeypad(const ChatLayout& g, bool nums, int x, int y,
                                        KeyboardField field = KeyboardField::Chat,
                                        bool shift = false) {
  PressTarget t;
  const KeyHit key = keyAt(g, nums, x, y, field);
  if (key.row < 0) return t;
  KeyDef defs[10];
  const int n = keyRow(nums, key.row, defs, field);
  if (key.col < 0 || key.col >= n) return t;
  t.kind = PressKind::Key;
  t.rect = g.keyHit[key.row][key.col];
  t.bubbleKey = g.keys[key.row][key.col];
  t.bubbleTopLimit = g.draft.y;
  if (defs[key.col].kind == KeyKind::Char && defs[key.col].label[0] != 0) {
    char c = defs[key.col].label[0];
    if (shift && c >= 'a' && c <= 'z') c = (char)(c - 32);
    t.cp = (uint32_t)(unsigned char)c;
  }
  return t;
}

// One emoji cell (a recent pick or a grid cell). The glyph is already key-sized, so no bubble.
inline PressTarget pressTargetForEmojiCell(const Rect& cell, uint32_t cp) {
  PressTarget t;
  if (cell.empty()) return t;
  t.kind = PressKind::Emoji;
  t.rect = cell;
  t.cp = cp;
  return t;
}

// S542 X3 (R5): one acting row of the message sheet. The row geometry is messageSheetRowAt()'s,
// but an informational row ("Heard repeats") returns no target at all; a tap there only closes
// the sheet like the header. The pressed rect IS the row rect the hit test accepted.
inline PressTarget pressTargetForMessageSheetRow(const MessageSheetLayout& g, const SheetRow* rows,
                                                 int rowCount, int x, int y) {
  PressTarget t;
  const int row = messageSheetActionRowAt(g, rows, rowCount, x, y);
  if (row < 0 || row >= g.rowCount) return t;
  t.kind = PressKind::Row;
  t.rect = g.rows[row];
  return t;
}

// S542 X3 (R5/R11): the path window has exactly ONE target -- its active floor command
// ("Show on map >"). Hop rows and the header are inert (no hit rectangle, no pressed look); the
// disabled footer answers no target either. The active footer's hit/pressed rect is footerTap,
// kTapMin tall around the drawn 24 px row.
inline PressTarget pressTargetForPathWindow(const PathWindowLayout& pw, bool footerEnabled, int x,
                                            int y) {
  PressTarget t;
  if (!footerEnabled || pw.footerTap.empty() || !pw.footerTap.contains(x, y)) return t;
  t.kind = PressKind::Row;
  t.rect = pw.footerTap;
  return t;
}

// One Settings row, its stepper keys, the tab row, Back and the title row's action.
// S542 X3 (R5): only rows that ACT are targets. Value / Note / Section / Warn rows and a Stepper's
// middle plate return no target at all; a disabled title action (titleActionOn false) does too.
// The stepper's -/+ keys keep their kTapMin targets, clipped to the visible row slice; a danger row
// carries the danger pressed tint (R7).
inline PressTarget pressTargetForSettings(const SettingsLayout& L, const SettingRow* rows, int count,
                                          int scroll, int x, int y, bool titleActionOn = true) {
  PressTarget t;
  if (!L.tabrow.empty() && L.tabrow.contains(x, y)) {
    const int tab = settingsTabAtIn(L, x, y);
    if (tab >= 0) {
      t.kind = PressKind::Tab;
      t.rect = L.tabs[tab];
    }
    return t;
  }
  if (!L.backTap.empty() && L.backTap.contains(x, y)) {
    t.kind = PressKind::Button;
    t.rect = L.backTap;
    return t;
  }
  // A dim title action has no hit rectangle and no pressed look (something has to be picked first).
  if (titleActionOn && !L.titleActionTap.empty() && settingsTitleActionHitIn(L, x, y)) {
    t.kind = PressKind::Button;
    t.rect = L.titleActionTap;
    return t;
  }
  if (rows == nullptr || count <= 0) return t;
  const int i = settingsRowAtIn(L, rows, count, x, y, scroll);
  if (i < 0) return t;
  const Rect row = settingsRowVisible(L, rows, count, i, scroll);
  if (rows[i].kind == SetRowKind::Stepper) {
    const Rect full = settingsRowRect(L, rows, count, i, scroll);
    const int part = settingsStepperPart(full, x, y);
    if (part < 0) {
      t.kind = PressKind::Button;
      t.rect = settingsStepMinusTapRect(full).intersect(row);
      return t;
    }
    if (part > 0) {
      t.kind = PressKind::Button;
      t.rect = settingsStepPlusTapRect(full).intersect(row);
      return t;
    }
    // The label and the value between the two keys: inert (R5), no hit rectangle and no look.
    return t;
  }
  if (!settingsRowTappable(rows[i].kind)) return t;
  t.kind = PressKind::Row;
  t.rect = row;
  t.danger = rows[i].danger;
  return t;
}

// EST-392: the Position row's open choice. Its two option rows are the only targets; a tap anywhere
// else is the Cancel that closes it (consumed), so nothing behind it shows a pressed look.
inline PressTarget pressTargetForPositionChoice(const SettingsChoiceLayout& c, int x, int y) {
  PressTarget t;
  const int i = settingsChoiceOptionAt(c, x, y);
  if (i < 0) return t;
  t.kind = PressKind::Row;
  t.rect = c.option[i];
  return t;
}

// S542 X1/X2: THE app-wide confirm sheet's two keys (RPTR migrated onto it in X2). The tap rectangle IS the pressed rectangle
// (cancelTap / confirmTap, both kTapMin tall), so a finger on the 2 px extension lights the key it
// will actually press (I36). Outside the two keys is the consumed Cancel: no target at all.
// S542 X3 (R7): when the sheet's answer is dangerous, the Confirm key carries `danger` so it gets
// the red pressed tint (kPressedDangerTint); Cancel stays gold.
inline PressTarget pressTargetForConfirmSheet(const ConfirmSheetLayout& m, int x, int y,
                                              bool confirmDanger = false) {
  PressTarget t;
  const ConfirmSheetHit hit = confirmSheetHitAt(m, x, y);
  const Rect* r = nullptr;
  if (hit == ConfirmSheetHit::Cancel) r = &m.cancelTap;
  else if (hit == ConfirmSheetHit::Confirm) r = &m.confirmTap;
  if (r == nullptr || r->empty() || !r->contains(x, y)) return t;
  t.kind = PressKind::Button;
  t.rect = *r;
  t.danger = (hit == ConfirmSheetHit::Confirm) && confirmDanger;
  return t;
}

// The map's own chrome: the five edge tabs, the hide/show chip, the ghost zoom zones, a marker and
// the callout. The canvas itself pans and is not a target.
inline PressTarget pressTargetForMap(const MapChrome& c, const MapMarker* markers, int count, int x,
                                     int y) {
  PressTarget t;
  const MapHit hit = mapHitAt(c, markers, count, x, y);
  switch (hit.kind) {
    case MapHitKind::ZoomIn:
      t.kind = PressKind::Tab;
      t.rect = c.tabsHidden ? c.zoomInShownTap : c.zoomInTap;
      break;
    case MapHitKind::ZoomOut:
      t.kind = PressKind::Tab;
      t.rect = c.tabsHidden ? c.zoomOutShownTap : c.zoomOutTap;
      break;
    case MapHitKind::Lock:   t.kind = PressKind::Tab; t.rect = c.lockTap; break;
    case MapHitKind::Traces: t.kind = PressKind::Tab; t.rect = c.tracesTap; break;
    case MapHitKind::Names:  t.kind = PressKind::Tab; t.rect = c.namesTap; break;
    case MapHitKind::TabsToggle: {
      t.kind = PressKind::Tab;
      t.rect = c.chipTap;    // the chip's kTapMin target
      // S542 X3 (R7): while the bars are hidden a 6 px sliver at the right edge also answers
      // TabsToggle; its pressed rect is that sliver itself, never the far-away top-right chip (I35).
      if (c.tabsHidden) {
        MapTab tabs[kMapTabCount];
        mapTabRects(c, tabs);
        for (int i = 0; i < kMapTabCount; ++i) {
          if (tabs[i].rect.contains(x, y)) {
            t.rect = tabs[i].rect;
            break;
          }
        }
      }
      break;
    }
    case MapHitKind::PathClose:
      // S541 round B: the pressed look covers the same kTapMin target the tap uses.
      t.kind = PressKind::Button;
      t.rect = c.pathCloseTap;
      break;
    case MapHitKind::Callout:
      t.kind = PressKind::Button;
      t.rect = c.callout;
      break;
    case MapHitKind::Marker: {
      // The hit test uses a radius; the drawn pressed plate is its bounding box, centred on the dot.
      const MapMarker& m = markers[hit.marker];
      t.kind = PressKind::Button;
      t.rect = Rect{(int16_t)(m.x - kMapMarkerHitR), (int16_t)(m.y - kMapMarkerHitR),
                    (int16_t)(2 * kMapMarkerHitR), (int16_t)(2 * kMapMarkerHitR)};
      break;
    }
    default:
      break;   // the canvas, the status bar, the tucked strip: no pressed look
  }
  return t;
}

// The RPTR list: the Scan chip and one row.
inline PressTarget pressTargetForRptrList(const RptrListLayout& r, int count, int scroll, int x,
                                          int y) {
  PressTarget t;
  const RptrHitResult hit = rptrListHitAt(r, count, scroll, x, y);
  if (hit.kind == RptrHit::Scan) {
    t.kind = PressKind::Button;
    t.rect = r.scan;
  } else if (hit.kind == RptrHit::ListRow) {
    // The hit test only accepts the VISIBLE slice of a partly scrolled row, so that is the rect.
    const RptrRow row = rptrListRow(r, hit.row, scroll);
    t.kind = PressKind::Row;
    t.rect = Rect{r.list.x, row.y, r.list.w, row.h}.intersect(r.list);
  }
  return t;
}

// One RPTR page: the fixed header keys, the one big key, the row keys and the console line.
inline PressTarget pressTargetForRptrPage(const RptrPageLayout& a, const rptr::ScreenOut& screen,
                                          int scroll, int x, int y) {
  PressTarget t;
  const RptrHitResult hit = rptrPageHitAt(a, screen, scroll, x, y);
  switch (hit.kind) {
    case RptrHit::Back:    t.kind = PressKind::Button; t.rect = a.backTap; break;
    // EST-399: the card's refresh key and the banner's button are CONTENT: they scroll with the
    // column. The pressed plate is the SAME scrolled slice rptrPageHitAt() accepted (EST-398 #2: it
    // used to paint the scroll-0 rectangle, so a scrolled page lit a gold plate lower down).
    case RptrHit::Refresh:
      t.kind = PressKind::Button;
      t.rect = rptrPageScrolledRect(a.refreshTap, scroll, a.body);
      break;
    case RptrHit::BannerButton:
      t.kind = PressKind::Button;
      t.rect = rptrPageScrolledRect(a.bannerButton, scroll, a.body);
      break;
    case RptrHit::Apply:
      t.kind = PressKind::Button;
      t.rect = a.apply;
      t.danger = screen.applyDanger;   // S542 X3 (R7): Radio / Repeat-off Apply is red
      break;
    case RptrHit::BigButton: t.kind = PressKind::Button; t.rect = a.big; break;
    case RptrHit::Input:   t.kind = PressKind::Row; t.rect = a.inputTap; break;
    case RptrHit::Send:    t.kind = PressKind::Button; t.rect = a.sendTap; break;
    case RptrHit::RowBody:
    case RptrHit::RowMinus:
    case RptrHit::RowPlus:
    case RptrHit::RowKey: {
      // The page's own hit test only accepts what is inside the scrolling viewport, so every rect
      // below is clipped to it.
      const rptr::UiRow& row = screen.rows[hit.row];
      const RptrRowRects rr = rptrPageRowRects(a, row, hit.row, scroll);
      t.kind = PressKind::Row;
      t.rect = rr.body.intersect(a.body);
      t.danger = row.danger;
      if (hit.kind == RptrHit::RowMinus) {
        t.kind = PressKind::Button;
        t.rect = rr.keyATap.intersect(a.body);
        t.danger = false;
      } else if (hit.kind == RptrHit::RowPlus) {
        t.kind = PressKind::Button;
        t.rect = rr.keyBTap.intersect(a.body);
        t.danger = false;
      } else if (hit.kind == RptrHit::RowKey) {
        t.kind = PressKind::Button;
        t.rect = rr.keyATap.intersect(a.body);
        t.danger = row.keyDanger;   // the region "x" key is red; the row stays normal
      }
      break;
    }
    default:
      break;
  }
  return t;
}

// The RPTR map picker's keys (the map itself moves the centre point and is not a target).
inline PressTarget pressTargetForRptrMapPick(const RptrMapPickLayout& m, int x, int y) {
  PressTarget t;
  switch (rptrMapPickHitAt(m, x, y)) {
    case RptrMapPickHit::Back:    t.kind = PressKind::Button; t.rect = m.backTap; break;
    case RptrMapPickHit::ZoomIn:  t.kind = PressKind::Button; t.rect = m.zoomInTap; break;
    case RptrMapPickHit::ZoomOut: t.kind = PressKind::Button; t.rect = m.zoomOutTap; break;
    case RptrMapPickHit::UseGps:  t.kind = PressKind::Button; t.rect = m.useGpsTap; break;
    case RptrMapPickHit::Apply:   t.kind = PressKind::Button; t.rect = m.applyTap; break;
    default: break;
  }
  return t;
}

}  // namespace ui
}  // namespace om
