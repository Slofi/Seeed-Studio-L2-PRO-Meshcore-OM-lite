// SPDX-License-Identifier: MIT
// S541 round D host test: the DIRECT text-message copies a radio hears, and the path a delivered
// DM borrows from them.
//
// 1. The raw-frame parser: direct TXT with 1/2/3-byte hashes, with transport codes, zero hops, and
//    the malformed frames it must refuse (flood route, other payload, truncated path, reserved
//    hash size, no payload).
// 2. The payload key: identical across copies of one packet that carry different paths, different
//    for a different payload (including the same bytes at a different length).
// 3. The 16-entry ring: newest first, overwrite oldest, the longest copy inside the 10 s window and
//    nothing outside it.
// 4. The late rule: a copy heard up to 5 s after delivery may lengthen a DM; after 5 s, a shorter
//    copy, a different payload or a copy stamped before delivery may not.
// 5. The UI model: the "heard copy" subtitle and the pinned route's dashed first-leg flag, set only
//    when the sender and the first heard hop are both drawable.
#include <stdio.h>
#include <string.h>

#include "dm_path_heard.h"
#include "history/history_log.h"
#include "ui/path_window.h"

using namespace om;
using namespace om::heard;
using namespace om::ui;

static int g_fail = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
      ++g_fail;                                                            \
    }                                                                      \
  } while (0)

#define CHECK_INT(got, want)                                                                    \
  do {                                                                                          \
    const long g_ = (long)(got), w_ = (long)(want);                                             \
    if (g_ != w_) {                                                                             \
      printf("FAIL %s:%d  got %ld, want %ld\n", __FILE__, __LINE__, g_, w_);                    \
      ++g_fail;                                                                                 \
    }                                                                                           \
  } while (0)

#define CHECK_STR(got, want)                                                                    \
  do {                                                                                          \
    const char* g_ = (got);                                                                     \
    const char* w_ = (want);                                                                    \
    if (g_ == nullptr || strcmp(g_, w_) != 0) {                                                 \
      printf("FAIL %s:%d  got \"%s\", want \"%s\"\n", __FILE__, __LINE__,                       \
             g_ != nullptr ? g_ : "(null)", w_);                                                \
      ++g_fail;                                                                                 \
    }                                                                                           \
  } while (0)

namespace {

// header | [transport codes x2] | path_len | path | payload, exactly Packet::writeTo().
int makeFrame(uint8_t* out, uint8_t route, uint8_t type, bool transport, uint8_t pathByte,
              const uint8_t* path, int pathBytes, const uint8_t* payload, int payloadLen) {
  int at = 0;
  out[at++] = (uint8_t)((type << 2) | route);
  if (transport) {
    out[at++] = 0x34;
    out[at++] = 0x12;
    out[at++] = 0x78;
    out[at++] = 0x56;
  }
  out[at++] = pathByte;
  for (int i = 0; i < pathBytes; ++i) out[at++] = path[i];
  for (int i = 0; i < payloadLen; ++i) out[at++] = payload[i];
  return at;
}

void testHeaderParse() {
  uint8_t raw[160];
  const uint8_t payload[7] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03};
  DirectTxtCopy c;

  // 1-byte hashes, two hops.
  {
    const uint8_t path[2] = {0x11, 0x22};
    const int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 2, path, 2, payload, 7);
    CHECK(parseDirectTxt(raw, n, &c));
    CHECK_INT(c.pathHashSize, 1);
    CHECK_INT(c.pathCount, 2);
    CHECK_INT(c.payloadOffset, 4);
    CHECK_INT(c.payloadLen, 7);
    CHECK_INT(c.path[0], 0x11);
    CHECK_INT(c.path[1], 0x22);
  }
  // 2-byte hashes, three hops: encoded path_len = 0x43.
  {
    const uint8_t path[6] = {0x11, 0x12, 0x21, 0x22, 0x31, 0x32};
    const int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0x43, path, 6, payload, 7);
    CHECK(parseDirectTxt(raw, n, &c));
    CHECK_INT(c.pathHashSize, 2);
    CHECK_INT(c.pathCount, 3);
    CHECK_INT(c.payloadOffset, 8);
    CHECK_INT(c.path[5], 0x32);
  }
  // 3-byte hashes, two hops: encoded path_len = 0x82.
  {
    const uint8_t path[6] = {0x11, 0x12, 0x13, 0x21, 0x22, 0x23};
    const int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0x82, path, 6, payload, 7);
    CHECK(parseDirectTxt(raw, n, &c));
    CHECK_INT(c.pathHashSize, 3);
    CHECK_INT(c.pathCount, 2);
    CHECK_INT(c.payloadOffset, 8);
    CHECK_INT(c.path[5], 0x23);
  }
  // Transport-direct: four code bytes before path_len.
  {
    const uint8_t path[2] = {0x11, 0x22};
    const int n = makeFrame(raw, kRouteTransportDirect, kPayloadTxtMsg, true, 2, path, 2, payload, 7);
    CHECK(parseDirectTxt(raw, n, &c));
    CHECK_INT(c.route, kRouteTransportDirect);
    CHECK_INT(c.payloadOffset, 8);
    CHECK_INT(c.pathCount, 2);
    CHECK_INT(c.payloadLen, 7);
  }
  // The delivered copy: zero hops, payload right after path_len.
  {
    const int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0, nullptr, 0, payload, 7);
    CHECK(parseDirectTxt(raw, n, &c));
    CHECK_INT(c.pathCount, 0);
    CHECK_INT(c.payloadOffset, 2);
  }
  // Refusals.
  {
    const uint8_t path[2] = {0x11, 0x22};
    int n = makeFrame(raw, 0x01, kPayloadTxtMsg, false, 2, path, 2, payload, 7);   // flood
    CHECK(!parseDirectTxt(raw, n, &c));
    n = makeFrame(raw, kRouteDirect, 0x04, false, 2, path, 2, payload, 7);         // ADVERT
    CHECK(!parseDirectTxt(raw, n, &c));
    n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0xC0, path, 2, payload, 7);  // hashSize 4
    CHECK(!parseDirectTxt(raw, n, &c));
    n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 2, path, 1, payload, 0);     // truncated
    CHECK(!parseDirectTxt(raw, n, &c));
    n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0, nullptr, 0, payload, 0);  // no payload
    CHECK(!parseDirectTxt(raw, n, &c));
    CHECK(!parseDirectTxt(nullptr, 10, &c));
  }
}

void testKey() {
  uint8_t a[160], b[160], c[160];
  const uint8_t payload[7] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03};
  const uint8_t other[7] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x04};
  const uint8_t path2[2] = {0x11, 0x22};
  const uint8_t path1[1] = {0x22};

  const int na = makeFrame(a, kRouteDirect, kPayloadTxtMsg, false, 2, path2, 2, payload, 7);
  const int nb = makeFrame(b, kRouteDirect, kPayloadTxtMsg, false, 1, path1, 1, payload, 7);
  const int nc = makeFrame(c, kRouteDirect, kPayloadTxtMsg, false, 0, nullptr, 0, payload, 7);
  DirectTxtCopy ca, cb, cc;
  CHECK(parseDirectTxt(a, na, &ca));
  CHECK(parseDirectTxt(b, nb, &cb));
  CHECK(parseDirectTxt(c, nc, &cc));
  const Key ka = keyFor(a + ca.payloadOffset, ca.payloadLen);
  const Key kb = keyFor(b + cb.payloadOffset, cb.payloadLen);
  const Key kc = keyFor(c + cc.payloadOffset, cc.payloadLen);
  CHECK(sameKey(ka, kb));
  CHECK(sameKey(ka, kc));
  const Key kd = keyFor(other, 7);
  CHECK(!sameKey(ka, kd));
  // Same bytes, one shorter: the length is part of the key.
  const Key kshort = keyFor(payload, 6);
  CHECK(!sameKey(ka, kshort));
  CHECK(!keyFor(nullptr, 7).valid);
  CHECK(!keyFor(payload, 0).valid);
}

void testRingLongest() {
  RecentCopies ring;
  ring.reset();
  const uint8_t payload[7] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03};
  const uint8_t path2[2] = {0x11, 0x22};
  const uint8_t path1[1] = {0x22};
  uint8_t raw[160];

  int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 2, path2, 2, payload, 7);
  CHECK(ring.note(raw, n, 1000));       // the sender's own copy: 2 hops
  n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 1, path1, 1, payload, 7);
  CHECK(ring.note(raw, n, 1200));       // the first repeater's forward: 1 hop
  n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 0, nullptr, 0, payload, 7);
  CHECK(ring.note(raw, n, 1400));       // the delivered copy: 0 hops
  CHECK_INT(ring.count(), 3);
  CHECK_INT(ring.at(0)->pathCount, 0);  // newest first
  CHECK_INT(ring.at(2)->pathCount, 2);

  const Key key = keyFor(payload, 7);
  Copy best;
  CHECK(ring.longest(key, 2000, kDirectAdoptWindowMs, &best));
  CHECK_INT(best.pathCount, 2);
  CHECK_INT(best.path[0], 0x11);
  CHECK_INT(best.path[1], 0x22);
  // Inside the window at exactly 10 s. One ms later the 2-hop copy is out and only the 1-hop copy
  // (t=1200) remains; the whole ring is out one ms after the newest copy's own 10 s.
  CHECK(ring.longest(key, 11000, kDirectAdoptWindowMs, &best));
  CHECK_INT(best.pathCount, 2);
  CHECK(ring.longest(key, 11001, kDirectAdoptWindowMs, &best));
  CHECK_INT(best.pathCount, 1);
  CHECK(!ring.longest(key, 11401, kDirectAdoptWindowMs, &best));
  // A payload that is not in the ring.
  const uint8_t other[3] = {1, 2, 3};
  CHECK(!ring.longest(keyFor(other, 3), 2000, kDirectAdoptWindowMs, &best));
  // A non-direct or non-TXT frame is not stored.
  n = makeFrame(raw, 0x01, kPayloadTxtMsg, false, 0, nullptr, 0, payload, 7);
  CHECK(!ring.note(raw, n, 2000));
  CHECK_INT(ring.count(), 3);
}

void testRingOverwriteOldest() {
  RecentCopies ring;
  ring.reset();
  const uint8_t payload[2] = {0xAA, 0xBB};
  uint8_t raw[32];
  for (int i = 0; i < kDirectRing + 1; ++i) {
    const uint8_t path[1] = {(uint8_t)i};
    const int n = makeFrame(raw, kRouteDirect, kPayloadTxtMsg, false, 1, path, 1, payload, 2);
    CHECK(ring.note(raw, n, (uint32_t)i));
  }
  CHECK_INT(ring.count(), kDirectRing);
  CHECK_INT(ring.at(0)->path[0], kDirectRing);       // the 17th copy is newest
  CHECK_INT(ring.at(kDirectRing - 1)->path[0], 1);   // copy 0 was overwritten, copy 1 is oldest
}

void testLateRule() {
  // A copy 5 s after delivery may update a shorter DM; one ms later may not.
  CHECK(canUpdateAfterDelivery(true, 1000, 6000, 0, 2));
  CHECK(!canUpdateAfterDelivery(true, 1000, 6001, 0, 2));
  // Only a STRICTLY longer path.
  CHECK(!canUpdateAfterDelivery(true, 1000, 2000, 2, 2));
  CHECK(!canUpdateAfterDelivery(true, 1000, 2000, 3, 2));
  // A different payload or a copy stamped before delivery.
  CHECK(!canUpdateAfterDelivery(false, 1000, 2000, 0, 2));
  CHECK(!canUpdateAfterDelivery(true, 2000, 1000, 0, 2));
}

struct FakeHop {
  uint8_t key;
  const char* name;
  bool hasPos;
  int32_t latE6;
  int32_t lonE6;
};

FakeHop g_table[4];
int g_tableCount = 0;

bool lookup(void*, const uint8_t* hash, uint8_t len, PathHopContact* out) {
  if (len != 1) return false;
  for (int i = 0; i < g_tableCount; ++i) {
    if (g_table[i].key == hash[0]) {
      out->name = g_table[i].name;
      out->hasPos = g_table[i].hasPos;
      out->latE6 = g_table[i].latE6;
      out->lonE6 = g_table[i].lonE6;
      return true;
    }
  }
  return false;
}

void resetTable() {
  g_tableCount = 0;
  memset(g_table, 0, sizeof(g_table));
}

void addHop(uint8_t key, const char* name, bool hasPos, int32_t latE6, int32_t lonE6) {
  FakeHop& h = g_table[g_tableCount++];
  h.key = key;
  h.name = name;
  h.hasPos = hasPos;
  h.latE6 = latE6;
  h.lonE6 = lonE6;
}

PathWindowModel buildModel(bool heard, bool senderHasPos, uint8_t firstHop) {
  const uint8_t path[2] = {firstHop, 0x22};
  PathWindowModel m;
  pathWindowBuild(&m, path, 1, 2, lookup, nullptr, "Ann", senderHasPos, 46000000, 14400000, true,
                  46200000, 14600000, heard);
  return m;
}

void testHistoryFlag() {
  // S541 D: bit 4 of the existing flags byte marks a heard path. The record LENGTH is unchanged;
  // this round-trips the bit together with the path bytes and the old low nibble.
  history::Msg m;
  m.setDm(true);
  m.setPathHeard(true);
  const uint8_t path[2] = {0x11, 0x22};
  history::msgSetPath(m, path, 1, 2);
  history::msgSetText(m, "Ann", "hi");
  uint8_t buf[history::kMaxPayload];
  const int n = history::encodeMsgPayload(m, buf, sizeof(buf));
  CHECK_INT(n, 31 + 3 + 2 + 2);   // fixed header + name + text + path, no new bytes
  CHECK_INT(buf[20] & 0x10, 0x10);
  CHECK_INT(buf[20] & 0x08, 0x08);   // the DM bit is untouched
  history::Msg back;
  CHECK(history::decodeMsgPayload(buf, n, &back));
  CHECK(back.pathHeard());
  CHECK(back.dm());
  CHECK_INT(back.pathCount, 2);
  CHECK_INT(back.path[1], 0x22);

  // A record with the bit clear and no path still decodes, as every pre-round-D card does.
  history::Msg old;
  history::msgSetText(old, "Ann", "hi");
  const int on = history::encodeMsgPayload(old, buf, sizeof(buf));
  CHECK_INT(on, 31 + 3 + 2);
  history::Msg oldBack;
  CHECK(history::decodeMsgPayload(buf, on, &oldBack));
  CHECK(!oldBack.pathHeard());
  CHECK_INT(oldBack.pathCount, 0);
}

void testHeardHeaderAndDashedLeg() {
  resetTable();
  addHop(0x11, "RPTR-A", true, 46100000, 14500000);
  addHop(0x22, "RPTR-B", true, 46150000, 14550000);

  PathWindowModel heard = buildModel(true, true, 0x11);
  CHECK(heard.heardCopy);
  char sub[64];
  pathWindowSubtitle(heard, sub, sizeof(sub));
  CHECK_STR(sub, "from Ann \xC2\xB7 heard copy");
  PinnedPath p;
  pathPinnedBuild(heard, &p);
  CHECK_INT(p.count, 4);   // sender + 2 hops + us
  CHECK(p.dashedFirst);

  PathWindowModel normal = buildModel(false, true, 0x11);
  CHECK(!normal.heardCopy);
  pathWindowSubtitle(normal, sub, sizeof(sub));
  CHECK_STR(sub, "from Ann");
  pathPinnedBuild(normal, &p);
  CHECK(!p.dashedFirst);

  // No sender position: the first drawn point is a hop, so nothing is dashed.
  PathWindowModel noSender = buildModel(true, false, 0x11);
  pathPinnedBuild(noSender, &p);
  CHECK((PathPointKind)p.pts[0].kind == PathPointKind::Hop);
  CHECK(!p.dashedFirst);

  // The first heard hop has no position: there is a gap, not a dashed leg.
  resetTable();
  addHop(0x11, "RPTR-A", false, 0, 0);
  addHop(0x22, "RPTR-B", true, 46150000, 14550000);
  PathWindowModel noFirstPos = buildModel(true, true, 0x11);
  pathPinnedBuild(noFirstPos, &p);
  CHECK(p.gapBefore[1]);
  CHECK(!p.dashedFirst);
}

}  // namespace

int main() {
  testHeaderParse();
  testKey();
  testRingLongest();
  testRingOverwriteOldest();
  testLateRule();
  testHistoryFlag();
  testHeardHeaderAndDashedLeg();
  if (g_fail == 0) printf("S541 DM path: all checks passed\n");
  return g_fail == 0 ? 0 : 1;
}
