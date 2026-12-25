// SPDX-License-Identifier: MIT
// S556 round P2: the one answer to "is a password keyboard open right now?". Every [tap] line that
// prints a coordinate and the CardKB key-code line check this before logging: a tap coordinate plus
// the known keyboard layout would reveal the typed password in the USB log. Defined in main.cpp,
// which owns the Settings editor; the tabs read it for their own tap-away lines.
#pragma once

namespace om {

// True while ANY password keyboard is open: the Settings Wi-Fi passphrase editor, the RPTR
// Manage/Admin password sheet, or the Ping password sheet. False for every other keyboard (the
// RPTR console reuses WifiPassword's key table with secret off and is not a password).
bool tapLogMasked();

}  // namespace om
