// SPDX-License-Identifier: MIT
// S542 round X4 host test: L2 OM Lite UI unification part 4 of 4.
//
//   1. R8: ONE Back key (label "Back", left chevron) on Settings, Nodes Info, RPTR pages and both
//      map pickers; no "< list" / "< back" / per-picker Cancel left; outside-press is Cancel on the
//      PRESS and consumed for the Settings selector/choice/keyboard and the RPTR/Nodes sheets.
//   2. R9: one commit-label table (OK for Settings/RPTR editors; Done for search; Log in for the
//      password; Connect for Wi-Fi; Chat keeps its draft-line Send button), accent long-press wired
//      for RPTR editors and Nodes search wherever keyboardAccents() is true, CardKB Enter/Esc one
//      meaning per context, and the Chat draft tap keeps the keyboard page/shift while open.
//   3. R10: one feedback per action (RPTR result line XOR toast stays); every Settings/Chat/Nodes
//      toast is one sentence with a full stop and no "..." for a finished action; 5 s + consumed
//      touch dismissal stay.
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ui/chat_layout.h"
#include "ui/node_info_layout.h"
#include "ui/rptr_layout.h"
#include "ui/settings_layout.h"
#include "ui/toast.h"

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

static size_t countOf(const std::string& hay, const char* needle) {
  size_t n = 0;
  const size_t len = strlen(needle);
  for (size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + len)) ++n;
  return n;
}

// The text from `start` up to (not including) `end`; empty when either is missing.
static std::string block(const std::string& src, const char* start, const char* end) {
  const size_t a = src.find(start);
  if (a == std::string::npos) return std::string();
  const size_t b = src.find(end, a + strlen(start));
  if (b == std::string::npos) return std::string();
  return src.substr(a, b - a);
}

static bool isUpperAscii(char c) { return c >= 'A' && c <= 'Z'; }

static bool sentenceStyle(const char* s) {
  if (s == nullptr) return false;
  const size_t n = strlen(s);
  if (n < 2) return false;
  if (!isUpperAscii(s[0])) return false;
  if (s[n - 1] != '.') return false;
  if (strstr(s, "...") != nullptr) return false;
  for (size_t i = 0; i < n; ++i) {
    if (s[i] == '\n' || s[i] == '\r' || s[i] == '\t') return false;
  }
  if (s[n - 2] == ' ') return false;
  return true;
}

static std::vector<std::string> quotedOnLine(const std::string& line) {
  std::vector<std::string> out;
  bool in = false;
  std::string cur;
  for (size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (!in) {
      if (c == '"') {
        in = true;
        cur.clear();
      }
    } else if (c == '\\') {
      if (i + 1 < line.size()) {
        cur += c;
        cur += line[++i];
      }
    } else if (c == '"') {
      in = false;
      out.push_back(cur);
    } else {
      cur += c;
    }
  }
  return out;
}

static std::string fileText(const char* rel, bool code) {
  const std::string raw = readFile(rel);
  return code ? codeOnly(raw) : raw;
}

// ------------------------------------------------------------------------------------------- 1. R8
static void testOneBackKey() {
  const std::string keysH = fileText("../../src/ui/keys.h", false);
  const std::string keysCpp = fileText("../../src/ui/keys.cpp", true);
  CHECK(contains(keysH, "constexpr const char* kBackLabel = \"Back\";"));
  CHECK(contains(keysH, "void drawBackKey("));
  CHECK(countOf(keysCpp, "void drawBackKey(") == 1);
  CHECK(contains(keysCpp, "r.x + 4"));
  CHECK(contains(keysCpp, "kBackLabel"));

  const std::string settings = fileText("../../src/ui/screen_settings.cpp", true);
  const std::string nodeInfo = fileText("../../src/ui/screen_node_info.cpp", true);
  const std::string rptr = fileText("../../src/ui/screen_rptr.cpp", true);
  const std::string mapPick = fileText("../../src/ui/map_pick.cpp", true);
  CHECK(contains(settings, "drawBackKey(d, L.backButton)"));
  CHECK(contains(nodeInfo, "drawBackKey(d, g.backKey)"));
  CHECK(contains(rptr, "drawBackKey(d, a.back)"));
  CHECK(contains(mapPick, "drawBackKey(d, m.back)"));
  CHECK(!contains(mapPick, "backLabel"));
  CHECK(!contains(fileText("../../src/ui/map_pick.h", false), "backLabel"));

  // No second label or per-picker word anywhere in src/.
  for (const auto& entry : std::filesystem::recursive_directory_iterator("../../src")) {
    if (!entry.is_regular_file()) continue;
    const std::string ext = entry.path().extension().string();
    if (ext != ".cpp" && ext != ".h") continue;
    const std::string text = readFile(entry.path().c_str());
    if (contains(text, "drawSheetBackKey")) {
      printf("FAIL %s still carries drawSheetBackKey\n", entry.path().c_str());
      ++g_fail;
    }
    if (contains(text, "\"< list\"") || contains(text, "\"< back\"")) {
      printf("FAIL %s still carries an old back label\n", entry.path().c_str());
      ++g_fail;
    }
  }

  // Model geometry: the one Back key sits inside each page's leave target; Nodes Info has it too.
  const Layout L = l2();
  const SettingsLayout sl = settingsLayoutFor(kScreenW, kScreenH, true);
  CHECK(!sl.backButton.empty() && sl.backTap.contains(sl.backButton.x + 2, sl.backButton.y + 2));
  const RptrPageLayout rp = rptrPageLayoutFor(L, false, false, false, false, false);
  CHECK(!rp.back.empty() && rp.backTap.contains(rp.back.x + 2, rp.back.y + 2));
  const RptrMapPickLayout mp = rptrMapPickLayoutFor(L, true);
  CHECK(!mp.back.empty() && mp.backTap.contains(mp.back.x + 2, mp.back.y + 2));
  const NodeInfoLayout ni = nodeInfoLayoutFor(L);
  CHECK(ni.back.contains(ni.backKey.x, ni.backKey.y));
  CHECK(ni.backKey.right() < ni.back.right());
  CHECK(ni.backKey.w >= 46 && ni.backKey.h >= 18);
  CHECK(ni.backKey.y >= ni.back.y && ni.backKey.bottom() <= ni.back.bottom());
}

static void testOutsidePressIsCancelOnPress() {
  // Pure geometry: a press outside the dropdown / choice panel is outside; inside is not.
  const SettingsLayout sel = settingsLayoutFor(kScreenW, kScreenH, false, true);
  CHECK(!sel.selPanel.empty());
  CHECK(!settingsOutsidePanel(sel.selPanel, sel.selPanel.x + 2, sel.selPanel.y + 2));
  CHECK(settingsOutsidePanel(sel.selPanel, sel.backButton.x + 2, sel.backButton.y + 2));

  const Rect row{0, 100, kScreenW, kRowH};
  const SettingsChoiceLayout choice = settingsChoiceLayoutFor(sel, row);
  CHECK(!choice.panel.empty());
  CHECK(!settingsOutsidePanel(choice.panel, choice.panel.x + 2, choice.panel.y + 2));
  CHECK(settingsOutsidePanel(choice.panel, row.x + 2, row.y + 2));

  // The keyboard sheet closes above its top edge only (the shared rule RPTR/Nodes/Settings use).
  const ChatLayout kg = chatLayoutFor(l2(), true, false, false, false, KeyboardField::NodeSearch);
  CHECK(chatSheetClosesAt(kg, 160, kg.sheet.y - 1));
  CHECK(!chatSheetClosesAt(kg, 160, kg.sheet.y + 5));

  // Source: Settings overlays and the RPTR sheet are cancelled on the PRESS and spend the gesture.
  const std::string mainSrc = fileText("../../src/main.cpp", true);
  const std::string away = block(mainSrc, "static bool settingsOverlayPressAway(", "static void handleSettingsTap(");
  CHECK(!away.empty());
  CHECK(contains(away, "settingsOutsidePanel(L.selPanel, x, y)"));
  CHECK(contains(away, "settingsOutsidePanel(c.panel, x, y)"));
  CHECK(contains(away, "chatSheetClosesAt(kg, x, y)"));
  CHECK(contains(away, "settingsBack();"));
  CHECK(contains(away, "g_setSelOpen = false;"));
  CHECK(contains(away, "g_posChoice = false;"));
  const std::string pe = block(mainSrc, "if (!g_spent && !g_ask.open && g_settings && settingsOverlayPressAway",
                               "if (!g_spent && !g_ask.open) om::nodes_tab::holdPress");
  CHECK(contains(pe, "settingsOverlayPressAway((int)x, (int)y)"));
  CHECK(contains(pe, "om::rptr_tab::closeSheetAwayFrom((int)x, (int)y)"));
  CHECK(countOf(pe, "g_spent = true;") >= 2);
  CHECK(countOf(pe, "g_drag = true;") >= 2);
  CHECK(countOf(pe, "g_acted = true;") >= 2);

  const std::string rptr = fileText("../../src/screens/rptr_tab.cpp", true);
  const std::string rptrAway = block(rptr, "bool closeSheetAwayFrom(int x, int y) {", "bool keyboardAccentArm(");
  CHECK(!rptrAway.empty());
  CHECK(contains(rptrAway, "chatSheetClosesAt(g, x, y)"));
  CHECK(contains(rptrAway, "g_rptrOsk = false;"));
  CHECK(contains(rptrAway, "drawRptrTab();"));

  const std::string nodes = fileText("../../src/screens/nodes_tab.cpp", true);
  const std::string nodesAway = block(nodes, "bool closeSheetAwayFrom(int x, int y) {", "void dragMove(");
  CHECK(contains(nodesAway, "if (g_nodeSearchKb)"));
  CHECK(contains(nodesAway, "chatSheetClosesAt(g, x, y)"));
  CHECK(contains(nodesAway, "g_nodeSearchKb = false;"));
}

// ------------------------------------------------------------------------------------------- 2. R9
static void testCommitLabelTable() {
  // The pure field table: every field where accents belong, and the ones that stay plain.
  CHECK(keyboardAccents(KeyboardField::Chat));
  CHECK(keyboardAccents(KeyboardField::NodeName));
  CHECK(keyboardAccents(KeyboardField::NodeSearch));
  CHECK(!keyboardAccents(KeyboardField::Base64Key));
  CHECK(!keyboardAccents(KeyboardField::WifiPassword));
  CHECK(!keyboardAccents(KeyboardField::RptrPassword));
  CHECK(!keyboardAccents(KeyboardField::RptrPosition));
  CHECK(!keyboardAccents(KeyboardField::RptrRegion));
  CHECK(keyboardAcceptsBytes(KeyboardField::NodeSearch, 29, 2));
  CHECK(!keyboardAcceptsBytes(KeyboardField::NodeSearch, 30, 2));

  const std::string mainSrc = fileText("../../src/main.cpp", true);
  // Settings editors: default OK; ONLY the Wi-Fi password names its destination (Connect).
  std::vector<std::string> labels;
  {
    std::istringstream in(mainSrc);
    std::string line;
    while (std::getline(in, line)) {
      const size_t p = line.find("g_setOkLabel = ");
      if (p == std::string::npos) continue;
      for (const std::string& q : quotedOnLine(line.substr(p))) labels.push_back(q);
    }
  }
  CHECK(labels.size() == 3);   // declaration, buildSettingsRows reset, WifiPass Connect
  bool hasOk = false, hasConnect = false;
  for (const std::string& l : labels) {
    if (l == "OK") hasOk = true;
    if (l == "Connect") hasConnect = true;
  }
  CHECK(hasOk && hasConnect);
  CHECK(contains(mainSrc, "g_setOkLabel = \"OK\";"));
  CHECK(contains(mainSrc, "g_setOkLabel = \"Connect\";"));
  CHECK(!contains(mainSrc, "g_setOkLabel = \"Set\""));
  CHECK(!contains(mainSrc, "g_setOkLabel = \"Join\""));
  CHECK(!contains(mainSrc, "g_setOkLabel = \"Send\""));
  CHECK(!contains(mainSrc, "g_setOkLabel = \"Done\""));

  // RPTR editors: password = Log in; every other editor = OK (no context-specific Send/Set/Join).
  const std::string rptr = fileText("../../src/screens/rptr_tab.cpp", true);
  CHECK(contains(rptr, "v.okLabel = g_rptrEditWhat == 1 ? \"Log in\" : \"OK\";"));
  CHECK(!contains(rptr, "v.okLabel = g_rptrEditWhat == 1 ? \"Log in\" : \"Send\""));
  // Nodes search keeps Done.
  const std::string nodesScreen = fileText("../../src/ui/screen_nodes.cpp", true);
  CHECK(contains(nodesScreen, "if (defs[c].kind == KeyKind::Send)"));
  CHECK(contains(nodesScreen, "\"Done\""));
  // Chat keeps its draft-line Send button (the sheet has no Send key).
  const std::string chat = fileText("../../src/ui/screen_chat.cpp", true);
  CHECK(contains(chat, "drawSendButton(d, g.sendBtn"));
  CHECK(contains(chat, "ChatHit::SendDraft"));
  const std::string chatLayout = fileText("../../src/ui/chat_layout.cpp", true);
  CHECK(contains(chatLayout, "if (field != KeyboardField::Chat) put(out[n++], \"Send\""));
}

static void testAccentWiring() {
  const std::string mainSrc = fileText("../../src/main.cpp", true);
  CHECK(contains(mainSrc, "om::rptr_tab::keyboardAccentArm("));
  CHECK(contains(mainSrc, "om::rptr_tab::keyboardAccentPreview();"));
  CHECK(contains(mainSrc, "om::rptr_tab::keyboardAccentCommit();"));
  CHECK(contains(mainSrc, "om::rptr_tab::keyboardAccentActive()"));
  CHECK(contains(mainSrc, "om::rptr_tab::keyboardAccentReset();"));
  CHECK(contains(mainSrc, "om::nodes_tab::searchAccentArm("));
  CHECK(contains(mainSrc, "om::nodes_tab::searchAccentPreview("));
  CHECK(contains(mainSrc, "om::nodes_tab::searchAccentCommit("));
  CHECK(contains(mainSrc, "om::nodes_tab::searchAccentClear();"));

  const std::string rptr = fileText("../../src/screens/rptr_tab.cpp", true);
  const std::string rptrArm = block(rptr, "bool keyboardAccentArm(int x, int y, int* row, int* col, uint32_t* cp) {",
                                    "void keyboardAccentPreview()");
  CHECK(!rptrArm.empty());
  CHECK(contains(rptrArm, "om::ui::keyboardAccents(field)"));
  CHECK(contains(rptrArm, "om::ui::accentCodePoint("));
  const std::string rptrAppend = block(rptr, "static bool rptrAppendCodepoint(uint32_t cp) {",
                                       "static bool rptrKeyPressed(");
  CHECK(!rptrAppend.empty());
  CHECK(contains(rptrAppend, "om::ui::keyboardAccents(field)"));
  CHECK(contains(rptrAppend, "om::ui::keyboardAcceptsBytes("));
  CHECK(contains(rptr, "v.accentRow = g_rptrAccentPreview"));
  CHECK(contains(rptr, "v.accentCol = g_rptrAccentPreview"));
  CHECK(contains(rptr, "v.accentCp = g_rptrAccentPreview"));

  const std::string rptrScreen = fileText("../../src/ui/screen_rptr.cpp", true);
  CHECK(contains(rptrScreen, "drawAccentBubble(d, g.keys[v.accentRow][v.accentCol], v.accentCp)"));

  const std::string nodes = fileText("../../src/screens/nodes_tab.cpp", true);
  const std::string nodesArm = block(nodes, "bool searchAccentArm(int x, int y, int* row, int* col, uint32_t* cp) {",
                                     "void searchAccentPreview(");
  CHECK(!nodesArm.empty());
  CHECK(contains(nodesArm, "om::ui::keyboardAccents(om::ui::KeyboardField::NodeSearch)"));
  CHECK(contains(nodesArm, "om::ui::accentCodePoint("));
  const std::string nodesCommit = block(nodes, "bool searchAccentCommit(uint32_t cp) {",
                                        "void begin(const Host& host");
  CHECK(!nodesCommit.empty());
  CHECK(contains(nodesCommit, "om::ui::utf8Encode(cp, bytes)"));
  CHECK(contains(nodesCommit, "g_nodeSearchShift.afterChar();"));
  CHECK(contains(nodes, "view.searchAccentRow = g_nodeSearchAccentRow;"));
  CHECK(contains(nodes, "view.searchAccentCp = g_nodeSearchAccentCp;"));

  const std::string nodesScreen = fileText("../../src/ui/screen_nodes.cpp", true);
  CHECK(contains(nodesScreen, "if (v.searchAccentCp != 0"));
  CHECK(contains(nodesScreen, "drawAccentBubble(d, g.keys[v.searchAccentRow][v.searchAccentCol], v.searchAccentCp)"));
  const std::string nodesView = fileText("../../src/ui/screen_nodes.h", false);
  CHECK(contains(nodesView, "int searchAccentRow = -1;"));
  CHECK(contains(nodesView, "uint32_t searchAccentCp = 0;"));
}

static void testCardKbTable() {
  const std::string mainSrc = fileText("../../src/main.cpp", true);
  const std::string kb = block(mainSrc, "static void cardKbKey(uint8_t code)", "static void cardKbStep");
  CHECK(!kb.empty());

  const std::string ask = block(kb, "if (g_ask.open) {", "if (g_tab == 1 && !g_settings && g_kb.open) {");
  CHECK(contains(ask, "if (k.action == om::cardkb::Action::Enter)"));
  CHECK(contains(ask, "confirmAnswer(om::ui::ConfirmSheetHit::Confirm)"));
  CHECK(contains(ask, "else if (k.action == om::cardkb::Action::Esc)"));
  CHECK(contains(ask, "confirmAnswer(om::ui::ConfirmSheetHit::Cancel)"));
  CHECK(countOf(ask, "Action::Enter") == 1);
  CHECK(countOf(ask, "Action::Esc") == 1);
  CHECK(contains(ask, "return;"));

  const std::string chat = block(kb, "if (g_tab == 1 && !g_settings && g_kb.open) {",
                                 "if (g_tab == 0 && !g_settings && om::nodes_tab::searchKbOpen()) {");
  CHECK(contains(chat, "case om::cardkb::Action::Enter:"));
  CHECK(contains(chat, "chatSendDraft();"));
  CHECK(contains(chat, "case om::cardkb::Action::Esc:"));
  CHECK(contains(chat, "g_kb.close();"));
  CHECK(countOf(chat, "Action::Enter") == 1);
  CHECK(countOf(chat, "Action::Esc") == 1);

  const std::string search = block(kb, "if (g_tab == 0 && !g_settings && om::nodes_tab::searchKbOpen()) {",
                                   "if (g_settings && g_setEditor != om::ui::SettingsEditor::None) {");
  CHECK(contains(search, "case om::cardkb::Action::Enter:"));
  CHECK(contains(search, "om::nodes_tab::searchConfirm();"));
  CHECK(contains(search, "case om::cardkb::Action::Esc:"));
  CHECK(contains(search, "om::nodes_tab::searchClose();"));
  CHECK(countOf(search, "Action::Enter") == 1);
  CHECK(countOf(search, "Action::Esc") == 1);

  const std::string settings = block(kb, "if (g_settings && g_setEditor != om::ui::SettingsEditor::None) {",
                                     "if (g_tab == 3 && !g_settings && om::rptr_tab::keyboardOpen()) {");
  CHECK(contains(settings, "case om::cardkb::Action::Enter:"));
  CHECK(contains(settings, "settingsEditorOk();"));
  CHECK(contains(settings, "case om::cardkb::Action::Esc:"));
  CHECK(contains(settings, "settingsBack();"));
  CHECK(countOf(settings, "Action::Enter") == 1);
  CHECK(countOf(settings, "Action::Esc") == 1);

  const std::string rptr = kb.substr(kb.find("if (g_tab == 3 && !g_settings && om::rptr_tab::keyboardOpen()) {"));
  CHECK(contains(rptr, "case om::cardkb::Action::Enter:"));
  CHECK(contains(rptr, "om::rptr_tab::keyboardConfirm();"));
  CHECK(contains(rptr, "case om::cardkb::Action::Esc:"));
  CHECK(contains(rptr, "om::rptr_tab::keyboardClose();"));
  CHECK(countOf(rptr, "Action::Enter") == 1);
  CHECK(countOf(rptr, "Action::Esc") == 1);

  // The popup owns the keyboard before every editor route.
  CHECK(kb.find("if (g_ask.open) {") < kb.find("if (g_tab == 1 && !g_settings && g_kb.open)"));
  CHECK(kb.find("if (g_ask.open) {") < kb.find("if (g_tab == 0 && !g_settings && om::nodes_tab::searchKbOpen())"));
  CHECK(kb.find("if (g_ask.open) {") < kb.find("if (g_settings && g_setEditor != om::ui::SettingsEditor::None)"));
  CHECK(kb.find("if (g_ask.open) {") < kb.find("if (g_tab == 3 && !g_settings && om::rptr_tab::keyboardOpen())"));

  // Nodes search Esc has ONE meaning: close the sheet, keep the filter (no layered clear/leave).
  const std::string nodes = fileText("../../src/screens/nodes_tab.cpp", true);
  const std::string close = block(nodes, "void searchClose() {", "bool searchOpen()");
  CHECK(!close.empty());
  CHECK(contains(close, "g_nodeSearchKb = false;"));
  CHECK(contains(close, "drawHome();"));
  CHECK(countOf(close, "g_nodeSearchKb = false;") == 1);
  CHECK(!contains(close, "g_nodeQuery"));
  CHECK(!contains(close, "searchChanged"));
  CHECK(!contains(close, "leaveSearch"));
}

static void testChatDraftTapKeepsPageShift() {
  KeyboardState kb;
  kb.openSheet();
  kb.toggleNumbers();
  kb.shift.tap(1000);
  const bool numsBefore = kb.nums();
  const bool upperBefore = kb.shift.isUpper();
  CHECK(kb.open && numsBefore && upperBefore);
  // The handler's guarded door: tapping the draft while the sheet is open changes nothing.
  if (!kb.open) kb.openSheet();
  CHECK(kb.open && kb.nums() == numsBefore && kb.shift.isUpper() == upperBefore);

  // Control: calling openSheet() unconditionally WOULD reset page/shift.
  KeyboardState reset = kb;
  reset.openSheet();
  CHECK(!reset.nums() && !reset.shift.isUpper());

  // The closed compose row still opens on letters with shift off.
  KeyboardState closed;
  closed.open = true;
  closed.toggleNumbers();
  closed.shift.tap(1000);
  closed.close();
  if (!closed.open) closed.openSheet();
  CHECK(closed.open && !closed.nums() && !closed.shift.isUpper());

  const std::string mainSrc = fileText("../../src/main.cpp", true);
  const std::string field = block(mainSrc, "case om::ui::ChatHit::Field:", "case om::ui::ChatHit::Key:");
  CHECK(!field.empty());
  CHECK(contains(field, "if (!g_kb.open) g_kb.openSheet();"));
  CHECK(countOf(field, "openSheet()") == 1);
}

// ------------------------------------------------------------------------------------------ 3. R10
static void testToastStyle() {
  const std::vector<const char*> toasts = {
      "Advert sent (flood).",
      "Advert sent (nearby).",
      "Advert already sent. Wait %ds.",
      "Advert not sent.",
      "Time not set.",
      "Time set.",
      "No GPS fix yet.",
      "Wi-Fi is off.",
      "New PIN saved.",
      "New PIN failed.",
      "Map recentred.",
      "Sound saved.",
      "Channel joined.",
      "Channel table is full.",
      "Scope not saved.",
      "Connecting to Wi-Fi.",
      "Could not start Wi-Fi.",
      "Auto-off time not saved.",
      "No such channel.",
      "Scope cleared.",
      "Scope set.",
      "Not a region name.",
      "Channel added.",
      "Channel not added.",
      "Channel renamed.",
      "That key is not a 16-byte base64 key.",
      "Could not clear the card copy.",
      "Messages cleared.",
      "Radio preset saved.",
      "Preset refused.",
      "Path hash saved.",
      "Path hash refused.",
      "Name saved.",
      "Channel removed.",
      "Network forgotten.",
      "Repeater forgotten.",
      "Keyboard setting not saved.",
      "Grove power failed.",
      "Position set to GPS.",
      "Fixed position saved.",
      "Position not saved.",
      "Marker cleared.",
      "Auto-off setting not saved.",
      "Keyboard disconnected.",
      "CardKB not found. Switch it off and on to retry.",
      "History not saved: card error, %lu dropped.",
      "History not saved: queue full, %lu dropped.",
      "History not saved: card error.",
      "Ping %s: %lu ms.",
      "Ping %s: no reply.",
      "Ping send failed.",
      "Trace came back.",
      "Trace returned no data.",
      "Ping sent to %s.",
      "Ping to %s failed.",
      "Trace sent to %s.",
      "Trace to %s failed: no path.",
      "Favourite removed.",
      "Favourite added.",
      "Contact removed.",
      "Path reset.",
      "Password required.",
      "Login not sent: no such contact.",
      "Type a command first.",
      "Name cannot be empty.",
      "Enter a latitude, e.g. 46.25000.",
      "Enter a longitude, e.g. 14.40000.",
      "A region name is needed.",
      "Scan not sent: mesh is not up.",
      "Scan sent, listening for replies.",
      "Status not requested.",
      "No stored password. Type it.",
      "Your position.",
  };

  const std::string mainRaw = readFile("../../src/main.cpp");
  const std::string mainSrc = codeOnly(mainRaw);
  const std::string nodesRaw = readFile("../../src/screens/nodes_tab.cpp");
  const std::string nodesSrc = codeOnly(nodesRaw);
  const std::string rptrRaw = readFile("../../src/screens/rptr_tab.cpp");
  const std::string rptrSrc = codeOnly(rptrRaw);
  const std::string mapRaw = readFile("../../src/screens/map_tab.cpp");
  const std::string mapSrc = codeOnly(mapRaw);
  const std::string all = mainRaw + nodesRaw + rptrRaw + mapRaw;

  for (const char* t : toasts) {
    if (!sentenceStyle(t)) {
      printf("FAIL toast style: %s\n", t);
      ++g_fail;
    }
    if (!contains(all, t)) {
      printf("FAIL toast missing from source: %s\n", t);
      ++g_fail;
    }
  }

  // Every direct showToast("..." / toast("...") literal in the four files must pass the style.
  const std::string* files[] = {&mainSrc, &nodesSrc, &rptrSrc, &mapSrc};
  const char* names[] = {"main.cpp", "nodes_tab.cpp", "rptr_tab.cpp", "map_tab.cpp"};
  int scanned = 0;
  for (int i = 0; i < 4; ++i) {
    std::istringstream in(*files[i]);
    std::string line;
    while (std::getline(in, line)) {
      if (line.find("showToast(") == std::string::npos && line.find("toast(") == std::string::npos) {
        continue;
      }
      if (line.find("void showToast(") != std::string::npos || line.find("void toast(") != std::string::npos) {
        continue;
      }
      for (const std::string& q : quotedOnLine(line)) {
        if (q.find('%') != std::string::npos || q.size() >= 4) {
          ++scanned;
          if (!sentenceStyle(q.c_str())) {
            printf("FAIL %s finished toast is not a sentence: \"%s\"\n", names[i], q.c_str());
            ++g_fail;
          }
        }
      }
    }
  }
  CHECK(scanned >= 40);

  // In-progress RPTR result lines keep their ellipsis; they are result text, never a finished toast.
  CHECK(contains(rptrSrc, "snprintf(g_rptrResult, sizeof(g_rptrResult), \"Applying...\");"));
  CHECK(contains(rptrSrc, "snprintf(g_rptrResult, sizeof(g_rptrResult), \"Sending advert (%s)...\""));
  // No old unfinished action-toast strings remain.
  const char* oldToasts[] = {
      "Path reset\"", "Contact removed\"", "Sound saved\"", "Map recentred\"", "Marker cleared\"",
      "Time set\"", "Time not set\"", "Channel added\"", "Channel joined\"", "Channel renamed\"",
      "Channel removed\"", "Messages cleared\"", "Name saved\"", "Network forgotten\"",
      "Repeater forgotten\"", "Favourite added\"", "Favourite removed\"", "Your position\"",
      "Advert sent (flood)\"", "Advert not sent\"",
  };
  for (const char* old : oldToasts) {
    if (contains(mainSrc, old) || contains(nodesSrc, old) || contains(rptrSrc, old) ||
        contains(mapSrc, old)) {
      printf("FAIL old unpunctuated toast still in source: %s\n", old);
      ++g_fail;
    }
  }

  // One feedback per action: the RPTR result-line XOR toast guard stays.
  const std::string rptrDone = block(rptrSrc, "static void rptrCheckApplyDone()", "\n}\n");
  const size_t guard = rptrDone.find("if (!onRptrPage)");
  const size_t notify = rptrDone.find("om::toasts::notify(");
  CHECK(guard != std::string::npos && notify != std::string::npos && guard < notify);

  // Toast stays 5 s, dismissal on touch, and the dismissing tap is consumed (EST-346).
  CHECK(kToastMs == 5000);
  ToastState ts;
  CHECK(ts.show("Path reset.", 1000, kToastMs));
  CHECK(ts.visible(5999) && !ts.visible(6000));
  CHECK(contains(mainSrc, "toastDismissOnPress(om::ui::toastState(), millis())"));
  CHECK(contains(mainSrc, "dismissed the toast, gesture spent"));
}

int main() {
  testOneBackKey();
  testOutsidePressIsCancelOnPress();
  testCommitLabelTable();
  testAccentWiring();
  testCardKbTable();
  testChatDraftTapKeepsPageShift();
  testToastStyle();
  if (g_fail != 0) {
    printf("test_s542_x4: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s542_x4: one Back key, press-away Cancel, commit labels, accents, CardKB table, "
         "Chat draft tap, one-style toasts: all checks passed\n");
  return 0;
}
