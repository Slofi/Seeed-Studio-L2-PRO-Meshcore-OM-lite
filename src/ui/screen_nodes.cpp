// SPDX-License-Identifier: MIT
// Nodes screen: real MeshCore contacts only. If the contact table is empty the honest empty state is
// shown, never sample nodes. The long-press sheet (EST-342) is drawn in the same frame, last, so it
// covers the tab bar exactly like the chat's bottom sheets.
#include "ui/screen_nodes.h"

#include <stdio.h>
#include <string.h>

#include "../fonts.h"   // om::useAppFont: restore the old screens' 12 px default before the frame closes
#include "board.h"
#include "ui/chat_layout.h"   // 2026-11-15: the search sheet's rectangles and key rows
#include "ui/keyboard_draw.h"
#include "ui/layout.h"
#include "ui/nodes_header.h"
#include "ui/nodes_search.h"   // the one matching rule and the sheet's "3 of 31"
#include "ui/ping_sheet.h"   // S556: the Ping result sheet and its shared password field
#include "ui/scroll_indicator.h"
#include "ui/theme.h"

namespace om {
namespace ui {
namespace {

int sheetRowCount(const NodesView& v) {
  if (v.trace != nullptr) return v.trace->count > 0 ? v.trace->count + 1 : 1;
  return v.menu != nullptr ? v.menuCount : 0;
}

void drawSheetHead(lgfx::LovyanGFX* d, const NodesView& v, const NodeSheetLayout& g) {
  const int cy1 = g.head.y + kSheetLine1Cy;
  drawTextEllipsis(d, FontRole::SansBody, kInk, kSheet, g.head.x, cy1, g.head.w,
                   v.menuTitle ? v.menuTitle : "");
  if (v.menuSub && v.menuSub[0]) {
    drawTextEllipsis(d, FontRole::MonoMeta, kDim, kSheet, g.head.x, g.head.y + kSheetLine2Cy,
                     g.head.w, v.menuSub);
  }
  d->drawFastHLine(g.head.x, g.head.bottom() - 1, g.head.w, kLine);
}

// EST-400: the value column is a theme constant, not a pixel typed into the drawing, the value is
// right-aligned a sheet pad in from the row's edge like every other sheet row, and the gold ink is
// an explicit flag instead of sniffing the first two characters of the string.
void drawActionRow(lgfx::LovyanGFX* d, const Rect& r, const char* label, const char* value,
                   bool valueAccent = false, bool danger = false) {
  const int cy = r.y + r.h / 2;
  // S542 X1: a destructive row (Remove contact) is danger red: kDangerBg fill, kDangerInk text,
  // kDangerLine bottom line, matching every Settings danger row.
  const uint16_t bg = danger ? kDangerBg : kSheet;
  if (danger) d->fillRect(r.x, r.y, r.w, r.h, kDangerBg);
  drawTextEllipsis(d, FontRole::SansBody, danger ? kDangerInk : kInk, bg, r.x, cy,
                   r.w - kNodeSheetValueW, label);
  if (value != nullptr && value[0] != 0) {
    drawTextRight(d, FontRole::MonoMeta, danger ? kDangerInk : (valueAccent ? kAcc : kDim), bg,
                  r.right() - kSheetPadX, cy, value);
  }
  d->drawFastHLine(r.x, r.bottom() - 1, r.w, danger ? kDangerLine : kRowLine);
}

void drawNodeSheet(lgfx::LovyanGFX* d, const NodesView& v) {
  const int rows = sheetRowCount(v);
  if (rows <= 0) return;
  const NodeSheetLayout g = nodeSheetLayout(l2(), rows);
  d->fillRoundRect(g.panel.x, g.panel.y, g.panel.w, (int16_t)(g.panel.h + kSheetRadius),
                   kSheetRadius, kSheet);
  d->drawFastHLine(g.panel.x, g.panel.y, g.panel.w, kLine);
  drawSheetHead(d, v, g);

  if (v.trace != nullptr) {
    const TraceView& t = *v.trace;
    if (t.count <= 0) {
      drawActionRow(d, g.rows[0], "No trace data back", "");
      return;
    }
    for (int i = 0; i < t.count && i < g.rowCount; ++i) {
      char value[24];
      snprintf(value, sizeof(value), "SNR %.1f", (double)t.hops[i].snr4 / 4.0);
      drawActionRow(d, g.rows[i], t.hops[i].name, value);
    }
    if (t.count < g.rowCount) {
      char value[24];
      snprintf(value, sizeof(value), "SNR %.1f", (double)t.finalSnr4 / 4.0);
      drawActionRow(d, g.rows[t.count], "at this node", value);
    }
    return;
  }

  for (int i = 0; i < v.menuCount && i < g.rowCount; ++i) {
    drawActionRow(d, g.rows[i], v.menu[i].label, v.menu[i].value, v.menu[i].valueAccent,
                  v.menu[i].danger);
  }
}

}  // namespace

// ------------------------------------------------------------------ the Nodes search (S508, 2026-11-15)
// Filip: "a magnifing glass that opens up a enter field to search. In the same row as '31 nodes
// heared'". So the magnifier is the header row's right end and the field IS the row: nothing moves
// when the search opens, and the list keeps every pixel it had.

namespace {

// The magnifier, from primitives so no face needs the glyph: a 9 px lens and a 4 px handle, centred in
// the header row's slot. The slot (Layout::searchSlot) is the tap target, so the drawing is the answer.
void drawSearchLens(lgfx::LovyanGFX* d, const Rect& slot, uint16_t col) {
  const int cx = slot.x + slot.w / 2 - 1;
  const int cy = slot.y + slot.h / 2 - 1;
  d->drawCircle(cx, cy, 4, col);
  d->drawLine(cx + 3, cy + 3, cx + 6, cy + 6, col);
}

// The header row: the count line and the magnifier, or, while searching, the field with the query and
// the X. One function, so the count line can never be drawn under the magnifier's slot.
void drawHeaderRow(lgfx::LovyanGFX* d, const NodesView& v) {
  const Layout& L = l2();
  const Rect head = L.listHeader();
  const Rect slot = L.searchSlot();
  const int cy = head.y + head.h / 2;

  if (!v.search) {
    char text[64];
    nodesHeaderText(text, sizeof(text), v.count, v.heardLastHour, v.heardLastHourKnown);
    drawTextEllipsis(d, FontRole::MonoMeta, kDim, kScreen, head.x + kRowPadX, cy,
                     slot.x - kRowPadX - (head.x + kRowPadX), text);
    drawSearchLens(d, slot, kDim);
    return;
  }

  // Searching: the row is a field, its right end is the X (the same slot the lens was drawn in).
  const Rect f = L.searchField();
  d->fillRoundRect(f.x, f.y, f.w, f.h, kRadiusSm, kFieldBg);
  d->drawRoundRect(f.x, f.y, f.w, f.h, kRadiusSm, v.searchKb ? kAcc : kLine);
  const char* q = v.query ? v.query : "";
  const int fcy = f.y + f.h / 2;
  // How many of the contact table the query matched, at the field's right end ("3 of 31"). It lives
  // HERE, not on the sheet: the shared sheet's own title line is drawn before its draft plate is filled
  // (see ui/screen_rptr.cpp), so a title there is painted over. The header row stays visible above the
  // sheet, so this is where the number is readable while typing.
  char count[16];
  nodeSearchCountText(count, sizeof(count), v.count, v.total);
  const int countW = textWidth(d, FontRole::MonoMeta, count) + kComposeCountGap;
  const int room = f.w - 2 * kFieldPadX - kCaretW - 1 - countW;
  if (q[0] == 0) {
    drawTextLeft(d, FontRole::MonoMeta, kDimmer, kFieldBg, f.x + kFieldPadX, fcy, "search nodes");
  } else {
    // The plate's room is measured for a 31-byte name at the mono advance; a longer query (only the
    // CardKB can type one here) is ellipsised rather than drawn under the X.
    const int w = textWidth(d, FontRole::MonoMeta, q);
    if (w <= room) {
      drawTextLeft(d, FontRole::MonoMeta, kInk, kFieldBg, f.x + kFieldPadX, fcy, q);
      if (v.searchKb) {
        d->fillRect(f.x + kFieldPadX + w, fcy - kCaretH / 2, kCaretW, kCaretH, kAcc);
      }
    } else {
      drawTextEllipsis(d, FontRole::MonoMeta, kInk, kFieldBg, f.x + kFieldPadX, fcy, room, q);
    }
  }
  drawTextRight(d, FontRole::MonoMeta, kDim, kFieldBg, f.right() - kFieldPadX, fcy, count);
  // Ink while there is something to clear, dim when the X's only act is leaving the search.
  drawClearCross(d, slot, q[0] != 0 ? kInk : kDimmer);
}

// The search sheet: the app's one keyboard, over the tab bar, exactly as the Settings and RPTR editors
// draw it. Its rectangles come from chatLayoutFor() with the NodeSearch field, which is the same call
// nodes_tab's tap test makes, so what is drawn and what answers cannot drift. Its Done key is the
// sheet's Send, relabelled here (the search applies as it is typed, so nothing is sent).
void drawSearchSheet(lgfx::LovyanGFX* d, const NodesView& v) {
  const ChatLayout g = chatLayoutFor(l2(), true, false, v.searchNums, false,
                                     KeyboardField::NodeSearch);
  d->fillRoundRect(g.sheet.x, g.sheet.y, g.sheet.w, g.sheet.h + kOskRadius, kOskRadius, kSheet);
  d->drawFastHLine(g.sheet.x, g.sheet.y, g.sheet.w, kLine);

  // Keys only: the query lives in ONE place, the header row above the sheet (Filip, 2026-11-15:
  // "why two search field for input?"). Its X is there too.
  for (int r = 0; r < 4; ++r) {
    KeyDef defs[10];
    const int n = keyRow(v.searchNums, r, defs, KeyboardField::NodeSearch);
    for (int c = 0; c < n && c < g.keyCount[r]; ++c) {
      if (defs[c].kind == KeyKind::Send) snprintf(defs[c].label, sizeof(defs[c].label), "Done");
      drawKeyCap(d, g.keys[r][c], defs[c], v.searchShift, v.searchCaps);
    }
  }
  // S542 X4 (R9): the accent long-press bubble, the same widget the Chat/Settings/RPTR sheets use.
  if (v.searchAccentCp != 0 && v.searchAccentRow >= 0 && v.searchAccentRow < 4 &&
      v.searchAccentCol >= 0 && v.searchAccentCol < 10) {
    drawAccentBubble(d, g.keys[v.searchAccentRow][v.searchAccentCol], v.searchAccentCp);
  }
}

}  // namespace

void nodesScreenDraw(const NodesView& view) {
  if (!omFrameBegin()) {
    omFrameEnd();
    return;
  }
  lgfx::LovyanGFX* d = om_display();
  if (!d) {
    omFrameEnd();
    return;
  }

  const Layout& L = l2();
  d->fillScreen(kScreen);

  // The one-line header above the list: the node count lives here now, not in the top bar, and the
  // magnifier sits at its right end (2026-11-15). It shows even when the table is empty
  // ("0 nodes heard"), so the number is never a mystery.
  drawHeaderRow(d, view);

  if (view.count <= 0 || view.items == nullptr) {
    // The empty state is centred in what the reader can SEE: with the search sheet up the list body
    // runs under it, so the box is cut at the sheet's top edge (Layout::listBodyAbove).
    Rect empty = L.listBody();
    if (view.searchKb) {
      const ChatLayout g = chatLayoutFor(l2(), true, false, view.searchNums, false,
                                         KeyboardField::NodeSearch);
      empty = L.listBodyAbove(g.sheet.y);
    }
    if (view.search && view.total > 0) {
      // One short line: drawEmptyState centres its sub without a width guard, so a long sentence
      // would run off both edges (seen on the glass with a 59-character first try).
      drawEmptyState(d, empty, "No matching nodes", "No heard node has that name.");
    } else {
      drawEmptyState(d, empty, "No nodes yet", "Waiting for adverts. Heard nodes appear here.");
    }
  } else {
    // One clip for the whole list: a row scrolled half under the header is cut there. The full row
    // rect keeps the text at its true centre; the clip is what trims it, exactly like the visible
    // rect the tap test uses.
    const Rect body = L.listBody();
    d->setClipRect(body.x, body.y, body.w, body.h);
    for (int i = 0; i < view.count; ++i) {
      if (L.rowVisible(i, view.scroll).empty()) continue;
      RowModel row;
      row.name = view.items[i].name;
      row.type = view.items[i].type;
      row.rssi = view.items[i].rssi;
      row.note = view.items[i].note;
      row.age = view.items[i].age;
      row.selected = (i == view.selected);
      row.favourite = view.items[i].favourite;
      drawListRow(d, L.row(i, view.scroll), row);
    }
    d->clearClipRect();
  }

  // EST-414: the scroll indicator, from the list's own body rectangle and the same count the rows
  // were drawn from. It sits in the body's 7 px right padding, so no row text is under it, and it
  // is drawn after the rows so a row's bottom line cannot cut through it.
  if (view.count > 0 && view.items != nullptr) {
    const Rect body = L.listBody();
    drawScrollIndicator(d, scrollIndicatorFor(body, view.count * kRowH, body.h, view.scroll,
                                             L.maxScroll(view.count), false));
  }

  drawStatusBar(d, L, view.status);
  drawTabBar(d, L, view.tabs);
  drawNodeSheet(d, view);   // over the tab bar, like the chat's message sheet
  // S556: the Ping result sheet, then its shared password keyboard over it.
  if (view.ping != nullptr) drawPingSheet(d, view);
  if (view.pingPwKb) drawPingPwSheet(d, view);
  // 2026-11-15 (S508): the search sheet, over everything (it replaces the tab bar while it is up). The
  // node sheet and the search cannot be open together: opening the search closes the sheet.
  if (view.searchKb) drawSearchSheet(d, view);

  // The old tabs share this frame and never set a font of their own; leave them the 12 px default.
  om::useAppFont(d);
  omFrameEnd();
}

Rect nodeSheetPanel(const NodesView& view) {
  const int rows = sheetRowCount(view);
  if (rows <= 0) return Rect{};
  return nodeSheetLayout(l2(), rows).panel;
}

int nodeSheetRowAt(const NodesView& view, int x, int y) {
  if (view.trace != nullptr) return -1;   // the trace sheet is information: any tap closes it
  if (view.menu == nullptr || view.menuCount <= 0) return -1;
  const NodeSheetLayout g = nodeSheetLayout(l2(), view.menuCount);
  return nodeSheetRowAt(g, x, y);
}

Rect nodeSheetRowRect(const NodesView& view, int row) {
  const int rows = sheetRowCount(view);
  if (rows <= 0 || row < 0 || row >= rows) return Rect{};
  return nodeSheetLayout(l2(), rows).rows[row];
}

}  // namespace ui
}  // namespace om
