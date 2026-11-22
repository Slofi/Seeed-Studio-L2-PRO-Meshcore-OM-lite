// SPDX-License-Identifier: MIT
// Per-channel flood scope, what MeshCore calls a Region / scope (S509).
//
// What it is
// ----------
// A MeshCore flood can carry a "transport scope": the packet's route type becomes
// ROUTE_TYPE_TRANSPORT_FLOOD and two 16-bit transport codes sit between the header and the path.
// A repeater keeps a map of named regions; for a hashtag region "#si" the region key is
// sha256("#si")'s first 16 bytes (RegionMap::getTransportKeysFor -> TransportKeyStore::getAutoKeyFor),
// and the code on the wire is HMAC-SHA256(key, payload type + payload)'s first 2 bytes
// (TransportKey::calcTransportCode). A repeater only forwards a scoped flood when code[0] matches a
// region it carries, so the channel's messages stay inside that region instead of crossing the whole
// mesh. The name is public (a #tag), so every node derives the same key with nothing exchanged.
//
// What a companion node can do with it (MeshCore 1.18)
// ---------------------------------------------------
// ONE device-global scope slot: CMD_SET_FLOOD_SCOPE_KEY sets a transient override (send_scope) and
// send_unscoped forces unscoped; the persistent default is _prefs.default_scope_name/key. Per-channel
// scope is not modelled upstream (`// TODO: have per-channel send_scope`, MyMesh.cpp), so the table
// here is ours: one stored value per channel, keyed by the channel HASH like the mute flag so a
// phone-side reorder cannot move it, applied by the send path in mesh_link.cpp.
//
// The model is OverMesh's (S470, Settings > MC Flood Scope), the app Filip already knows:
//   Default  -> follow the node's own default scope; unscoped when the node has none
//   No scope -> send unscoped even when the node has a default
//   Region   -> send scoped to that #tag region
// The stored sentinel for "No scope" is OverMesh's own "!none", so the two tools agree if a channel
// list is ever exported between them.
//
// Plain C++, no Arduino, no LovyanGFX, no MeshCore: test/host proves it with the system g++.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../rptr_model.h"   // regionNameChar(): MeshCore's one region-name rule, already host-tested

namespace om {
namespace ui {

// The stored value that means "No scope". OverMesh's MC_SCOPE_NONE carries the same text (S470).
constexpr const char* kScopeNone = "!none";
// RegionEntry::name[31], so 30 characters plus the terminator (om::rptr::kRegionNameMax).
constexpr int kScopeNameMax = om::rptr::kRegionNameMax;

enum class ScopeMode : uint8_t { Default = 0, None, Region };

// A stored value maps to exactly one mode: empty = Default (the channel was never set),
// the sentinel = No scope, anything else = that region.
// A hand-written compare because strcmp is not constexpr: the mode check must be usable in a
// constexpr context (the host test pins it there).
constexpr bool scopeIsNone(const char* stored) {
  if (stored == nullptr) return false;
  const char* none = kScopeNone;
  int i = 0;
  for (; none[i] != 0; ++i) {
    if (stored[i] != none[i]) return false;
  }
  return stored[i] == 0;
}

constexpr ScopeMode scopeModeFor(const char* stored) {
  if (stored == nullptr || stored[0] == 0) return ScopeMode::Default;
  if (scopeIsNone(stored)) return ScopeMode::None;
  return ScopeMode::Region;
}

// The canonical stored form of a typed name, or -1 when it is not a region name.
//   * a leading '#' is dropped: MeshCore's findByName skips it and getTransportKeysFor hashes
//     '#name', so "#si" and "si" are the same region and must not become two;
//   * the rest must pass MeshCore's own character rule (om::rptr::regionNameChar), 1..30 characters;
//   * a leading '$' is refused: that is a PRIVATE region, whose key is loaded from the node's
//     keystore and cannot be derived from the name (and MeshCore 1.18's store has no persistence for
//     it at all), so a '$' scope here would silently send unscoped.
int scopeNameCanonical(const char* typed, char* out, int cap);

// What one send resolves to. `region` is the #tag name the flood is scoped to, "" = unscoped.
// `inheritsDefault` says the name came from the node's default scope, not from the channel: the
// node default's key is stored beside its name (NodePrefs::default_scope_key) and is used as it is,
// because a private default's key cannot be re-derived from the name.
struct ScopePlan {
  ScopeMode mode = ScopeMode::Default;
  char region[kScopeNameMax + 1] = "";
  bool inheritsDefault = false;
};

// Resolution order, OverMesh's: channel setting -> node default -> unscoped.
ScopePlan scopePlanFor(const char* stored, const char* nodeDefault);

// The Channel page's row value, and the choice page's: the SETTING, not the resolution, so the row
// never pretends "Default" is a region of its own. "default" / "none" / "#si".
void scopeSettingText(const char* stored, char* out, int cap);

// What "Default" resolves to right now: "#si", or "unscoped" when the node has no default.
void scopeDefaultText(const char* nodeDefault, char* out, int cap);

// A region name as the screens show it: "#si".
void scopeRegionText(const char* region, char* out, int cap);

}  // namespace ui
}  // namespace om
