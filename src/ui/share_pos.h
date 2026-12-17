// SPDX-License-Identifier: MIT
// S546 round P: share the GPS receiver's own position into the open chat.
//
// Plain C++ (no Arduino, no LovyanGFX) so test/host proves every rule with the system g++:
//   * which point may be shared: the GPS receiver's point ONLY (never the Fixed point / posOwn()).
//     Fresh -> send as is; Old (the fix expired but this boot had one and its point is valid) ->
//     allowed with the age in the question and in the text; None -> nothing is sent or asked.
//   * the age wording ("45 s", "6 min", "2 h 5 min", "1 d"), wrap-safe in uint32 milliseconds.
//   * the message text (S546 round P2): the leading pin emoji, then an OpenStreetMap link and a
//     `geo:` link (full OM opens that one on its own map), one space between the pin, the links and
//     the age note. Both links carry the same two coordinates formatted by sharePosCoordText
//     (5 decimals rounded, '-' for S/W, no padding) - four identical coordinate copies in all.
//   * the confirmation question, both forms.
//   * the danger colour: a channel anyone can read (the Public PSK, or a '#' hashtag channel) is
//     red; a DM and a private channel are gold. The Public channel is found by its PSK, never by
//     its name.
//   * the byte budget for a DM and for a channel with our own name and no reply mention.
//
// Rule 9: nothing in this header logs anything, and no coordinate ever reaches a log line.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mesh_text.h"
#include "position_source.h"   // posCoordsValid
#include "ui/compose_text.h"   // composeAllowance (the channel text budget)

namespace om {
namespace ui {

// U+1F4CD ROUND PUSHPIN, the one non-ASCII character in the shared text (4 UTF-8 bytes).
constexpr const char* kSharePosPin = "\xF0\x9F\x93\x8D";

// S546 round P2: the link pieces, named so the OM side can be checked against them.
// The OSM link (verified in openstreetmap-website osm.js.erb: mlat+mlon put the marker and centre,
// zoom is honoured, default 12; osm.org 301-redirects to www.openstreetmap.org keeping the query).
// The geo: URI is what full OM opens on its own map.
constexpr const char* kSharePosOsmPrefix = "https://osm.org/?mlat=";
constexpr const char* kSharePosOsmMlon = "&mlon=";
constexpr const char* kSharePosOsmZoom = "&zoom=17";
constexpr const char* kSharePosGeoPrefix = "geo:";

enum class SharePosState : uint8_t {
  None = 0,   // never had a fix this boot, or the point is invalid
  Fresh,      // gps.valid: the live receiver point
  Old,        // !valid but this boot had a fix and its last point is usable
};

struct SharePosDecision {
  SharePosState state = SharePosState::None;
  double lat = 0.0;
  double lon = 0.0;
  uint32_t ageMs = 0;   // Old only: now - lastFixMs (wrap-safe)
};

// The three states, decided from the GPS receiver's own fields (g_gps), never posOwn():
//   a) gpsValid -> Fresh;
//   b) !gpsValid but lastFixMs != 0 and the point passes posCoordsValid -> Old;
//   c) otherwise None.
inline SharePosDecision sharePosDecide(bool gpsValid, double lat, double lon, uint32_t lastFixMs,
                                       uint32_t nowMs) {
  SharePosDecision d;
  if (!posCoordsValid(lat, lon)) return d;   // c: the point is invalid
  if (gpsValid) {
    d.state = SharePosState::Fresh;
    d.lat = lat;
    d.lon = lon;
    return d;
  }
  if (lastFixMs == 0u) return d;             // c: never had a fix this boot
  d.state = SharePosState::Old;
  d.lat = lat;
  d.lon = lon;
  d.ageMs = (uint32_t)(nowMs - lastFixMs);   // wrap-safe uint32 subtraction
  return d;
}

// The age as the question and the message write it: "45 s", "6 min", "2 h 5 min", "1 d".
// (ui/age.* is the timestamp/age fallback for chat lines: it writes "now", "5m", "3h", "12d",
// "30d+", so this ticket's wording is its own formatter here.)
inline void sharePosAgeText(uint32_t ageMs, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  const uint32_t sec = ageMs / 1000u;
  if (sec < 60u) {
    snprintf(out, cap, "%lu s", (unsigned long)sec);
  } else if (sec < 3600u) {
    snprintf(out, cap, "%lu min", (unsigned long)(sec / 60u));
  } else if (sec < 86400u) {
    const unsigned long h = (unsigned long)(sec / 3600u);
    const unsigned long m = (unsigned long)((sec % 3600u) / 60u);
    if (m == 0u) snprintf(out, cap, "%lu h", h);
    else snprintf(out, cap, "%lu h %lu min", h, m);
  } else {
    snprintf(out, cap, "%lu d", (unsigned long)(sec / 86400u));
  }
}

// One coordinate: 5 decimals, rounded to nearest (not truncated), '-' for a negative value (S/W),
// no '+' and no padding. Built from a scaled integer so a half-way value rounds up as asked
// (46.042015 -> 46.04202) and no float format ever reaches a log or a format string.
inline void sharePosCoordText(double v, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  const bool neg = v < 0.0;
  const double a = neg ? -v : v;
  const unsigned long scaled = (unsigned long)(a * 100000.0 + 0.5);
  const unsigned long whole = scaled / 100000UL;
  const unsigned long frac = scaled % 100000UL;
  if (neg) snprintf(out, cap, "-%lu.%05lu", whole, frac);
  else snprintf(out, cap, "%lu.%05lu", whole, frac);
}

// The text that goes on the air (one space between every piece, no trailing space):
//   fresh: "<pin> <OSM link> <geo link>"
//   old:   "<pin> <OSM link> <geo link> (fix <age> old)"
// e.g. "📍 https://osm.org/?mlat=46.04201&mlon=14.50451&zoom=17 geo:46.04201,14.50451"
// Empty when the state is None. Returns snprintf's would-be length (callers can detect truncation
// by comparing the return to cap), 0 when empty.
inline int sharePosText(const SharePosDecision& d, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  out[0] = 0;
  if (d.state == SharePosState::None) return 0;
  char lat[24];
  char lon[24];
  sharePosCoordText(d.lat, lat, sizeof(lat));
  sharePosCoordText(d.lon, lon, sizeof(lon));
  int n = 0;
  if (d.state == SharePosState::Old) {
    char age[24];
    sharePosAgeText(d.ageMs, age, sizeof(age));
    n = snprintf(out, cap, "%s %s%s%s%s%s %s%s,%s (fix %s old)",
                 kSharePosPin, kSharePosOsmPrefix, lat, kSharePosOsmMlon, lon, kSharePosOsmZoom,
                 kSharePosGeoPrefix, lat, lon, age);
  } else {
    n = snprintf(out, cap, "%s %s%s%s%s%s %s%s,%s",
                 kSharePosPin, kSharePosOsmPrefix, lat, kSharePosOsmMlon, lon, kSharePosOsmZoom,
                 kSharePosGeoPrefix, lat, lon);
  }
  return n < 0 ? 0 : n;
}

// The confirmation question. `chatName` is the open chat's name as the Chat header shows it (the
// channel's name, or "DM: <partner>" for a direct message).
inline void sharePosQuestion(char* out, size_t cap, const char* chatName, bool old,
                             const char* ageText) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  const char* name = (chatName != nullptr && chatName[0] != 0) ? chatName : "this chat";
  if (old && ageText != nullptr && ageText[0] != 0) {
    snprintf(out, cap, "Send your GPS position (fix %s old) to %s?", ageText, name);
  } else {
    snprintf(out, cap, "Send your GPS position to %s?", name);
  }
}

// The same question from a decision, formatting the age itself.
inline void sharePosQuestionFor(const SharePosDecision& d, const char* chatName, char* out,
                                size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  if (d.state == SharePosState::None) return;
  if (d.state == SharePosState::Old) {
    char age[24];
    sharePosAgeText(d.ageMs, age, sizeof(age));
    sharePosQuestion(out, cap, chatName, true, age);
  } else {
    sharePosQuestion(out, cap, chatName, false, "");
  }
}

// The danger rule: red when the open chat is a channel ANYONE can read:
//   * the Public channel, identified by its PSK == the well-known public key (never by its name),
//   * or a hashtag channel (its name starts with '#').
// A DM and a private channel are gold.
constexpr int kSharePosSecretBytes = 16;

inline bool sharePosIsPublicChannel(const uint8_t* secret, const uint8_t* publicPsk) {
  return secret != nullptr && publicPsk != nullptr &&
         memcmp(secret, publicPsk, (size_t)kSharePosSecretBytes) == 0;
}

inline bool sharePosDanger(bool isDm, const char* channelName, const uint8_t* secret,
                           const uint8_t* publicPsk) {
  if (isDm) return false;
  if (sharePosIsPublicChannel(secret, publicPsk)) return true;
  return channelName != nullptr && channelName[0] == '#';
}

// The byte budget the text must fit: a DM frame is kMeshDmTextMax; a channel text is the composer's
// composeAllowance with our own name and NO reply mention.
inline int sharePosBudget(bool dm, const char* ownName) {
  if (dm) return kMeshDmTextMax;
  return composeAllowance(false, nullptr,
                          ownName != nullptr && ownName[0] != 0 ? ownName : kMeshOwnName);
}

inline bool sharePosFits(const char* text, bool dm, const char* ownName) {
  if (text == nullptr) return false;
  return (int)strlen(text) <= sharePosBudget(dm, ownName);
}

// What the shared send path answered (the shell and the USB `sharepos` command agree on it).
enum class SharePosResult : uint8_t { Sent = 0, Failed, NoFix };

}  // namespace ui
}  // namespace om
