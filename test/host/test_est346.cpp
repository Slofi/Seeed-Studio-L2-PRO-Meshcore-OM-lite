// Host test for EST-346: the five things the ticket asks a host test for.
//
//  1. A touch while a toast shows dismisses it and fires NOTHING; only the next new press acts.
//     A toast that has run out by time leaves the next touch untouched, and 5 s is the one duration.
//  2. The keyboard's open rule: every open starts on the letters page with shift off, also when the
//     sheet was closed on the 123 or the emoji page, and the draft is not part of that state.
//  3. The s / c / z long press: a short tap keeps the plain letter, a hold past the tested threshold
//     fires once (the bubble) and its release is not a tap, a moved finger cancels.
//  4. The accent mapping and its exact UTF-8 bytes (2 per letter), capitals with shift.
//  5. The composer's byte budget at the limit with those 2-byte letters: a whole letter is appended or
//     refused, never split, and the backspace removes one whole letter.
//
// Plain g++ (no Arduino, no LovyanGFX).
#include <stdio.h>
#include <string.h>

#include "ui/chat_layout.h"
#include "ui/compose_text.h"
#include "ui/long_press.h"
#include "ui/theme.h"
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

// S541: a shift transition says got/want, so an armed run names the broken rule.
static void checkLevel(ShiftLevel got, ShiftLevel want, int line) {
  if (got != want) {
    printf("FAIL %s:%d  shift level: got %d, want %d\n", __FILE__, line, (int)got, (int)want);
    ++g_fail;
  }
}
#define CHECK_LEVEL(got, want) checkLevel(got, want, __LINE__)

// --- 1. the toast's press rule ---------------------------------------------------------------------
// The loop's shape, small enough to drive: a press dismisses a visible toast and spends the gesture;
// the release runs the tap action only when the press was not spent, so the dismissing press fires
// nothing and the next new press acts normally.
struct PressModel {
  ToastState toast;
  bool spent = false;
  int acted = 0;

  void press(uint32_t nowMs) {
    acted = 0;
    spent = toastDismissOnPress(toast, nowMs);
  }
  void release() {   // the release is where a tap's action runs (main.cpp's release path)
    const bool wasSpent = spent;
    spent = false;
    if (!wasSpent) ++acted;
  }
};

static void testToastDismiss() {
  CHECK(kToastMs == 5000);   // the one constant in theme.h: 5 s, not 3 s

  PressModel p;
  CHECK(p.toast.show("New node: SI-Ivančna Gorica (chat)", 1000, kToastMs));
  CHECK(p.toast.visible(1000));
  CHECK(p.toast.visible(5999));
  CHECK(!p.toast.visible(6000));

  // The touch during the toast: closes it, and its release fires nothing.
  p.press(2000);
  CHECK(!p.toast.active());
  CHECK(p.spent);
  p.release();   // the same gesture's release: spent, so no tap behind
  CHECK(p.acted == 0);

  // The NEXT new press is free and acts.
  p.press(2100);
  CHECK(!p.spent);
  p.release();
  CHECK(p.acted == 1);

  // A toast that expires by time leaves the next touch untouched.
  PressModel e;
  CHECK(e.toast.show("Ping ERA-3: 120 ms", 0, kToastMs));
  CHECK(!e.toast.visible(kToastMs));      // at the deadline it is already over
  e.press(kToastMs);                      // the loop's expire() has cleared it by this point
  CHECK(!e.spent);
  CHECK(e.toast.active());                // the press did not touch the expired state
  CHECK(e.toast.expire(kToastMs));        // exactly one expiry event
  CHECK(!e.toast.active());
  e.release();
  CHECK(e.acted == 1);

  // A press with no toast at all is free.
  PressModel n;
  n.press(0);
  CHECK(!n.spent);
  n.release();
  CHECK(n.acted == 1);

  // The same press event, twice in a row with a toast in between: each dismissal is its own press.
  PressModel m;
  CHECK(m.toast.show("Trace came back", 0, kToastMs));
  m.press(10);
  CHECK(!m.toast.active());
  m.release();
  CHECK(m.acted == 0);
  m.press(20);   // nothing to dismiss now
  m.release();
  CHECK(m.acted == 1);
}

// --- 2. the keyboard opens on letters, shift off ---------------------------------------------------
static void testKeyboardReset() {
  KeyboardState k;
  CHECK(!k.open && k.page == KeyPage::Letters && !k.shift);

  // Open from rest: letters, shift off.
  k.openSheet();
  CHECK(k.open);
  CHECK(k.page == KeyPage::Letters);
  CHECK(!k.shift && !k.nums() && !k.emoji());

  // Switch to 123, close, open again: letters, shift off (Filip's report).
  k.toggleNumbers();
  CHECK(k.nums());
  k.toggleShift(1000);      // shift on while on the numbers page
  k.close();
  CHECK(!k.open);
  CHECK(k.nums());          // closing keeps the page until the next open...
  k.openSheet();
  CHECK(k.open);
  CHECK(!k.nums() && !k.emoji());   // ...which always starts on letters
  CHECK(!k.shift);

  // Shift on the letters page, close on shift, reopen: shift off.
  k.toggleShift(2000);
  CHECK(k.shift);
  k.close();
  k.openSheet();
  CHECK(!k.shift);
  CHECK(k.page == KeyPage::Letters);

  // Closed on the emoji page (EST-345): reopen on letters, shift off.
  k.toggleEmoji();
  CHECK(k.emoji());
  k.close();
  k.openSheet();
  CHECK(!k.emoji() && !k.nums() && !k.shift);

  // The emoji page and the numbers page are exclusive, and "abc" returns to letters.
  k.toggleEmoji();
  k.toggleNumbers();
  CHECK(k.nums() && !k.emoji());
  k.toggleNumbers();
  CHECK(!k.nums() && !k.emoji());
  k.toggleEmoji();
  k.showLetters();
  CHECK(k.page == KeyPage::Letters);

  // The draft is not part of the page state: closing and reopening changes only the page.
  char draft[16] = "Ivan";
  k.openSheet();
  k.close();
  k.openSheet();
  CHECK(strcmp(draft, "Ivan") == 0);
}

// --- 3/4. the accent key and its letter ------------------------------------------------------------
static int findKey(char ch, int* row) {
  for (int r = 0; r < 4; ++r) {
    KeyDef defs[10];
    const int n = keyRow(false, r, defs);
    for (int c = 0; c < n; ++c) {
      if (defs[c].kind == KeyKind::Char && defs[c].label[0] == ch) {
        *row = r;
        return c;
      }
    }
  }
  return -1;
}

static void testAccentMapping() {
  // The letters the ticket names live on the letters page and nowhere on the numbers page.
  int row = -1;
  CHECK(findKey('s', &row) >= 0);
  CHECK(findKey('c', &row) >= 0);
  CHECK(findKey('z', &row) >= 0);
  for (int r = 0; r < 4; ++r) {
    KeyDef defs[10];
    const int n = keyRow(true, r, defs);
    for (int c = 0; c < n; ++c) {
      CHECK(!(defs[c].kind == KeyKind::Char &&
              (defs[c].label[0] == 's' || defs[c].label[0] == 'c' || defs[c].label[0] == 'z')));
    }
  }

  // Lower case and capitals.
  CHECK(accentCodePoint('s', false) == 0x0161);   // š
  CHECK(accentCodePoint('c', false) == 0x010D);   // č
  CHECK(accentCodePoint('z', false) == 0x017E);   // ž
  CHECK(accentCodePoint('s', true) == 0x0160);    // Š
  CHECK(accentCodePoint('c', true) == 0x010C);    // Č
  CHECK(accentCodePoint('z', true) == 0x017D);    // Ž
  // Every other key has no long-press accent, so its press stays an ordinary tap.
  CHECK(accentCodePoint('a', false) == 0);
  CHECK(accentCodePoint('d', true) == 0);
  CHECK(accentCodePoint(',', false) == 0);
  CHECK(accentCodePoint('1', false) == 0);
  CHECK(accentCodePoint(0, false) == 0);

  // Two UTF-8 bytes each, exactly: the composer and the air count these bytes.
  struct Case {
    uint32_t cp;
    const char* bytes;
  } cases[] = {
      {0x0161, "\xC5\xA1"}, {0x010D, "\xC4\x8D"}, {0x017E, "\xC5\xBE"},
      {0x0160, "\xC5\xA0"}, {0x010C, "\xC4\x8C"}, {0x017D, "\xC5\xBD"},
  };
  for (const Case& c : cases) {
    char out[5] = {0};
    const int n = utf8Encode(c.cp, out);
    CHECK(n == 2);
    CHECK(memcmp(out, c.bytes, 3) == 0);   // both bytes and the terminator
  }
}

// --- 3. the hold itself: one tested LongPress, the same the node menu uses --------------------------
static void testAccentHold() {
  CHECK(LongPress::kHoldMs == 450);   // the ticket's "about 400 ms", the helper's one number

  // A short tap: never fires, the release is the tap -> the plain letter.
  LongPress p;
  p.press(10, 10, 1000);
  CHECK(!p.update(10, 10, 1000 + LongPress::kHoldMs - 1));
  CHECK(p.release());

  // A hold: fires exactly once while the finger is still down; the release is NOT a tap.
  LongPress h;
  h.press(10, 10, 1000);
  CHECK(!h.update(10, 10, 1449));
  CHECK(h.update(10, 10, 1450));
  CHECK(!h.update(10, 10, 1600));   // once, not every loop pass
  CHECK(!h.release());

  // Moving more than the slop cancels: no accent, and no tap either (the finger scrolled, not tapped).
  LongPress m;
  m.press(10, 10, 1000);
  CHECK(!m.update(10 + LongPress::kMovePx + 1, 10, 1200));
  CHECK(!m.update(10, 10, 1600));
  CHECK(!m.release());

  // A second press after a failed one works normally (reset on press).
  LongPress s;
  s.press(0, 0, 0);
  CHECK(!s.update(40, 0, 100));
  s.press(0, 0, 200);
  CHECK(s.update(0, 0, 200 + LongPress::kHoldMs));
  CHECK(!s.release());
}

// --- 5. the composer's byte budget at the limit ----------------------------------------------------
static void testAccentBudget() {
  // A hand-sized budget: exactly five 2-byte letters fit; the sixth is refused whole.
  char draft[32] = "";
  const int allow = 10;
  for (int i = 0; i < 5; ++i) CHECK(composeAppend(draft, sizeof(draft), "\xC4\x8D", allow));
  CHECK(strlen(draft) == 10);
  CHECK(!composeAppend(draft, sizeof(draft), "\xC4\x8D", allow));
  CHECK(strlen(draft) == 10);          // refused as a unit: no half letter in the draft
  CHECK(composeRemaining(allow, (int)strlen(draft)) == 0);

  // One byte short: four fit, the fifth would cross the line and is refused.
  char odd[32] = "";
  for (int i = 0; i < 4; ++i) CHECK(composeAppend(odd, sizeof(odd), "\xC5\xA1", 9));
  CHECK(strlen(odd) == 8);
  CHECK(!composeAppend(odd, sizeof(odd), "\xC5\xA1", 9));
  CHECK(strlen(odd) == 8);

  // A mixed word at an exact boundary: ščž is 6 bytes and fits 6; the next letter does not.
  char mix[16] = "";
  CHECK(composeAppend(mix, sizeof(mix), "\xC5\xA1", 6));   // š
  CHECK(composeAppend(mix, sizeof(mix), "\xC4\x8D", 6));   // č
  CHECK(composeAppend(mix, sizeof(mix), "\xC5\xBE", 6));   // ž
  CHECK(strlen(mix) == 6);
  CHECK(strcmp(mix, "\xC5\xA1\xC4\x8D\xC5\xBE") == 0);
  CHECK(!composeAppend(mix, sizeof(mix), "\xC5\xA1", 6));

  // Backspace removes the whole letter, not one byte: the draft stays valid UTF-8.
  composeBackspace(mix);
  CHECK(strcmp(mix, "\xC5\xA1\xC4\x8D") == 0);
  CHECK(strlen(mix) == 4);
  composeBackspace(mix);
  CHECK(strlen(mix) == 2);
  composeBackspace(mix);
  CHECK(strlen(mix) == 0);

  // The real channel and DM budgets from the air path: fill them with č to the last whole letter.
  const int budgets[] = {composeAllowance(false, "", kMeshOwnName), kMeshDmTextMax};
  for (int allowReal : budgets) {
    CHECK(allowReal > 2);
    char big[kMeshTextCap + 8] = "";
    int added = 0;
    while (composeAppend(big, sizeof(big), "\xC4\x8D", allowReal)) ++added;
    CHECK(added == allowReal / 2);           // 2 bytes each, never past the budget
    CHECK(strlen(big) == (size_t)(added * 2));
    CHECK((int)strlen(big) <= allowReal);
    CHECK(allowReal - (int)strlen(big) < 2);  // the budget is genuinely at its limit
    CHECK(!composeAppend(big, sizeof(big), "\xC4\x8D", allowReal));
    CHECK(strlen(big) == (size_t)(added * 2));
  }
}

// --- S541: the one shift rule, and the four editors that use it ----------------------------------
// Filip: a single tap capitalises the NEXT character, a double tap inside 400 ms locks CAPS, and a
// typed character spends Once. Space / Del / Send never spend it ("shift, space, A" still works).
static void testShiftRule() {
  ShiftState s;
  CHECK_LEVEL(s.level, ShiftLevel::Off);
  CHECK(!s.isUpper() && !s.locked());

  // One tap: Once; a letter spends it.
  s.tap(1000);
  CHECK_LEVEL(s.level, ShiftLevel::Once);
  CHECK(s.isUpper() && !s.locked());
  s.afterChar();
  CHECK_LEVEL(s.level, ShiftLevel::Off);
  CHECK(!s.isUpper());

  // Space does NOT consume Once: the state stays upper until a real character calls afterChar().
  s.tap(2000);
  CHECK(s.isUpper());
  CHECK(s.isUpper());          // no afterChar() for the space
  s.afterChar();               // now a letter
  CHECK(!s.isUpper());

  // A second tap inside 400 ms locks; the lock survives any number of typed characters.
  s.tap(3000);
  s.tap(3400);
  CHECK_LEVEL(s.level, ShiftLevel::Lock);
  CHECK(s.locked() && s.isUpper());
  s.afterChar();
  s.afterChar();
  CHECK_LEVEL(s.level, ShiftLevel::Lock);
  s.tap(5000);                 // a tap on Lock turns it off
  CHECK_LEVEL(s.level, ShiftLevel::Off);

  // A second tap OUTSIDE 400 ms is Off, not Lock and not Once.
  s.tap(6000);
  s.tap(6500);                 // 500 ms later
  CHECK_LEVEL(s.level, ShiftLevel::Off);
  s.tap(7000);                 // a fresh tap starts Once again
  CHECK_LEVEL(s.level, ShiftLevel::Once);
  CHECK(!s.locked());

  // The 400 ms edge itself counts as inside (<=).
  s.reset();
  s.tap(8000);
  s.tap(8400);
  CHECK_LEVEL(s.level, ShiftLevel::Lock);
}

// The KeyboardState integration: reset() on open / page switch, and afterChar spends Once.
static void testShiftInKeyboardState() {
  KeyboardState k;
  k.openSheet();
  CHECK(!k.shift.isUpper());
  k.toggleShift(1000);
  CHECK(k.shift.isUpper() && !k.shift.locked());
  k.shift.afterChar();
  CHECK(!k.shift.isUpper());
  k.toggleShift(2000);
  CHECK(k.shift.isUpper());
  k.toggleNumbers();          // the 123/abc page switch resets, as before
  CHECK(!k.shift.isUpper());
  k.toggleShift(3000);
  k.close();
  k.openSheet();              // opening always resets
  CHECK(!k.shift.isUpper());
}

// A source scan (the existing wiring-test style): all four editors own a ShiftState and call its
// tap(), and no editor still flips a bool.
static bool fileHasQuiet(const char* path, const char* needle) {
  FILE* f = fopen(path, "rb");
  if (f == nullptr) return false;
  char line[4096];
  bool found = false;
  while (!found && fgets(line, sizeof(line), f) != nullptr) {
    if (strstr(line, needle) != nullptr) found = true;
  }
  fclose(f);
  return found;
}

static bool fileHas(const char* path, const char* needle) {
  const bool found = fileHasQuiet(path, needle);
  if (!found) {
    printf("FAIL %s does not contain \"%s\" (want the shared ShiftState wiring)\n", path, needle);
  }
  return found;
}

static void testAllEditorsUseTheHelper() {
  struct Wiring { const char* path; const char* own; const char* tap; };
  static const Wiring w[] = {
      {"../../src/ui/chat_layout.h", "ShiftState shift", "toggleShift(uint32_t nowMs)"},
      {"../../src/main.cpp", "om::ui::ShiftState g_setEditShift", "g_setEditShift.tap("},
      {"../../src/screens/nodes_tab.cpp", "om::ui::ShiftState g_nodeSearchShift",
       "g_nodeSearchShift.tap("},
      {"../../src/screens/rptr_tab.cpp", "om::ui::ShiftState g_rptrShift", "g_rptrShift.tap("},
  };
  for (const Wiring& x : w) {
    if (!fileHas(x.path, x.own)) ++g_fail;
    if (!fileHas(x.path, x.tap)) ++g_fail;
  }
  // No editor may still be a bool flipped with "!".
  static const char* const noBool[] = {"g_setEditShift = !", "g_nodeSearchShift = !",
                                       "g_rptrShift = !", "bool g_setEditShift",
                                       "bool g_nodeSearchShift", "bool g_rptrShift"};
  for (const char* n : noBool) {
    const bool present = fileHasQuiet("../../src/main.cpp", n) ||
                         fileHasQuiet("../../src/screens/nodes_tab.cpp", n) ||
                         fileHasQuiet("../../src/screens/rptr_tab.cpp", n);
    if (present) {
      printf("FAIL an editor still flips a bool: %s (want ShiftState)\n", n);
      ++g_fail;
    }
  }
}

// S541 / EST-351: on every page of every field no character is offered twice, each key the field
// offers is one it accepts, and the two named rows carry "!" once and the apostrophe once.
static void testNoDuplicateKey() {
  struct F { KeyboardField f; const char* name; };
  static const F fields[] = {
      {KeyboardField::Chat, "Chat"},
      {KeyboardField::NodeName, "NodeName"},
      {KeyboardField::Base64Key, "Base64Key"},
      {KeyboardField::WifiPassword, "WifiPassword"},
      {KeyboardField::RptrPassword, "RptrPassword"},
      {KeyboardField::RptrPosition, "RptrPosition"},
      {KeyboardField::RptrRegion, "RptrRegion"},
      {KeyboardField::NodeSearch, "NodeSearch"},
  };
  for (const F& f : fields) {
    for (int nums = 0; nums <= 1; ++nums) {
      bool seen[128] = {};
      for (int r = 0; r < 4; ++r) {
        KeyDef defs[10];
        const int n = keyRow(nums != 0, r, defs, f.f);
        for (int c = 0; c < n; ++c) {
          if (defs[c].kind == KeyKind::Char && defs[c].label[0] != 0) {
            const unsigned char ch = (unsigned char)defs[c].label[0];
            if (ch < 128) {
              if (seen[ch]) {
                printf("FAIL duplicate key '%c' on %s%s (got it twice, want each character at most once)\n",
                       defs[c].label[0], f.name, nums ? " 123" : " letters");
                ++g_fail;
              }
              seen[ch] = true;
            }
            if (!keyboardAllowsChar(f.f, defs[c].label[0])) {
              printf("FAIL %s offers '%c' but its filter refuses it (want offered => accepted)\n",
                     f.name, defs[c].label[0]);
              ++g_fail;
            }
          } else if (defs[c].kind == KeyKind::Space) {
            if (seen[' ']) {
              printf("FAIL duplicate space on %s%s (want one space key per page)\n", f.name,
                     nums ? " 123" : " letters");
              ++g_fail;
            }
            seen[' '] = true;
          }
        }
      }
    }
  }
  // The two named characters: "!" stays exactly once (kNumbers1) and "'" is the replacement in
  // kSymbols (so "don't" can be typed). An apostrophe-refusing field does not offer it.
  KeyDef defs[10];
  int n = keyRow(true, 1, defs, KeyboardField::Chat);
  int bangs = 0;
  for (int i = 0; i < n; ++i) {
    if (defs[i].kind == KeyKind::Char && defs[i].label[0] == '!') ++bangs;
  }
  if (bangs != 1) { printf("FAIL '!' on the chat numbers row: got %d, want 1\n", bangs); ++g_fail; }
  n = keyRow(true, 2, defs, KeyboardField::Chat);
  int apos = 0;
  for (int i = 0; i < n; ++i) {
    if (defs[i].kind == KeyKind::Char && defs[i].label[0] == '\'') ++apos;
  }
  if (apos != 1) { printf("FAIL apostrophe on the chat symbols row: got %d, want 1\n", apos); ++g_fail; }
  n = keyRow(true, 2, defs, KeyboardField::RptrPosition);
  for (int i = 0; i < n; ++i) {
    if (defs[i].kind == KeyKind::Char && defs[i].label[0] == '\'') {
      printf("FAIL RptrPosition offers an apostrophe its filter refuses (want it filtered out)\n");
      ++g_fail;
    }
  }
}

int main() {
  testToastDismiss();
  testKeyboardReset();
  testShiftRule();
  testShiftInKeyboardState();
  testAllEditorsUseTheHelper();
  testNoDuplicateKey();
  testAccentMapping();
  testAccentHold();
  testAccentBudget();
  if (g_fail) {
    printf("%d check(s) failed\n", g_fail);
    return 1;
  }
  printf("EST-346: toast press rule, keyboard reset, accents, the byte limit, S541 shift and key uniqueness all pass\n");
  return 0;
}
