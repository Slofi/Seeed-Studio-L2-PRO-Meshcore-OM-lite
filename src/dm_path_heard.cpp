// SPDX-License-Identifier: MIT
// S541 round D: the pure half of the heard DIRECT text-message copies. See dm_path_heard.h.
#include "dm_path_heard.h"

#include <string.h>

namespace om {
namespace heard {
namespace {

// MeshCore's Packet::writeTo layout, one byte at a time:
//   header | 4 transport-code bytes (transport routes only) | path_len | path bytes | payload
constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;

uint32_t fnv1a32(const uint8_t* p, int len) {
  uint32_t h = kFnvOffset;
  for (int i = 0; i < len; ++i) {
    h ^= p[i];
    h *= kFnvPrime;
  }
  return h;
}

}  // namespace

bool parseDirectTxt(const uint8_t* raw, int len, DirectTxtCopy* out) {
  if (out == nullptr) return false;
  *out = DirectTxtCopy();
  if (raw == nullptr || len < 2) return false;

  const uint8_t header = raw[0];
  const uint8_t route = (uint8_t)(header & 0x03);
  const uint8_t type = (uint8_t)((header >> 2) & 0x0F);
  if (route != kRouteDirect && route != kRouteTransportDirect) return false;
  if (type != kPayloadTxtMsg) return false;

  int at = 1;
  if (route == kRouteTransportDirect) at += 4;   // 2 x uint16 transport codes
  if (at >= len) return false;

  const uint8_t pathByte = raw[at++];
  const uint8_t hashSize = (uint8_t)((pathByte >> 6) + 1);
  const uint8_t pathCount = (uint8_t)(pathByte & 63);
  if (hashSize > 3) return false;   // MeshCore reserves 4 for the future
  const int pathBytes = (int)hashSize * (int)pathCount;
  if (pathBytes > kDirectPathMax) return false;
  if (at + pathBytes >= len) return false;   // the payload must have at least one byte

  out->valid = true;
  out->header = header;
  out->route = route;
  out->pathHashSize = hashSize;
  out->pathCount = pathCount;
  out->payloadOffset = at + pathBytes;
  out->payloadLen = len - out->payloadOffset;
  if (pathBytes > 0) memcpy(out->path, raw + at, (size_t)pathBytes);
  return true;
}

Key keyFor(const uint8_t* payload, int len) {
  Key k;
  if (payload == nullptr || len <= 0 || len > 0xFFFF) return k;
  k.hash = fnv1a32(payload, len);
  k.len = (uint16_t)len;
  k.valid = true;
  return k;
}

void RecentCopies::reset() {
  for (int i = 0; i < kDirectRing; ++i) entries_[i] = Copy();
  head_ = 0;
  count_ = 0;
}

bool RecentCopies::note(const uint8_t* raw, int len, uint32_t nowMs) {
  DirectTxtCopy c;
  if (!parseDirectTxt(raw, len, &c)) return false;
  const Key key = keyFor(raw + c.payloadOffset, c.payloadLen);
  return noteParsed(c, key, nowMs);
}

bool RecentCopies::noteParsed(const DirectTxtCopy& c, const Key& key, uint32_t nowMs) {
  if (!c.valid || !key.valid) return false;
  const int bytes = (int)c.pathHashSize * (int)c.pathCount;
  if (c.pathHashSize < 1 || c.pathHashSize > 3 || bytes > kDirectPathMax) return false;
  Copy& e = entries_[head_];
  e = Copy();
  e.key = key;
  e.atMs = nowMs;
  e.pathHashSize = c.pathHashSize;
  e.pathCount = c.pathCount;
  if (bytes > 0) memcpy(e.path, c.path, (size_t)bytes);
  head_ = (head_ + 1) % kDirectRing;
  if (count_ < kDirectRing) ++count_;
  return true;
}

const Copy* RecentCopies::at(int i) const {
  if (i < 0 || i >= count_) return nullptr;
  return &entries_[(head_ + kDirectRing - 1 - i) % kDirectRing];
}

bool RecentCopies::longest(const Key& key, uint32_t nowMs, uint32_t windowMs, Copy* out) const {
  if (out == nullptr || !key.valid) return false;
  const Copy* best = nullptr;
  for (int i = 0; i < count_; ++i) {
    const Copy* e = at(i);
    if (e == nullptr || !sameKey(e->key, key)) continue;
    const uint32_t age = (uint32_t)(nowMs - e->atMs);
    if (age > windowMs) continue;
    if (best == nullptr || e->pathCount > best->pathCount ||
        (e->pathCount == best->pathCount && (int32_t)(e->atMs - best->atMs) > 0)) {
      best = e;
    }
  }
  if (best == nullptr) return false;
  *out = *best;
  return true;
}

}  // namespace heard
}  // namespace om
