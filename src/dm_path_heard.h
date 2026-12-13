// SPDX-License-Identifier: MIT
// S541 round D: the DIRECT text-message copies this radio actually heard.
//
// MeshCore consumes a direct packet's path hop by hop: every repeater removes itself before it
// forwards, so the copy DELIVERED to us normally carries path_len with zero hops. But the radio
// often also hears an earlier copy of the SAME packet (the sender's own transmission still listing
// the repeaters, or a forward from a repeater further out). A direct packet's payload is
// byte-identical across those copies; only the header's path length and the path bytes differ. The
// longest path heard is the hops that were still ahead when that copy was sent, in travel order.
//
// This header is the pure half: the raw-frame parser (header / optional transport codes / encoded
// path_len / path / payload), the payload key that ties the copies of one packet together, and a
// small overwrite-oldest ring with "longest path for this key inside N ms". No Arduino and no
// LovyanGFX, so test/host drives it with real byte layouts.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace om {
namespace heard {

constexpr int kDirectRing = 16;              // recent copies kept (overwrite oldest)
constexpr int kDirectPathMax = 64;           // MeshCore's MAX_PATH_SIZE
constexpr uint32_t kDirectAdoptWindowMs = 10000;   // D2: a delivered DM looks back 10 s
constexpr uint32_t kDirectLateWindowMs = 5000;     // D2: a copy this soon AFTER delivery may update

// MeshCore's header fields (Packet.h): route in bits 0..1, payload type in bits 2..5.
constexpr uint8_t kRouteDirect = 0x02;
constexpr uint8_t kRouteTransportDirect = 0x03;
constexpr uint8_t kPayloadTxtMsg = 0x02;

// One raw DIRECT TXT frame, decoded. `path` is the encoded path exactly as that copy carried it.
struct DirectTxtCopy {
  bool valid = false;
  uint8_t header = 0;
  uint8_t route = 0;            // kRouteDirect or kRouteTransportDirect
  uint8_t pathHashSize = 0;     // 1..3 bytes per hop
  uint8_t pathCount = 0;        // 0 = that copy carried no hops
  int payloadOffset = -1;       // where the payload starts in the raw frame
  int payloadLen = 0;           // whole payload; identical across the copies of one packet
  uint8_t path[kDirectPathMax] = {};
};

// Parse one raw MeshCore frame. True only for PAYLOAD_TYPE_TXT_MSG on a DIRECT route, with or
// without transport codes. A malformed frame (short, bad path encoding, empty payload) is false.
bool parseDirectTxt(const uint8_t* raw, int len, DirectTxtCopy* out);

// FNV-1a 32 over the payload bytes, plus the payload length. The length is part of the key so a
// truncated copy can never match a longer one by a hash coincidence.
struct Key {
  uint32_t hash = 0;
  uint16_t len = 0;
  bool valid = false;
};

Key keyFor(const uint8_t* payload, int len);

inline bool sameKey(const Key& a, const Key& b) {
  return a.valid && b.valid && a.hash == b.hash && a.len == b.len;
}

// One heard copy in the ring. At most 64 path bytes; the key says which packet it belongs to.
struct Copy {
  Key key;
  uint32_t atMs = 0;
  uint8_t pathHashSize = 0;
  uint8_t pathCount = 0;
  uint8_t path[kDirectPathMax] = {};
};

// A fixed 16-entry overwrite-oldest ring. The newest copy is at(0); at(1) is one older, so the host
// test can drive the exact overwrite rule without a millisecond clock.
class RecentCopies {
 public:
  void reset();

  // Parse and store one raw frame. False when it is not a complete direct TXT copy.
  bool note(const uint8_t* raw, int len, uint32_t nowMs);

  // Store an already parsed copy (the caller keeps the payload key).
  bool noteParsed(const DirectTxtCopy& c, const Key& key, uint32_t nowMs);

  // 0 = newest, 1 = one older. nullptr when i is out of range.
  const Copy* at(int i) const;
  int count() const { return count_; }

  // The LONGEST path for `key` among copies heard in [nowMs - windowMs, nowMs]. On a tie the more
  // recently heard copy wins. False when no copy of that payload is inside the window.
  bool longest(const Key& key, uint32_t nowMs, uint32_t windowMs, Copy* out) const;

 private:
  Copy entries_[kDirectRing];
  int head_ = 0;      // next write
  int count_ = 0;     // entries written, capped at kDirectRing
};

// D2's late rule, pure: a copy that arrived after the DM was delivered may update it only when it
// belongs to the same payload, it is no older than `windowMs` after delivery, and its path is
// STRICTLY longer than the one the DM already has. The unsigned subtraction also rejects a copy
// stamped before the delivery.
inline bool canUpdateAfterDelivery(bool keyMatches, uint32_t deliveredMs, uint32_t heardMs,
                                   uint8_t dmPathCount, uint8_t copyPathCount,
                                   uint32_t windowMs = kDirectLateWindowMs) {
  if (!keyMatches) return false;
  if (copyPathCount <= dmPathCount) return false;
  return (uint32_t)(heardMs - deliveredMs) <= windowMs;
}

}  // namespace heard
}  // namespace om
