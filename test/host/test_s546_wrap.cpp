// SPDX-License-Identifier: MIT
// S546 round W host test: the word wrapper must never write a line with a negative length.
//
// The bug (Filip's position message in Chat): wrapText()'s "word does not fit after other words"
// branch closed the line and moved lineStart to the word but left lineEnd behind. The retried word
// was measured again as "not empty", so every pass wrote the same negative len (lineEnd < lineStart)
// until maxLines (24). Here the REAL src/ui/text_wrap.cpp runs with a fixed 7 px per byte / 14 px
// per emoji advance, the exact position text, and a coverage walk that proves every line is
// non-empty, in order, non-overlapping, and covers the whole source (only collapsed spaces skipped).
//
// Also proves the chat's own message-band model with a block TALLER than the band (kMaxWrapLines
// text lines + the DM status line): it scrolls, msgAt() answers only inside the band, and the
// visible rect (msgClipToBand, the pressed target) is always clipped to g.msgs. Source checks prove
// the draw loop clips to g.msgs and uses the same band clip for its skip test and both pressed
// targets (message block and sender name).
//
// Every failure prints got / want. The test is armed: remove `lineEnd = i;` from text_wrap.cpp and
// the position-text checks FAIL (repeated bad line + guard count); break msgClipToBand / the clip
// in screen_chat.cpp and the tall-block checks FAIL.
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>

#include "ui/chat_layout.h"
#include "ui/notice_panel.h"
#include "ui/text_wrap.h"
#include "ui/theme.h"

using namespace om;
using namespace om::ui;

static int g_fail = 0;

static void checkInt(const char* file, int line, const char* what, long long got, long long want) {
  if (got != want) {
    printf("FAIL %s:%d %s: got %lld, want %lld\n", file, line, what, got, want);
    ++g_fail;
  }
}

static void checkRange(const char* file, int line, const char* what, long long got, long long lo,
                       long long hi) {
  if (got < lo || got > hi) {
    printf("FAIL %s:%d %s: got %lld, want %lld..%lld\n", file, line, what, got, lo, hi);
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
#define CHECK_RANGE(got, lo, hi, what) \
  checkRange(__FILE__, __LINE__, what, (long long)(got), (long long)(lo), (long long)(hi))
#define CHECK_TRUE(cond, what) checkTrue(__FILE__, __LINE__, what, (cond))

// The device measure used by the ticket: 7 px per ASCII byte, 14 px for an emoji code point.
// walk by drawable unit so an emoji is one 14 px unit, never 4 x 7.
static int measure7(void* ctx, const char* text, int len) {
  (void)ctx;
  int w = 0;
  for (int i = 0; i < len;) {
    TextUnit u;
    const int next = textUnitAt(text, len, i, &u);
    if (next <= i) break;
    i = next;
    if (u.cp >= 0x1F000u) w += 14;
    else w += 7 * (u.end - u.start);
  }
  return w;
}

// The exact fresh position text from ui/share_pos.h (79 bytes, the pin emoji then two links).
static const char* const kPosText =
    "\xF0\x9F\x93\x8D https://osm.org/?mlat=46.04201&mlon=14.50451&zoom=17 "
    "geo:46.04201,14.50451";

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

// Code only: // comments stripped, so a source rule can never be satisfied by a comment.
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

// One wrap scenario: line count in [minLines, maxLines], every line non-empty, starts in order,
// no overlap, gaps only spaces, the last line reaches the end of the source, and each line fits
// its width. Also proves the negative-len guard never fired.
static void checkWrap(const char* what, const char* text, int firstW, int nextW, int minLines,
                      int maxLines) {
  WrapLine lines[kMaxWrapLines];
  const int before = wrapNegativeLenCount();
  const int n = wrapText(text, measure7, nullptr, firstW, nextW, lines, kMaxWrapLines);
  const int fired = wrapNegativeLenCount() - before;
  if (fired != 0) {
    printf("FAIL %s negative-len guard: got %d clamped line(s) (last raw len %d), want 0\n", what,
           fired, wrapLastNegativeLen());
    ++g_fail;
  }
  CHECK_RANGE(n, minLines, maxLines, what);

  const int srcLen = (int)strlen(text);
  int prevEnd = 0;
  for (int i = 0; i < n; ++i) {
    const int s = lines[i].start;
    const int len = lines[i].len;
    if (len <= 0) {
      printf("FAIL %s line %d (start %d) len: got %d, want > 0\n", what, i, s, len);
      ++g_fail;
    }
    if (s < 0 || s < prevEnd) {
      printf("FAIL %s line %d start: got %d, want in [%d, %d]\n", what, i, s, prevEnd, srcLen);
      ++g_fail;
    } else {
      for (int k = prevEnd; k < s; ++k) {
        if (text[k] != ' ') {
          printf("FAIL %s gap before line %d: text[%d] got 0x%02X, want a space\n", what, i, k,
                 (unsigned char)text[k]);
          ++g_fail;
          break;
        }
      }
    }
    if (s >= 0 && len > 0 && s + len > srcLen) {
      printf("FAIL %s line %d end: got %d, want <= %d\n", what, i, s + len, srcLen);
      ++g_fail;
    } else if (s >= 0 && len > 0) {
      const int w = measure7(nullptr, text + s, len);
      const int lim = (i == 0) ? firstW : nextW;
      if (w > lim) {
        printf("FAIL %s line %d width: got %d, want <= %d\n", what, i, w, lim);
        ++g_fail;
      }
    }
    if (s >= 0 && s + len > prevEnd) prevEnd = s + len;
  }
  if (prevEnd != srcLen) {
    printf("FAIL %s covered bytes: got %d, want %d (text in order, no gaps/overlap)\n", what,
           prevEnd, srcLen);
    ++g_fail;
  }
  if (wrapConsumed(text, lines, n) != srcLen && n < kMaxWrapLines) {
    printf("FAIL %s wrapConsumed: got %d, want %d\n", what, wrapConsumed(text, lines, n), srcLen);
    ++g_fail;
  }
}

static void testPositionText() {
  // The exact received/sent message, at the ticket's 7 px per byte / 14 per emoji, firstW 200,
  // nextW 296. Before the fix this returned 24 lines: "📍" then 23 lines of len -1 at start 5.
  checkWrap("position text", kPosText, 200, 296, 3, 5);

  WrapLine lines[kMaxWrapLines];
  const int n = wrapText(kPosText, measure7, nullptr, 200, 296, lines, kMaxWrapLines);
  CHECK_INT(n, 3, "position text line count");
  if (n >= 3) {
    CHECK_INT(lines[0].start, 0, "position line 0 start");
    CHECK_INT(lines[0].len, 4, "position line 0 len (the pin emoji)");
    CHECK_INT(lines[1].start, 5, "position line 1 start (the OSM link)");
    CHECK_INT(lines[1].len, 42, "position line 1 len");
    CHECK_INT(lines[2].start, 47, "position line 2 start");
    CHECK_INT(lines[2].len, 32, "position line 2 len");
  }
}

static void testWordScenarios() {
  char text[256];
  char word[128];

  // a long word after a short word (the !lineEmpty branch with a word that cannot fit alone)
  memset(word, 'a', 60);
  word[60] = 0;
  snprintf(text, sizeof(text), "hi %s", word);
  checkWrap("long word after short word", text, 100, 100, 5, 20);

  // a long word first (splits from an initially empty line)
  checkWrap("long word first", word, 100, 100, 4, 12);

  // two long words in a row
  char word2[128];
  memset(word2, 'b', 40);
  word2[40] = 0;
  snprintf(text, sizeof(text), "%s %s", word, word2);
  CHECK_INT((int)strlen(text) <= 160, true, "two long words message fits MAX_TEXT_LEN");
  checkWrap("two long words", text, 100, 100, 6, 24);

  // a long word last
  snprintf(text, sizeof(text), "aa bb %s", word2);
  checkWrap("long word last", text, 100, 100, 3, 12);

  // an emoji then a long word (the real case: pin emoji, then a URL longer than the whole line)
  char longWord[128];
  memset(longWord, 'x', 80);
  longWord[80] = 0;
  snprintf(text, sizeof(text), "\xF0\x9F\x93\x8D %s", longWord);
  checkWrap("emoji then long word", text, 200, 296, 2, 8);
}

static void testEmptyAndGuard() {
  WrapLine lines[kMaxWrapLines];
  const int before = wrapNegativeLenCount();
  int n = wrapText("", measure7, nullptr, 100, 100, lines, kMaxWrapLines);
  CHECK_INT(n, 1, "empty source line count");
  CHECK_INT(lines[0].len, 0, "empty source documented len");
  n = wrapText("   ", measure7, nullptr, 100, 100, lines, kMaxWrapLines);
  CHECK_INT(n, 1, "spaces-only source line count");
  CHECK_INT(lines[0].len, 0, "spaces-only source documented len");
  CHECK_INT(wrapNegativeLenCount() - before, 0, "empty source does not fire the guard");
}

// A message block taller than the band: kMaxWrapLines text lines + the DM status line (25 * 14 =
// 350 px) vs the band's 128 px (closed composer) / 42 px (keyboard open). The model must scroll it,
// msgAt() must answer only inside the band, and the visible/pressed rect must be clipped to it.
static void testTallBlock() {
  const Layout& L = l2();
  const int16_t tallH = (int16_t)((kMaxWrapLines + 1) * kMsgLineH);   // 24 lines + DM status
  CHECK_INT(tallH, (24 + 1) * 14, "tall block height");

  const int16_t heights[1] = {tallH};
  for (int osk = 0; osk <= 1; ++osk) {
    const ChatLayout g = chatLayoutFor(L, osk != 0, false, false, false);
    const Rect band = g.msgs;
    CHECK_TRUE(!band.empty(), "message band exists");
    if (tallH <= band.h) {
      printf("FAIL tall block vs band (osk=%d): got block %d, want > band %d\n", osk, tallH,
             band.h);
      ++g_fail;
    }
    const int maxS = msgMaxScroll(band, heights, 1);
    if (maxS <= 0) {
      printf("FAIL tall block maxScroll (osk=%d): got %d, want > 0\n", osk, maxS);
      ++g_fail;
    }
    for (int scroll = 0; scroll <= maxS; ++scroll) {
      int16_t tops[1];
      msgSpans(band, heights, 1, scroll, tops);
      const Rect block{band.x, tops[0], band.w, tallH};
      const Rect clipped = msgClipToBand(band, block);
      if (clipped.empty()) {
        printf("FAIL tall block clip (osk=%d scroll=%d): got empty, want visible part\n", osk,
               scroll);
        ++g_fail;
        continue;
      }
      const int wantTop = tops[0] > band.y ? tops[0] : band.y;
      const int wantBot = (tops[0] + tallH) < band.bottom() ? (tops[0] + tallH) : band.bottom();
      if (clipped.x != band.x || clipped.y != wantTop || clipped.w != band.w ||
          clipped.bottom() != wantBot) {
        printf("FAIL tall block clip (osk=%d scroll=%d): got (%d,%d %dx%d bottom %d), "
               "want (%d,%d %dx%d bottom %d)\n",
               osk, scroll, clipped.x, clipped.y, clipped.w, clipped.h, clipped.bottom(), band.x,
               wantTop, band.w, wantBot - wantTop, wantBot);
        ++g_fail;
      }
      if (clipped.y < band.y || clipped.bottom() > band.bottom() || clipped.x < band.x ||
          clipped.right() > band.right()) {
        printf("FAIL tall block clip outside band (osk=%d scroll=%d): got (%d,%d..%d), "
               "want inside band y %d..%d\n",
               osk, scroll, clipped.y, clipped.x, clipped.bottom(), band.y, band.bottom());
        ++g_fail;
      }
      const int midY = clipped.y + clipped.h / 2;
      CHECK_INT(msgAt(band, heights, 1, scroll, midY), 0, "msgAt inside the band");
      CHECK_INT(msgAt(band, heights, 1, scroll, band.y - 1), -1, "msgAt above the band");
      CHECK_INT(msgAt(band, heights, 1, scroll, band.bottom()), -1, "msgAt below the band");
    }
  }

  // A block entirely outside the band clips to empty; the same band clip keeps its pressed look off.
  const ChatLayout g = chatLayoutFor(L, false, false, false, false);
  const Rect off{g.msgs.x, (int16_t)(g.msgs.bottom() + 10), g.msgs.w, tallH};
  CHECK_TRUE(msgClipToBand(g.msgs, off).empty(), "off-band block clips to empty");
  const Rect straddle{g.msgs.x, (int16_t)(g.msgs.y - 20), g.msgs.w, tallH};
  const Rect clipped = msgClipToBand(g.msgs, straddle);
  CHECK_INT(clipped.y, g.msgs.y, "straddling block clipped top");
  CHECK_INT(clipped.bottom(), g.msgs.bottom(), "straddling block clipped bottom");
}

// The notice panel uses wrapText for its body: the exact position text stays valid there too.
static void testNoticeCaller() {
  const NoticeLayout lo = noticeLayout(kPosText, measure7, nullptr, kScreenW, kTabY, kStatusH);
  CHECK_TRUE(lo.lineCount >= 1 && lo.lineCount <= kNoticeMaxLines, "notice line count");
  CHECK_INT(lo.truncated, (wrapConsumed(kPosText, lo.lines, lo.lineCount) < (int)strlen(kPosText)),
            "notice truncated rule");
  for (int i = 0; i < lo.lineCount; ++i) {
    if (lo.lines[i].len <= 0) {
      printf("FAIL notice line %d len: got %d, want > 0\n", i, lo.lines[i].len);
      ++g_fail;
    }
  }
}

static void testSourceClips() {
  const std::string chat = codeOnly(readFile("../../src/ui/screen_chat.cpp"));
  const std::string clipStmt = "d->setClipRect(g.msgs.x, g.msgs.y, g.msgs.w, g.msgs.h);";
  const std::string drawStmt = "drawMessage(d, v, v.msgs[i], g.msgs, tops[i]);";
  const std::string clearStmt = "d->clearClipRect();";
  const size_t clipAt = chat.find(clipStmt);
  const size_t drawAt = chat.find(drawStmt);
  const size_t clearAt = clipAt == std::string::npos ? std::string::npos
                                                     : chat.find(clearStmt, clipAt);
  CHECK_TRUE(clipAt != std::string::npos, "drawMessages sets the band clip");
  CHECK_TRUE(drawAt != std::string::npos, "drawMessages calls drawMessage");
  CHECK_TRUE(clearAt != std::string::npos, "drawMessages clears the band clip");
  CHECK_TRUE(clipAt != std::string::npos && drawAt != std::string::npos &&
                 clipAt < drawAt && drawAt < clearAt,
             "messages are drawn inside g.msgs and clipped");
  CHECK_TRUE(contains(chat,
                      "if (msgClipToBand(g.msgs, Rect{g.msgs.x, tops[i], g.msgs.w, heights[i]})"
                      ".empty()) continue;"),
             "draw skip uses the same band clip");
  CHECK_TRUE(contains(chat,
                      "t.rect = msgClipToBand(g.msgs, Rect{g.msgs.x, tops[h.index], g.msgs.w, "
                      "heights[h.index]});"),
             "message pressed rect is clipped to g.msgs");
  CHECK_TRUE(contains(chat, "t.rect = msgClipToBand(g.msgs, name);"),
             "sender-name pressed rect is clipped to g.msgs");
}

int main() {
  testPositionText();
  testWordScenarios();
  testEmptyAndGuard();
  testTallBlock();
  testNoticeCaller();
  testSourceClips();

  if (g_fail) {
    printf("test_s546_wrap: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("test_s546_wrap: position text, long words, emoji, tall-block clip and source checks: "
         "all checks passed\n");
  return 0;
}
