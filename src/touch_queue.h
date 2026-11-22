// SPDX-License-Identifier: MIT
// EST-S517-touch: the touch sampler's queue and its "one queued state per loop pass" rule.
//
// The main loop used to read the GT911 once per pass. After a key the redraw blocks that pass for
// up to 150 ms (the firmware's own "[press] latency worst=150 ms" line), so a tap shorter than the
// window was never seen at all, and a lift inside it merged two presses into one. The panel has no
// event history and its INT pin is not wired, so the only fix is to sample faster than the loop:
// board.cpp's sampler task pushes every state CHANGE here and omTouch() pops one entry per call.
// A down/up pair that happened between two loop passes is then delivered as two passes, and every
// existing rule (tap_rule.h, the long press, the accent hold, TouchGate, OverlayDismiss, press
// feedback) works unchanged because it still sees one state per pass.
//
// Plain C++ (no Arduino), so test/host drives the exact ring and delivery rule with system g++.
#pragma once

#include <stdint.h>

namespace om {

struct TouchEvent {
  bool down;
  uint16_t x;
  uint16_t y;
  uint32_t ms;
  bool move = false;   // a down->down position change, not an edge (see replaceNewestMove)
};

// Fixed-capacity oldest-first ring. The producer is the sampler task; the consumer is the loop.
// board.cpp serialises push()/pop() with one short critical section because drop-oldest makes the
// producer advance tail_ too. The arithmetic stays plain so the host test drives it exactly.
class TouchRing {
 public:
  static constexpr int kCapacity = 32;

  void reset() {
    head_ = 0;
    tail_ = 0;
    overflows_ = 0;
    maxDepth_ = 0;
  }

  void push(const TouchEvent& e) {
    if (depth() >= kCapacity) {
      ++overflows_;   // the oldest entry is the one that goes
      ++tail_;
    }
    slots_[head_ % kCapacity] = e;
    ++head_;
    const int d = depth();
    if (d > maxDepth_) maxDepth_ = d;
  }

  // A slide produces a move every sample, but the loop only needs the newest position: delivered one
  // per pass, a backlog of moves made a scroll or a map pan trail the finger after a slow redraw, and
  // a long drag filled the ring until drop-oldest threw away the press edge itself (Claude's review,
  // S517). So a move overwrites a move still waiting at the head; presses and releases are edges and
  // are never overwritten, so their order and their points stay exact.
  bool replaceNewestMove(const TouchEvent& e) {
    if (depth() == 0) return false;
    TouchEvent& last = slots_[(head_ - 1) % kCapacity];
    if (!last.move) return false;
    last = e;
    return true;
  }

  bool pop(TouchEvent& out) {
    if (depth() == 0) return false;
    out = slots_[tail_ % kCapacity];
    ++tail_;
    return true;
  }

  int depth() const { return (int)(head_ - tail_); }
  uint32_t overflows() const { return overflows_; }
  int maxDepth() const { return maxDepth_; }

 private:
  TouchEvent slots_[kCapacity] = {};
  uint32_t head_ = 0;
  uint32_t tail_ = 0;
  uint32_t overflows_ = 0;
  int maxDepth_ = 0;
};

struct TouchStats {
  uint32_t samples;
  int maxDepth;
  uint32_t overflows;
};

// The sampler's state machine and the loop's one-state-per-call reader.
class TouchQueue {
 public:
  // One GT911 sample. A change of down/up is queued, and so is a down->down move whose x or y
  // changed. A stationary finger is not queued again: when the queue is empty next() keeps returning
  // the last state, exactly as the old getTouch() repeated a held press every pass.
  void sample(bool down, uint16_t x, uint16_t y, uint32_t ms) {
    ++samples_;
    if (!haveLive_) {
      // The first sample of a flight: a finger already down is a real press, not a move.
      if (down) queue(down, x, y, ms);
    } else if (down != liveDown_) {
      // A release keeps the last down point: getTouch() writes no coordinate when nothing is
      // touched, and the tap rule compares the release with the last real point.
      queue(down, down ? x : liveX_, down ? y : liveY_, ms);
    } else if (down && (x != liveX_ || y != liveY_)) {
      queue(down, x, y, ms, true);
    }
    if (down) {
      liveX_ = x;
      liveY_ = y;
    }
    liveDown_ = down;
    haveLive_ = true;
  }

  // The loop's call: the oldest queued state, or the last delivered state when the queue is empty.
  bool next(uint16_t& x, uint16_t& y) {
    TouchEvent e;
    if (ring_.pop(e)) {
      lastDown_ = e.down;
      lastX_ = e.x;
      lastY_ = e.y;
    }
    x = lastX_;
    y = lastY_;
    return lastDown_;
  }

  // Drop everything and start from this live state (screen sleep/wake, or the end of a screen
  // change that deliberately owns the touch). The last real point is kept on a release.
  void resetTo(bool down, uint16_t x, uint16_t y) {
    ring_.reset();
    haveLive_ = true;
    liveDown_ = down;
    lastDown_ = down;
    if (down) {
      liveX_ = x;
      liveY_ = y;
      lastX_ = x;
      lastY_ = y;
    }
    samples_ = 0;
    statsMaxDepth_ = 0;
    statsOverflows_ = 0;
  }

  // Per-window counters for the once-a-minute log line (the sampler task itself prints nothing).
  TouchStats takeStats() {
    TouchStats out{samples_, statsMaxDepth_, statsOverflows_};
    samples_ = 0;
    statsMaxDepth_ = 0;
    statsOverflows_ = 0;
    return out;
  }

  int depth() const { return ring_.depth(); }
  uint32_t overflows() const { return ring_.overflows(); }
  int maxDepth() const { return ring_.maxDepth(); }

 private:
  void queue(bool down, uint16_t x, uint16_t y, uint32_t ms, bool move = false) {
    const uint32_t before = ring_.overflows();
    TouchEvent e{down, x, y, ms, move};
    if (move && ring_.replaceNewestMove(e)) return;
    ring_.push(e);
    statsOverflows_ += ring_.overflows() - before;
    if (ring_.depth() > statsMaxDepth_) statsMaxDepth_ = ring_.depth();
  }

  TouchRing ring_;
  bool haveLive_ = false;
  bool liveDown_ = false;
  uint16_t liveX_ = 0;
  uint16_t liveY_ = 0;
  bool lastDown_ = false;
  uint16_t lastX_ = 0;
  uint16_t lastY_ = 0;
  uint32_t samples_ = 0;
  int statsMaxDepth_ = 0;
  uint32_t statsOverflows_ = 0;
};

}  // namespace om
