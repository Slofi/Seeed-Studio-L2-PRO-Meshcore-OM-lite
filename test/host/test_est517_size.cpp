// EST-S517-size host test: the bigger finger UI's two promises, on the real layout functions.
//
// The ticket (Filip, 2026-11-22: "increase the UI, so it is easier to select channels, etc. Look
// through it, and enlarge the tap space on those") changed sizes, not behaviour. This file proves
// the two things a reviewer cannot see from a single screen:
//
//   1. every tap target the ticket enlarged is at least kTapMin (30 px) in both axes, EXCEPT where
//      the screen itself is smaller (the status bar is 22 px tall) or the control is a dense grid
//      whose cells would overlap (keyboard 26, emoji 22, the two bottom sheets' rows);
//   2. no two NEIGHBOURING targets overlap, and every drawn control sits inside its own tap rect
//      (press.h's rule: the pressed look can never sit where the tap would not land);
//   3. the screens that are fixed all still fit 320x240: the chat with the keyboard open (with and
//      without the reply bar), the compose row, the Settings page, the two sheets at their largest,
//      the RPTR list and page, and the map.
//
// Plain C++, the system g++, no LovyanGFX: it compiles the firmware's own headers.
#include <stdio.h>

#include "ui/chat_layout.h"
#include "ui/confirm_sheet.h"
#include "ui/layout.h"
#include "ui/map_chrome.h"
#include "ui/message_sheet.h"
#include "ui/node_menu.h"
#include "ui/rptr_layout.h"
#include "ui/settings_layout.h"
#include "ui/theme.h"

using namespace om::ui;

static int g_fail = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

// A target is a finger target: both axes at kTapMin. Every call below is a control the ticket names
// as enlarged, so a regression trips this, not a comment.
static void atLeastMinimum(const Rect& r, const char* what) {
  if (r.w < kTapMin || r.h < kTapMin) {
    printf("FAIL %s: %d x %d is under %d\n", what, r.w, r.h, kTapMin);
    ++g_fail;
  }
}

static bool insideScreen(const Rect& r) {
  return r.x >= 0 && r.y >= 0 && r.right() <= kScreenW && r.bottom() <= kScreenH;
}

static bool containsRect(const Rect& outer, const Rect& inner) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
         inner.bottom() <= outer.bottom();
}

// --- 1. the constants: ONE place, the agreed numbers --------------------------------------------
static void testConstants() {
  CHECK(kTapMin == 30);
  CHECK(kTabH == 30);
  CHECK(kRowH == 36);
  CHECK(kSelRowH == kRowH);
  // S541 exception, quoted from Filip: "the 'Manage channels' button at the bottom of the
  // dropdown is too big, taking up space to easily select a desired channel." This ONE pinned footer
  // is a slim 26 px row; kTapMin is NOT lowered for anything else.
  if (kSelManageH != 26) {
    printf("FAIL footer height: got %d, want 26 (S541 exception)\n", kSelManageH);
    ++g_fail;
  }
  CHECK(kSelManageH < kTapMin);
  CHECK(kOskKeyH == 26);           // the value Filip agreed to try
  CHECK(kAdvertH == kTapMin && kChatHeadH == kTapMin);
  CHECK(kNodesHeadH == kTapMin);
  CHECK(kComposeH == kTapMin);
  // The two bottom sheets: the largest row that still keeps the whole panel above the status bar.
  CHECK(kSheetRowH == 24);
  CHECK(kNodeSheetRowH == 21);
  CHECK(2 * kSheetPadY + kSheetHeadH + kMaxSheetRows * kSheetRowH <= kScreenH - kStatusH);
  CHECK(2 * kSheetPadY + kSheetHeadH + kMaxNodeMenuRows * kNodeSheetRowH <= kScreenH - kStatusH);
  CHECK(kActionRowH == kTapMin);   // no reader today, kept as the one action-menu value
  CHECK(kRptrHeadH == kTapMin && kRptrBannerH == kTapMin);
  CHECK(kRptrPageRowH == kRowH);
  CHECK(kComposeH == 30 && kFieldH == 20);   // drawn plate unchanged, tap band is the row
}

// --- 2. the top bar: the gear and the fault mark ------------------------------------------------
static void testStatusBar() {
  const Layout& L = l2();
  const Rect gear = L.gear();
  const Rect gt = L.gearTap();
  const Rect fault = L.radioFault();
  const Rect ft = L.radioFaultTap();
  CHECK(gt.w == kTapMin);
  CHECK(gt.h == L.status.h);   // the bar is the vertical limit: 30 would reach the search slot
  CHECK(ft.w == kTapMin && ft.h == L.status.h);
  CHECK(!gt.overlaps(ft));
  CHECK(containsRect(gt, gear) && containsRect(ft, fault));
  CHECK(insideScreen(gt) && insideScreen(ft));
  // The gear's margin must not take the Nodes header's search slot (the two are the only targets
  // in that corner).
  CHECK(!gt.overlaps(L.searchSlot()));
  CHECK(!gt.overlaps(L.listHeader()));
}

// --- 3. the Nodes screen: the header is a 30 px row, the list rows are 36 ----------------------
static void testNodes() {
  const Layout& L = l2();
  const Rect head = L.listHeader();
  const Rect body = L.listBody();
  CHECK(head.h == kTapMin);
  CHECK(body.h == L.content.h - kNodesHeadH);
  atLeastMinimum(L.searchSlot(), "nodes: the magnifier / X slot");
  CHECK(containsRect(head, L.searchSlot()));
  CHECK(L.row(0, 0).h == kRowH);
  // The list shows fewer whole rows than before (158 / 36 = 4), and the scroll still reaches all.
  CHECK(L.visibleRows() == 4 || L.visibleRows() == 5);   // 4 whole + the clipped fifth
  CHECK(L.maxScroll(30) == 30 * kRowH - body.h);
}

// --- 4. the chat: the header, the compose band, the two X's, Send, the keys ---------------------
static void testChat() {
  const Layout& L = l2();
  const ChatLayout closed = chatLayoutFor(L, false, false, false, false);
  const ChatLayout open = chatLayoutFor(L, true, false, false, false);
  const ChatLayout reply = chatLayoutFor(L, true, true, false, false);

  // The header is the selector opener and carries ADVERT: one 30 px band, the drawn key is its tap.
  CHECK(closed.head.h == kTapMin);
  atLeastMinimum(closed.head, "chat: the header (selector opener)");
  atLeastMinimum(closed.advert, "chat: the ADVERT key");

  // The compose row: its band is the tap, the drawn plate is unchanged; the share-position pin
  // key (S546 round P) takes its own kTapMin slot at the left and the field band shrinks.
  CHECK(closed.compose.h == kTapMin);
  CHECK(closed.field.h == kFieldH);
  CHECK(closed.fieldTap.h == kTapMin && closed.fieldTap.w == closed.compose.w - kSharePosKeyW);
  CHECK(containsRect(closed.fieldTap, closed.field));
  CHECK(closed.sharePos.w == kSharePosKeySize && closed.sharePos.h == kSharePosKeySize);
  atLeastMinimum(closed.sharePosTap, "chat: the share-position pin");
  CHECK(containsRect(closed.sharePosTap, closed.sharePos));
  CHECK(!closed.sharePosTap.overlaps(closed.fieldTap));
  atLeastMinimum(closed.fieldClearTap, "chat: the compose field's X");
  CHECK(containsRect(closed.fieldClearTap, closed.fieldClear));
  CHECK(!closed.fieldClearTap.overlaps(L.tabbar));
  CHECK(insideScreen(closed.compose) && closed.compose.bottom() == L.tabbar.y);

  // The keyboard line: Send and the draft's X.
  CHECK(open.osk && open.compose.empty());
  atLeastMinimum(open.sendBtnTap, "chat: the Send button");
  atLeastMinimum(open.clearBtnTap, "chat: the sheet's draft X");
  CHECK(containsRect(open.sendBtnTap, open.sendBtn));
  CHECK(containsRect(open.clearBtnTap, open.clearBtn));
  CHECK(!open.sendBtnTap.overlaps(open.clearBtnTap));
  CHECK(open.clearBtnTap.right() == open.sendBtnTap.x);   // touching, never crossing

  // The keyboard sheet and the keyboard keys: 26 px is the ticket's own value, and the outer keys
  // still reach the screen edges.
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < open.keyCount[r]; ++c) {
      CHECK(open.keys[r][c].h == kOskKeyH);
      CHECK(insideScreen(open.keys[r][c]));
      CHECK(containsRect(open.keyHit[r][c], open.keys[r][c]));
      if (c > 0) CHECK(!open.keyHit[r][c - 1].overlaps(open.keyHit[r][c]));
    }
    if (r > 0) CHECK(!open.keyHit[r - 1][0].overlaps(open.keyHit[r][0]));
  }
  CHECK(open.keys[3][0].bottom() + kOskPad == open.sheet.bottom());
  CHECK(open.sheet.bottom() == kScreenH);
  CHECK(open.sheet.y < L.tabbar.y);   // it covers the bar completely

  // The tight case: the reply bar AND the keyboard. The message band above the sheet must still
  // show one whole line: kMsgPadY above the newest line, kMsgLineH tall.
  const int linesOpen = (open.msgs.h - kMsgPadY) / kMsgLineH;
  const int linesReply = (reply.msgs.h - kMsgPadY) / kMsgLineH;
  CHECK(linesOpen >= 2);
  CHECK(linesReply >= 1);
  CHECK(reply.replyBar.bottom() + kOskDraftGap == reply.draft.y);
  CHECK(!reply.replyBar.overlaps(reply.draft));
  CHECK(reply.draft.bottom() <= reply.sheet.bottom());
  // Nothing in the fixed parts leaves the screen or crosses another band.
  CHECK(insideScreen(reply.head) && insideScreen(reply.msgs) && insideScreen(reply.sheet));
  CHECK(reply.head.bottom() <= reply.msgs.y && reply.msgs.bottom() == reply.sheet.y);
  CHECK(reply.msgs.h > 0);

  // The keyboard's own arrows: the emoji page still fits its four key rows.
  const EmojiPadLayout e = emojiPadLayout(L, open, 16, 0, 0, 40);
  CHECK(!e.area.empty() && e.area.bottom() == open.keys[3][0].bottom());
  CHECK(e.rows >= 1 && e.cols > 0);
}

// --- 5. the chat selector: 36 px rows, no overlap between them ----------------------------------
static void testSelector() {
  const Layout& L = l2();
  const ChatLayout g = chatLayoutFor(L, false, false, false, true);
  if (g.selManage.h != kSelManageH) {
    printf("FAIL footer row height: got %d, want %d\n", g.selManage.h, kSelManageH);
    ++g_fail;
  }
  CHECK(g.selManage.h < kRowH);
  CHECK(!g.selList.overlaps(g.selManage));
  CHECK(insideScreen(g.selPanel));
  CHECK(g.selList.bottom() == g.selManage.y);
  // Every row a tap can land on is one row band, and consecutive rows in the SAME section share an
  // edge, never pixels (a section label sits between the channels and the DMs).
  for (int i = 0; i < 6; ++i) {
    const SelRowLayout a = selRowLayoutFor(g.selList, 4, 2, i, 8, 3, i == 0);
    CHECK(a.row.h == kRowH);
    CHECK(a.line1Cy == a.row.y + kSelLine1Cy);
    CHECK(a.line2Cy == a.row.y + kSelLine2Cy);
    // Both two-line centres are inside the row, so a taller row centres its text.
    CHECK(a.line1Cy > a.row.y && a.line2Cy < a.row.bottom());
    const bool nextSameSection = (i < 3) || (i >= 4 && i < 5);
    if (!nextSameSection) continue;
    const SelRowLayout b = selRowLayoutFor(g.selList, 4, 2, i + 1, 8, 3, false);
    CHECK(!a.row.overlaps(b.row));
    CHECK(a.row.bottom() == b.row.y);
  }
  // The DM section starts one label below the last channel row.
  const SelRowLayout lastChannel = selRowLayoutFor(g.selList, 4, 2, 3, 0, 0, false);
  const SelRowLayout firstDm = selRowLayoutFor(g.selList, 4, 2, 4, 0, 0, false);
  CHECK(firstDm.row.y == lastChannel.row.y + kRowH + kSelSectionH);
}

// --- 6. Settings: the title rows, the steppers, the tabs, the pop-up ----------------------------
static void testSettings() {
  const SettingsLayout root = settingsLayoutFor(kScreenW, kScreenH, false);
  const SettingsLayout sub = settingsLayoutFor(kScreenW, kScreenH, true, false, true);
  CHECK(root.tabs[0].h == kTabH);
  atLeastMinimum(root.tabs[0], "settings: a tab");
  atLeastMinimum(root.backTap, "settings: Back");
  atLeastMinimum(sub.titleActionTap, "settings: the page action");
  CHECK(containsRect(root.backTap, root.backButton));
  CHECK(containsRect(sub.titleActionTap, sub.titleAction));
  CHECK(!root.backTap.overlaps(root.titleActionTap));
  CHECK(insideScreen(root.body) && insideScreen(sub.body));
  CHECK(root.body.bottom() == kScreenH && sub.body.bottom() == kScreenH);
  CHECK(root.body.h > 0 && sub.body.h > 0);

  // A stepper's two keys, the row's own height, both targets at the minimum and never meeting.
  SettingRow row;
  row.kind = SetRowKind::Stepper;
  const Rect full = settingsRowRect(sub, &row, 1, 0, 0);
  CHECK(full.h == kRowH);
  const Rect minus = settingsStepMinusTapRect(full);
  const Rect plus = settingsStepPlusTapRect(full);
  atLeastMinimum(minus, "settings: a stepper's minus");
  atLeastMinimum(plus, "settings: a stepper's plus");
  CHECK(!minus.overlaps(plus));
  CHECK(containsRect(minus, settingsStepMinusRect(full)));
  CHECK(containsRect(plus, settingsStepPlusRect(full)));
  CHECK(containsRect(full, minus) && containsRect(full, plus));

  // The confirmation pop-up's two keys (S542 X1: the neutral ui/confirm_sheet.h geometry).
  const ConfirmSheetLayout m = confirmSheetLayoutFor(kScreenW, kScreenH);
  atLeastMinimum(m.cancelTap, "confirm sheet: Cancel");
  atLeastMinimum(m.confirmTap, "confirm sheet: Confirm");
  CHECK(!m.cancelTap.overlaps(m.confirmTap));
  CHECK(containsRect(m.box, m.cancelTap) && containsRect(m.box, m.confirmTap));
  CHECK(insideScreen(m.box));

  // Tappable rows are all the finger row; the text-only rows keep their own heights.
  CHECK(settingsRowHeight(SetRowKind::Value) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Chevron) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Check) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Toggle) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Stepper) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Button) == kRowH);
  CHECK(settingsRowHeight(SetRowKind::Section) == 20);
  CHECK(settingsRowHeight(SetRowKind::Note) == 22);
}

// --- 7. the message and Nodes sheets: as large as the screen allows -----------------------------
static void testSheets() {
  const Layout& L = l2();
  const MessageSheetLayout ms = messageSheetLayout(L, kMaxSheetRows);
  CHECK(ms.rowCount == kMaxSheetRows);
  CHECK(ms.panel.y >= kStatusH);          // the whole panel is above the status bar
  CHECK(ms.panel.bottom() == kScreenH);
  for (int i = 0; i < ms.rowCount; ++i) {
    CHECK(ms.rows[i].h == kSheetRowH);
    CHECK(insideScreen(ms.rows[i]));
    if (i > 0) CHECK(!ms.rows[i - 1].overlaps(ms.rows[i]));
  }

  const NodeSheetLayout ns = nodeSheetLayout(L, kMaxNodeMenuRows);
  CHECK(ns.rowCount == kMaxNodeMenuRows);
  CHECK(ns.panel.y >= kStatusH);
  CHECK(ns.panel.bottom() == kScreenH);
  for (int i = 0; i < ns.rowCount; ++i) {
    CHECK(ns.rows[i].h == kNodeSheetRowH);
    CHECK(insideScreen(ns.rows[i]));
    if (i > 0) CHECK(!ns.rows[i - 1].overlaps(ns.rows[i]));
  }
}

// --- 8. RPTR: the list, the page, the pop-up, the map picker ------------------------------------
static void testRptr() {
  const Layout& L = l2();
  const RptrListLayout list = rptrListLayoutFor(L);
  atLeastMinimum(list.scan, "rptr: the Scan chip");
  CHECK(insideScreen(list.head) && insideScreen(list.scan));
  CHECK(containsRect(list.head, list.scan));
  CHECK(list.scan.bottom() == list.head.bottom());
  CHECK(list.list.y == list.head.bottom() && list.list.bottom() == L.tabbar.y);

  const RptrPageLayout page = rptrPageLayoutFor(L, true, true, false, true, false);
  atLeastMinimum(page.backTap, "rptr: Back");
  CHECK(containsRect(page.backTap, page.back));
  atLeastMinimum(page.refreshTap, "rptr: the card refresh");
  atLeastMinimum(page.bannerButton, "rptr: the banner button");
  CHECK(page.bannerButton.h == kRptrBannerH);
  CHECK(insideScreen(page.body) && page.body.h > 0);
  CHECK(page.body.bottom() <= page.big.y && page.big.bottom() <= L.tabbar.y);
  CHECK(page.rowsY >= page.body.y);

  // A row's keys: drawn 26 x 24, both targets at the minimum and never meeting.
  om::rptr::UiRow row;
  row.stepKeys = true;
  row.label[0] = 'x';
  const RptrRowRects rr = rptrPageRowRects(page, row, 0, page.rowsY - page.body.y);
  atLeastMinimum(rr.keyATap, "rptr: a row's minus");
  atLeastMinimum(rr.keyBTap, "rptr: a row's plus");
  CHECK(!rr.keyATap.overlaps(rr.keyBTap));
  CHECK(containsRect(rr.keyATap, rr.keyA) && containsRect(rr.keyBTap, rr.keyB));
  CHECK(containsRect(rr.body, rr.keyATap) && containsRect(rr.body, rr.keyBTap));

  // The console's two controls (28 px drawn, 30 px target).
  const RptrPageLayout con = rptrPageLayoutFor(L, false, false, false, false, true);
  atLeastMinimum(con.inputTap, "rptr: the console line");
  atLeastMinimum(con.sendTap, "rptr: the console Send");
  CHECK(!con.inputTap.overlaps(con.sendTap));
  CHECK(containsRect(con.inputTap, con.input) && containsRect(con.sendTap, con.send));
  CHECK(con.inputTap.bottom() <= L.tabbar.y);

  // S542 X2: the confirmation is THE shared confirm sheet (RPTR's own modal is gone).
  const ConfirmSheetLayout modal = confirmSheetLayoutFor(L.width, L.height);
  atLeastMinimum(modal.cancelTap, "confirm sheet: Cancel");
  atLeastMinimum(modal.confirmTap, "confirm sheet: Confirm");
  CHECK(!modal.cancelTap.overlaps(modal.confirmTap));
  CHECK(insideScreen(modal.box));

  // The map picker: its back key, the 24 px zoom pair and the two panel keys.
  const RptrMapPickLayout pick = rptrMapPickLayoutFor(L, true);
  atLeastMinimum(pick.backTap, "rptr picker: Back");
  atLeastMinimum(pick.zoomInTap, "rptr picker: zoom +");
  atLeastMinimum(pick.zoomOutTap, "rptr picker: zoom -");
  atLeastMinimum(pick.useGpsTap, "rptr picker: Use my GPS");
  atLeastMinimum(pick.applyTap, "rptr picker: Apply");
  CHECK(containsRect(pick.backTap, pick.back));
  CHECK(containsRect(pick.zoomInTap, pick.zoomIn));
  CHECK(containsRect(pick.zoomOutTap, pick.zoomOut));
  CHECK(containsRect(pick.useGpsTap, pick.useGps));
  CHECK(containsRect(pick.applyTap, pick.apply));
  CHECK(!pick.zoomInTap.overlaps(pick.zoomOutTap));     // the pair that used to be 28 px apart
  CHECK(!pick.useGpsTap.overlaps(pick.applyTap));
  CHECK(!pick.backTap.overlaps(pick.zoomInTap));
  CHECK(pick.applyTap.bottom() <= kScreenH && pick.applyTap.y >= pick.panel.y);
}

// --- 9. the map: the chip and the five edge tabs ------------------------------------------------
static void testMap() {
  const Layout& L = l2();
  for (int hidden = 0; hidden < 2; ++hidden) {
    const MapChrome c = mapChromeFor(L, false, hidden != 0);
    atLeastMinimum(c.chipTap, "map: the hide/show chip");
    CHECK(insideScreen(c.chipTap));
    CHECK(containsRect(c.chipTap, c.chip) && containsRect(c.chipTap, c.chevron));
    CHECK(!c.chipTap.overlaps(c.status));
    const Rect taps[kMapTabCount] = {c.zoomOutTap, c.zoomInTap, c.lockTap, c.tracesTap,
                                     c.namesTap};
    for (int i = 0; i < kMapTabCount; ++i) {
      CHECK(insideScreen(taps[i]));
      if (hidden) {
        // The 6 px sliver is the one target the screen does not let grow: a 30 px target there
        // would cover the ghost + / - zones and hidden zooming would be dead.
        CHECK(taps[i].w == kMapTabSliverW);
      } else {
        atLeastMinimum(taps[i], "map: an edge tab");
      }
      for (int j = i + 1; j < kMapTabCount; ++j) CHECK(!taps[i].overlaps(taps[j]));
    }
    CHECK(!c.chipTap.overlaps(taps[4]));   // the chip's target sits above the top tab
    if (!hidden) {
      // The drawn tabs still answer at their own pixels, and the tab row ends on the bar.
      CHECK(containsRect(c.namesTap, c.names));
      CHECK(c.names.h == 30);
      CHECK(c.zoomOut.bottom() == L.tabbar.y);
    }
    // The ghost zoom targets (hidden state) are kTapMin wide too, and never overlap each other.
    CHECK(c.zoomInShownTap.w == kTapMin && c.zoomOutShownTap.w == kTapMin);
    CHECK(!c.zoomInShownTap.overlaps(c.zoomOutShownTap));
  }
}

int main() {
  testConstants();
  testStatusBar();
  testNodes();
  testChat();
  testSelector();
  testSettings();
  testSheets();
  testRptr();
  testMap();
  if (g_fail) {
    printf("est517 size: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("est517 size: kTapMin targets, drawn-inside-tap, no neighbour overlap, 320x240 fit ok\n");
  return 0;
}
