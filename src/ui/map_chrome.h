// SPDX-License-Identifier: MIT
// Map chrome (EST-351, reworked EST-368, EST-370, EST-372, EST-373 and EST-374): the rectangles of the
// zoom / locate / traces / names tabs, the 22 px hide/show chip and its chevron, the plain zoom label,
// the tile attribution, the centre cross and the tapped-marker callout, the tucked bottom bar, and the
// hit test that uses those same rectangles.
// The distance scale is gone (Filip, EST-368: "remove the distance markers, they are quite useless").
// Plain C++ (no LovyanGFX, no Arduino) so test/host can prove it with the system g++.
//
// The tiles are still map.cpp's job. EST-374: the canvas runs from the status bar's bottom edge to the
// screen's bottom edge (320 x 218 since S508), in both states, and every piece of chrome here is
// drawn OVER it.
#pragma once

#include <stdint.h>
#include <stdio.h>

#include "layout.h"
#include "theme.h"

namespace om {
namespace ui {

constexpr int kMapMaxMarkers = 32;
constexpr int16_t kMapMargin = 6;
constexpr int16_t kMapCalloutH = 40;
// EST-400: the callout's two text rows and their padding. Its height is kMapCalloutH, so these must
// add up inside it: 12 and 28 put the two 11/10 px lines on their own bands, 7 px in from the sides.
constexpr int16_t kMapCalloutPadX = 7;
constexpr int16_t kMapCalloutPadY = 8;    // the box sits this much above the bar
constexpr int16_t kMapCalloutLine1Cy = 12;
constexpr int16_t kMapCalloutLine2Cy = 28;
static_assert(kMapCalloutLine2Cy + 6 <= kMapCalloutH,
              "the callout's second line must stay inside its box");
static_assert(kMapCalloutLine1Cy + 8 <= kMapCalloutLine2Cy,
              "the two callout lines must not overlap");
constexpr int16_t kMapMarkerR = 4;
// S542 X3 (R11): the DRAWN dot stays kMapMarkerR (4 px radius); the finger's hit radius is 15 px,
// a 30 px diameter (= kTapMin) circle, and pressTargetForMap() paints its 30 x 30 bounding box.
constexpr int16_t kMapMarkerHitR = 15;

// EST-372 (Filip ~00:00): the right-hand keys are tabs out of the screen edge. They run to x == the
// screen width (no margin, no right border; the drawing rounds the left corners only).
// EST-373 (Filip 2026-11-11 ~00:38: "the point of making them tabs is so they could be shortened"):
// the width is no longer a guess. It is the WIDEST thing drawn on a tab plus 4 px on each side. The
// widest is the Follow lock: a 5 px radius circle with a 5 px arm on each side, 17 px across (the
// Traces and Names masks are 13 x 13, the + and - glyphs measure 12 and 5 px of ink in SansTitle).
// 17 + 4 + 4 = 25 px, so the tabs start at x 295 and the map gains the 19 px the old 44 px column
// took. The height is computed from the layout and never baked in. EST-374: the chip's 26 px tap
// target above the top tab took 1 px of the band, so it was 31; 2026-11-15 (S508) the 22 px status bar
// gave the band 4 px back and the five tabs are 32 (see kMapChipTapH).
constexpr int16_t kMapTabIconPad = 4;   // 4 px each side of the widest icon (the ticket's number)
constexpr int16_t kMapTabGap = 1;

// The Follow icon (screen_map.cpp draws it with primitives), the widest thing on the column: the
// circle's radius, the length of the four arms and where an arm starts, in px from the centre.
constexpr int16_t kMapLockR = 5;
constexpr int16_t kMapLockArmLen = 5;
constexpr int16_t kMapLockArmOut = 8;                    // arm's outer end, px from the centre
constexpr int16_t kMapLockW = 2 * kMapLockArmOut + 1;    // 17 px across
constexpr int16_t kMapTabIconW = kMapLockW;              // the widest icon drawn on the column
constexpr int16_t kMapTabW = kMapTabIconW + 2 * kMapTabIconPad;   // 25

// EST-373: hidden, each tab keeps this much of itself at the right edge, and nothing else.
// EST-374 (Filip): the tab and the bottom bar tuck together.
// EST-375 (Filip 2026-11-11 00:57): the hidden tab is not a square strip any more. It is the SAME
// left-rounded tab the shown state draws, just placed so only its left end is on the glass: the
// radius's 4 px plus 2 px of straight edge = 6 px, at x 314..320. kRadius lives in theme.h.
constexpr int16_t kMapTabSliverW = (int16_t)(kRadius + 2);   // 6

constexpr int16_t kMapZoomLabelH = 11;   // "z13" in mono 10 px
constexpr int16_t kMapZoomLabelW = 21;   // three 6 px glyphs plus 3 px of air
constexpr int16_t kMapZoomLabelGap = 2;  // chip -> label, chip target -> top tab

// EST-374 (Filip 2026-11-11: "a small chip with an arrow"): the hide/show key is a 22 x 22 rounded
// chip (kPanel fill, kLine edge) at the top right, flush with the tabs' right edge and starting on
// the status bar's bottom row. Inside it a chevron in kInk points right (">", the bars are out) or
// left ("<", they are tucked).
//
// The tap target is kTapMin x kTapMin and must never overlap the top tab's zone. The 22 px status bar
// above and the target's own 30 px height leave the top tab starting at 54 (the 2 px gap under the
// target), so five equal tabs in the 156 px band are 30 px each (S508 wrote 26 px, EST-S517-size makes
// it square: the chip is the hide/show control and 26 px tall was under the finger minimum).
constexpr int16_t kMapChipSize = 22;
constexpr int16_t kMapChipGap = kMapZoomLabelGap;
constexpr int16_t kMapChipTapW = kTapMin;
constexpr int16_t kMapChipTapH = kTapMin;
constexpr int16_t kMapChevronW = 4;         // the chevron's box inside the chip
constexpr int16_t kMapChevronH = 7;
constexpr int16_t kMapChevronStroke = 2;    // 2 px: the ticket's "1.5-2 px"
// EST-374: the unread hint while the bars are hidden (the bottom bar's badge is not visible then).
// A 6 px gold dot on the chip's top-left corner. Its top row is the map area's first row, so the
// status bar (drawn last) never eats it.
constexpr int16_t kMapUnreadDotD = 6;

// EST-373: the centre cross. TWO 1 px lines, 7 px long each (arm 3), in ONE dark ink (kMapCrossInk)
// and no outline under them: on a light topo tile the dark line reads on its own, and the old white
// kInk without its 1 px kMapBg plate would be invisible. EST-393: the Position picker now draws this
// same cross from the helper below instead of its old ring-and-ticks crosshair.
constexpr int16_t kMapCentreCrossArm = 3;   // 2 * 3 + 1 = 7 px

// EST-370: the tile canvas map.cpp renders into, and the point at its centre. mapRender() puts the
// view's geographic centre at this pixel, mapProject() and mapScreenToLatLon() use the same point,
// and the chrome draws its cross there. One source for the zoom focus, the cross and the picker.
//
// EST-374 (Filip): the canvas is the FULL map area, from the status bar's bottom edge to the screen
// floor, in BOTH states, so hiding the bars never moves the centre (and never needs a tile render:
// the chrome is repainted over the cached canvas). The canvas is whatever the bar leaves: 218 rows
// since S508's 22 px bar (240 - 22), 214 while the bar was 26. The old canvas was pushed at y 0, so
// its first rows were hidden under the status bar and the bottom row of the map band was a row short
// of the tab bar.
constexpr int16_t kMapCanvasW = kScreenW;                     // 320
constexpr int16_t kMapCanvasTop = kStatusH;                   // 22, under the status bar (S508)
constexpr int16_t kMapCanvasH = (int16_t)(kScreenH - kMapCanvasTop);   // 218
constexpr int16_t kMapCentreX = (int16_t)(kMapCanvasW / 2);            // 160
constexpr int16_t kMapCentreY = (int16_t)(kMapCanvasTop + kMapCanvasH / 2);   // 131

// EST-417: one arrow press on the Map pans by a quarter of the canvas. That is the fixed step the
// ticket asks for, expressed in the canvas it moves, and it is applied through om::mapPan() just as
// a drag's delta is, so markers, the callout and a running trace re-project for the new view.
constexpr int16_t kMapKeyPanX = (int16_t)(kMapCanvasW / 4);   // 80
constexpr int16_t kMapKeyPanY = (int16_t)(kMapCanvasH / 4);   // 53

// EST-374 (Filip): the tucked bottom bar. Shown it is the real 25 px page bar; hidden the SAME bar
// slides down by kBarSlideDy and only its top 3 px are still on the screen, in kPanel, with the Map
// tab's gold segment showing: it reads as "tucked under". The strip takes no taps (the map does).
constexpr int16_t kMapBarStripH = 3;
constexpr int16_t kMapTabSlideDx = (int16_t)(kMapTabW - kMapTabSliverW);   // EST-375: 19 (25 -> 6)
constexpr int16_t kMapBarSlideDy = (int16_t)(kTabH - kMapBarStripH);       // 22: how far the bar drops

// EST-374: the motion. The two groups slide together (the tabs right, the bar down) in this many
// FRAMES: 3 interpolated steps plus the steady frame. EST-375: the tab rides 19 px (25 -> 6) and
// the bar drops 22 px (25 -> 3), so over 4 steps the tabs go 4, 9 and 14 and the bar 5, 11 and 16.
// The estimate from the EST-371 numbers is a 19.8 ms canvas repush + an 11.5 ms panel push per frame
// (31 ms, under the ticket's 35 ms limit), so 4 frames is about 125 ms inside the 120-150 ms window.
// Set it to 1 for the instant switch; the log line says which one ran.
constexpr int kMapSlideSteps = 4;
// EST-375: the two distances are no longer equal (a tab keeps 6 px, the bar keeps 3), so the slide
// carries a tab offset and a bar offset separately. What must hold is that the tab's travel lands
// exactly on the steady hidden rectangle: the last frame is the same tab at x 314, not a second
// shape near it. The bar's own assert keeps its strip at 3 px.
static_assert(kScreenW - kMapTabW + kMapTabSlideDx == kScreenW - kMapTabSliverW,
              "the last slide frame and the steady hidden tab are the same x (314)");
static_assert(kMapTabSliverW == kRadius + 2, "6 px: both left corners plus 2 px of straight edge");
static_assert(kTabH - kMapBarSlideDy == kMapBarStripH, "the bar slide must leave its 3 px strip");

struct MapPoint {
  int16_t x = 0;
  int16_t y = 0;
};

// One projected contact marker. `type` is MeshCore's ADV_TYPE_* (1 client, 2 repeater, 3 room).
struct MapMarker {
  int16_t x = 0;
  int16_t y = 0;
  uint8_t type = 0;
  const char* name = "";
  bool selected = false;
  bool self = false;   // our own position: the white dot with the gold halo
  // EST-384: our own position is the Fixed point: the same marker rect, drawn as a small gold pin
  // instead of the GPS dot. Ignored on a contact marker.
  bool fixed = false;
};

// S541 round B: the pinned path's close key. A 22 px round button on the map area's top-right edge,
// UNDER the status bar. It sits immediately LEFT of the zN label, so it never touches the
// hide/show chip, the label, or the tab column in either of its two states (the host test walks every
// one of those rectangles). The finger target is kTapMin through the one tapRectAround() rule.
constexpr int16_t kMapPathCloseD = 22;
constexpr int16_t kMapPathCloseGap = 6;

struct MapChrome {
  Rect status;      // the status bar sits over the map and is never a map tap
  Rect view;        // 0,22,320,218: the full canvas, the tiles' area and the touch area that pans
  Rect chip;        // EST-374: the 22x22 hide/show chip, flush with the tabs' right edge
  Rect chipTap;     // EST-374: its 30x30 target (above the top tab, never on it)
  Rect chevron;     // EST-374: the chevron's box inside the chip
  Rect zoomLabel;   // EST-372: plain "z13", immediately left of the chip
  // S541 round B: the pinned path's close key; empty when no path is pinned.
  Rect pathClose;
  Rect pathCloseTap;
  Rect zoomIn;      // the tab rectangles THIS state draws: 25 px shown, 6 px (a sliver) hidden
  Rect zoomOut;
  Rect lock;
  Rect traces;      // EST-368: the Traces toggle, above the locate tab
  Rect names;       // EST-370: the Names toggle, the top tab of the right column
  Rect zoomInShown;   // EST-374: the SHOWN-state zoom tabs; while hidden they are the ghost + / -
  Rect zoomOutShown;  // tap zones (same rect, only the colours change)
  // EST-S517-size: the drawn tabs are 25 px wide (their widest icon plus 4 px each side); these are
  // the finger targets the hit test uses, extended LEFT to kTapMin because the right edge is the
  // screen edge. While hidden the 6 px sliver stays 6 px on purpose: a 30 px target there would sit
  // over the ghost + / - boxes and hidden zooming would be dead. The ghost zones keep 30 px.
  Rect zoomInTap;
  Rect zoomOutTap;
  Rect lockTap;
  Rect tracesTap;
  Rect namesTap;
  Rect zoomInShownTap;
  Rect zoomOutShownTap;
  Rect barStrip;    // EST-374: the tucked bottom bar's 3 px strip at the screen floor
  Rect callout;     // the tapped marker's panel; empty when nothing is selected
  int16_t creditBottom = 0;   // the lowest row the attribution may use (the bar, or the strip)
  bool tabsHidden = false;    // EST-373: the saved hide/show state the rects above were built for
};

// All rectangles from the screen size. `selected` adds the callout; it sits over the bottom of the
// map like the mock's .callout. The tabs stack upward from the shown bar's top edge: zoom out, zoom
// in, follow, Traces, Names; every tab's right edge IS the screen edge. `tabsHidden` gives each tab
// its 6 px sliver at that same edge: the tab rectangle and the tap zone move together, never one
// alone, and the ghost zoom zones keep the shown rectangles.
MapChrome mapChromeFor(const Layout& L, bool selected, bool tabsHidden = false,
                       bool pathPinned = false);

// EST-370: the map's centre point, derived from the same view rectangle every other piece of chrome
// uses. For the L2 it is (160, 133): the centre of the full canvas, the same in both states.
constexpr MapPoint mapCentreOf(const MapChrome& c) {
  return MapPoint{(int16_t)(c.view.x + c.view.w / 2), (int16_t)(c.view.y + c.view.h / 2)};
}

// The cross's 7x7 box around one centre (the screen draws the two 1 px dark lines inside it, nothing
// else). EST-393: the Map's cross and the Position picker both ask this, so neither can grow a box
// of its own.
constexpr Rect mapCentreCrossAt(int16_t cx, int16_t cy) {
  return Rect{(int16_t)(cx - kMapCentreCrossArm), (int16_t)(cy - kMapCentreCrossArm),
              (int16_t)(2 * kMapCentreCrossArm + 1), (int16_t)(2 * kMapCentreCrossArm + 1)};
}

constexpr Rect mapCentreCrossRect(const MapChrome& c) {
  const MapPoint p = mapCentreOf(c);
  return mapCentreCrossAt(p.x, p.y);
}

// EST-393 (Filip 2026-11-11 16:38): the ONE centre cross. The Map screen and the Position picker
// both call this with the cross's own 7x7 box, so the picker cannot drift into a second mark.
// Two 1 px lines in one dark ink, no outline, no plate, no dot: the EST-373 drawing exactly.
// A template keeps this header free of LovyanGFX and Arduino: the screens pass their LovyanGFX*,
// the host test passes a recorder. `fillRect` is the only call it makes.
template <typename Device>
inline void drawMapCentreCross(Device* d, const Rect& box) {
  const int16_t cx = (int16_t)(box.x + box.w / 2);
  const int16_t cy = (int16_t)(box.y + box.h / 2);
  const int16_t arm = kMapCentreCrossArm;
  const int16_t span = (int16_t)(2 * arm + 1);
  d->fillRect((int16_t)(cx - arm), cy, span, 1, kMapCrossInk);
  d->fillRect(cx, (int16_t)(cy - arm), 1, span, kMapCrossInk);
}

// EST-374: the unread dot's box on the chip's top-left corner, and the one rule that decides it: only
// while the bars are hidden (shown, the bottom bar's own badge is visible) and only when a chat has
// something unread. The screen draws a kAcc circle in this box.
constexpr Rect mapChipUnreadDotRect(const MapChrome& c) {
  return Rect{c.chip.x, c.chip.y, kMapUnreadDotD, kMapUnreadDotD};
}
constexpr bool mapChipShowsUnread(bool tabsHidden, int unread) {
  return tabsHidden && unread > 0;
}

// EST-374: the tucked bottom bar, and why it can never leak off the Map. The state is the saved
// `tabsHidden` key, but the tuck belongs to THIS screen: every other screen draws its own full bar
// (they still call drawTabBar), so a pop-up action, a notification, a USB tap or any page switch
// from code shows the bar on the next screen. Inside the Map it is ONE decision for both groups.
constexpr bool mapBarsTucked(bool tabsHidden, bool onMapScreen) { return tabsHidden && onMapScreen; }

// EST-368 (Filip ~21:35), EST-370 (~23:40: "no outline on the credits!"): the tile attribution is
// plain small dim text drawn straight on the map, no plate and no outline, on the bottom LEFT where
// the removed scale used to sit. `width` is the font's, measured by the caller; the screen draws it
// inside the returned box. EST-374: the box's floor is the lowest clear row, so the line stays
// visible above the shown bar and above the tucked strip.
constexpr int16_t kMapCreditH = 10;
constexpr const char* kMapCreditText = "Esri, HERE, Garmin, OSM";
Rect mapCreditRect(const MapChrome& c, int16_t width);

enum class MapHitKind : uint8_t {
  None = 0,
  ZoomIn,
  ZoomOut,
  Lock,
  Traces,      // EST-368: the Traces toggle
  Names,       // EST-370: the Names toggle
  TabsToggle,  // EST-373/374: the chip, and a hidden tab's 6 px sliver (brings them back)
  PathClose,   // S541 round B: the pinned path's X
  Marker,
  Map,
  Callout
};

// One tab: its rectangle and the hit kind that rectangle answers. The screen draws THIS rect and the
// hit test reads THIS rect, so the two can never drift apart (test_est373 proves it).
struct MapTab {
  MapHitKind kind = MapHitKind::None;
  Rect rect;
};

constexpr int kMapTabCount = 5;

// EST-375: the rectangle the rounded edge-tab box actually paints. A tab is rounded on the left and
// runs off the right edge, so the draw rectangle is the visible one extended to the right by kRadius;
// the frame clips whatever is past x 320. The shown tab and the hidden 6 px sliver use the SAME
// helper, so the last slide frame (shown geometry at x = 314) and the steady hidden frame are one
// shape. The host test asserts the hidden case extends to 320 + kRadius.
constexpr Rect mapEdgeTabDrawRect(const Rect& r) {
  return Rect{r.x, r.y, (int16_t)(r.w + kRadius), r.h};
}

// The five tabs, bottom up: zoom out, zoom in, follow, Traces, Names. Every one is out of the same
// MapChrome the screen draws, including the 6 px slivers while the tabs are hidden.
void mapTabRects(const MapChrome& c, MapTab out[kMapTabCount]);

// EST-416: the small box a zoom glyph is DRAWN into. While hidden the + and - stay on the glass as
// grey ghosts, and the finger has to find THEM, not the whole 25 x 31 ghost zone: a marker under the
// visible glyph must lose, a marker elsewhere in the zone must win. The box is the icon square the
// tab's width was already built from (kMapTabIconW), centred on the zone's centre, which is where
// drawZoomGlyph() puts the character (same centre, same datum). So the drawing and the hit test use
// ONE rectangle and there is no new number: the glyph's ink (12 x 9 for "+", 5 x 4 for "-") is
// inside it. One helper for a zone, so neither the drawing nor the test can drift.
constexpr Rect mapZoomGlyphRect(const Rect& zone) {
  // Centred with a rounding-half-up division: with an odd zone height and an odd box the plain
  // divide lands 1 px high (2026-11-15, S508: the 32 px tabs made it visible, the test caught it), and
  // one rectangle that is 1 px off the zone's own centre would be a lie in the name of the function.
  return Rect{(int16_t)(zone.x + (zone.w - kMapTabIconW + 1) / 2),
              (int16_t)(zone.y + (zone.h - kMapTabIconW + 1) / 2), kMapTabIconW, kMapTabIconW};
}

struct MapHit {
  MapHitKind kind = MapHitKind::None;
  int marker = -1;   // valid when kind == Marker
};

// The chrome, marker or map under a point, tested in DRAW order: whatever the screen draws on top
// wins the finger. EST-416 replaced the old "markers first" rule (a marker under a tab used to win,
// which is why the "-" tab opened a repeater's pop-up). Shown: status bar (never a map tap), chip,
// the five tabs, the callout, markers, map. Hidden: status bar, chip, the 6 px slivers (the hide/show
// key), the visible ghost + / - glyph boxes, the callout, markers, the REST of the ghost zoom zones,
// map. So a marker under a drawn button never wins, a marker elsewhere in a ghost zone does.
MapHit mapHitAt(const MapChrome& c, const MapMarker* markers, int count, int x, int y);

// EST-416: the pan continuation, as one pure decision. The map panel lifts for a sample or two
// during a drag, so a press within 400 ms and 80 px of the previous release continues that gesture:
// no tap, still a drag. What the press must NOT do is pan. Before EST-416 it called
// mapPan(g_lastX - x, ...) with g_lastX/Y still the PREVIOUS swipe's end point, so a fast new swipe
// (which starts back near where the last one started) threw the map up to 80 px at touch-down. The
// base is now the press point and only the following moves pan, each by its own delta. `notSpent` is
// the shell's !g_spent (a press that closed an overlay never continues a pan).
constexpr int kMapPanContinueMs = 400;
constexpr int kMapPanContinuePx = 80;

struct MapPressPan {
  bool cont = false;   // the press continues the last pan: no tap on the release
  int baseX = 0;       // the new pan base: ALWAYS the press point
  int baseY = 0;
};

constexpr MapPressPan mapPressPan(bool onMap, bool notSpent, bool hasRelease, uint32_t upMs,
                                  int upX, int upY, uint32_t nowMs, int x, int y) {
  MapPressPan r;
  r.baseX = x;
  r.baseY = y;
  const int dx = x > upX ? x - upX : upX - x;
  const int dy = y > upY ? y - upY : upY - y;
  r.cont = onMap && notSpent && hasRelease && (uint32_t)(nowMs - upMs) < (uint32_t)kMapPanContinueMs &&
           dx < kMapPanContinuePx && dy < kMapPanContinuePx;
  return r;   // no delta: the press moves nothing, the moves do
}

}  // namespace ui
}  // namespace om
