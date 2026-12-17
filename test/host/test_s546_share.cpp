// SPDX-License-Identifier: MIT
// S546 round P host test: share the GPS receiver's own position in the open chat.
//
// C++ (pure, system g++):
//   1. the pure rules in src/ui/share_pos.h: the three-state decision (fresh / old / none, including
//      the uint32 millis() wrap), the age wording, the rounded 5-decimal coordinate formatter, the
//      message text (pin + OpenStreetMap link + geo: link, one space between every piece, the same
//      coordinates in all four places, no trailing space), the confirmation question (both forms)
//      and the danger rule (Public by PSK, hashtag by name, private and DM gold);
//   2. the longest text fits BOTH budgets (DM and channel with our own name, no reply mention), and
//      the main.cpp send buffer holds it without truncation (snprintf's return compared to cap);
//   3. the popup wiring: ConfirmKind::SharePosition, verb "Send", the question survives the bounded
//      copy even at the longest DM/channel name, and the danger flag reaches the red key;
//   4. the layout of the closed compose row: the pin key drawn 26 x 26, tap/pressed rect >= 30 x 30,
//      disjoint from field / fieldTap / fieldClearTap, composeRowHitAt() answers SharePos on the pin
//      and Field just right of it, and the keyboard sheet is unchanged;
//   5. the USB command parser accepts `sharepos` with no arguments and refuses extra ones;
//   6. source checks for the shell and the screens: the share path reads g_gps only (never posOwn()
//      or the Fixed source), adds no draft/reply/keyboard state and no "@Name" mention, logs never
//      carry a coordinate or the text, and the send goes through meshDmSend / meshLinkSend.
//
// Every failure prints got / want. The test is armed: mutate the formatter to truncate, detect
// Public by name, read posOwn(), or log the coordinates, and it FAILs (proven in the round notes).
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "mesh_text.h"
#include "ui/chat_layout.h"
#include "ui/compose_text.h"
#include "ui/confirm_sheet.h"
#include "ui/share_pos.h"
#include "usb_cmd_logic.h"

using namespace om;
using namespace om::ui;

static int g_fail = 0;

static void checkInt(const char* file, int line, const char* what, long long got, long long want) {
  if (got != want) {
    printf("FAIL %s:%d %s: got %lld, want %lld\n", file, line, what, got, want);
    ++g_fail;
  }
}

static void checkAtMost(const char* file, int line, const char* what, long long got, long long want) {
  if (got > want) {
    printf("FAIL %s:%d %s: got %lld, want <= %lld\n", file, line, what, got, want);
    ++g_fail;
  }
}

static void checkAtLeast(const char* file, int line, const char* what, long long got, long long want) {
  if (got < want) {
    printf("FAIL %s:%d %s: got %lld, want >= %lld\n", file, line, what, got, want);
    ++g_fail;
  }
}

static void checkStr(const char* file, int line, const char* what, const char* got,
                     const char* want) {
  const char* g = got != nullptr ? got : "(null)";
  const char* w = want != nullptr ? want : "(null)";
  if (strcmp(g, w) != 0) {
    printf("FAIL %s:%d %s: got \"%s\", want \"%s\"\n", file, line, what, g, w);
    ++g_fail;
  }
}

static void checkTrue(const char* file, int line, const char* what, bool got) {
  if (!got) {
    printf("FAIL %s:%d %s: got false, want true\n", file, line, what);
    ++g_fail;
  }
}

#define CHECK_INT(got, want, what) checkInt(__FILE__, __LINE__, what, (long long)(got), (long long)(want))
#define CHECK_AT_MOST(got, want, what) checkAtMost(__FILE__, __LINE__, what, (long long)(got), (long long)(want))
#define CHECK_AT_LEAST(got, want, what) checkAtLeast(__FILE__, __LINE__, what, (long long)(got), (long long)(want))
#define CHECK_STR(got, want, what) checkStr(__FILE__, __LINE__, what, got, want)
#define CHECK_TRUE(cond, what) checkTrue(__FILE__, __LINE__, what, (cond))

// Exactly one space between pieces: no leading, no trailing, no "  ".
static bool singleSpacesOnly(const char* s) {
  if (s == nullptr || s[0] == 0) return false;
  const size_t n = strlen(s);
  if (s[0] == ' ' || s[n - 1] == ' ') return false;
  for (size_t i = 0; i + 1 < n; ++i) {
    if (s[i] == ' ' && s[i + 1] == ' ') return false;
  }
  return true;
}

static int countChar(const char* s, char c) {
  int n = 0;
  for (; s != nullptr && *s != 0; ++s) {
    if (*s == c) ++n;
  }
  return n;
}

static int countSubstr(const char* hay, const char* needle) {
  if (hay == nullptr || needle == nullptr || needle[0] == 0) return 0;
  int n = 0;
  const size_t len = strlen(needle);
  for (const char* p = strstr(hay, needle); p != nullptr; p = strstr(p + len, needle)) ++n;
  return n;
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

// Code only: // comments stripped (the source rules must not be satisfied by a comment).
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

static std::string block(const std::string& src, const char* start, const char* end) {
  const size_t a = src.find(start);
  if (a == std::string::npos) return std::string();
  const size_t b = src.find(end, a + strlen(start));
  if (b == std::string::npos) return src.substr(a);
  return src.substr(a, b - a);
}

static bool isFloatFormat(const std::string& fmt) {
  for (size_t i = 0; i < fmt.size(); ++i) {
    if (fmt[i] != '%') continue;
    size_t j = i + 1;
    while (j < fmt.size() && (fmt[j] == '-' || fmt[j] == '+' || fmt[j] == ' ' || fmt[j] == '0' ||
                              fmt[j] == '#')) {
      ++j;
    }
    while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') ++j;
    if (j < fmt.size() && fmt[j] == '.') {
      ++j;
      while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') ++j;
    }
    if (j < fmt.size() && (fmt[j] == 'f' || fmt[j] == 'F' || fmt[j] == 'e' || fmt[j] == 'E' ||
                           fmt[j] == 'g' || fmt[j] == 'G')) {
      return true;
    }
  }
  return false;
}

// A coordinate or the formatted position text in a log's arguments. The format's string literals
// are removed before this check, so words in a message are not mistaken for identifiers.
static bool logArgsLeak(const std::string& args) {
  static const char* const kTokens[] = {"lat", "lon", "latitude", "longitude", "g_gps", "posOwn",
                                        "msg", "g_kbText", "wire", "text"};
  for (const char* t : kTokens) {
    size_t pos = 0;
    while ((pos = args.find(t, pos)) != std::string::npos) {
      const bool leftOk = pos == 0 || !(isalnum((unsigned char)args[pos - 1]) ||
                                        args[pos - 1] == '_');
      const size_t end = pos + strlen(t);
      const bool rightOk = end >= args.size() || !(isalnum((unsigned char)args[end]) ||
                                                   args[end] == '_');
      if (leftOk && rightOk) return true;
      pos = end;
    }
  }
  return false;
}

// Every Serial.printf/println call in `src`, checked for a float format or a leaked coordinate/text
// argument. `count` receives how many statements were scanned (positive control).
static bool serialLeaks(const std::string& src, int* count = nullptr) {
  int n = 0;
  bool bad = false;
  static const char* const kCalls[] = {"Serial.printf(", "Serial.println("};
  for (const char* call : kCalls) {
    const size_t clen = strlen(call);
    for (size_t p = src.find(call); p != std::string::npos; p = src.find(call, p + clen)) {
      size_t i = p + clen;
      int depth = 1;
      while (i < src.size() && depth > 0) {
        if (src[i] == '(') ++depth;
        else if (src[i] == ')') --depth;
        ++i;
      }
      const std::string stmt = src.substr(p, i - p);
      ++n;
      // Format literals: everything between quotes (escapes skipped), joined.
      std::string fmt;
      std::string args;
      bool inStr = false;
      for (size_t k = 0; k < stmt.size(); ++k) {
        const char c = stmt[k];
        if (!inStr) {
          if (c == '"') {
            inStr = true;
            args += "\"\"";
            fmt += ' ';
          } else {
            args += c;
          }
        } else {
          if (c == '\\' && k + 1 < stmt.size()) {
            fmt += c;
            fmt += stmt[++k];
          } else if (c == '"') {
            inStr = false;
          } else {
            fmt += c;
          }
        }
      }
      if (isFloatFormat(fmt) || logArgsLeak(args)) bad = true;
    }
  }
  if (count) *count = n;
  return bad;
}

// ----------------------------------------------------------------------------------------- 1. state
static void testDecision() {
  // a) Fresh: g_gps.valid -> send as is, even before any lastFixMs stamp exists.
  SharePosDecision d = sharePosDecide(true, 46.04201, 14.50451, 0, 999999);
  CHECK_INT((int)d.state, (int)SharePosState::Fresh, "fresh state");
  CHECK_INT(d.ageMs, 0, "fresh ageMs");

  // b) Old: !valid but lastFixMs != 0 and the last point is valid.
  d = sharePosDecide(false, 46.04201, 14.50451, 1000, 1000 + 45000);
  CHECK_INT((int)d.state, (int)SharePosState::Old, "old state");
  CHECK_INT(d.ageMs, 45000, "old ageMs");

  // c) None: never had a fix this boot.
  d = sharePosDecide(false, 46.04201, 14.50451, 0, 999999);
  CHECK_INT((int)d.state, (int)SharePosState::None, "no-fix-this-boot state");

  // c) None: the point is invalid ((0,0), out of range, or invalid even with the valid flag set).
  d = sharePosDecide(false, 0.0, 0.0, 1000, 2000);
  CHECK_INT((int)d.state, (int)SharePosState::None, "invalid (0,0) state");
  d = sharePosDecide(false, 95.0, 14.5, 1000, 2000);
  CHECK_INT((int)d.state, (int)SharePosState::None, "invalid latitude state");
  d = sharePosDecide(false, -46.0, 181.0, 1000, 2000);
  CHECK_INT((int)d.state, (int)SharePosState::None, "invalid longitude state");
  d = sharePosDecide(true, 0.0, 0.0, 1000, 2000);
  CHECK_INT((int)d.state, (int)SharePosState::None, "valid flag with invalid point state");

  // millis() wrap: uint32 subtraction, not signed.
  d = sharePosDecide(false, 46.0, 14.0, 0xFFFFFF00u, 0x00000100u);
  CHECK_INT((int)d.state, (int)SharePosState::Old, "wrap state");
  CHECK_INT(d.ageMs, 0x200u, "wrap ageMs");
  d = sharePosDecide(false, 46.0, 14.0, 0xFFFFF000u, 0x00001000u);
  CHECK_INT(d.ageMs, 0x2000u, "wrap 8 s ageMs");
  char age[24];
  sharePosAgeText(d.ageMs, age, sizeof(age));
  CHECK_STR(age, "8 s", "wrap age wording");

  // A full day across the wrap still reads 1 d, not ~49 days.
  const uint32_t start = 0xFFFF0000u;
  const uint32_t now = (uint32_t)(start + 86400000u);
  d = sharePosDecide(false, 46.0, 14.0, start, now);
  CHECK_INT(d.ageMs, 86400000u, "wrap day ageMs");
  sharePosAgeText(d.ageMs, age, sizeof(age));
  CHECK_STR(age, "1 d", "wrap day wording");
}

// ------------------------------------------------------------------------------------------ 2. age
static void testAgeWording() {
  struct Case {
    uint32_t ms;
    const char* want;
  };
  const Case cases[] = {
      {0u, "0 s"},
      {45000u, "45 s"},
      {59999u, "59 s"},
      {60000u, "1 min"},
      {360000u, "6 min"},
      {3600000u, "1 h"},
      {7500000u, "2 h 5 min"},
      {86340000u, "23 h 59 min"},
      {86400000u, "1 d"},
      {5u * 86400000u, "5 d"},
  };
  for (const Case& c : cases) {
    char got[24];
    sharePosAgeText(c.ms, got, sizeof(got));
    CHECK_STR(got, c.want, "age wording");
  }
}

// ------------------------------------------------------------------------------------ 3. formatter
static void testFormatter() {
  char out[32];
  // 5 decimals, ROUNDED (not truncated).
  sharePosCoordText(46.042015, out, sizeof(out));
  CHECK_STR(out, "46.04202", "round 46.042015");
  sharePosCoordText(46.042014, out, sizeof(out));
  CHECK_STR(out, "46.04201", "round 46.042014");
  // negatives keep their minus sign (S/W), no '+' on positives, decimals zero-padded.
  sharePosCoordText(-89.99999, out, sizeof(out));
  CHECK_STR(out, "-89.99999", "negative latitude");
  sharePosCoordText(-179.99999, out, sizeof(out));
  CHECK_STR(out, "-179.99999", "negative longitude");
  sharePosCoordText(14.5, out, sizeof(out));
  CHECK_STR(out, "14.50000", "zero-padded decimals");
  sharePosCoordText(-14.5, out, sizeof(out));
  CHECK_STR(out, "-14.50000", "negative zero-padded decimals");
  sharePosCoordText(0.0, out, sizeof(out));
  CHECK_STR(out, "0.00000", "zero");

  // Link pieces are named constants the OM side can be checked against.
  CHECK_STR(kSharePosOsmPrefix, "https://osm.org/?mlat=", "OSM prefix constant");
  CHECK_STR(kSharePosOsmMlon, "&mlon=", "OSM mlon constant");
  CHECK_STR(kSharePosOsmZoom, "&zoom=17", "OSM zoom constant");
  CHECK_STR(kSharePosGeoPrefix, "geo:", "geo prefix constant");

  // The coordinates as the text must carry them (one formatter, four copies).
  char lat[24];
  char lon[24];
  sharePosCoordText(46.04201, lat, sizeof(lat));
  sharePosCoordText(14.50451, lon, sizeof(lon));

  // Fresh text: pin, OSM link, geo: link, exactly one space between them.
  SharePosDecision fresh = sharePosDecide(true, 46.04201, 14.50451, 0, 1000);
  char text[160];
  int n = sharePosText(fresh, text, sizeof(text));
  CHECK_STR(text,
            "\xF0\x9F\x93\x8D https://osm.org/?mlat=46.04201&mlon=14.50451&zoom=17 "
            "geo:46.04201,14.50451",
            "fresh text");
  CHECK_INT(n, (int)strlen(text), "fresh sharePosText return");
  CHECK_TRUE(singleSpacesOnly(text), "fresh: one space between pieces, no double space");
  CHECK_INT(countChar(text, ' '), 2, "fresh: exactly two spaces (pin/OSM, OSM/geo)");
  CHECK_TRUE(text[strlen(text) - 1] != ' ', "fresh: no trailing space");
  CHECK_INT(countSubstr(text, lat), 2, "fresh: latitude appears in both links");
  CHECK_INT(countSubstr(text, lon), 2, "fresh: longitude appears in both links");
  CHECK_TRUE(strstr(text, kSharePosOsmPrefix) != nullptr && strstr(text, kSharePosOsmMlon) != nullptr &&
                 strstr(text, kSharePosOsmZoom) != nullptr && strstr(text, kSharePosGeoPrefix) != nullptr,
             "fresh: OSM and geo prefix constants present");

  // Old text: the age note is one space after the geo link.
  SharePosDecision old = sharePosDecide(false, 46.04201, 14.50451, 1000000, 1000000 + 360000);
  n = sharePosText(old, text, sizeof(text));
  CHECK_STR(text,
            "\xF0\x9F\x93\x8D https://osm.org/?mlat=46.04201&mlon=14.50451&zoom=17 "
            "geo:46.04201,14.50451 (fix 6 min old)",
            "old text");
  CHECK_INT(n, (int)strlen(text), "old sharePosText return");
  CHECK_TRUE(singleSpacesOnly(text), "old: one space between pieces, no double space");
  CHECK_TRUE(strstr(text, "&zoom=17 geo:") != nullptr, "old: exactly one space between the links");
  CHECK_INT(countSubstr(text, " (fix 6 min old)"), 1, "old: exactly one space before the age note");
  CHECK_TRUE(text[strlen(text) - 1] != ' ', "old: no trailing space");
  CHECK_INT(countSubstr(text, lat), 2, "old: latitude appears in both links");
  CHECK_INT(countSubstr(text, lon), 2, "old: longitude appears in both links");

  // None: no text.
  SharePosDecision none = sharePosDecide(false, 0.0, 0.0, 0, 0);
  n = sharePosText(none, text, sizeof(text));
  CHECK_STR(text, "", "none text");
  CHECK_INT(n, 0, "none sharePosText return");
}

// --------------------------------------------------------------------- 4. longest case + budgets
static void testLongestFitsBothBudgets() {
  // 23 h 59 min is the longest age wording; -89.99999, -179.99999 the longest coordinate pair.
  const uint32_t ageMs = (23u * 3600u + 59u * 60u) * 1000u;
  SharePosDecision d = sharePosDecide(false, -89.99999, -179.99999, 1000, 1000 + ageMs);
  char text[160];
  const int ret = sharePosText(d, text, sizeof(text));
  CHECK_STR(text,
            "\xF0\x9F\x93\x8D https://osm.org/?mlat=-89.99999&mlon=-179.99999&zoom=17 "
            "geo:-89.99999,-179.99999 (fix 23 h 59 min old)",
            "longest text");
  const int len = (int)strlen(text);
  CHECK_INT(ret, len, "longest sharePosText return");
  CHECK_TRUE(singleSpacesOnly(text), "longest: one space between pieces, no trailing space");
  CHECK_TRUE(strstr(text, "&zoom=17 geo:") != nullptr, "longest: exactly one space between the links");
  char maxName[32];
  memset(maxName, 'n', 31);
  maxName[31] = 0;
  const int dmBudget = kMeshDmTextMax;
  const int chanBudget = composeAllowance(false, nullptr, "OM Lite");
  const int nameBudget = composeAllowance(false, nullptr, maxName);
  printf("share text longest case: %d bytes (DM budget %d, channel budget %d, 31-byte own name %d)\n",
         len, dmBudget, chanBudget, nameBudget);

  CHECK_AT_MOST(len, dmBudget, "longest text vs DM budget (kMeshDmTextMax)");
  CHECK_AT_MOST(len, chanBudget, "longest text vs channel budget (our name, no reply mention)");
  CHECK_AT_MOST(len, nameBudget, "longest text vs channel budget with a 31-byte own name");
  CHECK_TRUE(sharePosFits(text, true, "OM Lite"), "sharePosFits DM");
  CHECK_TRUE(sharePosFits(text, false, "OM Lite"), "sharePosFits channel");
  CHECK_INT(sharePosBudget(true, "OM Lite"), kMeshDmTextMax, "sharePosBudget DM");
  CHECK_INT(sharePosBudget(false, "OM Lite"), composeAllowance(false, nullptr, "OM Lite"),
            "sharePosBudget channel");

  // Four identical coordinate copies in the longest case too (two per link, same strings).
  char lat[24];
  char lon[24];
  sharePosCoordText(-89.99999, lat, sizeof(lat));
  sharePosCoordText(-179.99999, lon, sizeof(lon));
  CHECK_INT(countSubstr(text, lat), 2, "longest: latitude appears in both links");
  CHECK_INT(countSubstr(text, lon), 2, "longest: longitude appears in both links");

  // Truncation detection: snprintf's would-be length vs the buffer.
  char exact[120];
  const int exactRet = sharePosText(d, exact, (size_t)(len + 1));
  CHECK_TRUE(exactRet == len && (int)strlen(exact) == len, "len+1 buffer: no truncation");
  char small[96];
  const int smallRet = sharePosText(d, small, sizeof(small));
  CHECK_TRUE(smallRet >= (int)sizeof(small), "96-byte buffer: return >= cap detects truncation");
  CHECK_INT((int)strlen(small), (int)sizeof(small) - 1, "96-byte buffer is cut to cap-1 bytes");

  // The shell's real send buffer (main.cpp sharePositionSendNow) must hold the longest text with
  // margin AND sharePosText must return < cap there (no truncation).
  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  const std::string shareBlock = block(mainSrc, "static om::ui::SharePosDecision sharePosNow()",
                                       "static void handleChatTap(");
  int msgCap = 0;
  const size_t at = shareBlock.find("char msg[");
  if (at != std::string::npos) sscanf(shareBlock.c_str() + at, "char msg[%d]", &msgCap);
  CHECK_AT_LEAST(msgCap, len + 1 + 16,
                 "main.cpp msg buffer holds the longest text + terminator with margin");
  std::vector<char> sendBuf((size_t)(msgCap > 0 ? msgCap : 1), 0);
  const int sendRet = sharePosText(d, sendBuf.data(), sendBuf.size());
  CHECK_INT(sendRet, len, "sharePosText return in main.cpp's msg buffer");
  CHECK_TRUE(sendRet < msgCap, "sharePosText does not truncate at main.cpp's msg buffer size");
  CHECK_INT((int)strlen(sendBuf.data()), len, "main.cpp msg buffer text is complete");
}

// ------------------------------------------------------------------------------------- 5. question
static void testQuestionAndPopup() {
  char q[128];
  SharePosDecision fresh = sharePosDecide(true, 46.04201, 14.50451, 0, 1000);
  sharePosQuestionFor(fresh, "#si", q, sizeof(q));
  CHECK_STR(q, "Send your GPS position to #si?", "fresh question");

  SharePosDecision old = sharePosDecide(false, 46.04201, 14.50451, 1000000, 1000000 + 360000);
  sharePosQuestionFor(old, "DM: Alice", q, sizeof(q));
  CHECK_STR(q, "Send your GPS position (fix 6 min old) to DM: Alice?", "old question");

  // The popup kind: verb "Send", the question survives the bounded copy, and `on` carries danger.
  ConfirmAsk ask;
  CHECK_TRUE(ask.begin(ConfirmKind::SharePosition, 0, q, false), "begin SharePosition");
  CHECK_STR(ask.text, "Send your GPS position (fix 6 min old) to DM: Alice?", "popup question");
  CHECK_STR(confirmVerbFor(ask.kind, ask.on), "Send", "popup verb");
  CHECK_INT((int)confirmIsDangerous(ask.kind, ask.on), 0, "DM/danger=false is gold");
  CHECK_INT((int)ask.answer(ConfirmSheetHit::Confirm), (int)ConfirmKind::SharePosition,
            "popup confirm answer");
  CHECK_INT((int)ask.open, 0, "popup closed after confirm");

  // Longest possible question: 31-byte contact name under "DM: " + 23 h 59 min age.
  char maxName[32];
  memset(maxName, 'n', 31);
  maxName[31] = 0;
  char dmName[40];
  snprintf(dmName, sizeof(dmName), "DM: %s", maxName);
  const uint32_t ageMs = (23u * 3600u + 59u * 60u) * 1000u;
  SharePosDecision longest = sharePosDecide(false, 46.0, 14.0, 1000, 1000 + ageMs);
  sharePosQuestionFor(longest, dmName, q, sizeof(q));
  const int qlen = (int)strlen(q);
  CHECK_AT_MOST(qlen, ConfirmAsk::kValueCap - 1, "longest question fits ConfirmAsk::kValueCap");
  ConfirmAsk longAsk;
  CHECK_TRUE(longAsk.begin(ConfirmKind::SharePosition, 0, q, true), "begin longest question");
  CHECK_STR(longAsk.text, q, "longest question not truncated");
  CHECK_STR(confirmVerbFor(longAsk.kind, longAsk.on), "Send", "longest verb");
  CHECK_INT((int)confirmIsDangerous(longAsk.kind, longAsk.on), 1, "danger=true is red");
  CHECK_INT((int)longAsk.answer(ConfirmSheetHit::Cancel), (int)ConfirmKind::None,
            "popup cancel answer");
}

// --------------------------------------------------------------------------------------- 6. danger
static void testDangerColour() {
  uint8_t pub[16];
  uint8_t other[16];
  memset(pub, 0xAB, sizeof(pub));       // stands for mcPublicPsk()
  memset(other, 0x11, sizeof(other));   // a private channel's key

  // Public channel identified by its PSK (whatever its name is).
  CHECK_INT(sharePosDanger(false, "Public", pub, pub), 1, "Public PSK is red");
  CHECK_INT(sharePosDanger(false, "Anything", pub, pub), 1, "Public PSK under another name is red");
  // A hashtag channel is red by its name.
  CHECK_INT(sharePosDanger(false, "#si", other, pub), 1, "'#si' hashtag is red");
  CHECK_INT(sharePosDanger(false, "#si", pub, pub), 1, "'#si' with Public PSK is red");
  // Private channel is gold.
  CHECK_INT(sharePosDanger(false, "Private", other, pub), 0, "private channel is gold");
  // A channel NAMED "Public" with another PSK is gold: the PSK decides, never the name.
  CHECK_INT(sharePosDanger(false, "Public", other, pub), 0,
            "channel named Public with another PSK is gold");
  // A DM is gold.
  CHECK_INT(sharePosDanger(true, "DM: Alice", nullptr, pub), 0, "DM is gold");
  CHECK_INT(sharePosDanger(true, "#si", nullptr, pub), 0, "DM with a hashtag name is still gold");
}

// --------------------------------------------------------------------------------------- 7. layout
static void testLayout() {
  const Layout& L = l2();
  const ChatLayout closed = chatLayoutFor(L, false, false, false, false);

  // The pin key: drawn 26 x 26, tap rect >= 30 x 30 and the pressed look uses that same rect.
  CHECK_INT(closed.sharePos.w, 26, "pin drawn width");
  CHECK_INT(closed.sharePos.h, 26, "pin drawn height");
  CHECK_INT(closed.sharePosTap.w, kTapMin, "pin tap width");
  CHECK_INT(closed.sharePosTap.h, kTapMin, "pin tap height");
  CHECK_TRUE(closed.sharePosTap.x == closed.compose.x && closed.sharePosTap.y == closed.compose.y,
             "pin sits at the LEFT end of the compose row");
  CHECK_TRUE(closed.sharePosTap.contains(closed.sharePos.x, closed.sharePos.y) &&
                 closed.sharePos.right() <= closed.sharePosTap.right() &&
                 closed.sharePos.bottom() <= closed.sharePosTap.bottom(),
             "drawn pin inside its tap rect");

  // The field, fieldTap and fieldClearTap shrink by the pin's width: NO overlap with the pin.
  CHECK_TRUE(!closed.sharePosTap.overlaps(closed.field), "pin tap vs field: no overlap");
  CHECK_TRUE(!closed.sharePosTap.overlaps(closed.fieldTap), "pin tap vs fieldTap: no overlap");
  CHECK_TRUE(!closed.sharePosTap.overlaps(closed.fieldClearTap),
             "pin tap vs fieldClearTap: no overlap");
  CHECK_TRUE(!closed.sharePos.overlaps(closed.field), "drawn pin vs field: no overlap");
  CHECK_INT(closed.fieldTap.w, closed.compose.w - kSharePosKeyW, "fieldTap shrinks by pin width");
  CHECK_INT(closed.fieldTap.x, closed.sharePosTap.right(), "fieldTap starts at pin right edge");
  CHECK_INT(closed.field.w, closed.compose.w - kSharePosKeyW - 2 * kComposePadX,
            "field plate shrinks by pin width");
  CHECK_TRUE(closed.fieldTap.contains(closed.field.x, closed.field.y) &&
                 closed.field.right() <= closed.fieldTap.right(),
             "field plate inside its tap band");

  // chatScreenHit's closed-row order: SharePos on the pin, Field just right of it; a draft's X
  // still answers Clear, and the pin never triggers on the field.
  const int cy = closed.compose.y + closed.compose.h / 2;
  const int pinCx = closed.sharePosTap.x + closed.sharePosTap.w / 2;
  CHECK_INT((int)composeRowHitAt(closed, false, pinCx, cy), (int)ComposeHit::SharePos,
            "hit on the pin");
  CHECK_INT((int)composeRowHitAt(closed, false, closed.sharePosTap.right(), cy),
            (int)ComposeHit::Field, "hit just right of the pin is Field");
  CHECK_INT((int)composeRowHitAt(closed, true, closed.field.x + 2, cy), (int)ComposeHit::Field,
            "field does not trigger the pin");
  const int clearCx = closed.fieldClear.x + closed.fieldClear.w / 2;
  const int clearCy = closed.fieldClear.y + closed.fieldClear.h / 2;
  CHECK_INT((int)composeRowHitAt(closed, true, clearCx, clearCy), (int)ComposeHit::Clear,
            "draft X still hits Clear");

  // Not on the keyboard sheet: the open layout has no pin and the draft line is unchanged.
  const ChatLayout open = chatLayoutFor(L, true, false, false, false);
  CHECK_TRUE(open.sharePos.empty() && open.sharePosTap.empty(), "no pin on the keyboard sheet");
  CHECK_INT(open.draft.x, kOskPad, "sheet draft line x unchanged");
  CHECK_INT(open.draft.w, open.clearBtn.x - kOskKeyGap - kOskPad, "sheet draft line width unchanged");
  CHECK_INT(open.sendBtn.x, L.width - kOskPad - kSendBtnW, "sheet Send key unchanged");
}

// ----------------------------------------------------------------------------------- 8. USB parser
static void testUsbParser() {
  char a[] = "sharepos";
  om::usb::Command c = om::usb::parseCommand(a);
  CHECK_TRUE(c.error == nullptr, "sharepos parses");
  CHECK_INT((int)c.kind, (int)om::usb::Kind::SharePos, "sharepos kind");

  char b[] = "sharepos now";
  c = om::usb::parseCommand(b);
  CHECK_TRUE(c.error != nullptr && strcmp(c.error, "args") == 0, "sharepos refuses extra words");
}

// ---------------------------------------------------------------------------------- 9. source rules
static void testSourceChecks() {
  const std::string mainSrc = codeOnly(readFile("../../src/main.cpp"));
  const std::string chatSrc = codeOnly(readFile("../../src/ui/screen_chat.cpp"));
  const std::string usbSrc = codeOnly(readFile("../../src/usb_commands.cpp"));
  const std::string usbLogic = codeOnly(readFile("../../src/usb_cmd_logic.cpp"));
  const std::string shareH = readFile("../../src/ui/share_pos.h");

  // chatSend() split: the shared air door calls BOTH facade doors, and chatSend() keeps its lines.
  const std::string airDoor = block(mainSrc, "static bool chatSendOnOpenChat(",
                                    "static bool chatSend()");
  CHECK_TRUE(!airDoor.empty(), "chatSendOnOpenChat exists");
  CHECK_TRUE(contains(airDoor, "om::meshDmSend(thread, wire)"), "DM door is meshDmSend");
  CHECK_TRUE(contains(airDoor, "om::meshLinkSend(chan, wire)"), "channel door is meshLinkSend");
  const std::string chatSend = block(mainSrc, "static bool chatSend()", "static void chatSendDraft()");
  CHECK_TRUE(contains(chatSend, "chatSendOnOpenChat(g_kbText, true)"), "chatSend DM uses the door");
  CHECK_TRUE(contains(chatSend, "chatSendOnOpenChat(wire, false)"), "chatSend channel uses the door");
  CHECK_TRUE(contains(chatSend, "om::ui::sendEnabled(g_kbText)"), "chatSend still refuses empty");
  CHECK_TRUE(contains(chatSend, "[chat] send refused: %u bytes, %d allowed"),
             "chatSend still refuses over-long");
  CHECK_TRUE(contains(chatSend, "[mc] UI DM send: %s, %u B"), "chatSend DM log unchanged");
  CHECK_TRUE(contains(chatSend, "[mc] UI send: %s, %u B%s"), "chatSend channel log unchanged");
  CHECK_TRUE(contains(chatSend, "om::sounds::playEvent(SoundEvent::Sent)") == false,
             "sounds live in the shared door only");

  const std::string shareBlock = block(mainSrc, "static om::ui::SharePosDecision sharePosNow()",
                                       "static void handleChatTap(");
  CHECK_TRUE(!shareBlock.empty(), "share path block found");
  // The GPS receiver's own point only: never posOwn() / the Fixed source.
  CHECK_TRUE(!contains(shareBlock, "posOwn"), "share path never reads posOwn()");
  CHECK_TRUE(!contains(shareBlock, "ownPick"), "share path never reads the Fixed pick point");
  CHECK_TRUE(!contains(shareBlock, "posSource"), "share path never reads the Position source");
  CHECK_TRUE(contains(shareBlock, "g_gps.valid") && contains(shareBlock, "g_gps.lastFixMs"),
             "share path reads g_gps");
  // Same air door: the position send goes through chatSendOnOpenChat (meshDmSend / meshLinkSend).
  CHECK_TRUE(contains(shareBlock, "chatSendOnOpenChat(msg, dm)"),
             "position send goes through the shared air door");
  // Draft, reply bar and keyboard untouched; no "@Name" mention added.
  CHECK_TRUE(!contains(shareBlock, "g_kbText"), "share path never touches the draft");
  CHECK_TRUE(!contains(shareBlock, "g_replySeq") && !contains(shareBlock, "g_replyName"),
             "share path never touches the reply bar");
  CHECK_TRUE(!contains(shareBlock, "g_kb."), "share path never touches the keyboard state");
  CHECK_TRUE(!contains(shareBlock, "\"@%s"), "share path adds no @Name mention");
  CHECK_TRUE(contains(shareBlock, "showToast(\"No GPS fix yet.\")"), "state c shows the one toast");
  CHECK_TRUE(contains(shareBlock, "om::ui::ConfirmKind::SharePosition"),
             "the ask uses ConfirmKind::SharePosition");
  CHECK_TRUE(contains(mainSrc, "case om::ui::ChatHit::SharePos:"), "chat tap handles SharePos");
  const std::string apply = block(mainSrc, "static void applyConfirmed(", "static void confirmAnswer(");
  CHECK_TRUE(contains(apply, "case om::ui::ConfirmKind::SharePosition:"),
             "applyConfirmed handles SharePosition");
  CHECK_TRUE(contains(apply, "sharePositionSendNow();"), "applyConfirmed runs the share send");
  CHECK_TRUE(contains(mainSrc, "ui::SharePosResult sharePositionNow() { return ::sharePositionSendNow(); }"),
             "app_shell exposes the same path to the USB command");

  // Logs: rule 9. The share path's Serial statements carry no float format and no coordinate/text.
  int shareLogs = 0;
  CHECK_TRUE(!serialLeaks(shareBlock, &shareLogs), "share path logs carry no coordinate or text");
  CHECK_TRUE(shareLogs >= 3, "positive control: the share path's log statements were scanned");
  CHECK_TRUE(contains(shareBlock, "[chat] position shared: %s, %s, %s"),
             "shared log shape");
  CHECK_TRUE(contains(shareBlock, "[chat] position share refused: no fix"),
             "refused log shape");
  CHECK_TRUE(!contains(shareH, "Serial."), "share_pos.h logs nothing");
  CHECK_TRUE(!contains(shareH, "%f") && !contains(shareH, "%.5f"),
             "share_pos.h carries no float format string");
  // Armed negative controls: the scanner must catch the shapes rule 9 forbids.
  CHECK_TRUE(serialLeaks("Serial.printf(\"[chat] position shared: %.5f, %.5f\\n\", g_gps.lat, g_gps.lon);"),
             "negative control: coordinate log is caught");
  CHECK_TRUE(serialLeaks("Serial.printf(\"[chat] position shared: %s\\n\", msg);"),
             "negative control: position text log is caught");
  CHECK_TRUE(!serialLeaks("Serial.printf(\"[chat] position shared: %s, %s, %s\\n\", "
                          "sent ? \"ok\" : \"failed\", dm ? \"dm\" : \"channel\", fixLine);"),
             "clean log shape is not a false positive");

  // The screen wiring: composeRowHitAt in chatScreenHit, SharePos pressed rect == tap rect, drawing.
  CHECK_TRUE(contains(chatSrc, "composeRowHitAt(g, draftClearable(v.draft), x, y)"),
             "chatScreenHit uses composeRowHitAt");
  CHECK_TRUE(contains(chatSrc, "case ComposeHit::SharePos:") &&
                 contains(chatSrc, "r.hit = ChatHit::SharePos;"),
             "chatScreenHit maps SharePos");
  CHECK_TRUE(contains(chatSrc, "case ComposeHit::Field:") && contains(chatSrc, "r.hit = ChatHit::Field;"),
             "chatScreenHit maps Field");
  const std::string press = block(chatSrc, "case ChatHit::SharePos:", "case ChatHit::Field:");
  CHECK_TRUE(contains(press, "t.rect = g.sharePosTap;"), "pressed look = pin tap rect");
  CHECK_TRUE(contains(chatSrc, "drawSharePosKey(d, g.sharePos)"), "drawCompose draws the pin key");
  const std::string pinDraw = block(chatSrc, "void drawSharePosKey(", "void drawCompose(");
  CHECK_TRUE(contains(pinDraw, "fillCircle(") && contains(pinDraw, "fillTriangle("),
             "pin drawn with primitives");
  CHECK_TRUE(!contains(pinDraw, "drawString"), "pin needs no font glyph");

  // The USB command runs the same action and refuses with "refused: no fix".
  CHECK_TRUE(contains(usbSrc, "case om::usb::Kind::SharePos:"), "USB SharePos handler");
  CHECK_TRUE(contains(usbSrc, "om::app::sharePositionNow()"), "USB calls the shared action");
  CHECK_TRUE(contains(usbSrc, "cmdError(reply, cap, \"refused: no fix\")"),
             "USB refuses with refused: no fix");
  CHECK_TRUE(contains(usbLogic, "strcmp(verb, \"sharepos\") == 0"), "parser knows sharepos");
}

int main() {
  testDecision();
  testAgeWording();
  testFormatter();
  testLongestFitsBothBudgets();
  testQuestionAndPopup();
  testDangerColour();
  testLayout();
  testUsbParser();
  testSourceChecks();
  if (g_fail != 0) {
    printf("test_s546_share: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s546_share: GPS state/age/text/question/danger, budgets, pin layout, USB parser "
         "and share-path source rules: all checks passed\n");
  return 0;
}
