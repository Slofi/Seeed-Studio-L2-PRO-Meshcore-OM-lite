// SPDX-License-Identifier: MIT
// The Nodes screen's search rule (2026-11-15, S508). Plain C++, no Arduino and no LovyanGFX, so
// test/host proves it with the system g++: what a typed query matches, and the one number the search
// sheet shows.
//
// Filip asked for "a magnifing glass that opens up a enter field to search", in the same row as
// "31 nodes heard". ONE rule lives here rather than in the screen: a node is shown when its name
// contains what was typed, ignoring case. Nothing else is searched (not the path text, not the age,
// not the type), because the list shows names and a row that matched on something invisible would be
// a mystery to the reader.
#pragma once

#include <stddef.h>
#include <stdio.h>

namespace om {
namespace ui {

// ASCII fold only: a contact name may carry UTF-8 bytes and they are compared as they are, which is
// exactly how two names that look the same compare. No locale and no case table in flash.
constexpr char nodeSearchFold(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

// True when the node belongs in the filtered list. An empty (or null) query matches every node,
// which is what makes "cleared" and "not searching" the same picture on the glass.
inline bool nodeSearchMatches(const char* name, const char* query) {
  if (query == nullptr || query[0] == 0) return true;
  if (name == nullptr) return false;
  for (const char* start = name; *start != 0; ++start) {
    const char* n = start;
    const char* q = query;
    while (*n != 0 && *q != 0 && nodeSearchFold(*n) == nodeSearchFold(*q)) {
      ++n;
      ++q;
    }
    if (*q == 0) return true;   // the whole query fitted inside the name
  }
  return false;
}

// The search sheet's one number, "3 of 31". Both counts are clamped to three digits (a title line,
// not a table); an empty contact table reads "0 of 0".
inline void nodeSearchCountText(char* out, size_t cap, int matches, int total) {
  if (out == nullptr || cap == 0) return;
  const int m = matches < 0 ? 0 : (matches > 999 ? 999 : matches);
  const int t = total < 0 ? 0 : (total > 999 ? 999 : total);
  snprintf(out, cap, "%d of %d", m, t);
}

}  // namespace ui
}  // namespace om
