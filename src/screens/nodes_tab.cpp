// SPDX-License-Identifier: MIT
// EST-411: the Nodes tab's state, drawing glue and tap handling, moved out of main.cpp. The pixels,
// rectangles and hit tests stay in ui/screen_nodes.cpp, ui/screen_node_info.cpp, ui/node_info_layout.h
// and ui/node_menu.cpp; mesh_link.cpp owns the contact table and the favourites store. This file only
// owns the tab's own state, builds the one NodesView and runs the sheet's actions.
//
// The move is a move: same strings, same NVS keys, same USB answers, same log lines, same statics. The
// shell services come in through the Host in nodes_tab.h; the small functions below keep the names the
// moved code called in main.cpp, so the moved bodies are text-identical.
#include "screens/nodes_tab.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "map.h"
#include "position.h"
#include "rptr_link.h"   // S556: the repeater Ping facade and its saved-password store
#include "screens/map_tab.h"
#include "screens/rptr_tab.h"
#include "tap_log.h"   // S556 round P2: [tap] coordinates are masked while a password keyboard is open
#include "timekeeper.h"
#include "ui/age.h"
#include "ui/chat_layout.h"
#include "ui/compose_text.h"   // 2026-11-15: composeBackspace(), one whole code point
#include "ui/keys.h"   // 2026-11-15: editorKeyAt(), the sheet's key under a point
#include "ui/long_press.h"
#include "ui/node_info.h"
#include "ui/node_info_layout.h"
#include "ui/node_menu.h"
#include "ui/ping_layout.h"
#include "ui/nodes_search.h"   // the one matching rule
#include "ui/press_targets.h"
#include "ui/screen_node_info.h"
#include "ui/screen_nodes.h"

namespace om {
namespace nodes_tab {
namespace {

Host s_host;

// The shell services, through the Host. The names stay the ones the moved code used in main.cpp.
void showToast(const char* text) {
  if (s_host.toast != nullptr) s_host.toast(text);
}
void buildStatus(ui::StatusModel& s) {
  if (s_host.buildStatus != nullptr) s_host.buildStatus(s);
}
ui::TabBarModel currentTabBar(ui::Tab active) {
  if (s_host.tabBar == nullptr) return ui::TabBarModel();
  return s_host.tabBar(active);
}
bool chatOpenDmFor(const char* name) {
  return s_host.openDm != nullptr && s_host.openDm(name);
}
void showTab(int tab) {
  if (s_host.showTab != nullptr) s_host.showTab(tab);
}
bool visible() { return s_host.screenVisible != nullptr && s_host.screenVisible(); }

static void drawHome();

// ----------------------------------------------------------------------------- new UI: Nodes data
// The UI layer is fed from the real MeshCore contact table. meshContactList() returns 0 when the
// mesh is down or nothing has been heard yet; 0 is a real answer and draws the empty state.

static om::ui::NodeItem* g_nodes = nullptr;   // PSRAM, allocUiBuffers()
// 2026-11-15 (S508): the search. g_nodes stays the WHOLE contact table (the sheet's actions, the Info
// page and the USB answers all work by contact index), g_nodesShown is what the filter left in list
// order and g_nodeRow maps a shown row back to its contact. The screen draws exactly the rows the tap
// test walks, which is the rule every other list follows.
static om::ui::NodeItem* g_nodesShown = nullptr;   // PSRAM, allocUiBuffers()
static int g_nodeRow[om::nodes_tab::kNodeCap] = {0};   // shown row -> contact index
static int g_nodeShown = 0;
static bool g_nodeSearch = false;      // the header row is a field
static bool g_nodeSearchKb = false;    // the keyboard sheet is up
static bool g_nodeSearchNums = false;  // the sheet's 123 page
static om::ui::ShiftState g_nodeSearchShift;   // S541: the one shift rule
// S542 X4 (R9): the accent long-press bubble for the search field (keyboardAccents(NodeSearch)).
static int g_nodeSearchAccentRow = -1;
static int g_nodeSearchAccentCol = -1;
static uint32_t g_nodeSearchAccentCp = 0;
static char g_nodeQuery[om::ui::kNodeSearchMaxBytes + 1] = "";   // what is typed, 31 bytes at most
// refreshNodes()'s copy of the contact table (64 x 92 B): also PSRAM, never the loop stack.
static om::MeshContact* g_contactScratch = nullptr;
static int g_nodeCount = 0;
static int g_nodeLastHour = 0;       // contacts heard in the last hour, only when times are real
static bool g_nodeLastHourKnown = false;
static int g_nodeSel = -1;
static int g_nodeScroll = 0;
static int g_nodeScroll0 = 0;      // finger-down base for the list drag
// EST-414: true only while the list's own drag is stretching past an end, so refreshNodes keeps the
// give during the drag and clamps absolutely otherwise (a contact table that shrinks while nobody is
// dragging must not leave a gap at the last row).
static bool g_nodeDrag = false;
static uint32_t g_nodeSig = 0;     // contact-table change detector
// EST-342: the long-press sheet, the Info page and the new-node dot.
static om::ui::LongPress g_nodeHold;   // the one tested timing rule (ui/long_press.h)
static bool g_nodeHoldArmed = false;   // the press began on a Nodes row
static int g_nodeMenu = -1;            // node index whose sheet is open, -1 = closed
static om::ui::NodeMenuRow g_nodeMenuRows[om::ui::kMaxNodeMenuRows];
static int g_nodeMenuCount = 0;
static char g_nodeMenuTitle[32] = "";
static char g_nodeMenuSub[72] = "";
static om::ui::TraceView g_nodeTrace;      // the last trace result
static char g_nodeTraceTitle[32] = "";     // whose result it is (TraceView has no name)
static bool g_nodeTraceOpen = false;       // the sheet is showing that trace
// S556: the repeater Ping sheet and its shared RPTR password keyboard.
static bool g_nodePingOpen = false;
static char g_nodePingName[32] = "";
static bool g_nodePingHasKey = false;
static uint8_t g_nodePingKey[om::rptr::kPubKeyBytes] = {};
static int g_nodePingScroll = 0;
static int g_nodePingScroll0 = 0;
static uint32_t g_nodePingSerial = 0;
static bool g_nodePingPwKb = false;
static bool g_nodePingPwNums = false;
static char g_nodePingPw[om::rptr::kPasswordMax + 1] = "";
static int g_nodePingPwLen = 0;
static om::ui::ShiftState g_nodePingPwShift;
static int g_nodeInfo = -1;                // node index whose full Info page is open
static om::ui::NodeInfoModel g_nodeInfoModel;
static int g_nodeInfoScroll = 0;           // EST-400: the Info page's body offset (0 when opened)
static int g_nodeInfoScroll0 = 0;          // the finger-down base for that drag
static bool g_newNodeDot = false;          // a contact was added since Nodes was last opened

// 2026-11-15 (S508): what the filter left, in the contact table's own order (so favourites still come
// first). Cheap on purpose: the same copy refreshNodes already makes, walked once.
static void rebuildShown() {
  if (g_nodesShown == nullptr) {
    g_nodeShown = 0;
    return;
  }
  g_nodeShown = 0;
  for (int i = 0; i < g_nodeCount && g_nodeShown < kNodeCap; ++i) {
    if (!om::ui::nodeSearchMatches(g_nodes[i].name, g_nodeQuery)) continue;
    g_nodesShown[g_nodeShown] = g_nodes[i];
    g_nodeRow[g_nodeShown] = i;
    ++g_nodeShown;
  }
}

// A contact index as the row the list is showing it in, or -1 when the filter hides it.
static int shownRowOf(int contact) {
  for (int r = 0; r < g_nodeShown; ++r) {
    if (g_nodeRow[r] == contact) return r;
  }
  return -1;
}

static void refreshNodes() {
  // EST-357: the copy is 64 x MeshContact in PSRAM (g_contactScratch), not internal .bss and not the
  // loop task's stack.
  om::MeshContact* list = g_contactScratch;
  if (list == nullptr) return;
  const int n = om::meshContactList(list, kNodeCap);
  const uint32_t nowWall = om::timeKeeper().now();
  const uint32_t nowUp = millis() / 1000;
  const bool nowReal = om::timeKeeper().realSinceBoot();
  g_nodeCount = n;
  // "M in the last hour" is only honest once a real source has set the clock since boot; before
  // that every timestamp is a floor and the header drops the clause (ui/nodes_header.h).
  g_nodeLastHour = 0;
  g_nodeLastHourKnown = nowReal;
  for (int i = 0; i < n; ++i) {
    om::ui::NodeItem& it = g_nodes[i];
    snprintf(it.name, sizeof(it.name), "%s", list[i].name);
    it.hasKey = list[i].has_key;
    if (list[i].has_key) memcpy(it.key, list[i].pub_key, sizeof(it.key));
    else memset(it.key, 0, sizeof(it.key));
    switch (list[i].type) {
      case 1: it.type = om::ui::NodeType::Client; break;     // ADV_TYPE_CHAT
      case 2: it.type = om::ui::NodeType::Repeater; break;   // ADV_TYPE_REPEATER
      case 3: it.type = om::ui::NodeType::Room; break;       // ADV_TYPE_ROOM
      case 4: it.type = om::ui::NodeType::Sensor; break;     // ADV_TYPE_SENSOR
      default: it.type = om::ui::NodeType::Unknown; break;
    }
    // MeshCore's contact record has no RSSI, so no signal bars are claimed for a contact.
    it.rssi = om::ui::kNoRssi;
    it.favourite = list[i].favourite;   // EST-342: sorts first, drawn as a star at the right
    // out_path_len is already decoded to hops by the facade (mesh_path.h, EST-344): 0 = heard
    // directly, -1 = unknown. The raw encoded byte never reaches the screen.
    if (list[i].path_hops < 0) snprintf(it.note, sizeof(it.note), "path --");
    else if (list[i].path_hops == 0) snprintf(it.note, sizeof(it.note), "direct");
    else snprintf(it.note, sizeof(it.note), "path %d hop%s", (int)list[i].path_hops,
                  list[i].path_hops == 1 ? "" : "s");
    om::ui::Stamp when;
    when.wall = list[i].lastmod;
    when.uptime = list[i].lastmodUp;
    when.wallReal = list[i].lastmodReal;
    om::ui::stampText(it.age, sizeof(it.age), when, nowWall, nowUp, nowReal,
                      om::ui::StampForm::DayTime);
    // The same fixed 2025-01-01 cut-off the formatter uses: not in the future, not the old 2024
    // clock, and inside the hour.
    if (g_nodeLastHourKnown && list[i].lastmod != 0 && list[i].lastmod <= nowWall &&
        om::ui::stampIsReal(list[i].lastmod) && nowWall - list[i].lastmod <= 3600UL) {
      ++g_nodeLastHour;
    }
  }
  if (g_nodeSel >= n) g_nodeSel = n - 1;
  // 2026-11-15 (S508): the filter runs on every refresh, so a new advert shows up in a filtered list
  // the moment it matches, and a removed contact leaves it. A hidden selection stays selected (the
  // contact index is untouched); the list simply does not highlight it.
  rebuildShown();
  // EST-414: the drag's give past either end (listGiveScroll's kSelGive) is part of the scroll while
  // the finger is down, so this refresh must not clamp it away or the Nodes list would stop hard at
  // its last row again. Outside a drag the clamp is absolute; releaseSnap() does the same on release.
  // The scroll is clamped to the SHOWN rows: a filter that leaves two rows must not leave the old
  // scroll, or the two rows would be drawn above the list's top edge.
  const int maxScroll = om::ui::l2().maxScroll(g_nodeShown);
  g_nodeScroll = g_nodeDrag ? om::ui::listGiveScroll(0, g_nodeScroll, maxScroll)
                            : om::ui::listSnapScroll(g_nodeScroll, maxScroll);
}

// ------------------------------------------------------------------- Nodes: sheet, info, long press
// EST-342. All of it is built from the contact behind the row at the moment it opens, so the sheet
// cannot show one node's facts over another node's name.


static void buildNodeMenu(int node) {
  g_nodeMenuCount = 0;
  g_nodeMenuTitle[0] = 0;
  g_nodeMenuSub[0] = 0;
  if (node < 0 || node >= g_nodeCount) return;
  om::MeshContact c{};
  if (!om::meshContactByName(g_nodes[node].name, &c)) return;
  om::ui::NodeMenuContext ctx;
  ctx.advType = c.type;
  ctx.hasKey = c.has_key;
  ctx.hasPosition = c.has_pos;
  // A trace needs a real path; OUT_PATH_UNKNOWN (0xFF) means there is nowhere to aim it.
  ctx.pathKnown = c.path_hops >= 0;
  ctx.favourite = c.favourite;
  ctx.rptrTabExists = om::meshRptrTabExists();
  g_nodeMenuCount = om::ui::nodeMenuRows(ctx, g_nodeMenuRows, om::ui::kMaxNodeMenuRows);
  snprintf(g_nodeMenuTitle, sizeof(g_nodeMenuTitle), "%s", c.name);
  char path[48];
  if (!om::meshContactPathText(c.name, path, sizeof(path))) path[0] = 0;
  snprintf(g_nodeMenuSub, sizeof(g_nodeMenuSub), "%s \xC2\xB7 %s \xC2\xB7 %s",
           om::ui::advTypeName(c.type), g_nodes[node].age, path);
}

static void openNodeMenu(int node) {
  g_nodeTraceOpen = false;
  g_nodeMenu = node;
  g_nodeSel = node;   // the gold row behind the sheet is the cue that the hold registered
  buildNodeMenu(node);
  // EST-399: the row index and the sheet's size, never the node's name (REBUILD.md rule 9).
  Serial.printf("[nodes] menu %d, %d row(s)\n", node, g_nodeMenuCount);
  drawHome();
}

static void closeNodeSheets() {
  g_nodeMenu = -1;
  g_nodeTraceOpen = false;
}

// ------------------------------------------------------------------ S556: the Ping sheet + field
static void pingPwWipe() {
  memset(g_nodePingPw, 0, sizeof(g_nodePingPw));
  g_nodePingPwLen = 0;
}

// Closing the Ping sheet cancels the wait. Packets already on the air cannot be recalled; the link
// logs that one line (never here, and never with a password).
static void pingSheetClose(bool cancel) {
  if (!g_nodePingOpen) return;
  if (cancel) om::rptrPingCancel();
  g_nodePingOpen = false;
  g_nodePingPwKb = false;
  g_nodePingScroll = 0;
  pingPwWipe();
  drawHome();
}

static void openPingPwSheet() {
  if (!g_nodePingOpen) return;
  pingPwWipe();
  g_nodePingPwNums = false;
  g_nodePingPwShift.reset();
  g_nodePingPwKb = true;
  drawHome();
}

static void pingStartAgain(const char* typed) {
  g_nodePingScroll = 0;
  // Enter on the Ping sheet means "Ping again at once"; one Ping at a time, so a still-running
  // Ping is stopped waiting first (packets already sent cannot be recalled; the link logs that).
  if (om::rptrPingActive()) om::rptrPingCancel();
  // S556 P3-1: restart the exact contact this sheet was opened on (its key, not its name).
  const bool started = g_nodePingHasKey
                           ? (typed != nullptr && typed[0] != 0
                                  ? om::rptrPingStartTypedKey(g_nodePingKey, g_nodePingName, typed)
                                  : om::rptrPingStartKey(g_nodePingKey, g_nodePingName))
                           : false;
  if (!started) showToast("Ping not started: another Ping is running.");
  g_nodePingSerial = om::rptrPingSerial();
  drawHome();
}

// Enter / the sheet's Ping key. Non-empty: start again at once with the typed password. Empty: ask
// the one-line confirm; Confirm forgets the saved password and starts a blank guest Ping.
static void pingPwCommit() {
  if (!g_nodePingPwKb) return;
  g_nodePingPwKb = false;
  if (g_nodePingPwLen > 0) {
    char typed[om::rptr::kPasswordMax + 1] = "";
    om::rptr::passwordFilter(g_nodePingPw, typed, sizeof(typed));
    pingPwWipe();
    pingStartAgain(typed);
    memset(typed, 0, sizeof(typed));
    return;
  }
  pingPwWipe();
  drawHome();
  if (s_host.askConfirm != nullptr) {
    s_host.askConfirm(om::ui::ConfirmKind::PingClearPassword, 0, g_nodePingName, false);
  }
  drawHome();
}

static void pingPwCancel() {
  if (!g_nodePingPwKb) return;
  g_nodePingPwKb = false;
  pingPwWipe();
  drawHome();
}

static void openPingSheet(int node) {
  if (node < 0 || node >= g_nodeCount) return;
  const om::ui::NodeItem& row = g_nodes[node];
  // S556 P3-1: use the row's own public key, never a name lookup that can pick another contact
  // advertising the same name.
  if (row.type != om::ui::NodeType::Repeater || !row.hasKey) return;
  const bool started = om::rptrPingStartKey(row.key, row.name);
  if (!started) {
    showToast("Ping not started: another Ping is running.");
    return;
  }
  closeNodeSheets();
  g_nodePingOpen = true;
  g_nodePingScroll = 0;
  g_nodePingPwKb = false;
  pingPwWipe();
  snprintf(g_nodePingName, sizeof(g_nodePingName), "%s", row.name);
  g_nodePingHasKey = true;
  memcpy(g_nodePingKey, row.key, sizeof(g_nodePingKey));
  g_nodePingSerial = om::rptrPingSerial();
  Serial.println("[nodes] ping sheet opened");
  drawHome();
}

static bool buildNodeInfoModel(int node, om::ui::NodeInfoModel* m) {
  if (m == nullptr || node < 0 || node >= g_nodeCount) return false;
  om::MeshContact c{};
  if (!om::meshContactByName(g_nodes[node].name, &c)) return false;
  *m = om::ui::NodeInfoModel();
  snprintf(m->name, sizeof(m->name), "%s", c.name);
  m->advType = c.type;
  m->hasKey = c.has_key;
  if (c.has_key) memcpy(m->key, c.pub_key, sizeof(m->key));
  m->hasPosition = c.has_pos;
  m->lat_e6 = c.lat_e6;
  m->lon_e6 = c.lon_e6;
  snprintf(m->lastSeen, sizeof(m->lastSeen), "%s", g_nodes[node].age);
  if (!om::meshContactPathText(c.name, m->path, sizeof(m->path))) m->path[0] = 0;
  m->hasSnr = c.adv_snr_known;
  m->snr4 = c.adv_snr4;
  return true;
}

static void openNodeInfo(int node) {
  if (!buildNodeInfoModel(node, &g_nodeInfoModel)) return;
  g_nodeInfo = node;
  g_nodeInfoScroll = 0;   // EST-400: the page opens at its first row, never where the last one was
  closeNodeSheets();
  // EST-399: the row, not the name the sheet is showing (rule 9).
  Serial.printf("[nodes] info %d\n", node);
  drawHome();
}

// One NodesView for the drawing, the hit test and the long-press sheet: the three look at exactly
// the same rectangles because they look at the same filled structure.
static void buildNodesView(om::ui::NodesView& view) {
  view = om::ui::NodesView();
  buildStatus(view.status);
  view.items = g_nodesShown;
  view.count = g_nodeShown;
  view.total = g_nodeCount;
  // The selection is a CONTACT index (the sheet and the Info page work by it), so the list is told
  // which row that contact is in; -1 when the filter hides it, and then no row is highlighted.
  view.selected = shownRowOf(g_nodeSel);
  view.scroll = g_nodeScroll;
  view.tabs = currentTabBar(om::ui::Tab::Nodes);
  view.heardLastHour = g_nodeLastHour;
  view.heardLastHourKnown = g_nodeLastHourKnown;
  view.search = g_nodeSearch;
  view.searchKb = g_nodeSearchKb;
  view.searchNums = g_nodeSearchNums;
  view.searchShift = g_nodeSearchShift;
  view.searchCaps = g_nodeSearchShift.locked();
  view.searchAccentRow = g_nodeSearchAccentRow;
  view.searchAccentCol = g_nodeSearchAccentCol;
  view.searchAccentCp = g_nodeSearchAccentCp;
  view.query = g_nodeQuery;
  if (g_nodeTraceOpen) {
    view.trace = &g_nodeTrace;
    view.menuTitle = g_nodeTraceTitle;
    view.menuSub = "trace result";
  } else if (g_nodeMenu >= 0) {
    view.menu = g_nodeMenuRows;
    view.menuCount = g_nodeMenuCount;
    view.menuTitle = g_nodeMenuTitle;
    view.menuSub = g_nodeMenuSub;
  }
  if (g_nodePingOpen) {
    view.ping = &om::rptrPingResult();
    view.pingScroll = g_nodePingScroll;
    view.pingPwKb = g_nodePingPwKb;
    view.pingPwNums = g_nodePingPwNums;
    view.pingPwShift = g_nodePingPwShift.isUpper();
    view.pingPwCaps = g_nodePingPwShift.locked();
    view.pingPwText = g_nodePingPw;
    view.pingPwLen = g_nodePingPwLen;
  }
}

// The old home screen is gone; this name is kept because every old tab switch already calls it.
static void drawHome() {
  refreshNodes();
  om::ui::StatusModel status;
  buildStatus(status);
  // The Info page is a full page over the Nodes tab (EST-342); drawing it here means every caller
  // that returns to Nodes and every repaint keeps it open.
  if (g_nodeInfo >= 0) {
    if (!buildNodeInfoModel(g_nodeInfo, &g_nodeInfoModel)) {
      g_nodeInfo = -1;   // the contact went away (removed, or the table changed under us)
    } else {
      om::ui::nodeInfoDraw(status, g_nodeInfoModel, g_nodeInfoScroll);
      return;
    }
  }
  om::ui::NodesView view;
  buildNodesView(view);
  om::ui::nodesScreenDraw(view);
  // Opening the Nodes screen is what clears the new-node dot (the ticket's rule).
  g_newNodeDot = false;
  g_nodeSig = om::meshContactSignature();
}

// One row of the Nodes long-press sheet. Every case here was offered only because it can work
// (ui/node_menu.h), so a tap never lands on a row that silently does nothing.
static void handleNodeAction(om::ui::NodeAction action, int node) {
  if (node < 0 || node >= g_nodeCount) return;
  const char* name = g_nodes[node].name;
  om::MeshContact contact{};
  const bool known = om::meshContactByName(name, &contact);
  switch (action) {
    case om::ui::NodeAction::DirectMessage:
      closeNodeSheets();
      chatOpenDmFor(name);
      return;
    case om::ui::NodeAction::Info:
      openNodeInfo(node);
      return;
    case om::ui::NodeAction::ShowOnMap:
      if (known && contact.has_pos) {
        const double lat = (double)contact.lat_e6 / 1e6;
        const double lon = (double)contact.lon_e6 / 1e6;
        closeNodeSheets();
        om::map_tab::showPoint(lat, lon, name);
        // EST-397 removed the point; EST-399 removes the name too (rule 9: index/length only).
        Serial.printf("[nodes] map: opening the node's position\n");
        showTab(2);
      }
      return;
    case om::ui::NodeAction::Ping: {
      // S556: a REPEATER contact gets the full Ping sheet (guest login, status, telemetry,
      // neighbours, owner, direct anonymous owner/regions, trace). Other node types keep today's
      // one-request Ping and toast exactly as before.
      if (known && contact.type == om::ui::kAdvRepeater && contact.has_key) {
        openPingSheet(node);
        return;
      }
      const bool sent = om::meshNodePing(name);
      char text[64];
      snprintf(text, sizeof(text), sent ? "Ping sent to %s." : "Ping to %s failed.", name);
      closeNodeSheets();
      drawHome();
      showToast(text);
      return;
    }
    case om::ui::NodeAction::Trace: {
      const bool sent = om::meshNodeTrace(name);
      char text[64];
      snprintf(text, sizeof(text), sent ? "Trace sent to %s." : "Trace to %s failed: no path.", name);
      closeNodeSheets();
      drawHome();
      showToast(text);
      return;
    }
    case om::ui::NodeAction::ResetPath:
      // S542 X2 (E026): a change, so it asks first ("Reset the path to <name>?" gold Reset; nothing
      // is deleted). The node sheet stays open behind the confirm sheet for Cancel.
      if (s_host.askConfirm != nullptr) {
        s_host.askConfirm(om::ui::ConfirmKind::ResetPath, 0, name, false);
      }
      drawHome();
      return;
    case om::ui::NodeAction::Favourite: {
      bool nowFav = false;
      if (known) nowFav = contact.favourite;
      om::meshNodeFavourite(name, !nowFav);
      // The star sorts the node to the top, so the sheet is rebuilt for the node's NEW row, found
      // by name: rebuilding it at the old index would show another node's facts.
      char favName[32];
      snprintf(favName, sizeof(favName), "%s", name);
      refreshNodes();
      int at = -1;
      for (int i = 0; i < g_nodeCount; ++i) {
        if (strcmp(g_nodes[i].name, favName) == 0) {
          at = i;
          break;
        }
      }
      if (at >= 0) {
        g_nodeMenu = at;
        g_nodeSel = at;
        buildNodeMenu(at);
      }
      drawHome();
      showToast(nowFav ? "Favourite removed." : "Favourite added.");
      return;
    }
    case om::ui::NodeAction::RemoveContact:
      // S542 X1: never delete on the first tap and never "tap again". The one app-wide confirm
      // sheet asks ("Remove contact <name>?" with Cancel / red Remove); the node menu stays open
      // behind it so Cancel returns to it. The frame is redrawn here so the overlay is painted.
      if (s_host.askConfirm != nullptr) {
        s_host.askConfirm(om::ui::ConfirmKind::RemoveContact, 0, name, false);
      }
      drawHome();
      return;
    case om::ui::NodeAction::LoginRptr: {
      closeNodeSheets();
      om::rptr_tab::open(name);
      showTab(3);   // that node's login page (or straight in, when it is remembered and auto-login is on)
      return;
    }
    case om::ui::NodeAction::None:
    default:
      closeNodeSheets();
      drawHome();
      return;
  }
}

// ------------------------------------------------------- Nodes search: the state machine (S508, 2026-11-15)
// The rectangles are ui/screen_nodes.cpp's own (the same chatLayoutFor() call), so what is drawn and
// what answers a tap are one set of numbers. Everything here is about WHICH node list is shown: the
// filter runs in refreshNodes(), so every door that changes the query ends in drawHome().

static om::ui::ChatLayout searchLayout() {
  return om::ui::chatLayoutFor(om::ui::l2(), true, false, g_nodeSearchNums, false,
                               om::ui::KeyboardField::NodeSearch);
}

static void enterSearch() {
  closeNodeSheets();   // the search owns the screen: no node sheet over it
  g_nodeInfo = -1;
  g_nodeSearch = true;
  g_nodeSearchKb = true;
  g_nodeSearchNums = false;
  g_nodeSearchShift.reset();
  g_nodeSearchAccentRow = -1;
  g_nodeSearchAccentCol = -1;
  g_nodeSearchAccentCp = 0;
  g_nodeQuery[0] = 0;   // a fresh search never inherits the last one
  g_nodeScroll = 0;
  Serial.printf("[nodes] search open, %d contact(s)\n", g_nodeCount);
  drawHome();
}

static void leaveSearch() {
  g_nodeSearch = false;
  g_nodeSearchKb = false;
  g_nodeSearchAccentRow = -1;
  g_nodeSearchAccentCol = -1;
  g_nodeSearchAccentCp = 0;
  g_nodeQuery[0] = 0;
  g_nodeScroll = 0;
  Serial.printf("[nodes] search closed\n");
  drawHome();
}

// The query changed: filter and read the result from its first row, the way a search should read.
static void searchChanged() {
  g_nodeScroll = 0;
  drawHome();
}

// One key of the sheet, applied through the same functions the CardKB uses.
static void applySearchKey(const om::ui::EditorKeyHit& k) {
  switch (k.kind) {
    case om::ui::KeyKind::Char:  searchChar(k.ch); break;
    case om::ui::KeyKind::Space: searchChar(' '); break;
    case om::ui::KeyKind::Del:   searchBackspace(); break;
    case om::ui::KeyKind::Shift:
      g_nodeSearchShift.tap(millis());   // S541: one-shot, double tap locks
      drawHome();
      break;
    case om::ui::KeyKind::Mode:
      g_nodeSearchNums = !g_nodeSearchNums;
      g_nodeSearchShift.reset();
      drawHome();
      break;
    case om::ui::KeyKind::Send:  searchConfirm(); break;   // the sheet's Done
    default: break;
  }
}

}  // namespace

void searchChar(char c) {
  if (!g_nodeSearch || c == 0) return;
  const size_t n = strlen(g_nodeQuery);
  if (n + 1 >= sizeof(g_nodeQuery)) return;   // 31 bytes, a contact name's own cap
  g_nodeQuery[n] = c;
  g_nodeQuery[n + 1] = 0;
  g_nodeSearchShift.afterChar();   // S541: a typed character spends Once
  searchChanged();
}

void searchBackspace() {
  if (!g_nodeSearch) return;
  om::ui::composeBackspace(g_nodeQuery);   // one whole code point, as the sheet's Del does
  searchChanged();
}

void searchConfirm() {
  if (!g_nodeSearch) return;
  g_nodeSearchKb = false;   // Done: the sheet goes, the filter stays
  drawHome();
}

// S542 X4 (R9): Esc is the sheet's close/back, ONE meaning: it closes the keyboard sheet and keeps
// the filter. It never clears the query or leaves the search (the old layered close/clear/leave).
void searchClose() {
  if (!g_nodeSearch || !g_nodeSearchKb) return;
  g_nodeSearchKb = false;
  g_nodeSearchAccentRow = -1;
  g_nodeSearchAccentCol = -1;
  g_nodeSearchAccentCp = 0;
  drawHome();
}

bool searchOpen() { return g_nodeSearch; }
bool searchKbOpen() { return g_nodeSearchKb; }

// S542 X4 (R9): the accent hold for the Nodes search, only while keyboardAccents(NodeSearch) is
// true (it is, like every name field). Returns the s/c/z code point under (x, y) on the letters page.
bool searchAccentArm(int x, int y, int* row, int* col, uint32_t* cp) {
  if (!g_nodeSearchKb || g_nodeSearchNums) return false;
  if (!om::ui::keyboardAccents(om::ui::KeyboardField::NodeSearch)) return false;
  const om::ui::ChatLayout g = searchLayout();
  const om::ui::KeyHit key = om::ui::keyAt(g, false, x, y, om::ui::KeyboardField::NodeSearch);
  if (key.row < 0) return false;
  om::ui::KeyDef defs[10];
  const int n = om::ui::keyRow(false, key.row, defs, om::ui::KeyboardField::NodeSearch);
  if (key.col < 0 || key.col >= n || defs[key.col].kind != om::ui::KeyKind::Char) return false;
  const uint32_t c = om::ui::accentCodePoint(defs[key.col].label[0], g_nodeSearchShift);
  if (c == 0) return false;
  if (row != nullptr) *row = key.row;
  if (col != nullptr) *col = key.col;
  if (cp != nullptr) *cp = c;
  return true;
}

void searchAccentPreview(int row, int col, uint32_t cp) {
  g_nodeSearchAccentRow = row;
  g_nodeSearchAccentCol = col;
  g_nodeSearchAccentCp = cp;
  drawHome();
}

void searchAccentClear() {
  g_nodeSearchAccentRow = -1;
  g_nodeSearchAccentCol = -1;
  g_nodeSearchAccentCp = 0;
}

bool searchAccentCommit(uint32_t cp) {
  if (!g_nodeSearch || cp == 0) {
    searchAccentClear();
    return false;
  }
  char bytes[5] = {0};
  const int n = om::ui::utf8Encode(cp, bytes);
  if (n > 0) {
    bytes[n] = 0;
    const size_t have = strlen(g_nodeQuery);
    if (have + (size_t)n < sizeof(g_nodeQuery)) {
      memcpy(g_nodeQuery + have, bytes, (size_t)n + 1);
      g_nodeSearchShift.afterChar();   // S541: the accented letter spends Once
    }
  }
  searchAccentClear();
  searchChanged();
  return true;
}

void begin(const Host& host, ui::NodeItem* items, ui::NodeItem* shown, MeshContact* scratch) {
  s_host = host;
  g_nodes = items;
  g_nodesShown = shown;
  g_contactScratch = scratch;
}

void draw() { drawHome(); }

bool tap(int x, int y, bool longPress) {
  const om::ui::Layout& L = om::ui::l2();
  // The full Info page has one door: its header row. No tab bar is drawn there, so nothing else
  // is tappable until it closes (EST-342).
  if (g_nodeInfo >= 0) {
    if (om::ui::nodeInfoBackRect().contains(x, y)) {
      g_nodeInfo = -1;
      drawHome();
    }
    return true;
  }
  // S556: the Ping password keyboard owns every tap while it is up.
  if (g_nodePingPwKb) {
    const om::ui::ChatLayout g = om::ui::chatLayoutFor(
        om::ui::l2(), true, false, g_nodePingPwNums, false, om::ui::KeyboardField::RptrPassword);
    if (g.sheet.contains(x, y)) {
      const om::ui::EditorKeyHit k = om::ui::editorKeyAt(
          g, om::ui::KeyboardField::RptrPassword, g_nodePingPwNums, g_nodePingPwShift, x, y);
      if (k.pressed) {
        switch (k.kind) {
          case om::ui::KeyKind::Char:
            if (om::ui::keyboardAllowsChar(om::ui::KeyboardField::RptrPassword, k.ch) &&
                g_nodePingPwLen < om::rptr::kPasswordMax) {
              g_nodePingPw[g_nodePingPwLen++] = k.ch;
              g_nodePingPw[g_nodePingPwLen] = 0;
              g_nodePingPwShift.afterChar();
              drawHome();
            }
            break;
          case om::ui::KeyKind::Space:
            if (om::ui::keyboardAllowsChar(om::ui::KeyboardField::RptrPassword, ' ') &&
                g_nodePingPwLen < om::rptr::kPasswordMax) {
              g_nodePingPw[g_nodePingPwLen++] = ' ';
              g_nodePingPw[g_nodePingPwLen] = 0;
              drawHome();
            }
            break;
          case om::ui::KeyKind::Del:
            if (g_nodePingPwLen > 0) {
              g_nodePingPw[--g_nodePingPwLen] = 0;
              drawHome();
            }
            break;
          case om::ui::KeyKind::Shift:
            g_nodePingPwShift.tap(millis());
            drawHome();
            break;
          case om::ui::KeyKind::Mode:
            g_nodePingPwNums = !g_nodePingPwNums;
            g_nodePingPwShift.reset();
            drawHome();
            break;
          case om::ui::KeyKind::Send:
            pingPwCommit();
            break;
          default:
            break;
        }
        return true;
      }
      return true;   // title line / gap inside the sheet: consumed, no act
    }
    pingPwCancel();   // Cancel = back unchanged
    return true;
  }
  // S556: the Ping result sheet owns every tap while it is up: a Password row opens the password
  // field; a tap outside the panel (or on its header) closes the sheet and cancels the wait.
  if (g_nodePingOpen) {
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(L, pr);
    if (g.panel.contains(x, y)) {
      const int row = om::ui::pingSheetRowAt(g, pr, x, y, g_nodePingScroll);
      if (row >= 0) {
        rptr::PingSheetRow line;
        if (om::rptr::pingSheetLineAt(pr, row, &line) && line.passwordAction) openPingPwSheet();
      } else {
        pingSheetClose(true);   // header / panel gap: close + cancel
      }
    } else {
      pingSheetClose(true);
    }
    return true;
  }
  // 2026-11-15 (S508): the search sheet owns every tap while it is up. A key applies; the sheet's X
  // clears; anything else inside the sheet (its title line, a 2 px gap) does nothing; a tap ABOVE the
  // sheet closes it and is SPENT, the chat's own overlay rule (EST-339), so nothing behind the
  // keyboard is pressed. The filter stays: closing the keyboard is not clearing the search.
  if (g_nodeSearchKb) {
    const om::ui::ChatLayout g = searchLayout();
    if (g.sheet.contains(x, y)) {
      const om::ui::EditorKeyHit k = om::ui::editorKeyAt(
          g, om::ui::KeyboardField::NodeSearch, g_nodeSearchNums, g_nodeSearchShift, x, y);
      if (k.pressed) {
        applySearchKey(k);
        return true;
      }
      if (!g.clearBtn.empty() && g.clearBtn.contains(x, y)) {
        g_nodeQuery[0] = 0;
        searchChanged();
      }
      return true;
    }
    g_nodeSearchKb = false;
    drawHome();
    return true;
  }
  // A sheet over the Nodes list: a row is its action, the header or anything outside closes it.
  // The panel comes from the same NodesView the drawing used.
  if (g_nodeMenu >= 0 || g_nodeTraceOpen) {
    om::ui::NodesView sheet;
    buildNodesView(sheet);
    const om::ui::Rect panel = om::ui::nodeSheetPanel(sheet);
    if (panel.contains(x, y)) {
      const int r = om::ui::nodeSheetRowAt(sheet, x, y);
      if (!g_nodeTraceOpen && r >= 0 && r < g_nodeMenuCount) {
        handleNodeAction(g_nodeMenuRows[r].action, g_nodeMenu);
      } else {
        closeNodeSheets();
        drawHome();
      }
    } else {
      closeNodeSheets();
      drawHome();
    }
    return true;
  }
  // The header row: its whole width opens the search (the magnifier is the sign, the row is the
  // target). While searching the SAME row's right end is the X: it clears the query, and on an empty
  // query it leaves the search and gives the row back to the count line.
  if (L.listHeader().contains(x, y)) {
    if (!g_nodeSearch) {
      enterSearch();
      return true;
    }
    if (g_nodeQuery[0] != 0) {
      g_nodeQuery[0] = 0;
      searchChanged();
      return true;
    }
    leaveSearch();
    return true;
  }
  // Rows are SHOWN rows: the filter's list, mapped back to the contact the sheet and the Info page
  // work with.
  const int row = L.rowAt(x, y, g_nodeScroll, g_nodeShown);
  if (row >= 0) {
    const int contact = g_nodeRow[row];
    if (longPress) {
      openNodeMenu(contact);   // EST-342: a plain tap still just selects (Filip's rule)
    } else {
      g_nodeSel = contact;
      Serial.printf("[nodes] select %d\n", contact);   // EST-399: the row, not the node's name
      drawHome();
    }
    return true;
  }
  return false;
}

ui::PressTarget pressTarget(int x, int y) {
  om::ui::PressTarget t;
  const om::ui::Layout& L = om::ui::l2();
  // The full Info page has one door: its header row.
  if (g_nodeInfo >= 0) {
    if (om::ui::nodeInfoBackRect().contains(x, y)) {
      t.kind = om::ui::PressKind::Button;
      t.rect = om::ui::nodeInfoBackRect();
    }
    return t;
  }
  // S556: the Ping password keyboard and the Ping sheet own the pressed look too.
  if (g_nodePingPwKb) {
    const om::ui::ChatLayout g = om::ui::chatLayoutFor(
        om::ui::l2(), true, false, g_nodePingPwNums, false, om::ui::KeyboardField::RptrPassword);
    return om::ui::pressTargetForKeypad(g, g_nodePingPwNums, x, y,
                                        om::ui::KeyboardField::RptrPassword, g_nodePingPwShift);
  }
  if (g_nodePingOpen) {
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(L, pr);
    if (g.panel.contains(x, y)) {
      const int row = om::ui::pingSheetRowAt(g, pr, x, y, g_nodePingScroll);
      if (row >= 0) {
        rptr::PingSheetRow line;
        if (om::rptr::pingSheetLineAt(pr, row, &line) && line.passwordAction) {
          t.kind = om::ui::PressKind::Row;
          t.rect = om::ui::pingSheetRowRect(g, pr, row, g_nodePingScroll).intersect(g.body);
        }
      }
    }
    return t;
  }
  // 2026-11-15 (S508): the search sheet's keys and its X are the pressed look's targets; anything else
  // in the sheet is consumed (it does nothing), and a tap above it only closes it.
  if (g_nodeSearchKb) {
    const om::ui::ChatLayout g = searchLayout();
    const om::ui::EditorKeyHit k = om::ui::editorKeyAt(
        g, om::ui::KeyboardField::NodeSearch, g_nodeSearchNums, g_nodeSearchShift, x, y);
    if (k.pressed && k.row >= 0 && k.col >= 0) {
      t.kind = om::ui::PressKind::Button;
      // S542 X3 (R7): the tap uses keyHit (editorKeyAt -> keyAt), so the pressed rect is keyHit too,
      // not the smaller drawn key.
      t.rect = g.keyHit[k.row][k.col];
    } else if (!g.clearBtn.empty() && g.clearBtn.contains(x, y)) {
      t.kind = om::ui::PressKind::Button;
      t.rect = g.clearBtn;
    }
    return t;
  }
  // A Nodes sheet is over the list: a row is its action, the header closes it (consumed).
  if (g_nodeMenu >= 0 || g_nodeTraceOpen) {
    om::ui::NodesView sheet;
    buildNodesView(sheet);
    const int row = om::ui::nodeSheetRowAt(sheet, x, y);
    if (row >= 0) {
      t.kind = om::ui::PressKind::Row;
      t.rect = om::ui::nodeSheetRowRect(sheet, row);
      // S542 X3 (R7): Remove contact is the danger row; its pressed look is the red tint.
      t.danger = sheet.menu != nullptr && row < sheet.menuCount && sheet.menu[row].danger;
    }
    // The sheet's header or a gap, and every trace row (nodeSheetRowAt returns -1): consumed, no
    // pressed look (R5).
    return t;
  }
  // The header row is one button (the magnifier, or the X while searching): the WHOLE row is what
  // acts, so the pressed rectangle is the whole row too (R7 / I33), not just the magnifier slot.
  if (L.listHeader().contains(x, y)) {
    t.kind = om::ui::PressKind::Button;
    t.rect = L.listHeader();
    return t;
  }
  return om::ui::pressTargetForNodesRow(L, g_nodeScroll, g_nodeShown, x, y);
}

bool overlayOpen() {
  return g_nodeInfo >= 0 || g_nodeMenu >= 0 || g_nodeTraceOpen || g_nodeSearchKb ||
         g_nodePingOpen || g_nodePingPwKb;
}

bool modalOpen() {
  return g_nodeMenu >= 0 || g_nodeTraceOpen || g_nodeSearchKb || g_nodePingOpen || g_nodePingPwKb;
}

// EST-417: one arrow press scrolls this screen one row, clamped by the SAME rule a finger's release
// applies (ui/layout.h listSnapScroll) and by this screen's own ceiling. `dir` is +1 for the row
// below (the list moves up), -1 for the row above. The list uses the list's 30 px rows; the Info page
// its own 20 px ones, because those are the rows it draws. A sheet is not scrolled at all: the shell
// never routes an arrow here while one is up, and this refuses anyway. No give: a key has no finger.
void scrollByRow(int dir) {
  if (g_nodeMenu >= 0 || g_nodeTraceOpen) return;
  if (g_nodePingOpen) {
    if (g_nodePingPwKb) return;
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(om::ui::l2(), pr);
    const int next = om::ui::listSnapScroll(
        g_nodePingScroll + dir * (int)om::ui::kPingSheetRowH, g.maxScroll);
    if (next == g_nodePingScroll) return;
    g_nodePingScroll = next;
    drawHome();
    return;
  }
  if (g_nodeInfo >= 0) {
    const om::ui::NodeInfoLayout nl = om::ui::nodeInfoLayoutFor(om::ui::l2());
    const int maxScroll = om::ui::nodeInfoMaxScroll(om::ui::nodeInfoLineCount(g_nodeInfoModel), nl);
    const int next =
        om::ui::listSnapScroll(g_nodeInfoScroll + dir * (int)om::ui::kNodeInfoRowH, maxScroll);
    if (next == g_nodeInfoScroll) return;
    g_nodeInfoScroll = next;
    drawHome();
    return;
  }
  // The scroll clamp is the SHOWN list's (2026-11-15): a filtered list of two rows has no scroll.
  const int maxScroll = om::ui::l2().maxScroll(g_nodeShown);
  const int next = om::ui::listSnapScroll(g_nodeScroll + dir * (int)om::ui::kRowH, maxScroll);
  if (next == g_nodeScroll) return;
  g_nodeScroll = next;
  drawHome();
}

int count() { return g_nodeCount; }
const ui::NodeItem& item(int i) { return g_nodes[i]; }

void removeConfirmed(const char* name) {
  if (name == nullptr || name[0] == 0) return;
  closeNodeSheets();
  om::meshNodeRemove(name);
  g_nodeInfo = -1;
  refreshNodes();
  showToast("Contact removed.");
}

// S542 X2 (E026): Reset path is a change, so its one tap-once chain runs here after the shared
// sheet answered Confirm: reset the contact's out path, rebuild its open sheet (the path rows
// disappear), and show ONE feedback, the toast.
void resetPathConfirmed(const char* name) {
  if (name == nullptr || name[0] == 0) return;
  om::meshNodeResetPath(name);
  refreshNodes();
  for (int i = 0; i < g_nodeCount; ++i) {
    if (strcmp(g_nodes[i].name, name) == 0) {
      g_nodeMenu = i;
      g_nodeSel = i;
      buildNodeMenu(i);
      break;
    }
  }
  drawHome();
  showToast("Path reset.");
}
uint32_t seenSignature() { return g_nodeSig; }
bool newNodeDot() { return g_newNodeDot; }
void noteNewNode() { g_newNodeDot = true; }
void refresh() { refreshNodes(); }

void selectByName(const char* name) {
  refreshNodes();
  int at = -1;
  for (int i = 0; i < g_nodeCount; ++i) {
    if (strcmp(g_nodes[i].name, name) == 0) {
      at = i;
      break;
    }
  }
  if (at >= 0) g_nodeSel = at;
  // 2026-11-15 (S508): this is a jump from another screen (Chat > Node details), so a filter left over
  // from the Nodes screen must not hide the node being jumped to.
  if (g_nodeSearch) {
    g_nodeSearch = false;
    g_nodeSearchKb = false;
    g_nodeQuery[0] = 0;
  }
  g_nodeScroll = 0;
}

void setTrace(const ui::TraceView& tv, const char* title) {
  g_nodeTrace = tv;
  snprintf(g_nodeTraceTitle, sizeof(g_nodeTraceTitle), "%s", title);
  g_nodeTraceOpen = true;
  g_nodeMenu = -1;
}

void beginDrag() {
  g_nodeScroll0 = g_nodeScroll;
  g_nodeInfoScroll0 = g_nodeInfoScroll;   // EST-400: the Info page's own drag base
  g_nodePingScroll0 = g_nodePingScroll;   // S556: the Ping sheet's own drag base
  // EST-414: a new gesture starts inside the list's bounds. releaseSnap() clears this too, so this is
  // only the belt for an interrupted gesture (a screen change before the finger lifts); without it a
  // stale true would keep the next refresh from snapping a stretch that no finger is holding.
  g_nodeDrag = false;
}

void holdPress(int x, int y, uint32_t now) {
  // EST-342: a press that begins on a Nodes ROW arms the long-press rule (ui/long_press.h); a
  // press anywhere else, or while a sheet is open, never does. The release of a short press is
  // still an ordinary tap, so a plain tap keeps doing what it did.
  if (!visible() || g_nodeInfo >= 0 || g_nodeMenu >= 0 || g_nodeTraceOpen) return;
  // 2026-11-15 (S508): the header row and the search sheet are not rows, so a hold on either never
  // arms; a hold on a filtered-out contact cannot happen either, because its row is not drawn.
  if (om::ui::l2().rowAt(x, y, g_nodeScroll, g_nodeShown) >= 0) {
    g_nodeHold.press(x, y, now);
    g_nodeHoldArmed = true;
  }
}

void holdDisarm() { g_nodeHoldArmed = false; }

bool holdArmed() { return g_nodeHoldArmed; }
void holdReset() { g_nodeHold.reset(); }

bool holdUpdate(int x, int y, uint32_t now) {
  if (!g_nodeHoldArmed) return false;
  return g_nodeHold.update(x, y, now);
}

void holdRelease() {
  g_nodeHoldArmed = false;
  g_nodeHold.release();
}

bool closeSheetAwayFrom(int x, int y) {
  // EST-342: a press outside the Nodes long-press sheet closes it and spends its gesture, the same
  // rule the chat overlays follow, so nothing behind the sheet is scrolled or tapped.
  if (!visible()) return false;
  // S556: the Ping password keyboard is Cancel on the PRESS (the typed text is wiped, the Ping
  // result stays unchanged); a press outside the Ping sheet closes it and cancels the wait.
  if (g_nodePingPwKb) {
    const om::ui::ChatLayout g = om::ui::chatLayoutFor(
        om::ui::l2(), true, false, g_nodePingPwNums, false, om::ui::KeyboardField::RptrPassword);
    if (!om::ui::chatSheetClosesAt(g, x, y)) return false;
    // S556 round P2: capture before closing, while the password keyboard is still open.
    const bool tapMasked = om::tapLogMasked();
    g_nodePingPwKb = false;
    pingPwWipe();
    drawHome();
    if (tapMasked) {
      Serial.println("[tap] (password keyboard) away from the ping password keyboard: cancelled, gesture spent");
    } else {
      Serial.printf("[tap] %d,%d away from the ping password keyboard: cancelled, gesture spent\n", x, y);
    }
    return true;
  }
  if (g_nodePingOpen) {
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(om::ui::l2(), pr);
    if (g.panel.contains(x, y)) return false;
    const bool tapMasked = om::tapLogMasked();
    pingSheetClose(true);
    if (tapMasked) {
      Serial.println("[tap] (password keyboard) away from the ping sheet: closed, wait cancelled, gesture spent");
    } else {
      Serial.printf("[tap] %d,%d away from the ping sheet: closed, wait cancelled, gesture spent\n", x, y);
    }
    return true;
  }
  // S542 X4 (R8): the search keyboard sheet follows the same Cancel-on-PRESS rule. A press above
  // the sheet closes it (the filter stays) and spends the gesture.
  if (g_nodeSearchKb) {
    const om::ui::ChatLayout g = searchLayout();
    if (!om::ui::chatSheetClosesAt(g, x, y)) return false;
    const bool tapMasked = om::tapLogMasked();
    g_nodeSearchKb = false;
    g_nodeSearchAccentRow = -1;
    g_nodeSearchAccentCol = -1;
    g_nodeSearchAccentCp = 0;
    drawHome();
    if (tapMasked) {
      Serial.println("[tap] (password keyboard) away from the search keyboard: closed, gesture spent");
    } else {
      Serial.printf("[tap] %d,%d away from the search keyboard: closed, gesture spent\n", x, y);
    }
    return true;
  }
  if (g_nodeMenu < 0 && !g_nodeTraceOpen) return false;
  om::ui::NodesView sheet;
  buildNodesView(sheet);
  if (om::ui::nodeSheetPanel(sheet).contains(x, y)) return false;
  const bool tapMasked = om::tapLogMasked();
  closeNodeSheets();
  drawHome();
  if (tapMasked) {
    Serial.println("[tap] (password keyboard) away from the node sheet: closed, gesture spent");
  } else {
    Serial.printf("[tap] %d,%d away from the node sheet: closed, gesture spent\n", x, y);
  }
  return true;
}

void dragMove(int dy, uint32_t& lastRender) {
  if (g_nodePingPwKb) return;
  if (g_nodePingOpen) {
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(om::ui::l2(), pr);
    const int next = om::ui::listGiveScroll(g_nodePingScroll0, dy, g.maxScroll);
    if (next != g_nodePingScroll) {
      g_nodePingScroll = next;
      if (millis() - lastRender > 60) {
        lastRender = millis();
        drawHome();
      }
    }
    return;
  }
  if (g_nodeInfo >= 0) {
    // EST-400: the Info page's rows scroll with the finger once they do not fit the body (a
    // ninth row is one field away), through the same give rule as every other list.
    const om::ui::NodeInfoLayout nl = om::ui::nodeInfoLayoutFor(om::ui::l2());
    const int maxScroll =
        om::ui::nodeInfoMaxScroll(om::ui::nodeInfoLineCount(g_nodeInfoModel), nl);
    const int next = om::ui::nodeInfoDragScroll(g_nodeInfoScroll0, dy, maxScroll);
    if (next != g_nodeInfoScroll) {
      g_nodeInfoScroll = next;
      if (millis() - lastRender > 60) {
        lastRender = millis();
        drawHome();
      }
    }
  } else {
    // Nodes scrolls WITH the finger: the one shared give rule (ui/layout.h listGiveScroll, EST-400's
    // nodeInfoDragScroll moved there in EST-414) keeps the sign right and allows kSelGive px past
    // either end; releaseSnap() snaps it back.
    g_nodeDrag = true;   // the refresh must keep this give (EST-414)
    const int maxScroll = om::ui::l2().maxScroll(g_nodeShown);   // the SHOWN rows (2026-11-15)
    const int next = om::ui::listGiveScroll(g_nodeScroll0, dy, maxScroll);
    g_nodeScroll = next;
    if (millis() - lastRender > 60) {
      lastRender = millis();
      drawHome();
    }
  }
}

void releaseSnap(bool dragging) {
  if (g_nodePingPwKb) return;
  if (g_nodePingOpen) {
    const rptr::PingResult& pr = om::rptrPingResult();
    const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(om::ui::l2(), pr);
    const int clamped = om::ui::listSnapScroll(g_nodePingScroll, g.maxScroll);
    const bool changed = clamped != g_nodePingScroll;
    g_nodePingScroll = clamped;
    if (dragging || changed) drawHome();
    return;
  }
  // The Info page's scroll snaps its give back the same way, and its last drawn position is
  // always painted here too (the drag may not have drawn in the last 60 ms).
  if (g_nodeInfo >= 0) {
    const om::ui::NodeInfoLayout nl = om::ui::nodeInfoLayoutFor(om::ui::l2());
    const int maxScroll =
        om::ui::nodeInfoMaxScroll(om::ui::nodeInfoLineCount(g_nodeInfoModel), nl);
    const int clamped = om::ui::nodeInfoSnapScroll(g_nodeInfoScroll, maxScroll);
    const bool changed = clamped != g_nodeInfoScroll;
    g_nodeInfoScroll = clamped;
    if (dragging || changed) drawHome();
  } else {
    // The Nodes scroll is clamped and snapped back when the finger lifts, through the one shared
    // snap rule (EST-414); the last 60 ms of a drag may not have been drawn, so the final position
    // is always drawn here.
    g_nodeDrag = false;   // the drag is over: the refresh clamps absolutely again
    const int maxScroll = om::ui::l2().maxScroll(g_nodeShown);   // the SHOWN rows (2026-11-15)
    const int clamped = om::ui::listSnapScroll(g_nodeScroll, maxScroll);
    const bool changed = clamped != g_nodeScroll;
    g_nodeScroll = clamped;
    if (dragging || changed) drawHome();
  }
}

// ------------------------------------------------------------------ S556: Ping public hooks
bool pingPwOpen() { return g_nodePingPwKb; }

void pingPwText(char c) {
  if (!g_nodePingPwKb || c == 0) return;
  if (!om::ui::keyboardAllowsChar(om::ui::KeyboardField::RptrPassword, c)) return;
  if (g_nodePingPwLen >= om::rptr::kPasswordMax) return;
  g_nodePingPw[g_nodePingPwLen++] = c;
  g_nodePingPw[g_nodePingPwLen] = 0;
  g_nodePingPwShift.afterChar();
  drawHome();
}

void pingPwBackspace() {
  if (!g_nodePingPwKb) return;
  if (g_nodePingPwLen > 0) {
    g_nodePingPw[--g_nodePingPwLen] = 0;
    drawHome();
  }
}

void pingPwConfirm() { pingPwCommit(); }
void pingPwClose() { pingPwCancel(); }

void pumpPing() {
  if (!g_nodePingOpen) return;
  const uint32_t serial = om::rptrPingSerial();
  if (serial == g_nodePingSerial) return;
  g_nodePingSerial = serial;
  const rptr::PingResult& pr = om::rptrPingResult();
  const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(om::ui::l2(), pr);
  g_nodePingScroll = om::ui::pingSheetScrollClamp(g_nodePingScroll, g.maxScroll);
  drawHome();
}

void pingClearPasswordConfirmed(const char* name) {
  if (name == nullptr || name[0] == 0) return;
  // S556 P3-1: forget by key. The open Ping sheet's own key is exact; another name is resolved to
  // its contact once (only one key can be forgotten).
  uint8_t key[om::rptr::kPubKeyBytes] = {};
  bool haveKey = false;
  if (g_nodePingOpen && g_nodePingHasKey && strcmp(g_nodePingName, name) == 0) {
    memcpy(key, g_nodePingKey, sizeof(key));
    haveKey = true;
  } else {
    om::MeshContact c{};
    if (om::meshContactByName(name, &c) && c.has_key) {
      memcpy(key, c.pub_key, sizeof(key));
      haveKey = true;
    }
  }
  if (haveKey) om::rptrPingForgetSavedPasswordKey(key);   // same store RPTR Manage uses; no text logged
  showToast("Saved password cleared.");
  if (g_nodePingOpen && strcmp(g_nodePingName, name) == 0) pingStartAgain(nullptr);
}

}  // namespace nodes_tab
}  // namespace om
