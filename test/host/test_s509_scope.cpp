// SPDX-License-Identifier: MIT
// S509: the per-channel Region / scope model, with the system g++ and no device.
//
// What it proves (the same header+machine the firmware compiles):
//   * a stored value maps to exactly one mode: empty/null = Default, OverMesh's "!none" = No scope,
//     anything else = Region;
//   * the name canonicaliser: a leading '#' is dropped ("#si" and "si" are one region, which is what
//     MeshCore's hash does), MeshCore's character rule is enforced, 30 characters is the limit, a
//     leading '$' (a PRIVATE region, whose key cannot be derived) is refused, and nothing is written
//     on a refusal;
//   * resolution order, OverMesh's: the channel's scope, else the node default, else unscoped; "No
//     scope" BEATS a node default (the app had exactly this bug once, S470);
//   * a stored name that is no longer legal falls back to Default instead of being truncated into a
//     different region;
//   * the row texts: the Channel page shows the SETTING (default / none / #si), and the "Default"
//     row's value is what Default resolves to right now.
#include <stdio.h>
#include <string.h>

#include "ui/channel_scope.h"

static int g_fail = 0;

static void check(bool ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    ++g_fail;
  }
}

static const char* text(void (*fn)(const char*, char*, int), const char* a) {
  static char buf[64];
  buf[0] = 0;
  fn(a, buf, (int)sizeof(buf));
  return buf;
}

static void testModes() {
  check(om::ui::scopeModeFor("") == om::ui::ScopeMode::Default, "empty = Default");
  check(om::ui::scopeModeFor(nullptr) == om::ui::ScopeMode::Default, "missing = Default");
  check(om::ui::scopeModeFor("!none") == om::ui::ScopeMode::None, "the sentinel = No scope");
  check(om::ui::scopeModeFor("si") == om::ui::ScopeMode::Region, "a name = Region");
  // The sentinel is OverMesh's own text (S470): if one side changes, this fails.
  check(strcmp(om::ui::kScopeNone, "!none") == 0, "the sentinel is OverMesh's");
  // Compile-time usable too: the UI switches on it.
  static_assert(om::ui::scopeModeFor("") == om::ui::ScopeMode::Default, "constexpr Default");
  static_assert(om::ui::scopeModeFor("!none") == om::ui::ScopeMode::None, "constexpr None");
  static_assert(om::ui::scopeModeFor("#si") == om::ui::ScopeMode::Region, "constexpr Region");
  // A name that merely CONTAINS the sentinel is a region, not the sentinel.
  check(om::ui::scopeModeFor("!none2") == om::ui::ScopeMode::Region, "sentinel is exact");
}

static void testCanonical() {
  char out[64];

  int n = om::ui::scopeNameCanonical("si", out, (int)sizeof(out));
  check(n == 2 && strcmp(out, "si") == 0, "a plain name survives");

  n = om::ui::scopeNameCanonical("#si", out, (int)sizeof(out));
  check(n == 2 && strcmp(out, "si") == 0, "#si and si are one region");

  n = om::ui::scopeNameCanonical("  #si  ", out, (int)sizeof(out));
  check(n == 2 && strcmp(out, "si") == 0, "air around a pasted name is trimmed");

  n = om::ui::scopeNameCanonical("SI", out, (int)sizeof(out));
  check(n == 2 && strcmp(out, "SI") == 0, "case is kept: MeshCore hashes the name as typed");

  n = om::ui::scopeNameCanonical("si-lj", out, (int)sizeof(out));
  check(n == 5 && strcmp(out, "si-lj") == 0, "'-' is a name character");

  n = om::ui::scopeNameCanonical("eu$1", out, (int)sizeof(out));
  check(n == 4 && strcmp(out, "eu$1") == 0, "'$' inside a name is fine (only a LEADING one is private)");

  // Refusals. Each must leave `out` empty: nothing is written on a refusal.
  const char* bad[] = {"", "#", "   ", "$si", "#$si", "si lj", "si.lj", "si/lj", "*", "."};
  for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
    out[0] = 'x';
    n = om::ui::scopeNameCanonical(bad[i], out, (int)sizeof(out));
    if (n != -1 || out[0] != 0) {
      printf("FAIL refused name %u (%s) returned %d\n", i, bad[i], n);
      ++g_fail;
    }
  }
  check(om::ui::scopeNameCanonical(nullptr, out, (int)sizeof(out)) == -1, "null is refused");

  // The limit is MeshCore's RegionEntry::name[31]: 30 characters.
  char name31[40];
  memset(name31, 'a', sizeof(name31));
  name31[30] = 0;
  n = om::ui::scopeNameCanonical(name31, out, (int)sizeof(out));
  check(n == 30 && strlen(out) == 30, "30 characters is the limit");
  name31[30] = 'a';
  name31[31] = 0;
  check(om::ui::scopeNameCanonical(name31, out, (int)sizeof(out)) == -1, "31 characters is refused");

  // A buffer that cannot hold the name is a refusal, not a truncation.
  char small[4];
  check(om::ui::scopeNameCanonical("sisi", small, (int)sizeof(small)) == -1,
        "too small a buffer refuses instead of cutting the name");
  check(om::ui::scopeNameCanonical("si", small, (int)sizeof(small)) == 2 && strcmp(small, "si") == 0,
        "and it still works when the name fits");

  // An accented letter is two bytes and MeshCore accepts both (regionNameChar: any byte >= 'A').
  n = om::ui::scopeNameCanonical("lju", out, (int)sizeof(out));
  check(n == 3, "ASCII control");
  n = om::ui::scopeNameCanonical("s\xc5\xa1", out, (int)sizeof(out));   // "sš"
  check(n == 3, "a UTF-8 letter counts as its bytes");
}

static void testResolution() {
  om::ui::ScopePlan p;

  p = om::ui::scopePlanFor("si", "");
  check(p.mode == om::ui::ScopeMode::Region && strcmp(p.region, "si") == 0, "Region wins");
  check(!p.inheritsDefault, "a channel region is not the node's default");

  p = om::ui::scopePlanFor("", "si");
  check(p.mode == om::ui::ScopeMode::Default && strcmp(p.region, "si") == 0,
        "Default follows the node default");
  check(p.inheritsDefault, "and says so: the node's stored key is used, not a re-derived one");

  p = om::ui::scopePlanFor("", "");
  check(p.mode == om::ui::ScopeMode::Default && p.region[0] == 0, "Default with no node default = unscoped");
  check(p.inheritsDefault, "still inherited (nothing to inherit)");

  p = om::ui::scopePlanFor("!none", "si");
  check(p.mode == om::ui::ScopeMode::None && p.region[0] == 0,
        "No scope BEATS the node default (the S470 bug)");
  check(!p.inheritsDefault, "No scope is the channel's own choice");

  // A stored value that is no longer a legal name must not be truncated into a different region.
  p = om::ui::scopePlanFor("si lj", "");
  check(p.mode == om::ui::ScopeMode::Default && p.region[0] == 0, "corrupt stored name -> Default");

  // The node default itself is canonicalised as well (a phone may store "#si").
  p = om::ui::scopePlanFor("", "#si");
  check(p.mode == om::ui::ScopeMode::Default && strcmp(p.region, "si") == 0,
        "the node default is canonicalised too");
}

static void testTexts() {
  check(strcmp(text(om::ui::scopeSettingText, ""), "default") == 0, "row: default");
  check(strcmp(text(om::ui::scopeSettingText, "!none"), "none") == 0, "row: none");
  check(strcmp(text(om::ui::scopeSettingText, "si"), "#si") == 0, "row: #si");
  check(strcmp(text(om::ui::scopeSettingText, "#si"), "#si") == 0, "row: never ##si");

  check(strcmp(text(om::ui::scopeDefaultText, ""), "unscoped") == 0, "Default row: unscoped");
  check(strcmp(text(om::ui::scopeDefaultText, "si"), "#si") == 0, "Default row: #si");

  check(strcmp(text(om::ui::scopeRegionText, ""), "not set") == 0, "region row: not set");
  check(strcmp(text(om::ui::scopeRegionText, "si"), "#si") == 0, "region row: #si");
}

int main() {
  testModes();
  testCanonical();
  testResolution();
  testTexts();
  if (g_fail != 0) {
    printf("S509 scope: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("S509 scope: OK\n");
  return 0;
}
