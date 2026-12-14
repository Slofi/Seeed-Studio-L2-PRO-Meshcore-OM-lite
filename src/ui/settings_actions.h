// SPDX-License-Identifier: MIT
// EST-422 / S542 X1: the Settings action ids and the ONE list that says which of them ask before
// they change. The shared confirm sheet itself (ConfirmKind, ConfirmAsk, the geometry and the
// drawing) moved to the neutral ui/confirm_sheet.h so every screen can use it.
//
// The little switches used to change at the touch (EST-422); S542 X1 made EVERY Settings ON/OFF
// Toggle row ask in the one popup: Wi-Fi, Bluetooth, the Grove keyboard, screen auto-off, share
// position, the channel's Enabled/Sound, auto-login, master/touch/welcome sound and do-not-disturb.
// The two steppers (volume, brightness) and the harmless one-of-N check rows still apply at once.
//
// Two changes have no row id of their own: the node name changes when the name editor's OK is
// committed, and the Position mode changes on the GPS choice or on the map picker's Save. They name
// their ConfirmKind at that point instead of through the table.
#pragma once

#include <stdint.h>

#include "confirm_sheet.h"
#include "settings_layout.h"

// The shell's settings action ids, unchanged from EST-347 (they used to be a private enum in
// main.cpp). SetAct moved here so one table can say which of them ask first, and so the host test
// asks exactly the ids the shell switches on. File scope, like before, so main.cpp's switch reads
// A_Preset and friends without a namespace change.
enum SetAct : uint16_t {
  A_None = 0,
  A_Preset, A_TxPower, A_Hash, A_Node, A_NodeName, A_Channels, A_Wifi, A_WifiToggle, A_WifiScan, A_WifiSaved, A_Bt, A_BtToggle, A_BtNewPin, A_Sound,
  A_Brightness, A_Time, A_AdvertPos,
  // EST-412: the Grove keyboard switch (default OFF).
  A_GroveKeyboard,
  // EST-405: the screen auto-off switch and the row that opens its five time choices.
  A_IdleAutoOff, A_IdleTime,
  // EST-392: ONE position source control (the General page's `Position` row); it opens the small
  // GPS / Fixed choice.
  A_PosSource,
  A_Apply, A_Cancel,
  A_MapRecentre, A_MapClear, A_RptrForget, A_RptrAuto,
  // EST-414: Settings > RPTR > "Open repeater" jumps to the open session's page on the RPTR tab.
  A_RptrOpen,
  A_ChatPick, A_ChatOpen, A_ChatEnabled, A_ChatSound, A_ChatRename, A_ChatDelete,
  A_ChatMsgSound, A_ChatDmSound, A_ChatMenSound,
  A_SoundMaster, A_SoundVolume, A_SoundBoot, A_SoundMsg, A_SoundDm, A_SoundMen, A_SoundSent,
  A_SoundError, A_SoundNew, A_SoundBatt,
  A_SoundTouch, A_SoundClick, A_SoundDnd, A_SoundWelcome, A_SoundPickUse,
  A_ChanAdd, A_ChanRename, A_ChanEnabled, A_ChanSound, A_ChanClear, A_ChanDelete,
  // S509: the per-channel Region / scope. Three rows on the choice page, and the Region row IS the
  // typed field (it opens the keyboard); all of them belong to the channel that opened the page.
  A_ChanScope, A_ScopeDefault, A_ScopeNone, A_ScopeRegion,
  A_AddCreate, A_AddPrivate, A_AddPublic, A_AddHashtag,
  A_TimeManual, A_TimeApply,
  A_CustomOpen, A_CustomFreq, A_CustomBw, A_CustomSf, A_CustomCr, A_CustomApply,
  A_PresetBase = 100,      // 100..103 the four presets
  A_HashBase = 120,        // 120..122 = 1B / 2B / 3B
  A_PickBase = 140,        // 140.. the shared sound library, then Off
  A_ChanBase = 200,        // 200..207 one row per channel
  A_TimeFieldBase = 220,   // 220..224 year / month / day / hour / minute
  A_WifiNetBase = 240,     // 240..247 the scan rows on the Wi-Fi page (strongest first)
  A_WifiForgetBase = 250,  // 250..254 the saved rows on the Saved networks page
  A_IdleTimeBase = 260,    // 260..264 the five screen auto-off times, in kIdleTimes order
};

namespace om {
namespace ui {

// Every Settings ON/OFF Toggle row, with the ConfirmKind it raises and the name its question uses.
// The three connectivity/safety switches turn danger red when they are turned OFF; the rest use
// the accent gold in both directions. One table, so the drawing, the handler and the host test
// cannot disagree about which rows ask.
struct SettingsToggleInfo {
  uint16_t id;
  ConfirmKind kind;      // WifiSwitch / BtSwitch / KeyboardSwitch / Toggle
  const char* name;      // quoted in "Turn <name> on/off?"
  bool dangerOff;        // turning it OFF is destructive (connectivity / safety)
};

inline constexpr SettingsToggleInfo kSettingsToggles[] = {
    {A_WifiToggle, ConfirmKind::WifiSwitch, "Wi-Fi", true},
    {A_BtToggle, ConfirmKind::BtSwitch, "Bluetooth", true},
    {A_GroveKeyboard, ConfirmKind::KeyboardSwitch, "the keyboard", true},
    {A_IdleAutoOff, ConfirmKind::Toggle, "screen auto-off", false},
    {A_AdvertPos, ConfirmKind::Toggle, "share position", false},
    {A_ChatEnabled, ConfirmKind::Toggle, "the channel", false},
    {A_ChatSound, ConfirmKind::Toggle, "channel sound", false},
    {A_ChanEnabled, ConfirmKind::Toggle, "the channel", false},
    {A_ChanSound, ConfirmKind::Toggle, "channel sound", false},
    {A_RptrAuto, ConfirmKind::Toggle, "auto-login", false},
    {A_SoundMaster, ConfirmKind::Toggle, "master sound", false},
    {A_SoundTouch, ConfirmKind::Toggle, "touch sound", false},
    {A_SoundDnd, ConfirmKind::Toggle, "do not disturb", false},
    {A_SoundWelcome, ConfirmKind::Toggle, "welcome sound", false},
};

constexpr const SettingsToggleInfo* settingsToggleFor(uint16_t id) {
  for (const SettingsToggleInfo& t : kSettingsToggles) {
    if (t.id == id) return &t;
  }
  return nullptr;
}

// The one list. A row whose id answers None changes the moment it is touched.
constexpr ConfirmKind confirmKindForAction(uint16_t id) {
  if (const SettingsToggleInfo* t = settingsToggleFor(id)) return t->kind;
  switch (id) {
    case A_TxPower:       return ConfirmKind::TxPower;
    case A_ChatDelete:    return ConfirmKind::ChannelDelete;
    case A_ChanDelete:    return ConfirmKind::ChannelDelete;
    case A_RptrForget:    return ConfirmKind::RepeaterForget;
    case A_ChanClear:     return ConfirmKind::ClearMessages;
    case A_MapClear:      return ConfirmKind::ClearMarker;
    // The presets: the four rows and the custom page's Apply (both are a region change).
    case A_CustomApply:   return ConfirmKind::Preset;
    default: break;
  }
  if (id >= A_PresetBase && id < A_PresetBase + 4) return ConfirmKind::Preset;
  if (id >= A_HashBase && id < A_HashBase + 3) return ConfirmKind::PathHash;
  if (id >= A_WifiForgetBase && id < A_WifiForgetBase + 5) return ConfirmKind::WifiForget;
  return ConfirmKind::None;
}

// The harmless rows and the pages that change at the touch (the host test names them).
constexpr bool settingChangesAtOnce(uint16_t id) { return confirmKindForAction(id) == ConfirmKind::None; }

}  // namespace ui
}  // namespace om
