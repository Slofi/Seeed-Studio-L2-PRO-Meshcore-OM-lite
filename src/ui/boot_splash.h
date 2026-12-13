// SPDX-License-Identifier: MIT
// S541 round T: the animated boot splash's drawing half (deep space mesh).
//
// The first frame is drawn as soon as the panel is up (right after boardBegin()), before the host
// serial wait and before the app's first screen, so the old blank second is gone. setup() calls
// tick() between its own steps, inside its app-owned loops and in the serial wait; after setup() the
// shell holds the splash until splash::done(holdStartMs) says the picture has had its time.
//
// The state and every rule live in splash_logic.h (plain C++, host-tested). This file only draws.
#pragma once

#include <stdint.h>

#include "ui/splash_logic.h"   // the pure rules, including releaseWaitDone (S4)

namespace om {
namespace ui {
namespace splash {

// Reset the scheduler and draw the first frame now. Must be called after boardBegin() and
// omFrameInit(); it uses the off-screen frame (the same omFrameBegin/End path as every screen), and
// falls back to drawing straight to the panel if the frame buffer could not be allocated.
void begin(uint32_t nowMs);

// Cheap once-per-pass call: polls the touch queue for a tap (the splash's one input), advances the
// traces, and draws at most one frame when >= 33 ms have passed. Never blocks.
void tick();

// True when the hold's rule says the picture has had its time: >= kMinAnimMs of HOLD and a trace
// arrived after that mark, or the kMaxHoldMs cap, or a tap/key. `holdStartMs` is when the shell
// entered the post-setup hold (never the first frame). The shell then draws the first screen.
bool done(uint32_t holdStartMs);

// Stop and log the one line: "[boot] splash N frames, worst W us, shown T ms, held H ms".
// Idempotent; called once by the shell after the hold loop and its release wait.
void finish(uint32_t holdStartMs);

// True while the splash owns the screen.
bool active();

// S4: true once a touch (not just a key) ended the splash, so the shell must wait for the release.
bool touchEnded();

}  // namespace splash
}  // namespace ui
}  // namespace om
