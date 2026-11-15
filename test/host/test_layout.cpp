// Host test for src/ui/layout.h: splits, row rectangles under scroll, edge taps, tab overlap.
// Plain g++, no Arduino: layout.h and theme.h must stay device-free.
#include <stdio.h>
#include <string.h>

#include "ui/layout.h"
#include "ui/nodes_search.h"   // 2026-11-15 (S508): the Nodes search rule

using namespace om::ui;

static int g_fail = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

int main() {
  const Layout& L = l2();

  // --- the screen splits exactly: no gap, no overlap, whole height ---------
  CHECK(L.status.x == 0 && L.status.y == 0 && L.status.w == 320 && L.status.h == 22);   // 22 since S508
  CHECK(L.content.x == 0 && L.content.y == 22 && L.content.w == 320 && L.content.h == 193);
  CHECK(L.tabbar.x == 0 && L.tabbar.y == 215 && L.tabbar.w == 320 && L.tabbar.h == 25);
  CHECK(L.status.bottom() == L.content.y);
  CHECK(L.content.bottom() == L.tabbar.y);
  CHECK(L.tabbar.bottom() == 240);
  CHECK(L.content.h == 240 - 22 - 25);

  // --- four tabs: adjacent, full width, no overlap --------------------------
  Rect tabs[kTabCount];
  for (int i = 0; i < kTabCount; ++i) {
    tabs[i] = L.tab((Tab)i);
    CHECK(tabs[i].x == i * 80);
    CHECK(tabs[i].y == L.tabbar.y);
    CHECK(tabs[i].w == 80);
    CHECK(tabs[i].h == 25);
    CHECK(tabs[i].x >= L.tabbar.x && tabs[i].right() <= L.tabbar.right());
    CHECK(L.tabAt(tabs[i].x + tabs[i].w / 2, tabs[i].y + tabs[i].h / 2) == i);
  }
  for (int i = 0; i < kTabCount; ++i) {
    for (int j = i + 1; j < kTabCount; ++j) CHECK(!tabs[i].overlaps(tabs[j]));
    if (i > 0) CHECK(tabs[i - 1].right() == tabs[i].x);
  }
  CHECK(tabs[0].x == L.tabbar.x && tabs[3].right() == L.tabbar.right());
  CHECK(L.tabAt(0, 215) == 0);
  CHECK(L.tabAt(319, 239) == 3);
  CHECK(L.tabAt(0, 214) == -1);   // one pixel above the bar is not a tab
  CHECK(L.tabAt(0, 240) == -1);
  CHECK(L.tabAt(320, 220) == -1);
  CHECK(L.tabAt(80, 220) == 1);   // exact shared edge belongs to the right-hand tab

  // --- the content is split: a one-line Nodes header, then the list body -----
  const Rect head = L.listHeader();
  const Rect body = L.listBody();
  CHECK(head.x == 0 && head.y == 22 && head.w == 320 && head.h == kNodesHeadH);
  CHECK(body.x == 0 && body.y == 22 + kNodesHeadH && body.w == 320);
  CHECK(body.h == 193 - kNodesHeadH);
  CHECK(head.bottom() == body.y);
  CHECK(body.bottom() == L.content.bottom());
  CHECK(kNodesHeadH == 18);   // one 10 px mono line plus its breathing room

  // --- 2026-11-15 (S508): the Nodes search's two controls, in that same header row -----------
  // The magnifier's slot is the row's full height at the right end; the field (what the row becomes
  // while searching) stops before the slot, so the two never overlap and the list body does not move.
  const Rect slot = L.searchSlot();
  const Rect field = L.searchField();
  CHECK(slot.w == 22 && slot.h == kNodesHeadH);
  CHECK(slot.y == head.y && slot.bottom() == head.bottom());
  CHECK(slot.right() == 320 - kRowPadX);
  CHECK(field.x == kRowPadX);
  CHECK(field.right() == slot.x - kNodeSearchGap);
  CHECK(field.y >= head.y && field.bottom() <= head.bottom());
  CHECK(field.h == 16);   // 2 px more air under the text since the glass showed it on the border
  CHECK(!field.overlaps(slot));
  CHECK(!slot.overlaps(body) && !field.overlaps(body));   // the list starts below both
  CHECK(head.contains(slot.x, slot.y) && head.contains(field.x, field.y));
  CHECK(head.contains(slot.right() - 1, slot.bottom() - 1));   // the slot's last pixel is the row's

  // 2026-11-15 (S508): with a bottom sheet up, the empty state may only use the visible part of the
  // list: body top down to the sheet's top edge (the search keyboard left it half drawn otherwise).
  const Rect above = L.listBodyAbove(117);
  CHECK(above.y == body.y && above.h == 117 - body.y);
  CHECK(above.bottom() == 117);
  CHECK(!above.overlaps(Rect{0, 117, 320, 123}));             // never into the sheet
  CHECK(L.listBodyAbove(500).h == body.h);                     // a sheet below the list changes nothing
  CHECK(L.listBodyAbove(0).h == 0);                            // clamped, never a negative box
  CHECK(L.listBodyAbove(body.bottom()).h == body.h);

  // --- 2026-11-15 (S508): the one matching rule -----------------------------------------------
  // A node is shown when the query is a case-insensitive substring of its name; an empty query shows
  // everything, which is what makes "cleared" and "not searching" the same list.
  CHECK(nodeSearchMatches("ALICE-3 (SI)", ""));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", nullptr));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", "alice"));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", "ALICE"));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", "-3 ("));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", "alice-3 (si)"));
  CHECK(nodeSearchMatches("ALICE-3 (SI)", "SI)"));
  CHECK(!nodeSearchMatches("ALICE-3 (SI)", "alicex"));
  CHECK(!nodeSearchMatches("ALICE-3 (SI)", "alice-3 (si)x"));   // longer than the name
  CHECK(!nodeSearchMatches("ALICE-3 (SI)", "9"));
  CHECK(nodeSearchMatches("", ""));        // an empty name with no query
  CHECK(!nodeSearchMatches("", "a"));      // and nothing matches anything else
  CHECK(!nodeSearchMatches(nullptr, "a"));
  char cnt[16];
  nodeSearchCountText(cnt, sizeof(cnt), 3, 31);
  CHECK(strcmp(cnt, "3 of 31") == 0);
  nodeSearchCountText(cnt, sizeof(cnt), -2, 1200);   // clamped, never a negative count
  CHECK(strcmp(cnt, "0 of 999") == 0);
  nodeSearchCountText(cnt, sizeof(cnt), 0, 0);
  CHECK(strcmp(cnt, "0 of 0") == 0);

  // --- rows: 30 px pitch, first row starts at the list body's top -----------
  CHECK(L.visibleRows() == 6);                               // 175 / 30 -> 5 full + 1
  CHECK(L.row(0, 0).y == body.y);                            // 40: below the header
  CHECK(L.row(1, 0).y == body.y + 30);                       // 70
  CHECK(L.row(1, 0).h == 30);
  CHECK(L.row(0, 0).w == 320);
  CHECK(L.row(0, 0).bottom() == L.row(1, 0).y);
  CHECK(!L.row(0, 0).overlaps(L.row(1, 0)));

  // Under scroll: row 0 moves up but its visible part is clipped at the body top.
  CHECK(L.row(0, 17).y == body.y - 17);                      // 23
  CHECK(L.row(0, 17).bottom() == body.y + 13);               // 53
  CHECK(L.rowVisible(0, 17).y == body.y);
  CHECK(L.rowVisible(0, 17).bottom() == body.y + 13);
  CHECK(L.rowVisible(0, 17).h == 13);
  CHECK(L.rowVisible(1, 17).y == body.y + 13);
  CHECK(L.rowVisible(1, 17).h == 30);

  // The header is not a row: a tap on it selects nothing.
  CHECK(L.rowVisible(0, 30).empty());
  CHECK(L.rowAt(10, 22, 30, 10) == -1);
  CHECK(L.rowAt(10, body.y - 1, 30, 10) == -1);
  CHECK(L.rowAt(10, body.y, 30, 10) == 1);
  CHECK(L.rowAt(10, 25, 30, 10) == -1);

  // The last row is clipped by the tab bar, not drawn under it.
  const int big = 20;
  const int sc = L.maxScroll(big);
  CHECK(sc == big * 30 - body.h);
  CHECK(L.rowVisible(big - 1, sc).bottom() == body.bottom());
  CHECK(L.rowVisible(big, sc).empty());

  // maxScroll is 0 when everything fits.
  CHECK(L.maxScroll(3) == 0);
  CHECK(L.maxScroll(0) == 0);

  // --- edge taps: top edge in, bottom edge belongs to the next row ----------
  const Rect r1 = L.row(1, 0);   // y 70 .. 99
  CHECK(r1.contains(0, 70));     // top-left is inside
  CHECK(r1.contains(319, 70));
  CHECK(r1.contains(0, 99));     // last pixel row is inside
  CHECK(!r1.contains(0, 100));   // bottom edge is not
  CHECK(!r1.contains(320, 80));  // right edge is not
  CHECK(L.rowAt(0, 70, 0, 5) == 1);
  CHECK(L.rowAt(0, 99, 0, 5) == 1);
  CHECK(L.rowAt(0, 100, 0, 5) == 2);
  CHECK(L.rowAt(0, 25, 0, 5) == -1);
  CHECK(L.rowAt(0, 215, 0, 5) == -1);   // under the tab bar
  CHECK(L.rowAt(0, 500, 0, 5) == -1);

  // A count smaller than the index asked for never returns a phantom row.
  CHECK(L.rowAt(0, 116, 0, 2) == -1);

  // --- gear: inside the status bar, right aligned, and the same rect hit-tests ---------------
  // 13 px since EST-332 (the vector gear mask); the slot is the mask's size, not a literal.
  const Rect g = L.gear();
  CHECK(kGearSize == 13);
  CHECK(g.w == kGearSize && g.h == kGearSize);
  CHECK(g.x + g.w == 320 - 6);
  CHECK(g.y >= 0 && g.bottom() <= 22);
  CHECK(g.contains(g.x, g.y));
  CHECK(g.contains(g.x + g.w - 1, g.y + g.h - 1));
  CHECK(!g.contains(g.x + g.w, g.y));

  // --- the radio fault mark: one gap after the clock, the same rect draws and hit-tests -------
  const Rect f = L.radioFault();
  CHECK(f.w == kStatusIconFault && f.h == kStatusIconFault);
  CHECK(f.x == kStatusPadX + kStatusClockW + kStatusGap);   // 6 + 30 + 6 = 42
  CHECK(f.right() == kStatusPadX + kStatusClockW + kStatusGap + kStatusIconFault);
  CHECK(f.y >= 0 && f.bottom() <= 22);
  CHECK(f.contains(f.x, f.y));
  CHECK(!f.contains(f.right(), f.y));
  CHECK(!f.overlaps(g));
  CHECK(!f.overlaps(head));   // the mark lives in the bar, never over the list

  // --- a non-320 screen still splits without overlap ------------------------
  const Layout tan = layoutFor(800, 480);
  CHECK(tan.content.h == 480 - 22 - 25);
  CHECK(tan.tab((Tab)3).right() == 800);
  for (int i = 0; i < kTabCount; ++i) {
    for (int j = i + 1; j < kTabCount; ++j) CHECK(!tan.tab((Tab)i).overlaps(tan.tab((Tab)j)));
  }

  if (g_fail) {
    printf("%d layout check(s) FAILED\n", g_fail);
    return 1;
  }
  printf("layout: all checks passed\n");
  return 0;
}
