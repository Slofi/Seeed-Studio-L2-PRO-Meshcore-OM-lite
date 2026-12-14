// SPDX-License-Identifier: MIT
// S541 round B: the message's Path, as a window and as a pinned route on the Map.
//
// The message sheet's Path row now opens a bottom-sheet "path window": one row per repeater the packet
// came over, in the order it travelled, and a pinned "Show on map" command at the sheet's floor. The
// path bytes are COPIED into the window when it opens, because the chat's arrival ring may shift while
// it is open (screen_chat.h only pointed at the live ring).
//
// "Show on map" turns the same window into a separate route store for the Map (kPathPinnedMaxPoints =
// 32 hops plus the sender and us). It is deliberately NOT ui::TraceRoute: that one caps at 8 hops and
// is owned by the animated trace. A hop with no known position is a GAP: the painter draws no line
// across it, because a straight line over an unknown relay would put the packet where no relay is
// known to be.
//
// Plain C++ (no Arduino, no LovyanGFX), so test/host proves the rows, the gap rule, the fit and the
// close button with the system g++.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "layout.h"

namespace om {
namespace ui {

constexpr int kPathMaxSize = 64;          // MeshCore's MAX_PATH_SIZE
constexpr int kPathMaxHops = 32;          // the ticket's store: 32 hops plus the two ends
constexpr int kPathNameCap = 32;
constexpr int kPathShortNameCap = 11;     // ~10 chars plus NUL (the Map's own labels)
constexpr int kPathVisibleRows = 6;       // more hops than this scroll inside the sheet

// A hop's right-hand note. `Position` draws no note: the name is the whole story.
enum class PathHopState : uint8_t { Position = 0, NoPosition, Unknown };

// What one path hash resolved to. `name` may point into a caller-owned table; pathWindowBuild()
// copies it before returning. False from the lookup means "no contact matched" (unknown).
struct PathHopContact {
  const char* name = "";
  bool hasPos = false;
  int32_t latE6 = 0;
  int32_t lonE6 = 0;
};

using PathHopLookup = bool (*)(void* ctx, const uint8_t* hash, uint8_t len, PathHopContact* out);

struct PathHop {
  char name[kPathNameCap] = "";
  PathHopState state = PathHopState::Unknown;
  int32_t latE6 = 0;
  int32_t lonE6 = 0;
};

// One message's path, copied and resolved. `drawable` is the B2 pre-test: the sender, the positioned
// hops and us, and whether at least two of them have a position (the "Show on map" row only exists
// when a line can actually be drawn).
struct PathWindowModel {
  uint8_t path[kPathMaxSize] = {};
  uint8_t hashSize = 1;
  uint8_t hopCount = 0;
  // S541 round D: the path came from an earlier copy the radio heard, so the hops before the first
  // one may be missing. Line 2 says "heard copy" and the Map draws the first leg dashed.
  bool heardCopy = false;
  char sender[kPathNameCap] = "";
  PathHop hops[kPathMaxHops];
  bool senderHasPos = false;
  int32_t senderLatE6 = 0;
  int32_t senderLonE6 = 0;
  bool hasUs = false;
  int32_t usLatE6 = 0;
  int32_t usLonE6 = 0;
  int drawablePoints = 0;
  bool drawable = false;
};

// Copy the path and resolve every hop. `count` is capped at kPathMaxHops; the hash size must be 1..3
// (the panel simply stays empty for anything else).
void pathWindowBuild(PathWindowModel* out, const uint8_t* path, uint8_t hashSize, uint8_t count,
                     PathHopLookup lookup, void* ctx, const char* sender, bool senderHasPos,
                     int32_t senderLatE6, int32_t senderLonE6, bool hasUs, int32_t usLatE6,
                     int32_t usLonE6, bool heardCopy = false);

// "Path · N hops" (1 hop singular) and "from <sender>". The screen draws both; the host test pins the
// singular/plural rule here, not in the drawing.
int pathWindowHeadline(const PathWindowModel& m, char* out, size_t cap);
int pathWindowSubtitle(const PathWindowModel& m, char* out, size_t cap);

// "" / "no position" / "unknown": one source for the row's dim note.
const char* pathHopStateText(PathHopState s);

// The floor row's two forms: the command, or the reason no command exists.
const char* pathWindowFooterText(const PathWindowModel& m);
constexpr bool pathWindowFooterEnabled(const PathWindowModel& m) { return m.drawable; }

// The bottom sheet: same width, pads, header height and row height as the message sheet (theme.h),
// with `kPathVisibleRows` hop rows at most and the footer pinned on the sheet's floor.
struct PathWindowLayout {
  Rect panel;
  Rect head;
  Rect list;
  Rect footer;       // the DRAWN floor row (kSheetRowH = 24 px)
  // S542 X3 (R11): the footer's hit/pressed rect, kTapMin tall (tapRectAround around the drawn
  // footer). The hop rows above it are inert (only "Show on map" acts), so this margin cannot
  // overlap another target. Empty-meaning: built always; only the active footer uses it.
  Rect footerTap;
  int hopCount = 0;
  int visibleRows = 0;
};

PathWindowLayout pathWindowLayout(const Layout& L, int hopCount);
// The full row rectangle for hop `index` at `scroll` (may lie outside the list), and the visible slice.
Rect pathWindowRowRect(const PathWindowLayout& g, int scroll, int index);
Rect pathWindowRowVisible(const PathWindowLayout& g, int scroll, int index);
// The hop row under (x, y), or -1 (the header, the footer, the pads and anything outside the list).
int pathWindowRowAt(const PathWindowLayout& g, int scroll, int hopCount, int x, int y);
int pathWindowMaxScroll(const PathWindowLayout& g, int hopCount);

// --------------------------------------------------------------------------------- pinned route
// The pinned route keeps micro-degrees and is projected every frame, exactly as the animated trace
// does (EST-394), so pan, zoom and the bars' slide move it with the map.
constexpr int kPathPinnedMaxPoints = kPathMaxHops + 2;

enum class PathPointKind : uint8_t { Sender = 0, Hop, Self };

struct PathPinnedPoint {
  int32_t latE6 = 0;
  int32_t lonE6 = 0;
  uint8_t kind = (uint8_t)PathPointKind::Hop;
  char name[kPathShortNameCap] = "";
};

struct PinnedPath {
  bool set = false;
  uint8_t hopCount = 0;
  int count = 0;
  PathPinnedPoint pts[kPathPinnedMaxPoints];
  // gapBefore[i] means "draw no line from pts[i-1] to pts[i]": an unknown hop lies between them.
  // gapBefore[0] is always false.
  bool gapBefore[kPathPinnedMaxPoints] = {};
  uint8_t gaps = 0;
  // S541 round D: a HEARD direct path's first leg (sender -> first heard hop) is dashed, because
  // hops before that hop may not have been heard at all. Only set when pts[1] is that hop and there
  // is no gap before it.
  bool dashedFirst = false;
};

// Build the pinned route from the window model. Sender only when its contact has a position, every
// hop in order (positioned ones only), us only when known. Returns the number of drawable points.
int pathPinnedBuild(const PathWindowModel& w, PinnedPath* out);

// S541 review (Claude): a pinned path is projected through the CURRENT view, so zoomed in on a long
// route a point lies tens or hundreds of thousands of pixels away. Projected points stay 32-bit, and
// every segment is clipped to the screen (plus a margin) before it is drawn: blendLine() walks one
// step per pixel and its dx * i overflows past ~46,000 px. Liang-Barsky on doubles; false when the
// segment misses the rectangle entirely (then nothing is drawn).
bool pathClipSegment(int32_t& x0, int32_t& y0, int32_t& x1, int32_t& y1, int32_t xMin, int32_t yMin,
                     int32_t xMax, int32_t yMax);

// The map view that fits every drawable point inside `viewW x viewH` with `margin` px of air, at the
// highest zoom that does, clamped to [zoomMin, zoomMax]. `lat`/`lon` are the midpoint of the route's
// projected bounding box, so the fit is centred even across a wrapped/edge-heavy span.
struct PathFitView {
  double lat = 0.0;
  double lon = 0.0;
  int zoom = 0;
  bool valid = false;   // false when there is nothing to fit
};
PathFitView pathFitView(const PinnedPath& p, int zoomMin, int zoomMax, int viewW, int viewH,
                        int margin);

}  // namespace ui
}  // namespace om
