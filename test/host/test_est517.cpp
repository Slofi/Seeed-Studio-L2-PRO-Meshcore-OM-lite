// EST-S517-touch host test: the touch sampler's ring and the one-queued-state-per-pass rule.
//
// The firmware used to read the GT911 once per loop pass. A redraw after a key blocks that pass for
// up to 150 ms, so a tap shorter than the window was never seen and a lift inside it merged two
// presses into one. This test drives the real TouchQueue (src/touch_queue.h) with the same timeline
// the sampler would see: down/up pairs and down-to-down moves between two loop passes.
//
// It also runs a stub of today's behaviour: one panel read per pass, no history. The CHECKs on that
// stub pin the two losses (a whole tap gone, two taps merged into one). Build this file with
// -DOM_TOUCH_LEGACY_PROOF and the same expectations run against that stub instead of TouchQueue;
// that build FAILS, which is how the test is armed against the current code.
#include <stdio.h>
#include <stdint.h>

#include "touch_queue.h"

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

#if defined(OM_TOUCH_LEGACY_PROOF)
// Today's omTouch(): the loop's one getTouch() per pass. No state change is kept anywhere, so a
// down/up pair that happened between two calls is already gone when the next call reads the panel.
struct LegacyTouch {
  bool down_ = false;
  uint16_t x_ = 0;
  uint16_t y_ = 0;

  void sample(bool down, uint16_t x, uint16_t y, uint32_t) {
    down_ = down;
    if (down) {
      x_ = x;
      y_ = y;
    }
  }
  bool next(uint16_t& x, uint16_t& y) {
    x = x_;
    y = y_;
    return down_;
  }
  void resetTo(bool down, uint16_t x, uint16_t y) {
    down_ = down;
    if (down) {
      x_ = x;
      y_ = y;
    }
  }
  om::TouchStats takeStats() { return om::TouchStats{0, 0, 0}; }
  int depth() const { return 0; }
  uint32_t overflows() const { return 0; }
  int maxDepth() const { return 0; }
};
using TouchUnderTest = LegacyTouch;
#else
using TouchUnderTest = om::TouchQueue;
#endif

// --- the proof against today's one-read-per-pass loop ---------------------------------------------
struct PanelSample {
  uint32_t ms;
  bool down;
};

static bool panelDownAt(const PanelSample* samples, int n, uint32_t ms) {
  bool down = false;
  for (int i = 0; i < n && samples[i].ms <= ms; ++i) down = samples[i].down;
  return down;
}

static int legacyPresses(const PanelSample* samples, int n, const uint32_t* passes, int passCount) {
  int presses = 0;
  bool prev = false;
  for (int i = 0; i < passCount; ++i) {
    const bool down = panelDownAt(samples, n, passes[i]);
    if (down && !prev) ++presses;
    prev = down;
  }
  return presses;
}

static void testCurrentCodeLosesTheEdges() {
  // One tap that begins and ends between two passes: the old loop never sees a down at all.
  const PanelSample oneTap[] = {{1000, true}, {1012, false}};
  const uint32_t onePasses[] = {990, 1020};
  CHECK(legacyPresses(oneTap, 2, onePasses, 2) == 0);

  // Two fast taps on the same spot: the pass at 2020 lands inside the second press, so the old loop
  // sees one down edge and reports ONE press, not two.
  const PanelSample twoTaps[] = {{2000, true}, {2008, false}, {2016, true}, {2024, false}};
  const uint32_t twoPasses[] = {1990, 2020, 2030};
  CHECK(legacyPresses(twoTaps, 4, twoPasses, 3) == 1);
}

// --- the new ring and delivery rule --------------------------------------------------------------
static void testPairBetweenPasses() {
  TouchUnderTest q;
  q.sample(true, 100, 120, 1000);    // the sampler sees the press
  q.sample(false, 100, 120, 1012);   // and the lift, both before the next loop pass

  int taps = 0;
  bool prev = false;
  uint16_t x = 0, y = 0;
  for (int pass = 0; pass < 2; ++pass) {
    const bool down = q.next(x, y);
    if (down && !prev) ++taps;
    prev = down;
  }
  CHECK(taps == 1);
  CHECK(x == 100);
  CHECK(y == 120);

  // The third pass has an empty queue: it still says up, and keeps the last real point.
  uint16_t x2 = 0, y2 = 0;
  CHECK(!q.next(x2, y2));
  CHECK(x2 == 100);
  CHECK(y2 == 120);
}

static void testTwoFastTapsStayTwo() {
  TouchUnderTest q;
  q.sample(true, 80, 90, 2000);
  q.sample(false, 80, 90, 2008);
  q.sample(true, 80, 90, 2016);
  q.sample(false, 80, 90, 2024);

  int taps = 0;
  bool prev = false;
  uint16_t x = 0, y = 0;
  for (int pass = 0; pass < 4; ++pass) {
    const bool down = q.next(x, y);
    if (down && !prev) ++taps;
    prev = down;
  }
  CHECK(taps == 2);
  CHECK(x == 80);
  CHECK(y == 90);
}

static void testOnlyChangesAndMovesQueue() {
  TouchUnderTest q;
  uint16_t x = 0, y = 0;
  q.sample(true, 10, 10, 4000);
  CHECK(q.depth() == 1);          // the press is a change
  CHECK(q.next(x, y));            // consume it
  CHECK(q.depth() == 0);
  q.sample(true, 10, 10, 4008);   // held still: no new entry
  CHECK(q.depth() == 0);
  q.sample(true, 11, 10, 4016);   // a move: one entry
  CHECK(q.depth() == 1);
  CHECK(q.next(x, y));
  CHECK(x == 11);
  CHECK(y == 10);
}

// Claude's review (S517): a slide queues only its newest position, so a slow redraw cannot leave a
// backlog that makes a scroll trail the finger, and a long drag cannot overflow the ring and drop
// its own press. Edges are never merged: their order and their points stay exact.
static void testMovesCoalesce() {
  TouchUnderTest q;
  uint16_t x = 0, y = 0;
  q.sample(true, 10, 10, 0);                                   // press
  for (int i = 1; i <= 100; ++i) q.sample(true, (uint16_t)(10 + i), 10, (uint32_t)(i * 8));
  CHECK(q.depth() == 2);                                       // the press + ONE move
  CHECK(q.overflows() == 0);
  CHECK(q.next(x, y) && x == 10 && y == 10);                   // the press point, exact
  CHECK(q.next(x, y) && x == 110);                             // straight to the newest position
  CHECK(q.next(x, y) && x == 110);                             // empty: still down there

  // press, slide, lift, press, slide, slide: the edges keep their order and points; the move before
  // the lift is not merged with the moves after the next press.
  TouchUnderTest r;
  r.sample(true, 1, 1, 0);
  r.sample(true, 2, 1, 8);
  r.sample(true, 3, 1, 16);
  r.sample(false, 0, 0, 24);
  r.sample(true, 50, 50, 32);
  r.sample(true, 51, 50, 40);
  r.sample(true, 52, 50, 48);
  CHECK(r.depth() == 5);
  CHECK(r.next(x, y) && x == 1);                               // press 1
  CHECK(r.next(x, y) && x == 3);                               // its newest move
  CHECK(!r.next(x, y) && x == 3);                              // lift, at the last real point
  CHECK(r.next(x, y) && x == 50);                              // press 2, exact
  CHECK(r.next(x, y) && x == 52);                              // its newest move
}

static void testEmptyQueueKeepsLastState() {
  TouchUnderTest q;
  uint16_t x = 0, y = 0;
  CHECK(!q.next(x, y));   // never sampled: up at 0,0

  q.sample(true, 5, 6, 3000);
  CHECK(q.next(x, y));    // the press
  CHECK(x == 5);
  CHECK(y == 6);
  CHECK(q.next(x, y));    // empty, but the finger is still down: last state repeats

  q.sample(false, 5, 6, 3010);
  CHECK(!q.next(x, y));
  CHECK(!q.next(x, y));    // empty after the lift: still up
  CHECK(x == 5);
  CHECK(y == 6);           // the release keeps the last real point
}

static void testOverflowDropsOldestAndCounts() {
  // The ring itself: 40 pushes into 32 slots drop the first 8 and count them.
  om::TouchRing ring;
  for (int i = 0; i < 40; ++i) {
    const om::TouchEvent e{true, (uint16_t)i, 7, (uint32_t)(i * 8)};
    ring.push(e);
  }
  CHECK(ring.depth() == om::TouchRing::kCapacity);
  CHECK(ring.overflows() == 8);
  CHECK(ring.maxDepth() == om::TouchRing::kCapacity);
  om::TouchEvent out{};
  CHECK(ring.pop(out));
  CHECK(out.x == 8);   // entries 0..7 were dropped, 8 is the oldest still there

  // The queue's sampler path: 41 EDGES (press/release alternating, never read) overflow too. Moves
  // cannot do it any more: they merge (testMovesCoalesce). A release keeps the last press point, so
  // edge 9 (a release) carries edge 8's x.
  TouchUnderTest q;
  uint16_t x = 0, y = 0;
  for (int i = 0; i <= 40; ++i) q.sample(i % 2 == 0, (uint16_t)i, 0, (uint32_t)(i * 8));
  CHECK(q.depth() == om::TouchRing::kCapacity);
  CHECK(q.overflows() == 9);
  CHECK(!q.next(x, y));
  CHECK(x == 8);
}

static void testResetToLiveState() {
  TouchUnderTest q;
  uint16_t x = 0, y = 0;
  q.sample(true, 1, 2, 5000);
  q.sample(false, 1, 2, 5008);
  q.resetTo(true, 30, 40);   // a finger held through a wake: seed from the live read
  CHECK(q.next(x, y));
  CHECK(x == 30);
  CHECK(y == 40);
  q.resetTo(false, 0, 0);    // screen sleep or the end of a screen change
  CHECK(!q.next(x, y));
  CHECK(q.next(x, y) == false);
}

int main() {
  testCurrentCodeLosesTheEdges();
  testPairBetweenPasses();
  testTwoFastTapsStayTwo();
  testOnlyChangesAndMovesQueue();
  testMovesCoalesce();
  testEmptyQueueKeepsLastState();
  testOverflowDropsOldestAndCounts();
  testResetToLiveState();

  if (g_fail != 0) {
    printf("est517 touch queue: %d failure(s)\n", g_fail);
    return 1;
  }
  printf("est517 touch queue: ok\n");
  return 0;
}
