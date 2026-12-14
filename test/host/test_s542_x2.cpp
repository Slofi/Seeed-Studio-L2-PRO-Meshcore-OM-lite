// SPDX-License-Identifier: MIT
// S542 round X2 host test: the RPTR tab moves onto THE one confirmation pop-up (M2 is gone).
//
// C++ (pure, system g++):
//   1. every RPTR change kind has the right verb, colour and question in THE shared sheet
//      (Restart red, Remove region red, Set clock gold, Forget password red, Apply gold/red,
//      Path hash gold);
//   2. the Apply rule for every draft page (only Radio and Repeat OFF are red), including the
//      longest <page> changes to <repeater> wording (no truncation);
//   3. R12 danger colouring in the row model: Restart row, Forget password row, region "x" key,
//      and the Apply button for Radio / Repeat OFF;
//   4. Nodes Reset path is a gold Reset question (not destructive).
// Source checks (the shell and rptr_tab.cpp cannot be compiled on the host):
//   5. M2 is really gone: no RptrModalLayout / rptrModalLayoutFor / RptrModalHit / drawModal /
//      pressTargetForModalKey / g_rptrAsk / modal view state anywhere in src/;
//   6. RPTR reaches the one sheet through its Host: askConfirm + the confirmed callback installed
//      by begin(); main's applyConfirmed routes every RPTR kind through it and Reset path to Nodes;
//   7. every RPTR change action asks for the right kind (Apply hit + row Apply + picker Apply,
//      Restart, Remove region, Set clock, Forget password, Path hash);
//   8. sending actions (Advert now, Discover, Scan, Login, Console send) never open the sheet;
//   9. one feedback: a page result line does not also toast (I20) and the confirmed handler never
//      toasts;
//  10. the danger "x" key and the danger-row drawing are wired, not just modelled.
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "rptr_page.h"
#include "ui/confirm_sheet.h"
#include "ui/node_menu.h"

using namespace om::ui;
using namespace om::rptr;

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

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

static bool contains(const std::string& hay, const char* needle) {
  return hay.find(needle) != std::string::npos;
}

static std::string stripComment(const std::string& line) {
  const size_t p = line.find("//");
  return p == std::string::npos ? line : line.substr(0, p);
}

static std::string codeOnly(const std::string& src) {
  std::string out;
  std::istringstream in(src);
  std::string line;
  while (std::getline(in, line)) {
    out += stripComment(line);
    out += '\n';
  }
  return out;
}

static std::string block(const std::string& src, const char* start, const char* end) {
  const size_t a = src.find(start);
  if (a == std::string::npos) return std::string();
  const size_t b = src.find(end, a + strlen(start));
  if (b == std::string::npos) return src.substr(a);
  return src.substr(a, b - a);
}

// ------------------------------------------------------------------------------------ 1. kinds
struct KindCase {
  ConfirmKind kind;
  const char* value;
  const char* question;
  const char* verb;
  bool danger;
};

static void testRptrConfirmKinds() {
  const KindCase cases[] = {
      {ConfirmKind::RptrRestart, "Argus",
       "Restart Argus? It will be unreachable for a few seconds.", "Restart", true},
      {ConfirmKind::RptrRemoveRegion, "si",
       "Remove region si? Floods will no longer repeat there.", "Remove", true},
      {ConfirmKind::RptrSetClock,
       "Set the repeater's clock from not set to 10.11.2026 20:00?",
       "Set the repeater's clock from not set to 10.11.2026 20:00?", "Set clock", false},
      {ConfirmKind::RptrForgetPassword, "Argus",
       "Forget the saved password for Argus?", "Forget", true},
      {ConfirmKind::RptrApply, "Name changes to Argus", "Apply Name changes to Argus?", "Apply",
       false},
      {ConfirmKind::RptrApplyDanger, "Radio changes to Argus", "Apply Radio changes to Argus?",
       "Apply", true},
      {ConfirmKind::RptrPathHash, "3B", "Change path hash to 3B?", "Apply", false},
  };
  for (const KindCase& c : cases) {
    ConfirmAsk ask;
    CHECK(ask.begin(c.kind, 0, c.value));
    CHECK(ask.open);
    CHECK(strcmp(ask.text, c.question) == 0);
    CHECK(strcmp(confirmVerbFor(ask.kind, ask.on), c.verb) == 0);
    CHECK(confirmIsDangerous(ask.kind, ask.on) == c.danger);
    if (strcmp(ask.text, c.question) != 0) {
      printf("  got question: \"%s\"\n  want:         \"%s\"\n", ask.text, c.question);
    }
  }
  // Cancel / Outside / Confirm once in the shared state machine.
  ConfirmAsk ask;
  CHECK(ask.begin(ConfirmKind::RptrForgetPassword, 0, "Argus"));
  CHECK(ask.answer(ConfirmSheetHit::Cancel) == ConfirmKind::None);
  CHECK(!ask.open);
}

// -------------------------------------------------------------------------- 2. the Apply rule
static void testApplyRuleTable() {
  Facts facts;
  Draft d;
  RegionList regions;
  regionsParse("*\nsi F\nlj F", &regions);
  d.reset(facts, regions, "*", "");

  struct PageCase {
    Page page;
    bool danger;
  };
  const PageCase pages[] = {
      {Page::Name, false},        {Page::Position, false}, {Page::Radio, true},
      {Page::Tx, false},          {Page::Repeat, false},   {Page::Regions, false},
      {Page::AddRegion, false},   {Page::HomePicker, false}, {Page::DefaultPicker, false},
      {Page::Advertising, false}, {Page::More, false},
  };
  for (const PageCase& pc : pages) {
    if (pc.page == Page::Repeat) continue;   // both directions below
    CHECK(applyIsDangerous(pc.page, d) == pc.danger);
    char value[80];
    applyConfirmValue(pc.page, "Argus", value, sizeof(value));
    char want[120];
    snprintf(want, sizeof(want), "%s changes to Argus", pageName(pc.page));
    CHECK(strcmp(value, want) == 0);
    ConfirmAsk ask;
    const ConfirmKind kind =
        applyIsDangerous(pc.page, d) ? ConfirmKind::RptrApplyDanger : ConfirmKind::RptrApply;
    CHECK(ask.begin(kind, (int)pc.page, value));
    char wantQ[160];
    snprintf(wantQ, sizeof(wantQ), "Apply %s?", want);
    CHECK(strcmp(ask.text, wantQ) == 0);
    CHECK(strcmp(confirmVerbFor(ask.kind, ask.on), "Apply") == 0);
    CHECK(confirmIsDangerous(ask.kind, ask.on) == pc.danger);
  }

  // Repeat OFF is red, Repeat ON is gold.
  d.v.repeat = false;
  CHECK(applyIsDangerous(Page::Repeat, d));
  d.v.repeat = true;
  CHECK(!applyIsDangerous(Page::Repeat, d));

  // The longest real wording (Default scope + a 31-char repeater name) fits the sheet's value cap
  // and is not truncated by ConfirmAsk::begin.
  const char* longName = "ABCDEFGHIJKLMNOPQRSTUVWXYZ12345";
  CHECK(strlen(longName) == 31);
  char value[80];
  applyConfirmValue(Page::DefaultPicker, longName, value, sizeof(value));
  ConfirmAsk ask;
  CHECK(ask.begin(ConfirmKind::RptrApply, (int)Page::DefaultPicker, value));
  char want[160];
  snprintf(want, sizeof(want), "Apply Default scope changes to %s?", longName);
  CHECK(strcmp(ask.text, want) == 0);
}

// ------------------------------------------------------------------------ 3. danger colouring
static void testRowsDangerColours() {
  Facts facts;
  Draft d;
  RegionList regions;
  regionsParse("*\nsi F\nlj F", &regions);
  d.reset(facts, regions, "*", "");

  ScreenIn in;
  in.page = Page::Repeater;
  in.remembered = true;
  in.loggedIn = false;
  ScreenOut s;
  buildScreen(in, &s);
  const UiRow* forget = nullptr;
  for (int i = 0; i < s.count; ++i) {
    if (strcmp(s.rows[i].label, "Forget password") == 0) forget = &s.rows[i];
  }
  CHECK(forget != nullptr && forget->act == Act::Forget && forget->danger);

  in.loggedIn = true;
  in.facts = &facts;
  in.draft = &d;
  in.regions = &regions;
  buildScreen(in, &s);
  bool restartDanger = false;
  for (int i = 0; i < s.count; ++i) {
    if (s.rows[i].act == Act::Restart) restartDanger = s.rows[i].danger;
  }
  CHECK(restartDanger);

  // Regions page: the wildcard row has no remove key, every named row's "x" is danger coloured.
  in.page = Page::Regions;
  buildScreen(in, &s);
  CHECK(s.count >= 2);
  CHECK(s.rows[0].key[0] == 0 && !s.rows[0].keyDanger);
  CHECK(s.rows[1].key[0] == 'x' && s.rows[1].keyDanger);
  CHECK(s.rows[2].key[0] == 'x' && s.rows[2].keyDanger);
  CHECK(!s.rows[1].danger);   // the row stays normal; only the key is red

  // Radio Apply is red; Repeat Apply is red only while the draft turns Repeat off.
  in.page = Page::Radio;
  d.v.radio.freq_khz = 869525;
  d.v.radio.sf = 9;
  buildScreen(in, &s);
  CHECK(s.hasApply && s.applyDanger);

  in.page = Page::Repeat;
  facts.repeat = true;
  d.v.repeat = false;   // turning Repeat OFF: dirty + danger red
  buildScreen(in, &s);
  CHECK(s.hasApply && s.applyDanger);
  facts.repeat = false;
  d.v.repeat = true;    // turning Repeat ON: dirty + normal gold
  buildScreen(in, &s);
  CHECK(s.hasApply && !s.applyDanger);

  // A normal draft page's Apply is gold (not danger red).
  in.page = Page::Name;
  snprintf(d.name, sizeof(d.name), "new-name");
  buildScreen(in, &s);
  CHECK(s.hasApply && !s.applyDanger);
}

// ---------------------------------------------------------------------------- 4. Nodes Reset path
static void testResetPathKind() {
  ConfirmAsk reset;
  CHECK(reset.begin(ConfirmKind::ResetPath, 0, "Ann"));
  CHECK(strcmp(reset.text, "Reset the path to Ann?") == 0);
  CHECK(strcmp(confirmVerbFor(reset.kind, reset.on), "Reset") == 0);
  CHECK(!confirmIsDangerous(reset.kind, reset.on));

  // The Reset path row itself is not destructive red.
  NodeMenuContext c;
  c.advType = kAdvChat;
  c.hasKey = true;
  c.pathKnown = true;
  NodeMenuRow rows[kMaxNodeMenuRows];
  const int n = nodeMenuRows(c, rows, kMaxNodeMenuRows);
  bool found = false;
  for (int i = 0; i < n; ++i) {
    if (rows[i].action == NodeAction::ResetPath) {
      found = true;
      CHECK(!rows[i].danger);
      CHECK(strcmp(rows[i].label, "Reset path") == 0);
    }
  }
  CHECK(found);
}

// ------------------------------------------------------------------------------ source checks
static std::string concatSrc() {
  const char* files[] = {
      "../../src/main.cpp",
      "../../src/rptr_page.cpp",
      "../../src/rptr_page.h",
      "../../src/screens/rptr_tab.cpp",
      "../../src/screens/rptr_tab.h",
      "../../src/screens/nodes_tab.cpp",
      "../../src/ui/confirm_sheet.h",
      "../../src/ui/confirm_sheet.cpp",
      "../../src/ui/screen_rptr.cpp",
      "../../src/ui/screen_rptr.h",
      "../../src/ui/rptr_layout.cpp",
      "../../src/ui/rptr_layout.h",
      "../../src/ui/press_targets.h",
      "../../src/ui/keys.cpp",
  };
  std::string all;
  for (const char* f : files) {
    all += readFile(f);
    all += "\n";
  }
  return all;
}

static void testNoM2Left() {
  const std::string all = concatSrc();
  const char* gone[] = {
      "RptrModalLayout", "rptrModalLayoutFor", "RptrModalHit", "rptrModalHitAt",
      "drawModal", "pressTargetForModalKey", "g_rptrAsk", "g_rptrAskOpen", "modalText",
      "modalVerb", "modalWhat", "om::rptr::ConfirmAsk", "confirmForApply",
      "confirmRestart", "confirmRemoveRegion", "confirmClock",
  };
  for (const char* sym : gone) {
    if (contains(all, sym)) {
      printf("FAIL M2 symbol still in src: %s\n", sym);
      ++g_fail;
    }
  }
}

static void testHostWiring() {
  const std::string rptrH = codeOnly(readFile("../../src/screens/rptr_tab.h"));
  CHECK(contains(rptrH, "void (*askConfirm)(ui::ConfirmKind, int, const char*, bool)"));
  CHECK(contains(rptrH, "void (*confirmed)(ui::ConfirmKind, int, bool, const char*)"));
  CHECK(contains(rptrH, "void begin(Host& host);"));
  CHECK(!contains(rptrH, "modalOpen"));

  const std::string rptr = codeOnly(readFile("../../src/screens/rptr_tab.cpp"));
  CHECK(contains(rptr, "s_host.askConfirm(kind, arg, value, on)"));
  CHECK(contains(rptr, "host.confirmed = &rptrConfirmApplied"));

  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  CHECK(contains(mainSrc, "rptrHost.askConfirm = askChange;"));
  CHECK(contains(mainSrc, "om::rptr_tab::begin(rptrHost);"));
  CHECK(contains(mainSrc, "g_rptrHost = rptrHost;"));
  const std::string apply = block(
      mainSrc,
      "static void applyConfirmed(om::ui::ConfirmKind kind, int arg, bool on, const char* value) {",
      "\n}\n");
  CHECK(!apply.empty());
  for (const char* kind :
       {"RptrRestart", "RptrRemoveRegion", "RptrSetClock", "RptrForgetPassword", "RptrApply",
        "RptrApplyDanger", "RptrPathHash"}) {
    const std::string cs = std::string("case om::ui::ConfirmKind::") + kind + ":";
    CHECK(contains(apply, cs.c_str()));
  }
  CHECK(contains(apply, "g_rptrHost.confirmed(kind, arg, on, value)"));
  CHECK(contains(apply, "case om::ui::ConfirmKind::ResetPath:"));
  CHECK(contains(apply, "om::nodes_tab::resetPathConfirmed(value)"));
}

static void testRptrActionsAsk() {
  const std::string rptr = codeOnly(readFile("../../src/screens/rptr_tab.cpp"));

  // The Apply helpers choose gold vs dangerous and quote the page + repeater.
  const std::string askApply =
      block(rptr, "static void rptrAskApply(om::rptr::Page page)", "\n}");
  CHECK(contains(askApply, "om::rptr::applyConfirmValue(page, g_rptrNode"));
  CHECK(contains(askApply, "om::rptr::applyIsDangerous(page, g_rptrDraft)"));
  CHECK(contains(askApply, "ui::ConfirmKind::RptrApply"));
  CHECK(contains(askApply, "ui::ConfirmKind::RptrApplyDanger"));
  CHECK(contains(askApply, "s_host.askConfirm") || contains(rptr, "rptrAsk(danger"));

  // Restart, Remove region, Set clock, Forget password, Path hash helpers.
  CHECK(contains(block(rptr, "static void rptrAskRestart()", "\n}"),
                 "ui::ConfirmKind::RptrRestart"));
  CHECK(contains(block(rptr, "static void rptrAskForgetPassword()", "\n}"),
                 "ui::ConfirmKind::RptrForgetPassword"));
  CHECK(contains(block(rptr, "static void rptrAskPathHash(", "\n}"),
                 "ui::ConfirmKind::RptrPathHash"));
  CHECK(contains(block(rptr, "static void rptrRemoveRegion(", "\n}"),
                 "ui::ConfirmKind::RptrRemoveRegion"));
  const std::string clockPressed = block(rptr, "static void rptrClockPressed()", "\n}\n");
  CHECK(contains(clockPressed, "clockJumpText("));
  CHECK(contains(clockPressed, "ui::ConfirmKind::RptrSetClock"));

  // Every RPTR change action goes through the ask helpers (and never applies at the tap).
  const std::string restartCase = block(rptr, "case om::rptr::Act::Restart:", "case om::rptr::Act::Apply:");
  CHECK(contains(restartCase, "rptrAskRestart();"));
  CHECK(!contains(restartCase, "rptrQueue("));
  const std::string applyRow = block(rptr, "case om::rptr::Act::Apply:", "case om::rptr::Act::Toggle:");
  CHECK(contains(applyRow, "rptrAskApply(g_rptrPage);"));
  CHECK(!contains(applyRow, "rptrApplyNow("));
  const std::string applyHit = block(rptr, "case om::ui::RptrHit::Apply:", "case om::ui::RptrHit::BigButton:");
  CHECK(contains(applyHit, "rptrAskApply(g_rptrPage);"));
  CHECK(!contains(applyHit, "rptrApplyNow("));
  const std::string removeCase =
      block(rptr, "case om::rptr::Act::RegionToggle:", "case om::rptr::Act::Discover:");
  CHECK(contains(removeCase, "rptrRemoveRegion("));
  const std::string forgetTap = block(rptr, "if (row.act == om::rptr::Act::Forget) {", "int dir = 0;");
  CHECK(contains(forgetTap, "rptrAskForgetPassword();"));
  CHECK(!contains(forgetTap, "om::rptrForget("));
  CHECK(contains(forgetTap, "rptrAskForgetPassword"));
  const std::string pathHashTap = block(rptr, "row.index == 11", "} else if (g_rptrPage == om::rptr::Page::AddRegion)");
  CHECK(contains(pathHashTap, "rptrAskPathHash("));
  CHECK(!contains(pathHashTap, "g_rptrDraft.v.pathHash ="));
  const std::string pickerApply =
      block(rptr, "case om::ui::RptrMapPickHit::Apply:", "case om::ui::RptrMapPickHit::Map:");
  CHECK(contains(pickerApply, "rptrAskApply(om::rptr::Page::Position);"));
  CHECK(!contains(pickerApply, "rptrApplyNow("));

  // The confirmed callback really runs every action (and the picker closes only on Confirm).
  const std::string confirmed =
      block(rptr, "static void rptrConfirmApplied(", "static void rptrSendConsole()");
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrRestart:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrRemoveRegion:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrSetClock:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrForgetPassword:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrApply:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrApplyDanger:"));
  CHECK(contains(confirmed, "case ui::ConfirmKind::RptrPathHash:"));
  CHECK(contains(confirmed, "g_rptrMapPick = false;"));
  CHECK(contains(confirmed, "om::rptrForget(g_rptrNode);"));
  CHECK(contains(confirmed, "om::rptr::kCliReboot"));
}

static void testSendingActionsDoNotAsk() {
  const std::string rptr = codeOnly(readFile("../../src/screens/rptr_tab.cpp"));
  struct Case {
    const char* name;
    const char* start;
    const char* end;
  };
  const Case sending[] = {
      {"Advert now", "case om::rptr::Act::AdvertNow:", "case om::rptr::Act::MapPick:"},
      {"Discover", "case om::rptr::Act::Discover:", "case om::rptr::Act::AdvertNow:"},
      {"Scan", "case om::ui::RptrHit::Scan:", "case om::ui::RptrHit::ListRow:"},
      {"Login (big button)", "case om::ui::RptrHit::BigButton:", "case om::ui::RptrHit::Input:"},
      {"Console Send", "case om::ui::RptrHit::Send:", "case om::ui::RptrHit::RowBody:"},
      {"Console free send", "static void rptrSendConsole()", "static om::rptr::Page rptrReadPage"},
      {"Password login", "static void rptrLoginNow()", "static void rptrBack()"},
  };
  for (const Case& c : sending) {
    const std::string b = block(rptr, c.start, c.end);
    if (b.empty()) {
      printf("FAIL source block missing for sending action: %s\n", c.name);
      ++g_fail;
      continue;
    }
    if (contains(b, "rptrAsk(") || contains(b, "rptrAskApply") || contains(b, "askConfirm") ||
        contains(b, "ConfirmKind")) {
      printf("FAIL sending action opens the confirm sheet: %s\n", c.name);
      ++g_fail;
    }
  }
  // Neither does opening a repeater from the list (navigation acts at once).
  const std::string listTap = block(rptr, "case om::ui::RptrHit::ListRow:", "default:");
  CHECK(!contains(listTap, "rptrAsk"));
}

static void testOneFeedback() {
  const std::string rptr = codeOnly(readFile("../../src/screens/rptr_tab.cpp"));
  const std::string done = block(rptr, "static void rptrCheckApplyDone()", "\n}\n");
  const size_t guard = done.find("if (!onRptrPage)");
  const size_t notify = done.find("om::toasts::notify(");
  CHECK(guard != std::string::npos);
  CHECK(notify != std::string::npos);
  CHECK(guard < notify);   // the toast is inside the off-screen guard only
  const std::string onRptr = block(rptr, "const bool onRptrPage", "}");
  CHECK(contains(onRptr, "if (!onRptrPage)"));

  // The confirmed RPTR handler writes a page result line and never toasts (result line XOR toast).
  const std::string confirmed =
      block(rptr, "static void rptrConfirmApplied(", "static void rptrSendConsole()");
  CHECK(!confirmed.empty());
  CHECK(!contains(confirmed, "toast("));
  CHECK(contains(confirmed, "\"Restarting\""));
  CHECK(contains(confirmed, "\"Password forgotten\""));
}

static void testResetPathSource() {
  const std::string nodes = codeOnly(readFile("../../src/screens/nodes_tab.cpp"));
  const std::string tap = block(nodes, "case om::ui::NodeAction::ResetPath:", "case om::ui::NodeAction::Favourite:");
  CHECK(contains(tap, "s_host.askConfirm(om::ui::ConfirmKind::ResetPath, 0, name, false);"));
  CHECK(!contains(tap, "om::meshNodeResetPath("));
  const std::string done = block(nodes, "void resetPathConfirmed(const char* name)", "\nuint32_t seenSignature()");
  CHECK(contains(done, "om::meshNodeResetPath(name);"));
  // S542 X4 (R10): the toast is one sentence with a full stop.
  CHECK(contains(done, "showToast(\"Path reset.\");"));
  CHECK(!contains(done, "askConfirm"));

  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  CHECK(contains(mainSrc, "om::nodes_tab::resetPathConfirmed(value);"));
}

static void testDangerDrawing() {
  const std::string screen = codeOnly(readFile("../../src/ui/screen_rptr.cpp"));
  CHECK(contains(screen, "drawSmallKey(d, r.keyA, row.key, false, row.keyDanger)"));
  CHECK(!contains(screen, "drawModal"));
  const std::string keys = codeOnly(readFile("../../src/ui/keys.cpp"));
  CHECK(contains(keys, "danger ? kDangerBg :"));
  CHECK(contains(keys, "danger ? kBad :"));
  CHECK(contains(keys, "danger ? kDangerInk :"));
  const std::string confirm = codeOnly(readFile("../../src/ui/confirm_sheet.cpp"));
  CHECK(contains(confirm, "drawKeyBox(d, m.confirm, kSelBg2, kAcc, label, kAccInk)"));
  CHECK(contains(confirm, "drawKeyBox(d, m.confirm, kDangerBg, kDangerLine, label, kDangerInk)"));
}

int main() {
  testRptrConfirmKinds();
  testApplyRuleTable();
  testRowsDangerColours();
  testResetPathKind();
  testNoM2Left();
  testHostWiring();
  testRptrActionsAsk();
  testSendingActionsDoNotAsk();
  testOneFeedback();
  testResetPathSource();
  testDangerDrawing();
  if (g_fail != 0) {
    printf("test_s542_x2: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s542_x2: RPTR on one confirm sheet, danger colours, Reset path, one feedback: all checks passed\n");
  return 0;
}
