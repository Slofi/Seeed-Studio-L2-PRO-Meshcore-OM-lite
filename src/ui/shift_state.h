// SPDX-License-Identifier: MIT
// S541: ONE shift rule for every on-screen keyboard.
//
// Filip (2026-12-13): "On the keyboard 'shift' should work just for the first next key press for the
// CAPS, then return to normal, only stay in all caps when double tapped." Four editors used to keep
// their own bool (the chat composer, the Settings editor, the Nodes search, the RPTR editor), so they
// could drift. This struct is the whole rule, plain C++ (no Arduino, no LovyanGFX) and host-tested:
//
//   tap(now):   Off  -> Once
//               Once -> Lock when this tap is within kShiftDoubleTapMs of the previous tap, else Off
//               Lock -> Off
//   afterChar(): Once -> Off after a TYPED character is entered (Lock stays). Space, Del and Send
//                never call it, so "shift, space, A" still capitalises the A.
//   isUpper():   Once or Lock (the character entered is upper case); locked() separates Lock for the
//                key cap's "CAPS" look.
//
// A tap's time is the caller's monotonic millis(); the subtraction is unsigned, so the millis() wrap
// is handled by the arithmetic itself.
#pragma once

#include <stdint.h>

namespace om {
namespace ui {

constexpr uint32_t kShiftDoubleTapMs = 400;

enum class ShiftLevel : uint8_t { Off = 0, Once, Lock };

struct ShiftState {
  ShiftLevel level = ShiftLevel::Off;
  uint32_t lastTapMs = 0;
  bool lastTapValid = false;

  // Everything that reset shift before (opening the sheet, the 123/abc page switch, closing) calls
  // this, never a bare field write.
  void reset() {
    level = ShiftLevel::Off;
    lastTapValid = false;
  }

  void tap(uint32_t nowMs) {
    const bool doubleTap = lastTapValid && (uint32_t)(nowMs - lastTapMs) <= kShiftDoubleTapMs;
    lastTapMs = nowMs;
    lastTapValid = true;
    switch (level) {
      case ShiftLevel::Off:
        level = ShiftLevel::Once;
        break;
      case ShiftLevel::Once:
        level = doubleTap ? ShiftLevel::Lock : ShiftLevel::Off;
        break;
      case ShiftLevel::Lock:
        level = ShiftLevel::Off;
        break;
    }
  }

  // A letter, an accented letter, a digit or a symbol was entered. Once is spent; Lock stays.
  void afterChar() {
    if (level == ShiftLevel::Once) {
      level = ShiftLevel::Off;
      lastTapValid = false;
    }
  }

  bool isUpper() const { return level != ShiftLevel::Off; }
  bool locked() const { return level == ShiftLevel::Lock; }

  // The four editors' view structs and their old bool call sites read this: a ShiftState converts to
  // "is shift on at all", so a field that only needs the upper/lower answer stays a bool.
  operator bool() const { return isUpper(); }
};

}  // namespace ui
}  // namespace om
