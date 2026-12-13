// SPDX-License-Identifier: MIT
// S541 round K host test: ONE on-screen speed for every Map trace.
//
// The old model gave a route N x 420 ms for its whole length while the dot moved evenly by DISTANCE,
// so two long hops raced and five short hops crawled, and the 35 % tail dragged on long routes. Now
// the duration is the route's length in SCREEN pixels / kTraceSpeedPxS, clamped to
// [kTraceMinMs, kTraceMaxMs], and the tail is a fixed kTraceTailPx.
//
// The view here is flat: (latE6, lonE6) = (y, x), 1 micro-degree = 1 px, so a route's pixel length
// is exactly the distance between its points. Two routes of different length AND hop count (2 long
// hops = 400 px, 5 short hops = 100 px) are sampled at two times; the dot's projected x at each
// time gives the speed. The same checks cover the clamps, the fixed tail, the direct ring and the
// old per-hop fallback for a route that cannot be projected.
//
// Armed (done by hand, output in the round's notes):
//   * restore durMs_ = hops * kTraceHopMs      -> the equal-speed check fails (durations differ)
//   * restore the 35 % tail                    -> the tail check fails (140 / 35 px, want 24)
#include <math.h>
#include <stdio.h>

#include "ui/map_trace.h"

using namespace om::ui;

static int g_fail = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

// got / want are printed on every failure, so an armed run says exactly what broke.
#define CHECK_EQ(got, want)                                                \
  do {                                                                     \
    const long long g_ = (long long)(got);                                 \
    const long long w_ = (long long)(want);                                \
    if (g_ != w_) {                                                        \
      printf("FAIL %s:%d  got %lld, want %lld\n", __FILE__, __LINE__, g_, w_); \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

#define CHECK_NEAR(got, want, tol)                                         \
  do {                                                                     \
    const double g_ = (double)(got);                                       \
    const double w_ = (double)(want);                                      \
    if (fabs(g_ - w_) > (double)(tol)) {                                   \
      printf("FAIL %s:%d  got %.2f, want %.2f (+-%.2f)\n", __FILE__, __LINE__, g_, w_, \
             (double)(tol));                                               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

static bool flatProject(double lat, double lon, int& x, int& y) {
  x = (int)lround(lon * 1e6);
  y = (int)lround(lat * 1e6);
  return true;
}

static bool noProject(double, double, int&, int&) { return false; }

// The distance walked along the tail polyline (it may cross vertices on a bent route).
static double polylineLength(const TracePt* pts, int count) {
  double sum = 0.0;
  for (int i = 0; i + 1 < count; ++i) {
    const double dx = (double)pts[i + 1].x - pts[i].x;
    const double dy = (double)pts[i + 1].y - pts[i].y;
    sum += sqrt(dx * dx + dy * dy);
  }
  return sum;
}

// --------------------------------------------------------------- 1. one speed, any length/hops ----
static void testOneSpeed() {
  // 2 hops, 400 px: (0,0) -> (200,0) -> (400,0) in screen x.
  const TraceGeoPt longRoute[3] = {{0, 0}, {0, 200}, {0, 400}};
  // 5 hops, 100 px: six points 20 px apart.
  const TraceGeoPt shortRoute[6] = {{0, 0},   {0, 20},  {0, 40},
                                    {0, 60},  {0, 80},  {0, 100}};

  TraceAnim a;
  a.begin(longRoute, 3, false, 2, 0);
  TraceFrame fa;
  CHECK(a.sample(0, flatProject, &fa));
  const uint32_t durA = a.durationMs();
  CHECK_EQ(durA, (uint32_t)(400u * 1000u / kTraceSpeedPxS));   // 6666 ms, not 2 x 420
  CHECK(durA != 2 * kTraceHopMs);

  TraceAnim b;
  b.begin(shortRoute, 6, false, 5, 0);
  TraceFrame fb;
  CHECK(b.sample(0, flatProject, &fb));
  const uint32_t durB = b.durationMs();
  CHECK_EQ(durB, (uint32_t)(100u * 1000u / kTraceSpeedPxS));   // 1666 ms, not 5 x 420
  CHECK(durB != 5 * kTraceHopMs);

  // The same two times on both routes: the projected dot must move the same pixels per second.
  const uint32_t t1 = 500;
  const uint32_t t2 = 1500;
  CHECK(a.sample(t1, flatProject, &fa));
  const float ax1 = (float)fa.dot.x;
  CHECK(a.sample(t2, flatProject, &fa));
  const float ax2 = (float)fa.dot.x;
  CHECK(b.sample(t1, flatProject, &fb));
  const float bx1 = (float)fb.dot.x;
  CHECK(b.sample(t2, flatProject, &fb));
  const float bx2 = (float)fb.dot.x;

  const double dt = ((double)t2 - (double)t1) / 1000.0;
  const double speedA = ((double)ax2 - (double)ax1) / dt;
  const double speedB = ((double)bx2 - (double)bx1) / dt;
  // Both really moved, and both moved at the ONE configured speed.
  CHECK(ax2 > ax1 && bx2 > bx1);
  CHECK_NEAR(speedA, kTraceSpeedPxS, 2.0);
  CHECK_NEAR(speedB, kTraceSpeedPxS, 2.0);
  // Same speed despite 400 px / 2 hops vs 100 px / 5 hops.
  CHECK_NEAR(speedA, speedB, 1.0);
  printf("s541k: 2 hops / 400 px = %.2f px/s, 5 hops / 100 px = %.2f px/s (want %.0f)\n", speedA,
         speedB, (double)kTraceSpeedPxS);
}

// ------------------------------------------------------------------------------- 2. the clamps ----
static void testClamps() {
  const TraceGeoPt tiny[2] = {{0, 0}, {0, 10}};      // 10 px -> below the floor
  TraceAnim t;
  t.begin(tiny, 2, false, 1, 0);
  TraceFrame f;
  CHECK(t.sample(0, flatProject, &f));
  CHECK_EQ(t.durationMs(), kTraceMinMs);

  const TraceGeoPt huge[2] = {{0, 0}, {0, 1000}};    // 1000 px -> above the ceiling
  TraceAnim h;
  h.begin(huge, 2, false, 1, 0);
  CHECK(h.sample(0, flatProject, &f));
  CHECK_EQ(h.durationMs(), kTraceMaxMs);
}

// ------------------------------------------------------------- 3. the fixed pixel tail on both ----
static void testFixedTail() {
  const TraceGeoPt longRoute[3] = {{0, 0}, {0, 200}, {0, 400}};
  const TraceGeoPt shortRoute[6] = {{0, 0},   {0, 20},  {0, 40},
                                    {0, 60},  {0, 80},  {0, 100}};
  TraceFrame f;

  TraceAnim a;
  a.begin(longRoute, 3, false, 2, 0);
  CHECK(a.sample(0, flatProject, &f));                 // measures the route's pixel length
  CHECK(a.sample(a.durationMs() / 2, flatProject, &f));   // half way: past the 35 % mark
  const double tailA = polylineLength(f.tail, f.tailCount);
  CHECK(f.tailCount >= 2);
  CHECK_NEAR(tailA, kTraceTailPx, 1.0);
  CHECK_NEAR((double)f.tail[0].x, (double)f.dot.x - 24.0, 1.5);

  TraceAnim b;
  b.begin(shortRoute, 6, false, 5, 0);
  CHECK(b.sample(0, flatProject, &f));
  CHECK(b.sample(b.durationMs() / 2, flatProject, &f));
  const double tailB = polylineLength(f.tail, f.tailCount);
  CHECK(f.tailCount >= 2);
  CHECK_NEAR(tailB, kTraceTailPx, 1.0);

  // Same 24 px on a 400 px route and a 100 px route: no longer 35 % of each (140 / 35 px).
  CHECK_NEAR(tailA, tailB, 1.0);
  CHECK(fabs(tailB - 0.35 * 100.0) > 5.0);
  printf("s541k: tail 400 px route = %.2f px, 100 px route = %.2f px (want %.0f)\n", tailA, tailB,
         (double)kTraceTailPx);
}

// ------------------------------------------------- 4. a direct arrival keeps its own duration ----
static void testDirect() {
  const TraceGeoPt us[1] = {{0, 0}};
  TraceAnim d;
  d.begin(us, 1, true, 0, 0);
  CHECK_EQ(d.durationMs(), kTraceDirectMs);
  TraceFrame f;
  CHECK(d.sample(0, flatProject, &f));
  CHECK(f.direct && f.live);
  CHECK(d.sample(kTraceDirectMs / 2, flatProject, &f));
  CHECK(f.live && f.ringAlpha > 0);
  CHECK(!d.sample(kTraceDirectMs, flatProject, &f));
  CHECK(!d.active());
}

// ------------------------------------- 5. no projection: the old per-hop duration is the fallback --
static void testFallback() {
  const TraceGeoPt route[3] = {{0, 0}, {0, 200}, {0, 400}};
  TraceAnim a;
  a.begin(route, 3, false, 3, 0);
  TraceFrame f;
  CHECK(a.sample(0, noProject, &f));   // live, but nothing can be placed or measured
  CHECK_EQ(a.durationMs(), 3 * kTraceHopMs);
  CHECK(f.routeCount == 0 && !f.hasDot);
}

int main() {
  testOneSpeed();
  testClamps();
  testFixedTail();
  testDirect();
  testFallback();
  if (g_fail) {
    printf("%d failure(s)\n", g_fail);
    return 1;
  }
  printf("S541 round K: one trace speed, fixed tail, clamps, direct ring and fallback ok\n");
  return 0;
}
