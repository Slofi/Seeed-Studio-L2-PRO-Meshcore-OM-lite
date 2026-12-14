// SPDX-License-Identifier: MIT
// S541 round B: the path window's model, the pinned route and its fit. No Arduino, no LovyanGFX.
#include "ui/path_window.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace om {
namespace ui {

void pathWindowBuild(PathWindowModel* out, const uint8_t* path, uint8_t hashSize, uint8_t count,
                     PathHopLookup lookup, void* ctx, const char* sender, bool senderHasPos,
                     int32_t senderLatE6, int32_t senderLonE6, bool hasUs, int32_t usLatE6,
                     int32_t usLonE6, bool heardCopy) {
  if (out == nullptr) return;
  *out = PathWindowModel();
  out->hashSize = hashSize;
  out->heardCopy = heardCopy;
  out->senderHasPos = senderHasPos;
  out->senderLatE6 = senderLatE6;
  out->senderLonE6 = senderLonE6;
  out->hasUs = hasUs;
  out->usLatE6 = usLatE6;
  out->usLonE6 = usLonE6;
  if (sender != nullptr) snprintf(out->sender, sizeof(out->sender), "%s", sender);

  if (path == nullptr || hashSize < 1 || hashSize > 3 || count == 0) {
    // Still count the endpoints: a message with no path can have a sender and us.
    const int ends = (senderHasPos ? 1 : 0) + (hasUs ? 1 : 0);
    out->drawablePoints = ends;
    out->drawable = ends >= 2;
    return;
  }
  // The path as MeshCore carries it: `count` hashes of `hashSize` bytes, at most MAX_PATH_SIZE.
  int n = (int)count;
  if (n > kPathMaxHops) n = kPathMaxHops;
  if ((int)hashSize * n > kPathMaxSize) n = kPathMaxSize / (int)hashSize;
  out->hopCount = (uint8_t)n;
  memcpy(out->path, path, (size_t)n * hashSize);

  int known = (senderHasPos ? 1 : 0) + (hasUs ? 1 : 0);
  for (int i = 0; i < n; ++i) {
    const uint8_t* hash = path + (size_t)i * hashSize;
    PathHop& hop = out->hops[i];
    PathHopContact c;
    const bool matched = lookup != nullptr && lookup(ctx, hash, hashSize, &c);
    if (matched) {
      if (c.name != nullptr && c.name[0] != 0) {
        snprintf(hop.name, sizeof(hop.name), "%s", c.name);
      } else {
        for (int b = 0; b < hashSize; ++b) snprintf(hop.name + b * 2, 3, "%02x", hash[b]);
      }
      hop.state = c.hasPos ? PathHopState::Position : PathHopState::NoPosition;
      hop.latE6 = c.latE6;
      hop.lonE6 = c.lonE6;
      if (c.hasPos) ++known;
    } else {
      for (int b = 0; b < hashSize; ++b) snprintf(hop.name + b * 2, 3, "%02x", hash[b]);
      hop.state = PathHopState::Unknown;
    }
  }
  out->drawablePoints = known;
  // B2's pre-test: a line needs two drawable endpoints. One point is not a route.
  out->drawable = known >= 2;
}

int pathWindowHeadline(const PathWindowModel& m, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  return snprintf(out, cap, "Path \xC2\xB7 %u hop%s", (unsigned)m.hopCount,
                  m.hopCount == 1 ? "" : "s");
}

int pathWindowSubtitle(const PathWindowModel& m, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  // S541 round D: a direct path rebuilt from an earlier heard copy. Short, and the middle dot is the
  // one the rest of the UI uses.
  if (m.heardCopy) return snprintf(out, cap, "from %s \xC2\xB7 heard copy", m.sender);
  return snprintf(out, cap, "from %s", m.sender);
}

const char* pathHopStateText(PathHopState s) {
  switch (s) {
    case PathHopState::NoPosition: return "no position";
    case PathHopState::Unknown: return "unknown";
    case PathHopState::Position:
    default: return "";
  }
}

const char* pathWindowFooterText(const PathWindowModel& m) {
  return m.drawable ? "Show on map >" : "No hop has a known position";
}

PathWindowLayout pathWindowLayout(const Layout& L, int hopCount) {
  PathWindowLayout g;
  if (hopCount < 0) hopCount = 0;
  g.hopCount = hopCount;
  int rows = hopCount < 1 ? 1 : hopCount;
  if (rows > kPathVisibleRows) rows = kPathVisibleRows;
  g.visibleRows = rows;
  // Header + the visible hop rows + the pinned command row, on the same pads as the message sheet.
  const int16_t h = (int16_t)(2 * kSheetPadY + kSheetHeadH + rows * kSheetRowH + kSheetRowH);
  g.panel = Rect{0, (int16_t)(L.height - h), L.width, h};
  g.head = Rect{kSheetPadX, (int16_t)(g.panel.y + kSheetPadY),
                (int16_t)(L.width - 2 * kSheetPadX), kSheetHeadH};
  g.list = Rect{kSheetPadX, g.head.bottom(), (int16_t)(L.width - 2 * kSheetPadX),
                (int16_t)(rows * kSheetRowH)};
  g.footer = Rect{kSheetPadX, g.list.bottom(), (int16_t)(L.width - 2 * kSheetPadX), kSheetRowH};
  // S542 X3 (R11): the drawn footer stays 24 px; its hit/pressed rect is kTapMin around it.
  g.footerTap = tapRectAround(g.footer, g.panel);
  return g;
}

Rect pathWindowRowRect(const PathWindowLayout& g, int scroll, int index) {
  return Rect{g.list.x, (int16_t)(g.list.y + index * kSheetRowH - scroll), g.list.w, kSheetRowH};
}

Rect pathWindowRowVisible(const PathWindowLayout& g, int scroll, int index) {
  return pathWindowRowRect(g, scroll, index).intersect(g.list);
}

int pathWindowRowAt(const PathWindowLayout& g, int scroll, int hopCount, int x, int y) {
  if (!g.list.contains(x, y) || y - g.list.y + scroll < 0) return -1;
  const int i = (y - g.list.y + scroll) / kSheetRowH;
  if (i < 0 || i >= hopCount) return -1;
  // A row that starts below the list (after a short scroll at the end) is not there.
  if (!pathWindowRowVisible(g, scroll, i).contains(x, y)) return -1;
  return i;
}

int pathWindowMaxScroll(const PathWindowLayout& g, int hopCount) {
  const int content = hopCount * kSheetRowH;
  return content > g.list.h ? content - g.list.h : 0;
}

bool pathClipSegment(int32_t& x0, int32_t& y0, int32_t& x1, int32_t& y1, int32_t xMin, int32_t yMin,
                     int32_t xMax, int32_t yMax) {
  const double dx = (double)x1 - (double)x0;
  const double dy = (double)y1 - (double)y0;
  double t0 = 0.0, t1 = 1.0;
  const double p[4] = {-dx, dx, -dy, dy};
  const double q[4] = {(double)x0 - xMin, (double)xMax - x0, (double)y0 - yMin, (double)yMax - y0};
  for (int i = 0; i < 4; ++i) {
    if (p[i] == 0.0) {
      if (q[i] < 0.0) return false;   // parallel to this edge and outside it
      continue;
    }
    const double r = q[i] / p[i];
    if (p[i] < 0.0) {
      if (r > t1) return false;
      if (r > t0) t0 = r;
    } else {
      if (r < t0) return false;
      if (r < t1) t1 = r;
    }
  }
  const double ax = (double)x0, ay = (double)y0;
  x0 = (int32_t)lround(ax + t0 * dx);
  y0 = (int32_t)lround(ay + t0 * dy);
  x1 = (int32_t)lround(ax + t1 * dx);
  y1 = (int32_t)lround(ay + t1 * dy);
  return true;
}

int pathPinnedBuild(const PathWindowModel& w, PinnedPath* out) {
  if (out == nullptr) return 0;
  *out = PinnedPath();
  out->hopCount = w.hopCount;
  bool haveLast = false;
  int unknownSince = 0;

  auto addPoint = [&](PathPointKind kind, int32_t lat, int32_t lon, const char* name) {
    if (out->count >= kPathPinnedMaxPoints) return;
    PathPinnedPoint& p = out->pts[out->count];
    p = PathPinnedPoint();
    p.latE6 = lat;
    p.lonE6 = lon;
    p.kind = (uint8_t)kind;
    if (name != nullptr) {
      // The Map's short label: at most kPathShortNameCap - 1 characters (the ticket's ~10).
      size_t n = strlen(name);
      if (n >= sizeof(p.name)) n = sizeof(p.name) - 1;
      memcpy(p.name, name, n);
      p.name[n] = 0;
    }
    // A run of unknown hops between two drawable points is ONE break on the line between them. A run
    // before the first point has nothing to break, so it is not counted (and no segment existed).
    if (haveLast && unknownSince > 0) {
      out->gapBefore[out->count] = true;
      ++out->gaps;
    }
    unknownSince = 0;
    haveLast = true;
    ++out->count;
  };

  if (w.senderHasPos) addPoint(PathPointKind::Sender, w.senderLatE6, w.senderLonE6, w.sender);
  for (int i = 0; i < w.hopCount; ++i) {
    const PathHop& hop = w.hops[i];
    if (hop.state == PathHopState::Position) {
      addPoint(PathPointKind::Hop, hop.latE6, hop.lonE6, hop.name);
    } else {
      ++unknownSince;
    }
  }
  if (w.hasUs) addPoint(PathPointKind::Self, w.usLatE6, w.usLonE6, "");
  // S541 round D: only a heard direct path's SENDER -> FIRST HEARD HOP leg is dashed. If the sender
  // has no position, or that first hop has none (then gapBefore[1] is already true), there is no
  // such leg to draw, so the flag stays false.
  out->dashedFirst = w.heardCopy && out->count >= 2 &&
                     (PathPointKind)out->pts[0].kind == PathPointKind::Sender &&
                     (PathPointKind)out->pts[1].kind == PathPointKind::Hop && !out->gapBefore[1];
  out->set = out->count > 0;
  return out->count;
}

namespace {

// The Map's own projection arithmetic (map.cpp). Kept here so the fit is plain C++ and the host test
// can prove the same numbers the device uses.
double lonToXf(double lon, int z) { return (lon + 180.0) / 360.0 * (double)(1UL << z); }
double latToYf(double lat, int z) {
  const double r = lat * M_PI / 180.0;
  const double n = log(tan(r) + 1.0 / cos(r));
  return (1.0 - n / M_PI) / 2.0 * (double)(1UL << z);
}
double xfToLon(double px, int z) { return px / (double)(1UL << z) * 360.0 - 180.0; }
double yfToLat(double py, int z) {
  const double n = M_PI * (1.0 - 2.0 * py / (double)(1UL << z));
  return atan(sinh(n)) * 180.0 / M_PI;
}

}  // namespace

PathFitView pathFitView(const PinnedPath& p, int zoomMin, int zoomMax, int viewW, int viewH,
                        int margin) {
  PathFitView v;
  if (p.count <= 0 || viewW <= 0 || viewH <= 0) return v;
  if (zoomMax < zoomMin) zoomMax = zoomMin;
  if (margin < 0) margin = 0;
  const double roomW = (double)(viewW - 2 * margin);
  const double roomH = (double)(viewH - 2 * margin);
  int chosen = zoomMin;
  for (int z = zoomMax; z >= zoomMin; --z) {
    double minX = 1e300, maxX = -1e300, minY = 1e300, maxY = -1e300;
    for (int i = 0; i < p.count; ++i) {
      const double x = lonToXf((double)p.pts[i].lonE6 / 1e6, z) * 256.0;
      const double y = latToYf((double)p.pts[i].latE6 / 1e6, z) * 256.0;
      if (x < minX) minX = x;
      if (x > maxX) maxX = x;
      if (y < minY) minY = y;
      if (y > maxY) maxY = y;
    }
    if (maxX - minX <= roomW && maxY - minY <= roomH) {
      chosen = z;
      break;
    }
  }
  // The midpoint of the bounding box at the chosen zoom, back to degrees. This is exactly the point
  // mapProject() will put at the canvas centre.
  double minX = 1e300, maxX = -1e300, minY = 1e300, maxY = -1e300;
  for (int i = 0; i < p.count; ++i) {
    const double x = lonToXf((double)p.pts[i].lonE6 / 1e6, chosen);
    const double y = latToYf((double)p.pts[i].latE6 / 1e6, chosen);
    if (x < minX) minX = x;
    if (x > maxX) maxX = x;
    if (y < minY) minY = y;
    if (y > maxY) maxY = y;
  }
  v.lon = xfToLon((minX + maxX) * 0.5, chosen);
  v.lat = yfToLat((minY + maxY) * 0.5, chosen);
  v.zoom = chosen;
  v.valid = true;
  return v;
}

}  // namespace ui
}  // namespace om
