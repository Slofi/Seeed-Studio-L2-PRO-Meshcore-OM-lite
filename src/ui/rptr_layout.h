// SPDX-License-Identifier: MIT
// EST-362: RPTR geometry. Two layouts only: the list (a header with Scan, the rows) and one page (a
// back key, a title, an optional status card with its refresh icon, an optional banner with one
// button, the scrolling rows, and at most one Apply button). The confirmation is a pop-up over the
// page, so it has its own small layout.
//
// Every rectangle is handed out here and the same rectangle answers the tap, so no screen repeats a
// coordinate.
#pragma once

#include <stdint.h>

#include "layout.h"
#include "rptr_page.h"
#include "theme.h"

namespace om {
namespace ui {

// EST-S517-size: the list header is kTapMin and the Scan chip fills it, because the chip is a finger
// target (it was a 58 x 18 pill in a 26 px row). The list rows were already 36; the PAGE rows grow
// from 30 to the same 36, so a row can be tapped like a list row. Both lists simply show fewer rows.
constexpr int16_t kRptrHeadH = kTapMin;   // list header under the status bar
constexpr int16_t kRptrRowH = 36;       // list row: name + one mono line
constexpr int16_t kRptrPageRowH = kRowH;   // a page row: label + value (or one line)
constexpr int16_t kRptrBackW = 62;
constexpr int16_t kRptrCardH = 44;      // the status card (2 columns x 3 rows)
constexpr int16_t kRptrCardRowH = 14;
// EST-367 (Filip): the card's first row was drawn with its centre at card.y + 3, so an 11 px glyph
// started above the card's top line while the bottom had air. The padding is now the SAME above row
// 0 and below row 2, and the cell's line comes from rptrCardCellAt(), not from the drawing.
constexpr int16_t kRptrCardPad = (kRptrCardH - 3 * kRptrCardRowH) / 2;   // 1 px, top == bottom
constexpr int16_t kRptrCardPadX = 8;      // the label's inset from the card's side
constexpr int16_t kRptrCardValuePad = 6;  // the value's inset from the column's right edge
// EST-364: the refresh icon used to be drawn on top of the right column's values ("-119 dBm" ran
// under it in docs/shots/2026-11-10-2034-argus-logged-in.png). It now has a gutter of its own at the
// card's right edge, outside both value columns, and a 40x40 finger target.
constexpr int16_t kRptrRefreshIcon = 20;   // the ring that is drawn
constexpr int16_t kRptrRefreshTap = 40;    // the finger target around it
constexpr int16_t kRptrCardGutter = 42;    // reserved at the card's right: the 40 px target + 2
// EST-363: the page's own header is two lines. In EST-362 the title was drawn at the vertical centre
// of a 26 px band and the subtitle at the centre of a band that started 16 px below the top, so the
// two glyph rows sat on top of each other (docs/shots/2026-11-10-2008-rptr-page.png). One band per
// line: 18 px for the title, 14 px for the subtitle underneath it.
constexpr int16_t kRptrPageHeadH = 32;  // title 18 + subtitle 14
constexpr int16_t kRptrTitleH = 18;
constexpr int16_t kRptrSubH = 14;
// EST-S517-size: 30, so the banner's Set clock key is a finger target drawn inside its own band
// (it was a 70 x 18 button that could only have grown into the card above or the first row below).
constexpr int16_t kRptrBannerH = kTapMin;   // one 11 px line and its padding (a short sentence)
constexpr int16_t kRptrApplyH = kTapMin;
// EST-S517-size: 34 -> 30, still a finger key and the SAME height as Apply, which gives the whole
// status page back 4 px for its first row (the card and the banner take the rest; see the test).
constexpr int16_t kRptrBigH = kTapMin;
constexpr int16_t kRptrApplyGap = 3;    // between the last row and the Apply button
constexpr int16_t kRptrBigGap = 4;      // between the last row and the big Log in button
constexpr int16_t kRptrKeyW = 26;       // a row's small key
constexpr int16_t kRptrKeyH = 24;
constexpr int16_t kRptrModalW = 288;
constexpr int16_t kRptrModalH = 118;
// EST-393 (Filip 2026-11-11 16:38): the picker's coordinate banner. It is 42 px and sits FLUSH with
// the screen floor. Its bottom used to be L.tabbar.y (215), a leftover from when the map canvas
// stopped above the tab bar; since EST-374 the canvas runs to y 240, so the banner hovered 25 px
// above the bottom edge with map showing under it.
constexpr int16_t kRptrPickPanelH = 42;
// EST-400: the "Map pack not open." band's height, centred in the picker's map area. Its width and x
// come from the layout (m.empty), never from a screen-sized literal in the drawing.
constexpr int16_t kMapPickEmptyH = 100;
// S541 (Filip: the picker's confirmation was "not visible / blocked by the bottom row"): the tab bar
// is up ONLY when nothing full-frame covers it. The picker's panel is flush with the screen floor
// (EST-393), so the 30 px bar drawn over it covered coordinates and the ENTIRE Apply/Use-GPS row,
// and the shell's tab hit test swallowed the tap (it switched tabs instead). ONE rule, read by the
// drawing (screen_rptr.cpp) and by the shell's hit test (rptr_tab::tabBarShown()), so they cannot
// disagree again.
constexpr bool rptrTabBarShown(bool modal, bool osk, bool mapPick) {
  return !modal && !osk && !mapPick;
}

struct RptrListLayout {
  Rect head;       // "REPEATERS"
  Rect scan;       // the Scan chip (the tab scans by itself; this is the rescan)
  Rect list;       // the scrolling list body
  Rect empty;      // the empty state's area
  int visibleRows = 0;
};

RptrListLayout rptrListLayoutFor(const Layout& L);

struct RptrRow {
  int16_t y = 0;
  int16_t h = 0;
};

RptrRow rptrListRow(const RptrListLayout& r, int index, int scroll);
int rptrListRowAt(const RptrListLayout& r, int count, int scroll, int x, int y);
constexpr int rptrListMaxScroll(const RptrListLayout& r, int count) {
  const int total = count * (int)kRptrRowH;
  return total > r.list.h ? total - (int)r.list.h : 0;
}

struct RptrPageLayout {
  Rect back;
  Rect backTap;        // EST-S517-size: the 62 x 20 drawn Back key's 30 px finger target
  Rect title;
  Rect sub;
  // EST-366 (rule 2): the page is ONE scrolling column. `body` is the viewport; the card, the banner
  // and the rows are its content, drawn at their `...y - scroll` position and clipped to `body`. Only
  // the header (back + title + subtitle) is fixed. The rectangles below are the content positions at
  // scroll == 0, so the same rectangle answers a tap once the scroll is subtracted.
  Rect card;           // empty (w 0) when the page has no status card
  Rect refresh;        // the card's refresh ICON (kRptrRefreshIcon square, in its own gutter)
  Rect refreshTap;     // the finger target: kRptrRefreshTap square around the icon
  int16_t cardColW = 0;   // the width of ONE value column: the gutter is not part of it
  Rect banner;         // empty when there is no line to say
  Rect bannerButton;   // "Set clock" inside the banner (drawn as tall as the banner since S517)
  Rect body;           // the scrolling viewport (clip rect)
  int16_t rowsY = 0;   // where row 0 starts, below the card and the banner (at scroll 0)
  Rect apply;          // the one Apply button (empty when the page has none)
  Rect big;            // the one big "Log in" button (empty otherwise)
  Rect input;          // console: the free command line
  Rect inputTap;       // EST-S517-size: the 28 px line's 30 px finger target
  Rect send;           // console: Send
  Rect sendTap;
  int visibleRows = 0;
  int contentTop() const { return body.y; }
};

// EST-399: a CONTENT rectangle (the card's refresh key, the banner's button) at this scroll, cut to
// the viewport. The page is one scrolling column, so the scroll-0 rectangles above are only the
// content positions; both the hit test and the pressed look must come through here. They did not:
// ui/press_targets.h painted the scroll-0 rectangle while rptrPageHitAt() tested the scrolled one, so
// a scrolled page lit a gold plate over a settings row lower down (EST-398 #2).
constexpr Rect rptrPageScrolledRect(const Rect& r, int scroll, const Rect& body) {
  Rect out = r;
  out.y = (int16_t)(out.y - scroll);
  return out.intersect(body);
}

// `hasCard` / `hasBanner` / `hasApply` / `big` / `console` say which pieces the page uses; the shell
// passes what buildScreen() produced.
RptrPageLayout rptrPageLayoutFor(const Layout& L, bool hasCard, bool hasBanner, bool hasApply,
                                 bool big, bool console);

// EST-367: one cell of the status card. Both texts are drawn with a middle datum on `cy`, so this is
// the line they sit on; the card's padding is inside the layout (kRptrCardPad), never in the drawing.
struct RptrCardCell {
  int16_t x = 0;           // the label's left edge
  int16_t valueRight = 0;  // the value's right edge
  int16_t cy = 0;          // the line both texts are centred on (at scroll 0)
};
RptrCardCell rptrCardCellAt(const RptrPageLayout& a, int col, int row);

// A page row's pieces. `stepKeys` adds the -/+ pair, `key` the one small key at the right, `arrow`
// the ">" (a key too). The body is the whole row.
struct RptrRowRects {
  Rect body;
  Rect label;
  Rect value;
  Rect keyA;   // "-" (stepKeys) or the one key
  Rect keyB;   // "+"
  // EST-S517-size: the DRAWN keys are 26 x 24; these are their kTapMin finger targets, split at the
  // midpoint between the two keys so a pair can both grow and still never overlap.
  Rect keyATap;
  Rect keyBTap;
  Rect box;    // the checkbox (0 when the row has none)
};

RptrRowRects rptrPageRowRects(const RptrPageLayout& a, const rptr::UiRow& row, int index,
                              int scroll);
int rptrPageMaxScroll(const RptrPageLayout& a, int rowCount);

enum class RptrHit : uint8_t {
  None = 0,
  Scan, ListRow, Back, Refresh, BannerButton, BigButton, Apply,
  RowBody, RowMinus, RowPlus, RowKey, Input, Send,
};

struct RptrHitResult {
  RptrHit kind = RptrHit::None;
  int row = -1;
};

RptrHitResult rptrListHitAt(const RptrListLayout& r, int count, int scroll, int x, int y);

// One hit test for a page: the back key, the card's refresh, the banner's button, the Apply button,
// the console's input/Send, and the row's own parts. `screen` is the same model the drawing uses.
RptrHitResult rptrPageHitAt(const RptrPageLayout& a, const rptr::ScreenOut& screen, int scroll,
                            int x, int y);

// The one confirmation pop-up. A tap outside the box is a Cancel and is consumed.
struct RptrModalLayout {
  Rect box;
  Rect text;
  Rect cancel;
  Rect cancelTap;   // EST-S517-size: the 26 px key's 30 px finger target
  Rect confirm;
  Rect confirmTap;
};

RptrModalLayout rptrModalLayoutFor(const Layout& L, const char* verb);
enum class RptrModalHit : uint8_t { None = 0, Cancel, Confirm, Outside };
RptrModalHit rptrModalHitAt(const RptrModalLayout& m, int x, int y);

// --------------------------------------------------------------------------------- the map picker
// EST-366 (rule 6): the Position page's map. It is the Map tab's own renderer (map.cpp, offline
// tiles). EST-393: its mark is the Map's OWN centre cross (ui/map_chrome.h), drawn by the same
// helper on the same 7x7 box, and the coordinate it saves is still the cross's pixel.
// `apply` false means the draft still equals the repeater's position, so the Apply key is not drawn
// (rule 4 applies here too).
struct RptrMapPickLayout {
  Rect map;        // the tile area (map.cpp's 320x214 view)
  Rect back;       // "< back" over the map, under the status bar
  Rect backTap;    // EST-S517-size: the 62 x 20 drawn key's 30 px finger target
  Rect hint;       // EST-394: the zoom label ("z15"), UNDER the back key, clear of its box
  Rect zoomIn;
  Rect zoomOut;
  Rect zoomInTap;  // EST-S517-size: the 24 x 24 keys' 30 x 30 finger targets
  Rect zoomOutTap;
  Rect panel;      // EST-393: the coordinate banner, 42 px, FLUSH with the screen floor
  Rect coords;     // the two coordinate lines' box
  Rect useGps;     // "Use my GPS position"
  Rect useGpsTap;  // EST-S517-size: the 20 px keys' 30 px finger targets
  Rect apply;      // empty when there is nothing to apply
  Rect applyTap;
  Rect cross;      // EST-393: the Map's OWN 7x7 centre cross box (ui/map_chrome.h)
  Rect empty;      // EST-400: the "Map pack not open." band inside `map`, kMapMargin in from its sides
};
RptrMapPickLayout rptrMapPickLayoutFor(const Layout& L, bool apply);

enum class RptrMapPickHit : uint8_t {
  None = 0, Back, ZoomIn, ZoomOut, UseGps, Apply, Map,
};
// Buttons win over the map; any other tap inside the tile area is a pan/drop.
RptrMapPickHit rptrMapPickHitAt(const RptrMapPickLayout& m, int x, int y);

}  // namespace ui
}  // namespace om
