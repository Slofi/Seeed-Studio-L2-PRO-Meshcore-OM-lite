// SPDX-License-Identifier: MIT
#include "ui/text_wrap.h"

#include <string.h>

#include "ui/theme.h"

namespace om {
namespace ui {
namespace {

// S546 round W: the final guard at wrapText's single line writer. A negative len is a wrap defect,
// not a drawable range: clamp it to 0 and count it instead of letting it reach a caller silently.
int s_negativeLenCount = 0;
int s_lastNegativeLen = 0;

void writeLine(WrapLine* lines, int at, int start, int len) {
  if (len < 0) {
    ++s_negativeLenCount;
    s_lastNegativeLen = len;
    len = 0;
  }
  lines[at].start = (int16_t)start;
  lines[at].len = (int16_t)len;
}

// Bytes of one sequence from a lead byte, or 1 when it cannot start one.
int seqLen(uint8_t lead) {
  if (lead < 0x80) return 1;
  if (lead >= 0xC2 && lead <= 0xDF) return 2;
  if (lead >= 0xE0 && lead <= 0xEF) return 3;
  if (lead >= 0xF0 && lead <= 0xF4) return 4;
  return 1;
}

}  // namespace

int utf8SeqLen(uint8_t lead) { return seqLen(lead); }

int wrapNegativeLenCount() { return s_negativeLenCount; }
int wrapLastNegativeLen() { return s_lastNegativeLen; }

uint32_t utf8Decode(const char* s, int* i) {
  if (s == nullptr || i == nullptr) return kUtf8Invalid;
  const int at = *i;
  const uint8_t lead = (uint8_t)s[at];
  if (lead < 0x80) {
    *i = at + 1;
    return lead;
  }
  const int n = seqLen(lead);
  if (n == 1) {   // an invalid lead byte: one byte, one placeholder
    *i = at + 1;
    return kUtf8Invalid;
  }
  uint32_t cp = lead & (uint32_t)(0x7F >> n);
  for (int k = 1; k < n; ++k) {
    const uint8_t cont = (uint8_t)s[at + k];
    if ((cont & 0xC0) != 0x80) {   // truncated or not a continuation: do not walk into the next char
      *i = at + 1;
      return kUtf8Invalid;
    }
    cp = (cp << 6) | (cont & 0x3F);
  }
  *i = at + n;
  return cp;
}

int utf8Encode(uint32_t cp, char* out) {
  if (out == nullptr || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0;
  if (cp < 0x80u) {
    out[0] = (char)cp;
    return 1;
  }
  if (cp < 0x800u) {
    out[0] = (char)(0xC0 | (cp >> 6));
    out[1] = (char)(0x80 | (cp & 0x3F));
    return 2;
  }
  if (cp < 0x10000u) {
    out[0] = (char)(0xE0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[2] = (char)(0x80 | (cp & 0x3F));
    return 3;
  }
  out[0] = (char)(0xF0 | (cp >> 18));
  out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
  out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
  out[3] = (char)(0x80 | (cp & 0x3F));
  return 4;
}

int textUnitAt(const char* s, int end, int i, TextUnit* out) {
  if (out == nullptr) return end;
  out->start = (int16_t)i;
  out->coreEnd = (int16_t)i;
  out->end = (int16_t)i;
  out->cp = kUtf8Invalid;
  out->zero = true;
  if (s == nullptr || i < 0 || i >= end) return end;

  int at = i;
  const uint32_t cp = utf8Decode(s, &at);
  if (at > end) at = end;
  if (at <= i) at = i + 1;
  out->cp = cp;
  out->coreEnd = (int16_t)at;
  out->end = (int16_t)at;

  // A selector or modifier with no base in front of it: no room, nothing drawn.
  if (utf8IsEmojiModifier(cp)) return at;
  out->zero = false;

  // They belong to the base. A ZWJ also belongs to the part before it; the part after it is
  // the next unit, so a joined sequence draws its parts in order.
  int j = at;
  while (j < end) {
    int k = j;
    const uint32_t next = utf8Decode(s, &k);
    if (k > end) k = end;
    if (k <= j) k = j + 1;
    if (utf8IsEmojiModifier(next)) {
      j = k;
      out->end = (int16_t)j;
      continue;
    }
    if (next == kUtf8Zwj) {
      j = k;
      out->end = (int16_t)j;
    }
    break;
  }
  return (int)out->end;
}

int measureUtf8(const char* text, int len, GlyphWidthFn glyph, void* ctx, int spaceW) {
  if (text == nullptr || glyph == nullptr || len <= 0) return 0;
  int w = 0;
  for (int i = 0; i < len;) {
    TextUnit u;
    const int next = textUnitAt(text, len, i, &u);
    if (next <= i) break;              // never loop on a refused unit
    i = next;
    if (u.zero) continue;              // a stray selector takes no room
    const int gw = glyph(ctx, u.cp);
    w += gw > 0 ? gw : spaceW + kMissingExtra;
  }
  return w;
}

int wrapText(const char* text, MeasureFn measure, void* ctx, int firstW, int nextW,
             WrapLine* lines, int maxLines) {
  if (text == nullptr || measure == nullptr || lines == nullptr || maxLines <= 0) return 0;

  int i = 0;
  while (text[i] == ' ') ++i;          // leading spaces never start a line
  int lineStart = i;
  int lineEnd = i;
  if (text[i] == 0) {
    writeLine(lines, 0, 0, 0);
    return 1;
  }

  int n = 0;             // lines written so far
  int width = firstW;
  while (text[i] != 0) {
    while (text[i] == ' ') ++i;
    if (text[i] == 0) break;

    int wordEnd = i;
    while (text[wordEnd] != 0 && text[wordEnd] != ' ') ++wordEnd;

    const int cand = measure(ctx, text + lineStart, wordEnd - lineStart);
    const bool lineEmpty = (lineEnd == lineStart);
    if (cand <= width) {
      lineEnd = wordEnd;
      i = wordEnd;
      continue;
    }

    if (!lineEmpty) {
      // The word does not fit after what is already on this line: close the line and retry the word
      // on the next one, where it starts as an empty line. S546 round W: lineEnd MUST move to i
      // too; without it the retried word still looked "not empty" (lineEnd < lineStart) and every
      // pass wrote the same negative len until maxLines.
      writeLine(lines, n, lineStart, lineEnd - lineStart);
      if (++n >= maxLines) return n;
      width = nextW;
      lineStart = i;
      lineEnd = i;
      continue;
    }

    // A single word wider than the whole line: split it between characters, never mid-byte and
    // never inside a UTF-8 sequence (a half sequence is what drew a bright bar in mid-word).
    int fit = lineStart;
    for (int k = i; k < wordEnd;) {
      int at = k;
      utf8Decode(text, &at);
      if (at > wordEnd) at = wordEnd;
      if (measure(ctx, text + lineStart, at - lineStart) <= width) fit = at;
      else break;
      k = at;
    }
    if (fit == lineStart) {
      int at = lineStart;
      utf8Decode(text, &at);
      fit = at > wordEnd ? wordEnd : at;          // one character per line at worst
      if (fit <= lineStart) fit = lineStart + 1;
    }
    writeLine(lines, n, lineStart, fit - lineStart);
    if (++n >= maxLines) return n;
    width = nextW;
    lineStart = fit;
    lineEnd = fit;                              // the rest of the word continues on a fresh line
    i = fit;
  }

  // A split that ended exactly on the last character of the last word leaves nothing behind: no
  // empty line is appended after it.
  if (lineEnd > lineStart) {
    writeLine(lines, n, lineStart, lineEnd - lineStart);
    return n + 1;
  }
  return n > 0 ? n : 1;
}

int wrapConsumed(const char* text, const WrapLine* lines, int count) {
  if (text == nullptr || lines == nullptr || count <= 0) return 0;
  int end = 0;
  for (int i = 0; i < count; ++i) {
    const int e = lines[i].start + lines[i].len;
    if (e > end) end = e;
  }
  return end;
}

int ellipsisFit(const char* text, MeasureFn measure, void* ctx, int maxW) {
  if (text == nullptr || measure == nullptr || maxW <= 0) return 0;
  const int len = (int)strlen(text);
  if (measure(ctx, text, len) <= maxW) return -1;   // the whole string fits: no cut, no dots
  const int ellW = measure(ctx, "...", 3);
  int cut = 0;
  int w = 0;
  for (int i = 0; i < len;) {
    TextUnit u;
    const int next = textUnitAt(text, len, i, &u);
    if (next <= i) break;                           // never loop on a refused unit
    if (!u.zero) {
      const int cw = measure(ctx, text + u.start, u.end - u.start);
      if (w + cw + ellW > maxW) break;
      w += cw;
      cut = u.end;
    } else {
      cut = u.end;                                  // a stray selector takes no room
    }
    i = next;
  }
  return cut;
}

}  // namespace ui
}  // namespace om
