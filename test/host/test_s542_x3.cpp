// SPDX-License-Identifier: MIT
// S542 round X3 host test: L2 OM Lite UI unification part 3 of 4.
//
//   1. R5: inert rows have NO hit rectangle and NO pressed target (Settings Value/Section/Warn/Note,
//      stepper middle plates, dim title action, disabled path-window footer, RPTR Act::None rows and
//      console log area, message-sheet "Heard repeats", path-window hop rows, Nodes trace/Info rows
//      via source checks).
//   2. R7: pressed rect == hit rect for the four inventory mismatches (Nodes header E017/E018, Chat
//      head vs ADVERT E034, Map hidden sliver vs chip E086, popup keys) plus the Nodes search keys
//      and the expanded Manage footer; danger controls carry the danger pressed tint.
//   3. R11: every listed control is >= kTapMin or in the documented exception list; expanded
//      rectangles never overlap a neighbour on each screen touched.
//
// The test file is plain C++ (system g++); the source half reads the firmware's own files.
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ui/chat_layout.h"
#include "ui/chat_selector.h"
#include "ui/confirm_sheet.h"
#include "ui/layout.h"
#include "ui/map_chrome.h"
#include "ui/message_sheet.h"
#include "ui/node_menu.h"
#include "ui/path_window.h"
#include "ui/press.h"
#include "ui/press_targets.h"
#include "ui/rptr_layout.h"
#include "ui/settings_actions.h"
#include "ui/settings_layout.h"
#include "ui/theme.h"

using namespace om;
using namespace om::ui;

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

static bool sameRect(const Rect& a, const Rect& b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static bool insideScreen(const Rect& r) {
  return r.x >= 0 && r.y >= 0 && r.right() <= kScreenW && r.bottom() <= kScreenH;
}

static bool containsRect(const Rect& outer, const Rect& inner) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
         inner.bottom() <= outer.bottom();
}

static std::string readFile(const char* path) {
  std::ifstream in(path);
  if (!in) {
    printf("FAIL cannot open %s\n", path);
    ++g_fail;
    return std::string();
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

static std::string codeOnly(const std::string& src) {
  std::string out;
  std::istringstream in(src);
  std::string line;
  while (std::getline(in, line)) {
    const size_t p = line.find("//");
    out += p == std::string::npos ? line : line.substr(0, p);
    out += '\n';
  }
  return out;
}

static bool contains(const std::string& hay, const char* needle) {
  return hay.find(needle) != std::string::npos;
}

static void checkNoOverlap(const char* screen, const std::vector<Rect>& rects) {
  for (size_t i = 0; i < rects.size(); ++i) {
    if (rects[i].empty() || !insideScreen(rects[i])) {
      printf("FAIL %s: rect %zu (%d,%d %dx%d) is empty/off-screen\n", screen, i, rects[i].x,
             rects[i].y, rects[i].w, rects[i].h);
      ++g_fail;
    }
    for (size_t j = i + 1; j < rects.size(); ++j) {
      if (rects[i].overlaps(rects[j])) {
        printf("FAIL %s: rect %zu (%d,%d %dx%d) overlaps rect %zu (%d,%d %dx%d)\n", screen, i,
               rects[i].x, rects[i].y, rects[i].w, rects[i].h, j, rects[j].x, rects[j].y,
               rects[j].w, rects[j].h);
        ++g_fail;
      }
    }
  }
}

// --------------------------------------------------------------------------------- 1. R5 inert rows
static void testInertSettingsRows() {
  const SetRowKind inert[] = {SetRowKind::Value, SetRowKind::Section, SetRowKind::Note,
                              SetRowKind::Warn};
  for (SetRowKind kind : inert) {
    CHECK(!settingsRowTappable(kind));
    SettingRow r;
    r.kind = kind;
    snprintf(r.label, sizeof(r.label), "inert");
    const SettingsLayout L = settingsLayoutFor(kScreenW, kScreenH, true);
    const Rect vis = settingsRowVisible(L, &r, 1, 0, 0);
    CHECK(!vis.empty());
    const PressTarget t = pressTargetForSettings(L, &r, 1, 0, vis.x + 20, vis.y + vis.h / 2);
    CHECK(!t.valid());
  }
  const SetRowKind acts[] = {SetRowKind::Chevron, SetRowKind::Check, SetRowKind::Toggle,
                             SetRowKind::Button, SetRowKind::Selector};
  for (SetRowKind kind : acts) {
    CHECK(settingsRowTappable(kind));
    SettingRow r;
    r.kind = kind;
    snprintf(r.label, sizeof(r.label), "acts");
    const SettingsLayout L = settingsLayoutFor(kScreenW, kScreenH, true);
    const Rect vis = settingsRowVisible(L, &r, 1, 0, 0);
    const PressTarget t = pressTargetForSettings(L, &r, 1, 0, vis.x + 20, vis.y + vis.h / 2);
    CHECK(t.valid() && t.kind == PressKind::Row && sameRect(t.rect, vis));
  }
  // A stepper's middle plate (value and label) is inert; only its two keys answer.
  {
    SettingRow r;
    r.kind = SetRowKind::Stepper;
    snprintf(r.label, sizeof(r.label), "TX power");
    const SettingsLayout L = settingsLayoutFor(kScreenW, kScreenH, true);
    const Rect full = settingsRowRect(L, &r, 1, 0, 0);
    const Rect vis = settingsRowVisible(L, &r, 1, 0, 0);
    const Rect value = settingsStepValueRect(full);
    CHECK(!pressTargetForSettings(L, &r, 1, 0, value.x + 4, value.y + 4).valid());
    CHECK(!pressTargetForSettings(L, &r, 1, 0, vis.x + 8, vis.y + vis.h / 2).valid());
    const Rect minusTap = settingsStepMinusTapRect(full);
    const Rect plusTap = settingsStepPlusTapRect(full);
    const PressTarget pm = pressTargetForSettings(L, &r, 1, 0, minusTap.x + 4, minusTap.y + 4);
    const PressTarget pp = pressTargetForSettings(L, &r, 1, 0, plusTap.x + 4, plusTap.y + 4);
    CHECK(pm.valid() && sameRect(pm.rect, minusTap.intersect(vis)));
    CHECK(pp.valid() && sameRect(pp.rect, plusTap.intersect(vis)));
  }
  // A dim title action is no hit rectangle and no pressed look.
  {
    const SettingsLayout L = settingsLayoutFor(kScreenW, kScreenH, true, false, true);
    const int x = L.titleAction.x + 4;
    const int y = L.titleAction.y + 4;
    CHECK(!pressTargetForSettings(L, nullptr, 0, 0, x, y, false).valid());
    const PressTarget t = pressTargetForSettings(L, nullptr, 0, 0, x, y, true);
    CHECK(t.valid() && sameRect(t.rect, L.titleActionTap));
    // The title row's Back stays its own target.
    const PressTarget b = pressTargetForSettings(L, nullptr, 0, 0, L.backButton.x + 2,
                                                 L.backButton.y + 2, false);
    CHECK(b.valid() && sameRect(b.rect, L.backTap));
  }
  // A danger Button row carries the danger pressed flag; a normal row does not.
  {
    SettingRow d;
    d.kind = SetRowKind::Button;
    d.danger = true;
    snprintf(d.label, sizeof(d.label), "Delete channel");
    const SettingsLayout L = settingsLayoutFor(kScreenW, kScreenH, true);
    const Rect vis = settingsRowVisible(L, &d, 1, 0, 0);
    const PressTarget t = pressTargetForSettings(L, &d, 1, 0, vis.x + 10, vis.y + vis.h / 2);
    CHECK(t.valid() && t.danger);
    d.danger = false;
    const PressTarget n = pressTargetForSettings(L, &d, 1, 0, vis.x + 10, vis.y + vis.h / 2);
    CHECK(n.valid() && !n.danger);
  }
}

static void testInertRptrRows() {
  const Layout& L = l2();
  const RptrPageLayout a = rptrPageLayoutFor(L, false, false, false, false, false);
  {
    // Fact / progress / info row: Act::None is inert.
    rptr::ScreenOut s{};
    s.count = 1;
    snprintf(s.rows[0].label, sizeof(s.rows[0].label), "Regions");
    snprintf(s.rows[0].value, sizeof(s.rows[0].value), "reading...");
    s.rows[0].act = rptr::Act::None;
    s.rows[0].progress = 50;
    const RptrRowRects rr = rptrPageRowRects(a, s.rows[0], 0, 0);
    const int x = rr.body.x + 20;
    const int y = rr.body.y + 10;
    const RptrHitResult hit = rptrPageHitAt(a, s, 0, x, y);
    CHECK(hit.kind == RptrHit::None && hit.row == -1);
    CHECK(!pressTargetForRptrPage(a, s, 0, x, y).valid());
  }
  {
    // An acting row (arrow) answers body and key, with the rects its hit test uses.
    rptr::ScreenOut s{};
    s.count = 1;
    snprintf(s.rows[0].label, sizeof(s.rows[0].label), "Home region");
    s.rows[0].act = rptr::Act::Pick;
    s.rows[0].arrow = true;
    const RptrRowRects rr = rptrPageRowRects(a, s.rows[0], 0, 0);
    const int bx = rr.body.x + 20;
    const int by = rr.body.y + 10;
    const RptrHitResult bh = rptrPageHitAt(a, s, 0, bx, by);
    CHECK(bh.kind == RptrHit::RowBody && bh.row == 0);
    const PressTarget bt = pressTargetForRptrPage(a, s, 0, bx, by);
    CHECK(bt.valid() && sameRect(bt.rect, rr.body.intersect(a.body)));
    const int kx = rr.keyA.x + 2;
    const int ky = rr.keyA.y + 2;
    CHECK(rptrPageHitAt(a, s, 0, kx, ky).kind == RptrHit::RowKey);
    const PressTarget kt = pressTargetForRptrPage(a, s, 0, kx, ky);
    CHECK(kt.valid() && sameRect(kt.rect, rr.keyATap.intersect(a.body)));
  }
  {
    // A stepper's middle plate is inert; its -/+ keys are targets.
    rptr::ScreenOut s{};
    s.count = 1;
    snprintf(s.rows[0].label, sizeof(s.rows[0].label), "Frequency");
    s.rows[0].act = rptr::Act::Step;
    s.rows[0].stepKeys = true;
    const RptrRowRects rr = rptrPageRowRects(a, s.rows[0], 0, 0);
    const int midX = rr.body.x + 60;
    const int midY = rr.body.y + 10;
    const RptrHitResult mh = rptrPageHitAt(a, s, 0, midX, midY);
    CHECK(mh.kind == RptrHit::None && mh.row == -1);
    CHECK(!pressTargetForRptrPage(a, s, 0, midX, midY).valid());
    CHECK(rptrPageHitAt(a, s, 0, rr.keyA.x + 2, rr.keyA.y + 2).kind == RptrHit::RowMinus);
    CHECK(rptrPageHitAt(a, s, 0, rr.keyB.x + 2, rr.keyB.y + 2).kind == RptrHit::RowPlus);
    CHECK(pressTargetForRptrPage(a, s, 0, rr.keyA.x + 2, rr.keyA.y + 2).valid());
    CHECK(pressTargetForRptrPage(a, s, 0, rr.keyB.x + 2, rr.keyB.y + 2).valid());
  }
  {
    // Console log area: no rows, no hit, no target.
    rptr::ScreenOut s{};
    s.count = 0;
    s.hasConsole = true;
    const RptrPageLayout con = rptrPageLayoutFor(L, false, false, false, false, true);
    const int x = con.body.x + 20;
    const int y = con.body.y + 10;
    CHECK(con.body.contains(x, y));
    CHECK(rptrPageHitAt(con, s, 0, x, y).kind == RptrHit::None);
    CHECK(!pressTargetForRptrPage(con, s, 0, x, y).valid());
  }
}

static void testInertMessageAndPathRows() {
  {
    // "Heard repeats" is informational: no action row, no target. Every acting row stays a target.
    CHECK(!sheetRowTappable(SheetAction::None));
    CHECK(!sheetRowTappable(SheetAction::HeardRepeats));
    for (SheetAction a : {SheetAction::Reply, SheetAction::DirectMessage, SheetAction::CopyText,
                          SheetAction::Mention, SheetAction::NodeDetails, SheetAction::ShowOnMap,
                          SheetAction::Path, SheetAction::Resend}) {
      CHECK(sheetRowTappable(a));
    }
    SheetContext own;
    own.mine = true;
    own.dm = false;
    SheetRow rows[kMaxSheetRows];
    const int n = messageSheetRows(own, rows, kMaxSheetRows);
    CHECK(n >= 3);
    int heardRow = -1;
    for (int i = 0; i < n; ++i) {
      if (rows[i].action == SheetAction::HeardRepeats) heardRow = i;
    }
    CHECK(heardRow >= 0);
    const MessageSheetLayout g = messageSheetLayout(l2(), n);
    const Rect& hr = g.rows[heardRow];
    const int hx = hr.x + 10;
    const int hy = hr.y + hr.h / 2;
    CHECK(messageSheetRowAt(g, hx, hy) == heardRow);          // geometry still knows the row
    CHECK(messageSheetActionRowAt(g, rows, n, hx, hy) == -1); // but it is not an action row
    CHECK(!pressTargetForMessageSheetRow(g, rows, n, hx, hy).valid());
    // An acting row answers with the row rect itself.
    const int ai = heardRow == 0 ? 1 : 0;
    const Rect& ar = g.rows[ai];
    CHECK(messageSheetActionRowAt(g, rows, n, ar.x + 10, ar.y + ar.h / 2) == ai);
    const PressTarget at = pressTargetForMessageSheetRow(g, rows, n, ar.x + 10, ar.y + ar.h / 2);
    CHECK(at.valid() && sameRect(at.rect, ar));
  }
  {
    // Path window: hop rows are inert, the active footer is the one target (kTapMin footerTap).
    const PathWindowLayout g = pathWindowLayout(l2(), 3);
    CHECK(g.footer.h == kSheetRowH);
    CHECK(g.footerTap.w >= kTapMin && g.footerTap.h >= kTapMin);
    CHECK(containsRect(g.panel, g.footerTap));
    CHECK(containsRect(g.footerTap, g.footer));
    const int fx = g.footerTap.x + 10;
    const int fy = g.footerTap.y + g.footerTap.h / 2;
    const PressTarget ft = pressTargetForPathWindow(g, true, fx, fy);
    CHECK(ft.valid() && ft.kind == PressKind::Row && sameRect(ft.rect, g.footerTap));
    // Disabled footer: no target.
    CHECK(!pressTargetForPathWindow(g, false, fx, fy).valid());
    // A hop row (inside the scrolling list, clear of the footerTap overlap) is never a target.
    const int hx = g.list.x + 10;
    const int hy = g.list.y + 6;
    CHECK(!g.footerTap.contains(hx, hy));
    CHECK(!pressTargetForPathWindow(g, true, hx, hy).valid());
    PathWindowModel m;
    CHECK(!pathWindowFooterEnabled(m));
    // At the maximum 6 visible hop rows the footerTap is still a kTapMin target on screen.
    const PathWindowLayout wide = pathWindowLayout(l2(), 32);
    CHECK(wide.footerTap.h >= kTapMin && insideScreen(wide.footerTap));
  }
}

// ------------------------------------------------------------------- 2. R7 rects, mismatches, danger
static void testFixedMismatches() {
  // Chat header vs ADVERT (I34): the head rect excludes the key; the two tile the row.
  {
    const ChatLayout g = chatLayoutFor(l2(), false, false, false, false);
    const Rect headHit = chatHeadHitRect(g);
    CHECK(!headHit.overlaps(g.advert));
    CHECK(headHit.x == g.head.x && headHit.y == g.head.y && headHit.h == g.head.h);
    CHECK(headHit.right() == g.advert.x);
    const int cy = g.head.y + g.head.h / 2;
    for (int x = 0; x < g.advert.x; ++x) {
      CHECK(headHit.contains(x, cy));
      CHECK(!g.advert.contains(x, cy));
    }
    for (int x = g.advert.x; x < kScreenW; ++x) {
      CHECK(!headHit.contains(x, cy));
      CHECK(g.advert.contains(x, cy) == (x < g.advert.right()));
    }
  }
  // Map hidden sliver vs chip (I35): the sliver's press rect is the sliver, the chip's is its own.
  {
    const MapChrome c = mapChromeFor(l2(), false, true);
    MapTab tabs[kMapTabCount];
    mapTabRects(c, tabs);
    for (int i = 0; i < kMapTabCount; ++i) {
      const int x = tabs[i].rect.x + 1;
      const int y = tabs[i].rect.y + 2;
      CHECK(mapHitAt(c, nullptr, 0, x, y).kind == MapHitKind::TabsToggle);
      const PressTarget t = pressTargetForMap(c, nullptr, 0, x, y);
      CHECK(t.valid() && sameRect(t.rect, tabs[i].rect));
      CHECK(!sameRect(t.rect, c.chipTap));
    }
    const int cx = c.chipTap.x + c.chipTap.w / 2;
    const int cy = c.chipTap.y + c.chipTap.h / 2;
    const PressTarget chip = pressTargetForMap(c, nullptr, 0, cx, cy);
    CHECK(chip.valid() && sameRect(chip.rect, c.chipTap));
  }
  // Popup keys: drawn 100x26, tap/pressed rects are the kTapMin taps (I36).
  {
    const ConfirmSheetLayout m = confirmSheetLayoutFor(kScreenW, kScreenH);
    const PressTarget c = pressTargetForConfirmSheet(m, m.cancel.x + 4, m.cancel.y + 4);
    const PressTarget k = pressTargetForConfirmSheet(m, m.confirm.x + 4, m.confirm.y + 4);
    CHECK(c.valid() && sameRect(c.rect, m.cancelTap));
    CHECK(k.valid() && sameRect(k.rect, m.confirmTap));
    CHECK(!pressTargetForConfirmSheet(m, 2, 2).valid());
  }
  // Selector Manage footer: drawn 26 px, hit/pressed selManageTap (30 px); list rows stop above it.
  {
    const ChatLayout g = chatLayoutFor(l2(), false, false, false, true);
    CHECK(g.selManage.h == kSelManageH);
    CHECK(g.selManageTap.h >= kTapMin && g.selManageTap.w >= kTapMin);
    CHECK(containsRect(g.selPanel, g.selManageTap));
    CHECK(containsRect(g.selManageTap, g.selManage));
    const Rect hitList = selListHitRect(g.selList, g.selManageTap);
    CHECK(hitList.bottom() <= g.selManageTap.y);
    const int mx = g.selManageTap.x + 10;
    const int my = g.selManageTap.y + 1;   // inside the 4 px expansion over the list's bottom
    SelectorModel sm;
    sm.channelCount = 4;
    sm.dmCount = 2;
    sm.chatCount = 6;
    CHECK(selectorHit(sm, g.selPanel, g.selList, g.selManageTap, mx, my).kind ==
          SelectorHitKind::Manage);
    const PressTarget mt = pressTargetForSelectorRow(g.selList, 4, 2, 0, g.selManageTap, mx, my);
    CHECK(mt.valid() && sameRect(mt.rect, g.selManageTap));
    // A row at the max scroll that would otherwise reach list.bottom() is clipped to hitList and
    // never overlaps the expanded footer.
    const int scroll = selMaxScroll(g.selList, 4, 2);
    for (int i = 0; i < 6; ++i) {
      const int top = selRowTop(g.selList, 4, 2, i, scroll);
      const Rect row{g.selList.x, (int16_t)top, g.selList.w, kSelRowH};
      const Rect clip = row.intersect(hitList);
      if (clip.empty()) continue;
      CHECK(!clip.overlaps(g.selManageTap));
      const PressTarget rt =
          pressTargetForSelectorRow(g.selList, 4, 2, scroll, g.selManageTap, clip.x + 4,
                                    clip.y + clip.h / 2);
      CHECK(rt.valid() && sameRect(rt.rect, clip));
      CHECK(!rt.rect.overlaps(g.selManageTap));
    }
  }
  // Same footer geometry in the Settings selector (there the panel reaches the screen floor).
  {
    const SettingsLayout sl = settingsLayoutFor(kScreenW, kScreenH, true, true, false);
    CHECK(sl.selManage.h == kSelManageH);
    CHECK(sl.selManageTap.h >= kTapMin && sl.selManageTap.w >= kTapMin);
    CHECK(containsRect(sl.selPanel, sl.selManageTap));
    const Rect hitList = selListHitRect(sl.selList, sl.selManageTap);
    CHECK(hitList.bottom() <= sl.selManageTap.y);
    const PressTarget mt = pressTargetForSelectorRow(sl.selList, 4, 2, 0, sl.selManageTap,
                                                     sl.selManageTap.x + 10, sl.selManageTap.y + 2);
    CHECK(mt.valid() && sameRect(mt.rect, sl.selManageTap));
  }
}

static void testDangerPressedTint() {
  CHECK(kPressedDangerTint == kBad);
  CHECK(kPressedDangerTint != kPressedTint);
  {
    const ConfirmSheetLayout m = confirmSheetLayoutFor(kScreenW, kScreenH);
    const PressTarget k = pressTargetForConfirmSheet(m, m.confirm.x + 4, m.confirm.y + 4, true);
    CHECK(k.valid() && k.danger);
    const PressTarget c = pressTargetForConfirmSheet(m, m.cancel.x + 4, m.cancel.y + 4, true);
    CHECK(c.valid() && !c.danger);   // Cancel is never a danger control
    const PressTarget kn = pressTargetForConfirmSheet(m, m.confirm.x + 4, m.confirm.y + 4, false);
    CHECK(kn.valid() && !kn.danger);
  }
  // Nodes long-press sheet: the danger row flag reaches the press target.
  {
    const NodeSheetLayout g = nodeSheetLayout(l2(), 4);
    const int x = g.rows[1].x + 10;
    const int y = g.rows[1].y + 10;
    const PressTarget d = pressTargetForNodeSheetRow(g, x, y, true);
    const PressTarget n = pressTargetForNodeSheetRow(g, x, y, false);
    CHECK(d.valid() && d.danger && n.valid() && !n.danger);
  }
  // RPTR: danger rows, the region "x" key and the red Apply button carry the flag.
  {
    rptr::ScreenOut s{};
    s.count = 3;
    snprintf(s.rows[0].label, sizeof(s.rows[0].label), "Restart repeater");
    s.rows[0].act = rptr::Act::Restart;
    s.rows[0].danger = true;
    snprintf(s.rows[1].label, sizeof(s.rows[1].label), "Regions");
    s.rows[1].act = rptr::Act::RegionToggle;
    snprintf(s.rows[1].key, sizeof(s.rows[1].key), "x");
    s.rows[1].keyDanger = true;
    snprintf(s.rows[2].label, sizeof(s.rows[2].label), "Repeat");
    s.rows[2].act = rptr::Act::Toggle;
    const RptrPageLayout a = rptrPageLayoutFor(l2(), false, false, false, false, false);
    const RptrRowRects r0 = rptrPageRowRects(a, s.rows[0], 0, 0);
    const RptrRowRects r1 = rptrPageRowRects(a, s.rows[1], 1, 0);
    const RptrRowRects r2 = rptrPageRowRects(a, s.rows[2], 2, 0);
    const PressTarget t0 = pressTargetForRptrPage(a, s, 0, r0.body.x + 10, r0.body.y + 8);
    CHECK(t0.valid() && t0.danger);
    const PressTarget t1b = pressTargetForRptrPage(a, s, 0, r1.body.x + 10, r1.body.y + 8);
    CHECK(t1b.valid() && !t1b.danger);
    const PressTarget t1k = pressTargetForRptrPage(a, s, 0, r1.keyA.x + 2, r1.keyA.y + 2);
    CHECK(t1k.valid() && t1k.danger);
    const PressTarget t2 = pressTargetForRptrPage(a, s, 0, r2.body.x + 10, r2.body.y + 8);
    CHECK(t2.valid() && !t2.danger);
    // Apply red only when applyDanger is set.
    rptr::ScreenOut ap{};
    ap.hasApply = true;
    ap.applyDanger = true;
    const RptrPageLayout a2 = rptrPageLayoutFor(l2(), false, false, true, false, false);
    const PressTarget at = pressTargetForRptrPage(a2, ap, 0, a2.apply.x + 10, a2.apply.y + 8);
    CHECK(at.valid() && at.danger);
    ap.applyDanger = false;
    const PressTarget an = pressTargetForRptrPage(a2, ap, 0, a2.apply.x + 10, a2.apply.y + 8);
    CHECK(an.valid() && !an.danger);
  }
}

// --------------------------------------------------------------------- 3. R11 tap sizes and overlaps
static void testTapSizes() {
  CHECK(kTapMin == 30);
  const Layout& L = l2();
  // Status bar: the bar is 22 px, kept and documented.
  CHECK(L.gearTap().w == kTapMin && L.gearTap().h == L.status.h);
  CHECK(L.radioFaultTap().w == kTapMin && L.radioFaultTap().h == L.status.h);
  CHECK(L.status.h == kStatusH);
  CHECK(containsRect(L.gearTap(), L.gear()));
  CHECK(containsRect(L.radioFaultTap(), L.radioFault()));

  // Message sheet stays the 24 px dense-sheet exception (7 * 30 would be 256 > 240) and fits above
  // the status bar.
  CHECK(kSheetRowH == 24);
  CHECK(2 * kSheetPadY + kSheetHeadH + kMaxSheetRows * kSheetRowH <= kScreenH - kStatusH);
  {
    const MessageSheetLayout ms = messageSheetLayout(L, kMaxSheetRows);
    for (int i = 0; i < ms.rowCount; ++i) CHECK(ms.rows[i].h == kSheetRowH);
  }

  // Nodes long-press sheet: 30 px rows for <= 6, 21 px for 7-8 (documented exception).
  for (int n = 1; n <= 6; ++n) {
    CHECK(nodeSheetRowHeight(n) == kTapMin);
    const NodeSheetLayout ns = nodeSheetLayout(L, n);
    CHECK(ns.panel.y >= 0);
    for (int i = 0; i < ns.rowCount; ++i) {
      CHECK(ns.rows[i].h == kTapMin);
      CHECK(insideScreen(ns.rows[i]));
      if (i > 0) CHECK(!ns.rows[i - 1].overlaps(ns.rows[i]));
    }
  }
  for (int n = 7; n <= 8; ++n) {
    CHECK(nodeSheetRowHeight(n) == kNodeSheetRowH);
    const NodeSheetLayout ns = nodeSheetLayout(L, n);
    CHECK(ns.panel.y >= kStatusH);
    for (int i = 0; i < ns.rowCount; ++i) CHECK(ns.rows[i].h == kNodeSheetRowH);
  }

  // Manage channels footer: drawn 26, tap 30 in both selectors.
  {
    const ChatLayout g = chatLayoutFor(L, false, false, false, true);
    CHECK(g.selManage.h == kSelManageH);
    CHECK(g.selManageTap.h >= kTapMin && g.selManageTap.w >= kTapMin);
    const SettingsLayout sl = settingsLayoutFor(kScreenW, kScreenH, true, true, false);
    CHECK(sl.selManage.h == kSelManageH);
    CHECK(sl.selManageTap.h >= kTapMin && sl.selManageTap.w >= kTapMin);
  }

  // Map markers: hit radius 15 (30 px diameter) without changing the drawn dot.
  CHECK(kMapMarkerHitR == 15);
  CHECK(kMapMarkerR == 4);
  {
    const MapChrome c = mapChromeFor(L, false, false);
    MapMarker m;
    m.x = 120;
    m.y = 120;
    m.name = "R1";
    m.type = 2;
    CHECK(mapHitAt(c, &m, 1, 120, 120).kind == MapHitKind::Marker);
    CHECK(mapHitAt(c, &m, 1, 120 + 14, 120).kind == MapHitKind::Marker);
    CHECK(mapHitAt(c, &m, 1, 120 + 15, 120).kind == MapHitKind::Marker);
    CHECK(mapHitAt(c, &m, 1, 120 + 16, 120).kind == MapHitKind::Map);
    const PressTarget t = pressTargetForMap(c, &m, 1, 120 + 3, 120 + 2);
    CHECK(t.valid() && t.kind == PressKind::Button);
    CHECK(t.rect.w == kTapMin && t.rect.h == kTapMin);
    CHECK(t.rect.x == m.x - kMapMarkerHitR && t.rect.y == m.y - kMapMarkerHitR);
  }

  // Map chrome: chip and shown tabs >= 30; hidden slivers keep 6 px width (documented exception).
  for (int hidden = 0; hidden < 2; ++hidden) {
    const MapChrome c = mapChromeFor(L, false, hidden != 0);
    CHECK(c.chipTap.w >= kTapMin && c.chipTap.h >= kTapMin);
    MapTab tabs[kMapTabCount];
    mapTabRects(c, tabs);
    const Rect taps[kMapTabCount] = {c.zoomOutTap, c.zoomInTap, c.lockTap, c.tracesTap,
                                     c.namesTap};
    for (int i = 0; i < kMapTabCount; ++i) {
      if (hidden) {
        CHECK(taps[i].w == kMapTabSliverW);
      } else {
        CHECK(taps[i].w >= kTapMin && taps[i].h >= kTapMin);
        CHECK(containsRect(taps[i], tabs[i].rect));
      }
      CHECK(insideScreen(taps[i]));
    }
    if (hidden) {
      // The ghost zoom zones remain kTapMin wide and stop at the sliver's left edge.
      CHECK(c.zoomInShownTap.w == kTapMin && c.zoomOutShownTap.w == kTapMin);
      CHECK(!c.zoomInShownTap.overlaps(tabs[0].rect) &&
            !c.zoomInShownTap.overlaps(tabs[1].rect));
      CHECK(!c.zoomOutShownTap.overlaps(tabs[0].rect) &&
            !c.zoomOutShownTap.overlaps(tabs[1].rect));
    }
  }

  // Dense-grid exception: emoji cells and keyboard keys keep their drawn size; the keyboard's outer
  // keys still reach the screen edges and the bottom row the floor.
  {
    CHECK(kEmojiCell == 22 && kEmojiRecentCell == 15 && kEmojiRailCellH == 15);
    CHECK(kOskKeyH == 26);
    const ChatLayout g = chatLayoutFor(L, true, false, false, false);
    const EmojiPadLayout e = emojiPadLayout(L, g, 16, 0, 0, 60);
    CHECK(e.recent[0].w == kEmojiRecentCell && e.recent[0].h == kEmojiRecentCell);
    CHECK(emojiCellRect(e, 0).w == kEmojiCell);
    for (int r = 0; r < 4; ++r) {
      for (int c = 0; c < g.keyCount[r]; ++c) {
        CHECK(g.keys[r][c].h == kOskKeyH);
        CHECK(containsRect(g.keyHit[r][c], g.keys[r][c]));
        if (c > 0) CHECK(!g.keyHit[r][c - 1].overlaps(g.keyHit[r][c]));
      }
      if (r > 0) CHECK(!g.keyHit[r - 1][0].overlaps(g.keyHit[r][0]));
      CHECK(g.keyHit[r][0].x == 0);
      CHECK(g.keyHit[r][g.keyCount[r] - 1].right() == L.width);
    }
    for (int c = 0; c < g.keyCount[3]; ++c) CHECK(g.keyHit[3][c].bottom() == L.height);
  }

  // Path-window footer: drawn 24, tap 30.
  {
    const PathWindowLayout g = pathWindowLayout(L, 3);
    CHECK(g.footer.h == kSheetRowH);
    CHECK(g.footerTap.h >= kTapMin && g.footerTap.w >= kTapMin);
  }
}

static void testNoNeighbourOverlap() {
  const Layout& L = l2();
  // Chat closed.
  {
    const ChatLayout g = chatLayoutFor(L, false, false, false, false);
    std::vector<Rect> v;
    for (int i = 0; i < kTabCount; ++i) v.push_back(L.tab((Tab)i));
    v.push_back(L.gearTap());
    v.push_back(L.radioFaultTap());
    v.push_back(chatHeadHitRect(g));
    v.push_back(g.advert);
    v.push_back(g.fieldTap);
    checkNoOverlap("chat closed", v);
  }
  // Chat keyboard open (draft, Send, X and every key; no dead 2 px overlap).
  {
    const ChatLayout g = chatLayoutFor(L, true, false, false, false);
    std::vector<Rect> v = {chatHeadHitRect(g), g.advert, g.draft, g.sendBtnTap, g.clearBtnTap};
    for (int r = 0; r < 4; ++r) {
      for (int c = 0; c < g.keyCount[r]; ++c) v.push_back(g.keyHit[r][c]);
    }
    checkNoOverlap("chat keyboard", v);
  }
  // Chat selector: clipped list rows and the expanded Manage footer.
  {
    const ChatLayout g = chatLayoutFor(L, false, false, false, true);
    const Rect hitList = selListHitRect(g.selList, g.selManageTap);
    std::vector<Rect> v = {g.selManageTap};
    for (int i = 0; i < 6; ++i) {
      const int top = selRowTop(g.selList, 4, 2, i, 0);
      const Rect row{g.selList.x, (int16_t)top, g.selList.w, kSelRowH};
      const Rect clip = row.intersect(hitList);
      if (!clip.empty()) v.push_back(clip);
    }
    checkNoOverlap("chat selector", v);
  }
  // Settings selector: same rows/footer.
  {
    const SettingsLayout sl = settingsLayoutFor(kScreenW, kScreenH, true, true, false);
    const Rect hitList = selListHitRect(sl.selList, sl.selManageTap);
    std::vector<Rect> v = {sl.selManageTap};
    for (int i = 0; i < 6; ++i) {
      const int top = selRowTop(sl.selList, 4, 2, i, 0);
      const Rect row{sl.selList.x, (int16_t)top, sl.selList.w, kSelRowH};
      const Rect clip = row.intersect(hitList);
      if (!clip.empty()) v.push_back(clip);
    }
    checkNoOverlap("settings selector", v);
  }
  // Settings page: Back, title action, acting row slices and stepper keys.
  {
    SettingRow rows[8];
    rows[0].kind = SetRowKind::Chevron;
    rows[1].kind = SetRowKind::Stepper;
    rows[2].kind = SetRowKind::Button;
    rows[2].danger = true;
    rows[3].kind = SetRowKind::Value;
    rows[4].kind = SetRowKind::Section;
    rows[5].kind = SetRowKind::Check;
    rows[6].kind = SetRowKind::Toggle;
    rows[7].kind = SetRowKind::Note;
    for (int i = 0; i < 8; ++i) snprintf(rows[i].label, sizeof(rows[i].label), "row %d", i);
    const SettingsLayout sl = settingsLayoutFor(kScreenW, kScreenH, true, false, true);
    std::vector<Rect> v = {sl.backTap, sl.titleActionTap};
    for (int i = 0; i < 8; ++i) {
      const Rect vis = settingsRowVisible(sl, rows, 8, i, 0);
      if (vis.empty()) continue;
      if (rows[i].kind == SetRowKind::Stepper) {
        const Rect full = settingsRowRect(sl, rows, 8, i, 0);
        const Rect a = settingsStepMinusTapRect(full).intersect(vis);
        const Rect b = settingsStepPlusTapRect(full).intersect(vis);
        if (!a.empty()) v.push_back(a);
        if (!b.empty()) v.push_back(b);
      } else if (settingsRowTappable(rows[i].kind)) {
        v.push_back(vis);
      }
    }
    checkNoOverlap("settings page", v);
  }
  // Nodes list: tabs, gear/fault, the whole header row and the visible list rows.
  {
    std::vector<Rect> v;
    for (int i = 0; i < kTabCount; ++i) v.push_back(L.tab((Tab)i));
    v.push_back(L.gearTap());
    v.push_back(L.radioFaultTap());
    v.push_back(L.listHeader());
    for (int i = 0; i < 8; ++i) {
      const Rect vis = L.rowVisible(i, 0);
      if (!vis.empty()) v.push_back(vis);
    }
    checkNoOverlap("nodes list", v);
  }
  // Nodes sheet (<= 6 rows, the grown 30 px case): rows tile without overlap.
  {
    const NodeSheetLayout ns = nodeSheetLayout(L, 6);
    std::vector<Rect> v;
    for (int i = 0; i < ns.rowCount; ++i) v.push_back(ns.rows[i]);
    checkNoOverlap("nodes sheet", v);
  }
  // RPTR page: tappable row bands and the stepper keys.
  {
    rptr::ScreenOut s{};
    s.count = 3;
    snprintf(s.rows[0].label, sizeof(s.rows[0].label), "Name");
    s.rows[0].act = rptr::Act::Open;
    snprintf(s.rows[1].label, sizeof(s.rows[1].label), "Frequency");
    s.rows[1].act = rptr::Act::Step;
    s.rows[1].stepKeys = true;
    snprintf(s.rows[2].label, sizeof(s.rows[2].label), "Repeat");
    s.rows[2].act = rptr::Act::Toggle;
    const RptrPageLayout a = rptrPageLayoutFor(L, false, false, false, false, false);
    std::vector<Rect> bands = {rptrPageRowRects(a, s.rows[0], 0, 0).body.intersect(a.body),
                               rptrPageRowRects(a, s.rows[2], 2, 0).body.intersect(a.body)};
    checkNoOverlap("rptr row bands", bands);
    const RptrRowRects sr = rptrPageRowRects(a, s.rows[1], 1, 0);
    std::vector<Rect> keys = {sr.keyATap.intersect(a.body), sr.keyBTap.intersect(a.body)};
    checkNoOverlap("rptr stepper keys", keys);
    for (const Rect& k : keys) {
      CHECK(!k.overlaps(bands[0]));
      CHECK(!k.overlaps(bands[1]));
    }
  }
  // Map shown: chip, five tab targets, pinned-path close and one clear marker box (the existing
  // est517 neighbour set; the callout's own full-width panel is not part of the X3 expansion).
  {
    const MapChrome c = mapChromeFor(L, true, false, true);
    std::vector<Rect> v = {c.chipTap, c.zoomOutTap, c.zoomInTap, c.lockTap,
                           c.tracesTap, c.namesTap, c.pathCloseTap};
    MapMarker m;
    m.x = 100;
    m.y = 120;
    v.push_back(Rect{(int16_t)(m.x - kMapMarkerHitR), (int16_t)(m.y - kMapMarkerHitR),
                     (int16_t)(2 * kMapMarkerHitR), (int16_t)(2 * kMapMarkerHitR)});
    checkNoOverlap("map shown", v);
  }
  // Map hidden: chip, five slivers and the two ghost zoom zones (all disjoint now).
  {
    const MapChrome c = mapChromeFor(L, false, true);
    MapTab tabs[kMapTabCount];
    mapTabRects(c, tabs);
    std::vector<Rect> v = {c.chipTap, c.zoomInShownTap, c.zoomOutShownTap};
    for (int i = 0; i < kMapTabCount; ++i) v.push_back(tabs[i].rect);
    checkNoOverlap("map hidden", v);
  }
  // RPTR console controls.
  {
    const RptrPageLayout con = rptrPageLayoutFor(L, false, false, false, false, true);
    std::vector<Rect> v = {con.inputTap, con.sendTap};
    checkNoOverlap("rptr console", v);
  }
  // The confirm sheet's two keys.
  {
    const ConfirmSheetLayout m = confirmSheetLayoutFor(kScreenW, kScreenH);
    std::vector<Rect> v = {m.cancelTap, m.confirmTap};
    checkNoOverlap("confirm sheet", v);
  }
}

// ------------------------------------------------------------------------------- 4. source wiring
static void testSourceChecks() {
  const std::string themeRaw = readFile("../../src/ui/theme.h");
  const std::string theme = codeOnly(themeRaw);
  CHECK(contains(theme, "constexpr uint16_t kPressedDangerTint = kBad;"));
  // The one consolidated exception list lives beside kTapMin.
  CHECK(contains(themeRaw, "the ONE place the tap-target exceptions are documented"));
  CHECK(contains(themeRaw, "status gear and radio-fault mark"));
  CHECK(contains(themeRaw, "map hidden tab slivers"));
  CHECK(contains(themeRaw, "message sheet action rows"));
  CHECK(contains(themeRaw, "Nodes long-press sheet rows above six"));
  CHECK(contains(themeRaw, "dense-grid exception"));
  {
    size_t n = 0;
    for (size_t pos = themeRaw.find("dense-grid exception"); pos != std::string::npos;
         pos = themeRaw.find("dense-grid exception", pos + 1)) {
      ++n;
    }
    CHECK(n == 1);
  }

  const std::string pressCpp = codeOnly(readFile("../../src/ui/press_feedback.cpp"));
  CHECK(contains(pressCpp, "t.danger ? kPressedDangerTint : kPressedTint"));

  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  CHECK(contains(mainSrc, "pressTargetForConfirmSheet("));
  CHECK(contains(mainSrc, "confirmIsDangerous(g_ask.kind, g_ask.on)"));
  CHECK(contains(mainSrc, "sl.selManageTap"));
  CHECK(contains(mainSrc, "pressTargetForSettings(sl, v.rows, v.rowCount, v.scroll, x, y, v.titleActionOn)"));

  const std::string chat = codeOnly(readFile("../../src/ui/screen_chat.cpp"));
  CHECK(contains(chat, "chatHeadHitRect(g)"));
  CHECK(contains(chat, "messageSheetActionRowAt(m, rows, n, x, y)"));
  CHECK(contains(chat, "pressTargetForMessageSheetRow(m, rows, n, x, y)"));
  CHECK(contains(chat, "pressTargetForPathWindow(pw, false, x, y)"));
  CHECK(contains(chat, "pressTargetForPathWindow(pw, true, x, y)"));
  CHECK(contains(chat, "g.selManageTap"));

  const std::string nodes = codeOnly(readFile("../../src/screens/nodes_tab.cpp"));
  CHECK(contains(nodes, "t.rect = L.listHeader();"));
  CHECK(contains(nodes, "t.rect = g.keyHit[k.row][k.col];"));
  CHECK(contains(nodes, "t.danger = sheet.menu != nullptr"));
  CHECK(!contains(nodes, "t.rect = L.searchSlot();"));
  // Nodes Info body rows are inert: the only target on that page is the back header.
  CHECK(contains(nodes, "t.rect = om::ui::nodeInfoBackRect();"));

  const std::string settings = codeOnly(readFile("../../src/ui/screen_settings.cpp"));
  CHECK(contains(settings, "if (v.titleAction[0] == 0 || !v.titleActionOn) return false;"));
  CHECK(contains(settings, "settingsRowTappable(v.rows[i].kind)"));
  CHECK(contains(settings, "L.selManageTap"));

  const std::string rptrLayout = codeOnly(readFile("../../src/ui/rptr_layout.cpp"));
  CHECK(contains(rptrLayout, "if (!rptr::tappable(row.act)) return out;"));
  CHECK(contains(rptrLayout, "if (row.stepKeys) {"));
  CHECK(contains(rptrLayout, "else out.row = -1;"));

  const std::string rptrTab = codeOnly(readFile("../../src/screens/rptr_tab.cpp"));
  CHECK(contains(rptrTab, "if (!om::rptr::tappable(row.act)) return true;"));
  CHECK(contains(rptrTab, "if (row.stepKeys && hit.kind == om::ui::RptrHit::RowBody) return true;"));
  CHECK(contains(rptrTab, "if (dir == 0) break;"));

  const std::string nodesScreen = codeOnly(readFile("../../src/ui/screen_nodes.cpp"));
  CHECK(contains(nodesScreen, "if (view.trace != nullptr) return -1;"));

  const std::string pathCpp = codeOnly(readFile("../../src/ui/path_window.cpp"));
  CHECK(contains(pathCpp, "g.footerTap = tapRectAround(g.footer, g.panel);"));

  const std::string nodeMenuCpp = codeOnly(readFile("../../src/ui/node_menu.cpp"));
  CHECK(contains(nodeMenuCpp, "const int16_t rowH = nodeSheetRowHeight(rowCount);"));

  const std::string mapCpp = codeOnly(readFile("../../src/ui/map_chrome.cpp"));
  CHECK(contains(mapCpp, "const Rect ghostBounds{0, 0, (int16_t)(w - kMapTabSliverW), (int16_t)L.height};"));
}

int main() {
  testInertSettingsRows();
  testInertRptrRows();
  testInertMessageAndPathRows();
  testFixedMismatches();
  testDangerPressedTint();
  testTapSizes();
  testNoNeighbourOverlap();
  testSourceChecks();
  if (g_fail != 0) {
    printf("test_s542_x3: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s542_x3: inert rows, pressed==hit mismatches, danger pressed tint, kTapMin targets, "
         "no neighbour overlap: all checks passed\n");
  return 0;
}
