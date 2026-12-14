// SPDX-License-Identifier: MIT
// S542 round X1 host test: THE one confirmation pop-up for the whole app, every Settings ON/OFF
// toggle behind it, and every destructive action outside RPTR's pages behind the danger key.
//
// C++ (pure, system g++):
//   1. the popup state machine: open, question/verb/danger, Cancel, Outside, Confirm once, close;
//   2. the one geometry and the tap rect == pressed rect rule for both keys (press_targets.h);
//   3. every Settings Toggle row (the table in ui/settings_actions.h) asks, asks "Turn <name> on/off?",
//      uses [Turn on]/[Turn off], and turning OFF Wi-Fi / Bluetooth / the Grove keyboard is danger
//      red with one consequence sentence;
//   4. every destructive action outside RPTR asks with its specific verb on a danger key, and
//      Nodes Remove contact has no "tap again" state any more;
//   5. decision (b): harmless one-of-N choices still apply at the touch and the risky ones ask.
// Source checks (the shell cannot be compiled on the host):
//   6. drawFrameOverlays draws the confirm sheet on EVERY screen (neutral kLine edge, gold vs red);
//   7. CardKB while the sheet is open: Enter = Confirm, Esc = Cancel, every other key swallowed
//      BEFORE the editor routes (nothing reaches the hidden editor);
//   8. the press edge cancels an outside press on the PRESS and spends the gesture; taps check the
//      sheet first; the pressed look uses pressTargetForConfirmSheet (tap rect == pressed rect).
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ui/confirm_sheet.h"
#include "ui/node_menu.h"
#include "ui/press_targets.h"
#include "ui/settings_actions.h"

using namespace om::ui;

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

// Strip // comments from one line (the source scans must not be satisfied by a comment).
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

// ------------------------------------------------------------------------------------ 1. state machine
struct Fake {
  int applies = 0;
  ConfirmKind kind = ConfirmKind::None;
  int arg = -1;
  bool on = false;
  char value[ConfirmAsk::kValueCap] = "";
};

static void fakeApply(void* ctx, ConfirmKind kind, int arg, bool on, const char* value) {
  Fake* f = (Fake*)ctx;
  ++f->applies;
  f->kind = kind;
  f->arg = arg;
  f->on = on;
  snprintf(f->value, sizeof(f->value), "%s", value != nullptr ? value : "");
}

static void testPopupStateMachine() {
  ConfirmAsk ask;
  CHECK(!ask.open);
  CHECK(ask.begin(ConfirmKind::TxPower, 21, "21 dBm"));
  CHECK(ask.open);
  CHECK(ask.kind == ConfirmKind::TxPower);
  CHECK(ask.arg == 21);
  CHECK(strcmp(ask.text, "Change TX power to 21 dBm?") == 0);
  CHECK(strcmp(confirmVerbFor(ask.kind, ask.on), "Apply") == 0);
  CHECK(!confirmIsDangerous(ask.kind, ask.on));

  // Cancel and Outside both answer None, change nothing, and close the sheet.
  Fake none;
  CHECK(!confirmTap(ask, ConfirmSheetHit::Cancel, fakeApply, &none));
  CHECK(!ask.open);
  CHECK(none.applies == 0);
  CHECK(ask.begin(ConfirmKind::TxPower, 21, "21 dBm"));
  CHECK(!confirmTap(ask, ConfirmSheetHit::Outside, fakeApply, &none));
  CHECK(!ask.open);
  CHECK(none.applies == 0);

  // Confirm runs the apply exactly once, with the kind, payload and quoted value.
  Fake f;
  CHECK(ask.begin(ConfirmKind::Preset, 2, "New Zealand"));
  CHECK(confirmTap(ask, ConfirmSheetHit::Confirm, fakeApply, &f));
  CHECK(f.applies == 1);
  CHECK(f.kind == ConfirmKind::Preset);
  CHECK(f.arg == 2);
  CHECK(strcmp(f.value, "New Zealand") == 0);
  CHECK(!ask.open);
  CHECK(!confirmTap(ask, ConfirmSheetHit::Confirm, fakeApply, &f));
  CHECK(f.applies == 1);

  // close() drops an open ask without applying.
  CHECK(ask.begin(ConfirmKind::PathHash, 2, "2B"));
  ask.close();
  CHECK(!ask.open);
  CHECK(ask.kind == ConfirmKind::None);
}

// ------------------------------------------------------------------------------------ 2. geometry / press
static bool sameRect(const Rect& a, const Rect& b) {
  return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void testGeometryAndPressedRect() {
  const ConfirmSheetLayout m = confirmSheetLayoutFor(kScreenW, kScreenH);
  CHECK(m.box.x >= 0 && m.box.y >= 0 && m.box.right() <= kScreenW && m.box.bottom() <= kScreenH);
  CHECK(!m.cancelTap.overlaps(m.confirmTap));
  CHECK(m.cancelTap.w >= kTapMin && m.cancelTap.h >= kTapMin);
  CHECK(m.confirmTap.w >= kTapMin && m.confirmTap.h >= kTapMin);
  CHECK(m.cancelTap.contains(m.cancel.x, m.cancel.y));
  CHECK(m.confirmTap.contains(m.confirm.x, m.confirm.y));
  const Rect box = m.box;
  CHECK(box.contains(m.cancelTap.x, m.cancelTap.y));
  CHECK(box.contains(m.confirmTap.x, m.confirmTap.y));
  CHECK(m.cancelTap.right() <= m.confirmTap.x);   // Cancel left, action right

  // Every pixel of the screen: the hit test and the pressed-look map agree, and the pressed rect IS
  // the tap rect (cancelTap / confirmTap) -- never the 26 px drawn key (I36).
  for (int y = 0; y < kScreenH; y += 2) {
    for (int x = 0; x < kScreenW; x += 2) {
      const ConfirmSheetHit hit = confirmSheetHitAt(m, x, y);
      const PressTarget t = pressTargetForConfirmSheet(m, x, y);
      if (hit == ConfirmSheetHit::Cancel) {
        CHECK(t.valid() && sameRect(t.rect, m.cancelTap));
      } else if (hit == ConfirmSheetHit::Confirm) {
        CHECK(t.valid() && sameRect(t.rect, m.confirmTap));
      } else {
        CHECK(!t.valid());
      }
      CHECK(confirmCancelOnPress(m, x, y) == (hit == ConfirmSheetHit::Outside));
    }
  }
  // The 2 px band above the drawn key is the tap rect, and lights that same rect.
  const PressTarget ext = pressTargetForConfirmSheet(m, m.confirm.x + 5, m.confirm.y - 1);
  CHECK(ext.valid() && sameRect(ext.rect, m.confirmTap));

  // The drawing itself: neutral kLine box edge, gold normal key, danger red destructive key.
  const std::string draw = codeOnly(readFile("../../src/ui/confirm_sheet.cpp"));
  CHECK(contains(draw, "drawRoundRect(m.box.x, m.box.y, m.box.w, m.box.h, kRadius, kLine)"));
  CHECK(contains(draw, "drawKeyBox(d, m.cancel, kSelBg2, kAcc, \"Cancel\", kAccInk)"));
  CHECK(contains(draw, "drawKeyBox(d, m.confirm, kSelBg2, kAcc, label, kAccInk)"));
  CHECK(contains(draw, "drawKeyBox(d, m.confirm, kDangerBg, kDangerLine, label, kDangerInk)"));
}

// ------------------------------------------------------------------------------------ 3. every toggle
struct ToggleCase {
  uint16_t id;
  const char* code;   // the SetAct identifier text in main.cpp
  const char* name;   // the question's <Name>
  bool dangerOff;
};

static const ToggleCase kToogles[] = {
    {A_WifiToggle, "A_WifiToggle", "Wi-Fi", true},
    {A_BtToggle, "A_BtToggle", "Bluetooth", true},
    {A_GroveKeyboard, "A_GroveKeyboard", "the keyboard", true},
    {A_IdleAutoOff, "A_IdleAutoOff", "screen auto-off", false},
    {A_AdvertPos, "A_AdvertPos", "share position", false},
    {A_ChatEnabled, "A_ChatEnabled", "the channel", false},
    {A_ChatSound, "A_ChatSound", "channel sound", false},
    {A_ChanEnabled, "A_ChanEnabled", "the channel", false},
    {A_ChanSound, "A_ChanSound", "channel sound", false},
    {A_RptrAuto, "A_RptrAuto", "auto-login", false},
    {A_SoundMaster, "A_SoundMaster", "master sound", false},
    {A_SoundTouch, "A_SoundTouch", "touch sound", false},
    {A_SoundDnd, "A_SoundDnd", "do not disturb", false},
    {A_SoundWelcome, "A_SoundWelcome", "welcome sound", false},
};

static void testEverySettingsToggle() {
  CHECK(sizeof(kToogles) / sizeof(kToogles[0]) == 14);
  CHECK(sizeof(kSettingsToggles) / sizeof(kSettingsToggles[0]) == 14);
  for (const ToggleCase& c : kToogles) {
    const SettingsToggleInfo* t = settingsToggleFor(c.id);
    CHECK(t != nullptr);
    if (t == nullptr) continue;
    CHECK(t->kind == confirmKindForAction(c.id));
    CHECK(t->kind != ConfirmKind::None);
    CHECK(!settingChangesAtOnce(c.id));
    CHECK(strcmp(t->name, c.name) == 0);
    CHECK(t->dangerOff == c.dangerOff);

    // Turning it ON: normal gold, [Turn on], "Turn <Name> on?".
    ConfirmAsk onAsk;
    CHECK(onAsk.begin(t->kind, c.id, t->name, true));
    CHECK(strcmp(onAsk.text + strlen(onAsk.text) - 1, "?") == 0);
    CHECK(strstr(onAsk.text, " on?") != nullptr);
    CHECK(strstr(onAsk.text, c.name) != nullptr);
    CHECK(strcmp(confirmVerbFor(onAsk.kind, onAsk.on), "Turn on") == 0);
    CHECK(!confirmIsDangerous(onAsk.kind, onAsk.on));

    // Turning it OFF: "Turn <Name> off?", [Turn off]; danger red only for Wi-Fi/BT/keyboard, and
    // those carry exactly one consequence sentence after the question.
    ConfirmAsk offAsk;
    CHECK(offAsk.begin(t->kind, c.id, t->name, false));
    CHECK(strstr(offAsk.text, " off?") != nullptr);
    CHECK(strstr(offAsk.text, c.name) != nullptr);
    CHECK(strcmp(confirmVerbFor(offAsk.kind, offAsk.on), "Turn off") == 0);
    CHECK(confirmIsDangerous(offAsk.kind, offAsk.on) == c.dangerOff);
    if (c.dangerOff) {
      const char* q = strchr(offAsk.text, '?');
      CHECK(q != nullptr);
      CHECK(strchr(offAsk.text, '?') == q && strrchr(offAsk.text, '?') == q);  // ONE question mark
      CHECK(q != nullptr && strlen(q + 1) > 10);   // the one consequence sentence follows
    } else {
      CHECK(strchr(offAsk.text, '?') == offAsk.text + strlen(offAsk.text) - 1);  // question only
    }
  }

  // Source: every SetRowKind::Toggle row in buildSettingsRows is in the table, and each toggle's
  // handler in handleSettingsRow only asks (no store is flipped at the touch).
  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  const char* needle = "SetRowKind::Toggle, ";
  size_t pos = 0;
  int toggleRows = 0;
  while ((pos = mainSrc.find(needle, pos)) != std::string::npos) {
    pos += strlen(needle);
    size_t end = pos;
    while (end < mainSrc.size() && (isalnum((unsigned char)mainSrc[end]) || mainSrc[end] == '_')) {
      ++end;
    }
    const std::string id = mainSrc.substr(pos, end - pos);
    bool found = false;
    for (const ToggleCase& c : kToogles) {
      if (id == c.code) {
        found = true;
        break;
      }
    }
    if (!found) {
      printf("FAIL toggle row %s is not in the ask table\n", id.c_str());
      ++g_fail;
    }
    ++toggleRows;
  }
  CHECK(toggleRows == 15);   // 14 distinct ids; Share position is on General and on the Node page
  for (const ToggleCase& c : kToogles) {
    const std::string handler =
        block(mainSrc, (std::string("case ") + c.code + ":").c_str(), "\n    case ");
    CHECK(!handler.empty());
    CHECK(contains(handler, "askToggle("));
    for (const char* flip : {"setMasterOn", "setTouchClicks", "setDnd", "setWelcome",
                             "mcChannelSetEnabled", "mcChannelSetMuted", "meshAdvertPosPolicySet",
                             "rptrSetAutoLogin", "g_idlePrefs.setEnabled", "wifiSetEnabled",
                             "bleSetEnabled", "g_kbEnabled ="}) {
      if (contains(handler, flip)) {
        printf("FAIL toggle %s flips %s at the tap instead of asking\n", c.code, flip);
        ++g_fail;
      }
    }
  }
  // And the one apply really runs every toggle (generic ones under their own case; Wi-Fi/BT/keyboard
  // under their dedicated kinds).
  const std::string apply = block(
      mainSrc,
      "static void applyConfirmed(om::ui::ConfirmKind kind, int arg, bool on, const char* value) {",
      "\n}\n");
  CHECK(!apply.empty());
  for (const ToggleCase& c : kToogles) {
    if (strcmp(c.code, "A_WifiToggle") == 0 || strcmp(c.code, "A_BtToggle") == 0 ||
        strcmp(c.code, "A_GroveKeyboard") == 0) {
      continue;   // the dedicated ConfirmKind cases below
    }
    const std::string cs = std::string("case ") + c.code + ":";
    if (!contains(apply, cs.c_str())) {
      printf("FAIL toggle %s has no apply case\n", c.code);
      ++g_fail;
    }
  }
  CHECK(contains(apply, "case om::ui::ConfirmKind::WifiSwitch:"));
  CHECK(contains(apply, "case om::ui::ConfirmKind::BtSwitch:"));
  CHECK(contains(apply, "case om::ui::ConfirmKind::KeyboardSwitch:"));
  CHECK(contains(apply, "om::wifiSetEnabled(on)"));
  CHECK(contains(apply, "om::bleSetEnabled(on)"));
}

// ------------------------------------------------------------------------------------ 4. destructive
static void testDestructiveActions() {
  struct Case {
    ConfirmKind kind;
    uint16_t id;
    const char* verb;
    const char* questionPart;
    const char* value;
  };
  const Case cases[] = {
      {ConfirmKind::ChannelDelete, A_ChatDelete, "Delete", "Delete the channel X",
       "X"},
      {ConfirmKind::ChannelDelete, A_ChanDelete, "Delete", "Delete the channel X", "X"},
      {ConfirmKind::ClearMessages, A_ChanClear, "Clear", "Clear all messages in X", "X"},
      {ConfirmKind::RepeaterForget, A_RptrForget, "Forget", "Forget the saved repeater X", "X"},
      {ConfirmKind::WifiForget, A_WifiForgetBase + 1, "Forget", "Forget the Wi-Fi network X", "X"},
      {ConfirmKind::ClearMarker, A_MapClear, "Clear", "Clear the map marker?", ""},
  };
  for (const Case& c : cases) {
    CHECK(confirmKindForAction(c.id) == c.kind);
    ConfirmAsk a;
    CHECK(a.begin(c.kind, 0, c.value));
    CHECK(strcmp(confirmVerbFor(a.kind, a.on), c.verb) == 0);
    CHECK(confirmIsDangerous(a.kind, a.on));
    CHECK(strstr(a.text, c.questionPart) != nullptr);
    CHECK(strchr(a.text, '?') != nullptr);
  }

  // Remove contact (Nodes): the specific verb on the danger key, and the row itself is danger red.
  ConfirmAsk rm;
  CHECK(rm.begin(ConfirmKind::RemoveContact, 0, "Ann"));
  CHECK(strcmp(rm.text, "Remove contact Ann?") == 0);
  CHECK(strcmp(confirmVerbFor(rm.kind, rm.on), "Remove") == 0);
  CHECK(confirmIsDangerous(rm.kind, rm.on));

  NodeMenuContext c;
  c.advType = kAdvChat;
  c.hasKey = true;
  c.pathKnown = true;
  NodeMenuRow rows[kMaxNodeMenuRows];
  const int n = nodeMenuRows(c, rows, kMaxNodeMenuRows);
  int removeIdx = -1;
  for (int i = 0; i < n; ++i) {
    if (rows[i].action == NodeAction::RemoveContact) removeIdx = i;
  }
  CHECK(removeIdx >= 0);
  if (removeIdx >= 0) {
    CHECK(strcmp(rows[removeIdx].label, "Remove contact") == 0);
    CHECK(rows[removeIdx].danger);
  }

  // No "tap again" state anywhere in the Sources for the Nodes remove.
  const std::string nodes = codeOnly(readFile("../../src/screens/nodes_tab.cpp"));
  const std::string menu = codeOnly(readFile("../../src/ui/node_menu.cpp"));
  const std::string menuH = codeOnly(readFile("../../src/ui/node_menu.h"));
  CHECK(!contains(nodes, "g_nodeMenuRemoveArmed"));
  CHECK(!contains(menu, "Remove: tap again"));
  CHECK(!contains(menuH, "removeArmed"));
  CHECK(contains(nodes, "s_host.askConfirm(om::ui::ConfirmKind::RemoveContact"));

  // Destructive Settings rows are danger red (main.cpp's buildSettingsRows).
  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  CHECK(contains(mainSrc, "A_ChatDelete, \"Delete channel\", \"\", false, true)"));
  CHECK(contains(mainSrc, "A_ChanDelete, \"Delete channel\", \"\", false, true)"));
  CHECK(contains(mainSrc, "A_ChanClear, \"Clear messages\", \"\", false, true)"));
  CHECK(contains(mainSrc, "A_RptrForget, \"Forget repeater\", \"\", false, true)"));
  CHECK(contains(mainSrc, "A_MapClear, \"Clear marker\", \"\", false, true)"));
  CHECK(contains(mainSrc, "A_WifiForgetBase + i), \"Forget\", \"\", false,"));
}

// ------------------------------------------------------------------------------------ 5. decisions (b)
static void testSafeChoicesApplyOnTap() {
  // Harmless one-of-N choices apply at the touch: auto-off time, sound picks, scope defaults.
  CHECK(settingChangesAtOnce(A_IdleTimeBase + 0));
  CHECK(settingChangesAtOnce(A_IdleTimeBase + 1));
  CHECK(settingChangesAtOnce(A_PickBase + 0));
  CHECK(settingChangesAtOnce(A_PickBase + 1));
  CHECK(settingChangesAtOnce(A_ScopeDefault));
  CHECK(settingChangesAtOnce(A_ScopeNone));
  CHECK(settingChangesAtOnce(A_SoundVolume));
  CHECK(settingChangesAtOnce(A_Brightness));
  // Risky choices ask: radio preset, custom preset, path hash, TX power.
  CHECK(!settingChangesAtOnce(A_PresetBase + 0));
  CHECK(!settingChangesAtOnce(A_CustomApply));
  CHECK(!settingChangesAtOnce(A_HashBase + 0));
  CHECK(!settingChangesAtOnce(A_TxPower));
  // Position (GPS / fixed) asks at its commit points.
  ConfirmAsk pos;
  CHECK(pos.begin(ConfirmKind::Position, 0, "GPS"));
  CHECK(strcmp(pos.text, "Change the position to GPS?") == 0);
  CHECK(strcmp(confirmVerbFor(pos.kind, pos.on), "Apply") == 0);
  CHECK(!confirmIsDangerous(pos.kind, pos.on));

  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  // The auto-off time row still writes on tap; the sound pick still selects on tap.
  const std::string idle =
      block(mainSrc, "if (id >= A_IdleTimeBase && id < A_IdleTimeBase + om::kIdleTimeCount) {",
            "\n      }");
  CHECK(contains(idle, "g_idlePrefs.setTimeIndex(choice)"));
  CHECK(!contains(idle, "askChange"));
  const std::string pick =
      block(mainSrc, "} else if (id >= A_PickBase && id < A_ChanBase) {", "} else if (id >= A_ChanBase");
  CHECK(contains(pick, "g_setSoundPending ="));
  CHECK(!contains(pick, "askChange"));
  // Position asks at the GPS choice and at the map picker's Save.
  CHECK(contains(mainSrc, "askChange(om::ui::ConfirmKind::Position, 0, \"GPS\")"));
  CHECK(mainSrc.find("askChange(om::ui::ConfirmKind::Position, 1, \"a fixed point\")") !=
        std::string::npos);
  CHECK(contains(mainSrc, "case A_CustomApply:"));
  CHECK(contains(mainSrc, "om::ui::ConfirmKind::Preset, om::ui::kRadioCustomPreset"));
}

// ------------------------------------------------------------------------------------ 6/7/8. source
static void testShellWiring() {
  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));

  // 6. Every frame overlay draws the confirm sheet first, then the pressed tint, then the toast.
  const std::string overlays =
      block(mainSrc, "static void drawFrameOverlays(", "\n}");
  const size_t cd = overlays.find("drawConfirmSheet(");
  const size_t pd = overlays.find("drawPressOverlay(");
  const size_t td = overlays.find("drawToastOverlay(");
  CHECK(cd != std::string::npos && pd != std::string::npos && td != std::string::npos);
  CHECK(cd < pd && pd < td);
  CHECK(contains(overlays, "if (g_ask.open)"));
  CHECK(contains(overlays, "confirmVerbFor(g_ask.kind, g_ask.on)"));
  CHECK(contains(overlays, "confirmIsDangerous(g_ask.kind, g_ask.on)"));
  // The status-bar clock repaint is suppressed by the sheet on EVERY screen, not only Settings.
  CHECK(contains(mainSrc, "statusClockCellShown(g_screenOn, g_change.active(), g_ask.open)"));
  CHECK(!contains(mainSrc, "statusClockCellShown(g_screenOn, g_change.active(), g_settings && g_ask.open)"));

  // 7. CardKB: the sheet owns the keyboard while it is open, BEFORE the editor routes.
  const std::string kb = block(mainSrc, "static void cardKbKey(uint8_t code)", "static void cardKbStep");
  const size_t askKb = kb.find("if (g_ask.open) {");
  const size_t chatRoute = kb.find("if (g_tab == 1 && !g_settings && g_kb.open)");
  const size_t setRoute = kb.find("if (g_settings && g_setEditor != om::ui::SettingsEditor::None)");
  const size_t searchRoute = kb.find("if (g_tab == 0 && !g_settings && om::nodes_tab::searchKbOpen())");
  CHECK(askKb != std::string::npos && chatRoute != std::string::npos &&
        setRoute != std::string::npos && searchRoute != std::string::npos);
  CHECK(askKb < chatRoute && askKb < setRoute && askKb < searchRoute);
  const std::string askKbBlock = block(kb, "if (g_ask.open) {", "\n  }");
  CHECK(contains(askKbBlock, "om::cardkb::Action::Enter"));
  CHECK(contains(askKbBlock, "confirmAnswer(om::ui::ConfirmSheetHit::Confirm)"));
  CHECK(contains(askKbBlock, "om::cardkb::Action::Esc"));
  CHECK(contains(askKbBlock, "confirmAnswer(om::ui::ConfirmSheetHit::Cancel)"));
  CHECK(contains(askKbBlock, "return;"));

  // 8. Tap and press: the sheet is the topmost layer on every screen.
  const std::string tap = block(mainSrc, "static void handleTap(", "if (!g_settings && g_tab == 1) {");
  CHECK(contains(tap, "if (g_ask.open) {"));
  CHECK(contains(tap, "confirmSheetHitAt(m, x, y)"));
  CHECK(contains(tap, "confirmAnswer("));
  const std::string press = block(mainSrc, "static bool pressTargetAt(", "if (g_settings) {");
  CHECK(contains(press, "if (g_ask.open) {"));
  CHECK(contains(press, "pressTargetForConfirmSheet("));
  CHECK(contains(press, "confirmIsDangerous(g_ask.kind, g_ask.on)"));

  // The press edge cancels an outside press on the PRESS and spends the whole gesture.
  const size_t pe = mainSrc.find("confirmCancelOnPress(m, x, y)");
  CHECK(pe != std::string::npos);
  const std::string away = mainSrc.substr(pe, 420);
  CHECK(contains(away, "g_ask.close();"));
  CHECK(contains(away, "g_spent = true;"));
  CHECK(contains(away, "g_drag = true;"));
  CHECK(contains(away, "g_acted = true;"));
  CHECK(contains(away, "redrawCurrentScreen();"));
  // And the press edge's behind-the-sheet rules never run while the sheet is open.
  CHECK(contains(mainSrc, "if (!g_spent && !g_ask.open) om::nodes_tab::holdPress("));
  CHECK(contains(mainSrc, "if (!g_spent && !g_ask.open) {\n      g_spent = g_dismiss.onPress"));
  CHECK(contains(mainSrc, "if (!g_spent && !g_ask.open && om::nodes_tab::closeSheetAwayFrom("));
  const std::string drag = block(mainSrc, "if (g_drag && !g_spent) {", "else if (g_settings && g_posChoice) {");
  CHECK(contains(drag, "if (g_ask.open) {"));
  // Nodes' Remove contact asks through the shell's one confirm door (Host->askChange).
  CHECK(contains(mainSrc, "nodesHost.askConfirm = askChange;"));
  CHECK(contains(mainSrc, "case om::ui::ConfirmKind::RemoveContact:"));
  CHECK(contains(mainSrc, "om::nodes_tab::removeConfirmed(value);"));
}

int main() {
  testPopupStateMachine();
  testGeometryAndPressedRect();
  testEverySettingsToggle();
  testDestructiveActions();
  testSafeChoicesApplyOnTap();
  testShellWiring();
  if (g_fail != 0) {
    printf("test_s542_x1: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s542_x1: one popup, every Settings toggle, every destructive action: all checks passed\n");
  return 0;
}
