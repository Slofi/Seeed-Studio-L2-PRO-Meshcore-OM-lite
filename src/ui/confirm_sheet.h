// SPDX-License-Identifier: MIT
// S542 X1: THE one confirmation pop-up for the whole app. This is the EST-422 Settings confirm
// sheet (ConfirmAsk + SettingsModalLayout + drawAsk) moved to a neutral home so Settings, Nodes and
// any later screen share ONE state machine, ONE geometry and ONE set of pixels.
//
// The state and the arithmetic are plain C++ (no Arduino, no LovyanGFX) so test/host proves them
// with the system g++; the drawing lives in confirm_sheet.cpp.
//
// Rules (Filip, 2026-12-14, and round W's R6):
//   * one centred box with a neutral kLine edge over a full-screen scrim;
//   * [Cancel] on the left (the default side, gold), the action verb on the right;
//   * the right key is the accent gold for a normal confirmation and the danger red
//     (kDangerBg / kDangerLine / kDangerInk) for a destructive one;
//   * tap rectangle == pressed rectangle for both keys (cancelTap / confirmTap);
//   * a tap outside the two keys is Cancel and is consumed on the PRESS;
//   * the question keeps the "Change X to Y?" / "Turn X on/off?" / delete-forget-remove shape.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "theme.h"

// The real declaration: LovyanGFX lives in the inline namespace `lgfx::v1`, so this merges with the
// library's own class instead of clashing with it, and this header stays usable on the host.
namespace lgfx {
inline namespace v1 {
class LovyanGFX;
}
}  // namespace lgfx

namespace om {
namespace ui {

// Every confirmed change in the app. ConfirmKind::None means "no question" (a harmless choice that
// applies at the touch). The Settings action -> kind table lives in ui/settings_actions.h.
enum class ConfirmKind : uint8_t {
  None = 0,
  Preset,            // radio region / preset, including the custom values
  TxPower,
  PathHash,
  NodeName,          // committed by the name editor's OK
  ChannelDelete,     // Chat page and Channel page
  WifiForget,        // one saved network
  RepeaterForget,    // the remembered repeater's password
  WifiSwitch,        // Settings > Wi-Fi on/off (danger when turning off)
  BtSwitch,          // Settings > Bluetooth on/off (danger when turning off)
  KeyboardSwitch,    // Settings > Keyboard (Grove) on/off (danger when turning off)
  Position,          // GPS, or a point picked on the map
  ClearMessages,     // a channel's card copy
  Toggle,            // any other Settings on/off row (arg = its SetAct id)
  ClearMarker,       // Settings > Map > Clear marker
  RemoveContact,     // Nodes long-press menu > Remove contact
  ResetPath,         // S542 X2: Nodes long-press menu > Reset path (gold: nothing is deleted)
  // S542 X2: RPTR's changes, all in THE same sheet (M2 is gone).
  RptrRestart,       // Restart repeater (danger)
  RptrRemoveRegion,  // a region's "x" key (danger)
  RptrSetClock,      // the clock jump confirmation (gold)
  RptrForgetPassword,  // the remembered repeater password (danger)
  RptrApply,         // Apply a draft page (gold)
  RptrApplyDanger,   // Apply Radio, or Repeat turned off (red)
  RptrPathHash,      // More > Path hash cycle (gold)
  // S546 round P: share the GPS position into the open chat. `value` is the whole question (built
  // by ui/share_pos.h); `on` carries the danger flag (false = gold for a DM or private channel,
  // true = red for a channel anyone can read).
  SharePosition,
  // S556: the Ping password field's empty entry clears the repeater's saved password.
  PingClearPassword,
};

// Destructive answers keep the red key; non-destructive confirmations use the gold one. Turning
// OFF a connectivity/safety feature (Wi-Fi, Bluetooth, the Grove keyboard) is destructive too.
constexpr bool confirmIsDangerous(ConfirmKind k, bool nextOn = true) {
  switch (k) {
    case ConfirmKind::ChannelDelete:
    case ConfirmKind::WifiForget:
    case ConfirmKind::RepeaterForget:
    case ConfirmKind::ClearMessages:
    case ConfirmKind::ClearMarker:
    case ConfirmKind::RemoveContact:
    case ConfirmKind::RptrRestart:
    case ConfirmKind::RptrRemoveRegion:
    case ConfirmKind::RptrForgetPassword:
    case ConfirmKind::RptrApplyDanger:
      return true;
    case ConfirmKind::WifiSwitch:
    case ConfirmKind::BtSwitch:
    case ConfirmKind::KeyboardSwitch:
      return !nextOn;
    // S546 round P: the share question's `on` flag IS its danger answer (ui/share_pos.h decides:
    // red for the Public channel / a '#' hashtag channel, gold for a DM and a private channel).
    case ConfirmKind::SharePosition:
      return nextOn;
    default:
      return false;
  }
}

// The right key always names the action, never a generic Apply for a destructive question.
constexpr const char* confirmVerbFor(ConfirmKind k, bool nextOn = true) {
  switch (k) {
    case ConfirmKind::ChannelDelete:  return "Delete";
    case ConfirmKind::WifiForget:     return "Forget";
    case ConfirmKind::RepeaterForget: return "Forget";
    case ConfirmKind::ClearMessages:  return "Clear";
    case ConfirmKind::ClearMarker:    return "Clear";
    case ConfirmKind::RemoveContact:  return "Remove";
    case ConfirmKind::ResetPath:      return "Reset";
    case ConfirmKind::RptrRestart:    return "Restart";
    case ConfirmKind::RptrRemoveRegion: return "Remove";
    case ConfirmKind::RptrSetClock:   return "Set clock";
    case ConfirmKind::RptrForgetPassword: return "Forget";
    case ConfirmKind::SharePosition:  return "Send";
    case ConfirmKind::PingClearPassword: return "Clear";
    case ConfirmKind::WifiSwitch:
    case ConfirmKind::BtSwitch:
    case ConfirmKind::KeyboardSwitch:
    case ConfirmKind::Toggle:
      return nextOn ? "Turn on" : "Turn off";
    default:
      return "Apply";
  }
}

// The question. `value` is the new value or the name quoted in full; `nextOn` is the requested
// state for an ON/OFF row. Turning off Wi-Fi/Bluetooth/keyboard adds ONE consequence sentence.
inline void confirmQuestionFor(ConfirmKind k, bool nextOn, const char* value, char* out, int cap) {
  if (out == nullptr || cap <= 0) return;
  const char* v = (value != nullptr && value[0]) ? value : "this";
  switch (k) {
    case ConfirmKind::Preset:
      snprintf(out, (size_t)cap, "Change region to %s? The radio restarts on the new preset.", v);
      break;
    case ConfirmKind::TxPower:     snprintf(out, (size_t)cap, "Change TX power to %s?", v); break;
    case ConfirmKind::PathHash:    snprintf(out, (size_t)cap, "Change path hash to %s?", v); break;
    case ConfirmKind::NodeName:    snprintf(out, (size_t)cap, "Change the node name to %s?", v); break;
    case ConfirmKind::ChannelDelete:
      snprintf(out, (size_t)cap, "Delete the channel %s and its messages?", v);
      break;
    case ConfirmKind::WifiForget:  snprintf(out, (size_t)cap, "Forget the Wi-Fi network %s?", v); break;
    case ConfirmKind::RepeaterForget:
      snprintf(out, (size_t)cap, "Forget the saved repeater %s?", v);
      break;
    case ConfirmKind::WifiSwitch:
      if (nextOn) snprintf(out, (size_t)cap, "Turn Wi-Fi on?");
      else snprintf(out, (size_t)cap, "Turn Wi-Fi off? Wi-Fi scans and network time stop.");
      break;
    case ConfirmKind::BtSwitch:
      if (nextOn) snprintf(out, (size_t)cap, "Turn Bluetooth on?");
      else
        snprintf(out, (size_t)cap,
                 "Turn Bluetooth off? The MeshCore phone app loses its link to this node.");
      break;
    case ConfirmKind::KeyboardSwitch:
      if (nextOn) snprintf(out, (size_t)cap, "Turn the keyboard on?");
      else
        snprintf(out, (size_t)cap,
                 "Turn the keyboard off? The Grove keyboard stops typing and its power turns off.");
      break;
    case ConfirmKind::Toggle:
      snprintf(out, (size_t)cap, "Turn %s %s?", v, nextOn ? "on" : "off");
      break;
    case ConfirmKind::Position:    snprintf(out, (size_t)cap, "Change the position to %s?", v); break;
    case ConfirmKind::ClearMessages:
      snprintf(out, (size_t)cap, "Clear all messages in %s? This cannot be undone.", v);
      break;
    case ConfirmKind::ClearMarker:
      snprintf(out, (size_t)cap, "Clear the map marker?");
      break;
    case ConfirmKind::RemoveContact:
      snprintf(out, (size_t)cap, "Remove contact %s?", v);
      break;
    case ConfirmKind::ResetPath:
      snprintf(out, (size_t)cap, "Reset the path to %s?", v);
      break;
    case ConfirmKind::RptrRestart:
      snprintf(out, (size_t)cap,
               "Restart %s? It will be unreachable for a few seconds.", v);
      break;
    case ConfirmKind::RptrRemoveRegion:
      snprintf(out, (size_t)cap, "Remove region %s? Floods will no longer repeat there.", v);
      break;
    case ConfirmKind::RptrSetClock:
      // The RPTR model's clockJumpText() owns the two local dates; its sentence is the question.
      snprintf(out, (size_t)cap, "%s", v);
      break;
    case ConfirmKind::RptrForgetPassword:
      snprintf(out, (size_t)cap, "Forget the saved password for %s?", v);
      break;
    case ConfirmKind::RptrApply:
    case ConfirmKind::RptrApplyDanger:
      // `value` is "<page> changes to <repeater>" (rptr::applyConfirmValue()).
      snprintf(out, (size_t)cap, "Apply %s?", v);
      break;
    case ConfirmKind::RptrPathHash:
      snprintf(out, (size_t)cap, "Change path hash to %s?", v);
      break;
    case ConfirmKind::SharePosition:
      // S546 round P: ui/share_pos.h's sharePosQuestion() already built the whole question (fresh or
      // with the fix's age) and the shell handed it in as `value`.
      snprintf(out, (size_t)cap, "%s", v);
      break;
    case ConfirmKind::PingClearPassword:
      snprintf(out, (size_t)cap, "Clear the saved password for %s? The Ping will try a blank guest login.", v);
      break;
    default:
      out[0] = 0;
      break;
  }
}

// ------------------------------------------------------------------------------------ the layout
// EST-382 / EST-422 geometry, unchanged: a 288 px wide box (screen - 24) 112 px high, the question
// inset 12 px, two 100 x 26 keys at the floor. EST-S517-size: the keys are DRAWN 26 px tall and
// their tap rectangles are kTapMin, centred and still inside the box.
struct ConfirmSheetLayout {
  Rect box;
  Rect text;
  Rect cancel;
  Rect cancelTap;    // the key's kTapMin finger target: tap rect == pressed rect
  Rect confirm;
  Rect confirmTap;
};

constexpr ConfirmSheetLayout confirmSheetLayoutFor(int16_t w, int16_t h) {
  ConfirmSheetLayout m;
  const int16_t boxW = w > 32 ? (int16_t)(w - 24) : w;
  const int16_t boxH = 112;
  m.box = Rect{(int16_t)((w - boxW) / 2), (int16_t)((h - boxH) / 2), boxW, boxH};
  m.text = Rect{(int16_t)(m.box.x + 12), (int16_t)(m.box.y + 10), (int16_t)(boxW - 24),
                (int16_t)(boxH - 58)};
  const int16_t bw = 100;
  const int16_t bh = 26;
  m.cancel = Rect{(int16_t)(m.box.x + 12), (int16_t)(m.box.bottom() - bh - 12), bw, bh};
  m.confirm = Rect{(int16_t)(m.box.right() - 12 - bw), (int16_t)(m.box.bottom() - bh - 12), bw, bh};
  m.cancelTap = tapRectAround(m.cancel, m.box);
  m.confirmTap = tapRectAround(m.confirm, m.box);
  return m;
}

enum class ConfirmSheetHit : uint8_t { None = 0, Cancel, Confirm, Outside };

constexpr ConfirmSheetHit confirmSheetHitAt(const ConfirmSheetLayout& m, int x, int y) {
  if (m.cancelTap.contains(x, y)) return ConfirmSheetHit::Cancel;
  if (m.confirmTap.contains(x, y)) return ConfirmSheetHit::Confirm;
  return ConfirmSheetHit::Outside;
}

// True when a new press at (x, y) lands outside both keys: the shell cancels on the PRESS and
// spends the whole gesture, so nothing behind the sheet is pressed, dragged or tapped.
constexpr bool confirmCancelOnPress(const ConfirmSheetLayout& m, int x, int y) {
  return confirmSheetHitAt(m, x, y) == ConfirmSheetHit::Outside;
}

// ------------------------------------------------------------------------------------ the state
// The sheet's whole state. One instance app-wide (the shell's g_ask).
struct ConfirmAsk {
  // S546 round P: raised 80 -> 96 so the longest share question (a 35-byte "DM: <name>" or a 31-byte
  // channel name plus "(fix 23 h 59 min old)") survives begin()'s bounded copy intact.
  static constexpr int kValueCap = 96;   // "Apply <page> changes to <repeater>" / clock / share question
  static constexpr int kTextCap = 160;

  bool open = false;
  ConfirmKind kind = ConfirmKind::None;
  int arg = 0;                    // payload: preset index, channel, SetAct id, ...
  bool on = false;                // requested state for an ON/OFF row
  char value[kValueCap] = "";     // the new value or the name the question quotes
  char text[kTextCap] = "";       // the question, wrapped by the shared wrapper when drawn

  // The sheet goes up: nothing is changed yet. A None kind is a caller bug and is refused.
  bool begin(ConfirmKind k, int a, const char* v, bool nextOn = false) {
    kind = k;
    arg = a;
    on = nextOn;
    open = (k != ConfirmKind::None);
    value[0] = 0;
    text[0] = 0;
    if (!open) return false;
    if (v != nullptr) {
      // Bounded copy (not snprintf): a caller's longer string truncates here without a
      // format-truncation warning in every host test that includes this header.
      size_t n = strlen(v);
      if (n >= sizeof(value)) n = sizeof(value) - 1;
      memcpy(value, v, n);
      value[n] = 0;
    }
    confirmQuestionFor(k, on, value, text, (int)sizeof(text));
    return true;
  }

  // A tap on the sheet. Cancel and Outside (the scrim, the default side) answer None and change
  // nothing; Confirm answers the kind the shell must apply now. Either way the sheet closes.
  ConfirmKind answer(ConfirmSheetHit hit) {
    if (!open) return ConfirmKind::None;
    const ConfirmKind k = (hit == ConfirmSheetHit::Confirm) ? kind : ConfirmKind::None;
    open = false;
    kind = ConfirmKind::None;
    return k;
  }

  void close() {
    open = false;
    kind = ConfirmKind::None;
  }
};

// The whole flow: one tap on the sheet. Returns true when a change was applied.
using ConfirmApplyFn = void (*)(void* ctx, ConfirmKind kind, int arg, bool on, const char* value);

inline bool confirmTap(ConfirmAsk& a, ConfirmSheetHit hit, ConfirmApplyFn apply, void* ctx) {
  const ConfirmKind k = a.answer(hit);
  if (k == ConfirmKind::None) return false;
  if (apply != nullptr) apply(ctx, k, a.arg, a.on, a.value);
  return true;
}

// Draw the sheet into the finished frame: full-screen scrim, centred box with a neutral kLine
// edge, wrapped question, Cancel on the left (gold) and `verb` on the right (gold, or danger red
// when `danger`). The caller has already drawn the screen behind it; the pressed tint and the
// toast are drawn after this, on top.
void drawConfirmSheet(lgfx::LovyanGFX* d, const char* text, const char* verb, bool danger);

}  // namespace ui
}  // namespace om
