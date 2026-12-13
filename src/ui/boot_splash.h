// SPDX-License-Identifier: MIT
// S541 round R: the animated boot splash's drawing half.
//
// The first frame is drawn as soon as the panel is up (right after boardBegin()), before the host
// serial wait and before the app's first screen, so the old blank second is gone. setup() calls
// tick() between its own steps and inside the serial wait; after setup() the shell holds the splash
// until splash::done() says the picture has had its time.
//
// The state and every rule live in splash_logic.h (plain C++, host-tested). This file only draws.
#pragma once

#include <stdint.h>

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

// True when the splash has finished its rule (>= 1800 ms and a trace arrived after that, or the
// 3000 ms cap, or a tap/key). The shell then draws the normal first screen.
bool done();

// Stop and log the one line: "[boot] splash N frames, worst W us, shown T ms". Idempotent; called
// once by the shell after the hold loop.
void finish();

// True while the splash owns the screen.
bool active();

}  // namespace splash
}  // namespace ui
}  // namespace om
