// SPDX-License-Identifier: MIT
// S556: drawing the repeater Ping result sheet and its shared RPTR password keyboard (pixels only;
// the geometry and text live in ui/ping_layout.h and rptr_ping.h). Kept in its own file so the
// Nodes screen keeps its one list scroll-indicator call, and the sheet draws through the same
// off-screen frame the Nodes screen opened.
#pragma once

#include <LovyanGFX.hpp>

#include "ui/screen_nodes.h"

namespace om {
namespace ui {

void drawPingSheet(lgfx::LovyanGFX* d, const NodesView& view);
void drawPingPwSheet(lgfx::LovyanGFX* d, const NodesView& view);

}  // namespace ui
}  // namespace om
