// SPDX-License-Identifier: MIT
// Nodes tab on the new UI layer. Draws only into the off-screen frame.
#pragma once

#include <stdint.h>

#include "rptr_ping.h"
#include "ui/node_menu.h"
#include "ui/widgets.h"

namespace om {
namespace ui {

struct NodeItem {
  char name[32] = "";
  NodeType type = NodeType::Unknown;
  int16_t rssi = kNoRssi;
  char note[16] = "";   // "direct", "path 4B", ...
  char age[16] = "";    // "14:02", "Mon 14:02", "10.11. 14:02", or an age when the clock was not real
  bool favourite = false;   // a star, kept in our own NVS
  // S556 P3-1: the row's own 32-byte public key, so Ping targets this exact contact even when two
  // contacts advertise the same name.
  bool hasKey = false;
  uint8_t key[32] = {};
};

struct NodesView {
  StatusModel status;
  const NodeItem* items = nullptr;
  int count = 0;
  int selected = -1;
  int scroll = 0;
  // EST-365: the tab bar's badge, built by the shell's one currentTabBar() call. A screen never
  // passes a count to drawTabBar() itself, so the RPTR page cannot drop it again.
  TabBarModel tabs;
  // The one-line header above the list: "<N> nodes heard", plus "<M> in the last hour" only when
  // the timestamps are real (main computes both from the contact table).
  int heardLastHour = 0;
  bool heardLastHourKnown = false;
  // 2026-11-15 (S508): the Nodes search. `count` above is what the filter LEFT, `total` is the whole
  // contact table, so the search sheet can say "3 of 31" and the list draws exactly the rows the tap
  // test walks. The query is the shell's buffer, never copied here.
  int total = 0;
  bool search = false;      // the header row is a field (the magnifier was tapped)
  bool searchKb = false;    // the shared keyboard sheet is up
  bool searchNums = false;  // the sheet's 123 page
  bool searchShift = false;   // upper case (Once or Lock)
  bool searchCaps = false;    // S541: Lock
  // S542 X4 (R9): the accent long-press bubble (row/col on the sheet, code point), -1/0 when off.
  int searchAccentRow = -1;
  int searchAccentCol = -1;
  uint32_t searchAccentCp = 0;
  const char* query = "";
  // EST-342: the long-press sheet. A menu (rows built by nodeMenuRows) or a trace result; nullptr
  // and no trace means the sheet is closed. The shell fills these from the contact table.
  const NodeMenuRow* menu = nullptr;
  int menuCount = 0;
  const char* menuTitle = "";
  const char* menuSub = "";
  const TraceView* trace = nullptr;
  // S556: the repeater Ping result sheet and its shared RPTR password keyboard. `ping` non-null
  // draws the scrollable sheet over the Nodes screen; `pingPwKb` draws the keyboard over it.
  const rptr::PingResult* ping = nullptr;
  int pingScroll = 0;
  bool pingPwKb = false;
  bool pingPwNums = false;
  bool pingPwShift = false;
  bool pingPwCaps = false;
  const char* pingPwText = "";
  int pingPwLen = 0;
};

// Opens the frame, draws the screen, closes (and pushes) the frame. The caller keeps the state.
void nodesScreenDraw(const NodesView& view);

// The open sheet's panel, or an empty rect when it is closed. The shell needs it on the PRESS so a
// touch outside closes the sheet instead of acting on the list behind it.
Rect nodeSheetPanel(const NodesView& view);
// The row under (x, y) in a node MENU; -1 for the header, the pads, a trace sheet or anything
// outside. The row index is the one nodeMenuRows() returned.
int nodeSheetRowAt(const NodesView& view, int x, int y);

// EST-390: the row's own rectangle, from the same layout nodeSheetRowAt() tested. The pressed look
// goes on exactly this rect.
Rect nodeSheetRowRect(const NodesView& view, int row);

}  // namespace ui
}  // namespace om
