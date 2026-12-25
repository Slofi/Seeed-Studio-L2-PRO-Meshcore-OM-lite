// SPDX-License-Identifier: MIT
// S556 host tests: the repeater Ping (guest login + anonymous info) and the password rules.
// Plain C++ against the real rptr_ping.cpp and rptr_model.cpp: the strict 13-in-16 LOGIN_OK parse,
// every answer parser, the step machine (login ok / no answer / rate limited / no direct route),
// the honest top line, the password save/prominence rules, the anonymous 4-per-180-s budget, the
// out-and-back trace plan, the scrollable sheet rows and the UI geometry.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rptr_ping.h"
#include "rptr_model.h"
#include "ui/chat_layout.h"
#include "ui/ping_layout.h"

using namespace om::rptr;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    g_checks++;                                                            \
    if (!(cond)) {                                                         \
      g_failures++;                                                        \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);               \
    }                                                                      \
  } while (0)

#define CHECK_EQ(got, want)                                                \
  do {                                                                     \
    g_checks++;                                                            \
    const long g_ = (long)(got), w_ = (long)(want);                        \
    if (g_ != w_) {                                                        \
      g_failures++;                                                        \
      printf("FAIL %s:%d  %s == %s (got %ld, want %ld)\n", __FILE__, __LINE__, \
             #got, #want, g_, w_);                                         \
    }                                                                      \
  } while (0)

#define CHECK_STR(got, want)                                               \
  do {                                                                     \
    g_checks++;                                                            \
    if (strcmp((got), (want)) != 0) {                                      \
      g_failures++;                                                        \
      printf("FAIL %s:%d  got \"%s\" want \"%s\"\n", __FILE__, __LINE__,   \
             (got), (want));                                               \
    }                                                                      \
  } while (0)

static void putLe32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
  p[2] = (uint8_t)((v >> 16) & 0xFF);
  p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void putLe16(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
}

// ------------------------------------------------------------------------------- strict LOGIN_OK
static void testLoginStrict() {
  using namespace om::rptr;
  // The 13-byte record padded to one 16-byte AES block: clock(4) | 0 | 0 | admin | perms | rand(4) | fw.
  uint8_t plain16[16] = {};
  putLe32(plain16, 1750000100u);
  plain16[4] = 0;
  plain16[5] = 0;
  plain16[6] = 1;    // is_admin
  plain16[7] = 3;    // admin role
  plain16[8] = 0xAA;
  plain16[12] = 2;   // FIRMWARE_VER_LEVEL
  LoginAnswer a;
  CHECK(parseLoginReplyStrict(plain16, sizeof(plain16), &a));
  CHECK(a.ok && !a.legacy && a.admin);
  CHECK_EQ(a.permissions, 3);
  CHECK_EQ(a.fwLevel, 2);
  CHECK_EQ(a.clock, 1750000100u);
  CHECK(a.clockValid);
  CHECK_STR(pingRoleText(a), "admin");

  // The raw 13-byte record is accepted too; 12 bytes is one short.
  CHECK(parseLoginReplyStrict(plain16, 13, &a));
  CHECK(!parseLoginReplyStrict(plain16, 12, &a));
  // A 64-byte status reply (zero battery/queue and all) is never a login answer.
  uint8_t status64[64] = {};
  putLe32(status64, 0x11223344u);
  status64[12] = 2;
  CHECK(!parseLoginReplyStrict(status64, sizeof(status64), &a));
  // An impossible is_admin / role bits fail even inside 16 bytes.
  status64[6] = 2;
  CHECK(!parseLoginReplyStrict(status64, 16, &a));
  plain16[7] = 0x04;   // reserved role bits
  CHECK(!parseLoginReplyStrict(plain16, sizeof(plain16), &a));

  // Guest (0), read-only (1), read-write (2), admin (3).
  plain16[6] = 0;
  for (uint8_t role = 0; role < 4; ++role) {
    plain16[7] = role;
    CHECK(parseLoginReplyStrict(plain16, sizeof(plain16), &a));
    const char* want = role == 0 ? "guest" : role == 1 ? "read-only" : role == 2 ? "read-write" : "admin";
    CHECK_STR(pingRoleText(a), want);
  }

  // Legacy "OK" in the 16-byte block still reads as admin.
  uint8_t legacy[16] = {};
  putLe32(legacy, 1750000100u);
  legacy[4] = 'O';
  legacy[5] = 'K';
  CHECK(parseLoginReplyStrict(legacy, sizeof(legacy), &a));
  CHECK(a.ok && a.legacy && a.admin);

  // The L2 Listener body shape: body is 12 bytes (9 record + 3 padding) with the clock as `tag`.
  uint8_t body12[12] = {};
  body12[2] = 1;
  body12[3] = 3;
  body12[8] = 2;
  CHECK(parseLoginBodyStrict(body12, sizeof(body12), 1750000100u, &a));
  CHECK(a.ok && a.admin && a.fwLevel == 2 && a.clock == 1750000100u);
  CHECK(parseLoginBodyStrict(body12, 9, 1750000100u, &a));   // unpadded 9-byte body
  CHECK(!parseLoginBodyStrict(status64, 60, 0x11223344u, &a)); // a status body is not a login
}

// ---------------------------------------------------------------------------------------- parsers
static void testParsers() {
  using namespace om::rptr;
  const uint32_t tag = 0x01020304u;

  // Telemetry: LPP voltage (type 116, 0.01 V) and temperature (type 103, 0.1 C). Body has padding.
  uint8_t telem[16] = {};
  telem[0] = 1; telem[1] = 116; telem[2] = 0x01; telem[3] = 0x9B;   // 4.11 V
  telem[4] = 1; telem[5] = 103; telem[6] = 0x01; telem[7] = 0x27;   // 29.5 C
  PingTelemetry t;
  CHECK(parsePingTelemetryBody(telem, sizeof(telem), &t));
  CHECK(t.valid && t.haveVoltage && t.haveTemp);
  CHECK_EQ(t.voltageMv, 4110);
  CHECK(t.tempC > 29.49f && t.tempC < 29.51f);

  // Neighbours: total(2), results(2), each prefix(4)+secs(4)+snr4(1).
  uint8_t nb[32] = {};
  putLe16(&nb[0], 12);
  putLe16(&nb[2], 2);
  const uint8_t p1[4] = {0xAA, 0xBB, 0xCC, 0xDD};
  const uint8_t p2[4] = {0x11, 0x22, 0x33, 0x44};
  memcpy(&nb[4], p1, 4); putLe32(&nb[8], 14); nb[12] = 44;
  memcpy(&nb[13], p2, 4); putLe32(&nb[17], 300); nb[21] = (uint8_t)(int8_t)-12;
  PingNeighbours nbs;
  CHECK(parsePingNeighboursBody(nb, sizeof(nb), 4, nullptr, nullptr, &nbs));
  CHECK(nbs.valid && nbs.total == 12 && nbs.results == 2 && nbs.count == 2);
  CHECK_EQ(nbs.items[0].snr4, 44);
  CHECK_EQ(nbs.items[0].secsAgo, 14);
  CHECK_EQ(nbs.items[1].snr4, -12);

  // A zero-neighbour answer is all zero after total/results; it parses as Neighbours AND its bytes
  // look like a login record, which is why pingReplyIsLoginForStep exists (tested below).
  uint8_t nb0[12] = {};
  CHECK(parsePingNeighboursBody(nb0, sizeof(nb0), 4, nullptr, nullptr, &nbs));
  CHECK(nbs.valid && nbs.total == 0 && nbs.results == 0 && nbs.count == 0);
  LoginAnswer la;
  CHECK(parseLoginBodyStrict(nb0, sizeof(nb0), tag, &la));   // the shape collision is real
  CHECK(!pingReplyIsLoginForStep(true, PingStep::Neighbours, tag, tag, true));
  CHECK(pingReplyIsLoginForStep(true, PingStep::Neighbours, tag, tag, false));
  CHECK(pingReplyIsLoginForStep(true, PingStep::Login, tag, tag, false));

  // Owner info 0x07 (3 lines) and its 2-line fallback.
  const char* oiBody = "v1.18.0\nRPT-Test\nOwner Name\nSecond line";
  uint8_t oi[64] = {};
  memcpy(oi, oiBody, strlen(oiBody));
  PingOwnerInfo oiOut;
  CHECK(parsePingOwnerInfoBody(oi, sizeof(oi), &oiOut));
  CHECK_STR(oiOut.firmware, "v1.18.0");
  CHECK_STR(oiOut.name, "RPT-Test");
  CHECK_STR(oiOut.owner, "Owner Name\nSecond line");

  // Anonymous owner: body starts at the repeater clock (tag stripped by MeshCore).
  uint8_t ao[48] = {};
  putLe32(ao, 1750000200u);
  const char* aoBody = "RPT-Anon\nOwner One";
  memcpy(&ao[4], aoBody, strlen(aoBody));
  PingAnonOwner aoOut;
  CHECK(parsePingAnonOwnerBody(ao, sizeof(ao), &aoOut));
  CHECK(aoOut.valid && aoOut.clockValid && aoOut.clock == 1750000200u);
  CHECK_STR(aoOut.name, "RPT-Anon");
  CHECK_STR(aoOut.owner, "Owner One");

  // Anonymous regions: comma-separated names, "*" wildcard, duplicates dropped, too-long truncated.
  uint8_t ar[64] = {};
  putLe32(ar, 1750000300u);
  const char* arBody = "*,sisi-notsi,goreueurope,*";
  memcpy(&ar[4], arBody, strlen(arBody));
  PingAnonRegions arOut;
  CHECK(parsePingAnonRegionsBody(ar, sizeof(ar), &arOut));
  CHECK(arOut.valid && arOut.clockValid && arOut.count == 3);
  CHECK_STR(arOut.names[0], "*");
  CHECK_STR(arOut.names[1], "sisi-notsi");
  CHECK_STR(arOut.names[2], "goreueurope");

  // Telemetry with a 0.0 C temp entry is not a fake reading.
  uint8_t zt[16] = {};
  zt[0] = 1; zt[1] = 116; zt[2] = 0x01; zt[3] = 0x9B;
  zt[4] = 1; zt[5] = 103; zt[6] = 0; zt[7] = 0;
  CHECK(parsePingTelemetryBody(zt, sizeof(zt), &t));
  CHECK(t.haveVoltage && !t.haveTemp && t.sawZeroTemp);
}

// ------------------------------------------------------------------------------ trace plan/answer
static void testTrace() {
  using namespace om::rptr;
  uint8_t target[32] = {};
  target[0] = 0x77;
  PingTracePlan p;
  CHECK(buildPingTracePlan(1, nullptr, 0, target, &p));
  CHECK_EQ(p.entries, 1);
  CHECK_EQ(p.pathBytes, 1);
  CHECK_EQ(p.path[0], 0x77);
  const uint8_t relays[2] = {0xA1, 0xB2};
  CHECK(buildPingTracePlan(1, relays, 2, target, &p));
  CHECK_EQ(p.entries, 5);
  CHECK_EQ(p.pathBytes, 5);
  const uint8_t want[5] = {0xA1, 0xB2, 0x77, 0xB2, 0xA1};
  CHECK_EQ(memcmp(p.path, want, 5), 0);
  CHECK(!buildPingTracePlan(3, relays, 1, target, &p));   // 3-byte stored hashes have no encoding

  // Out-and-back: one relay (A) and target (T). SNR bytes are one per forwarding entry, and our
  // receiver's final SNR is the last leg back to us.
  uint8_t trelays[1] = {0xA1};
  CHECK(buildPingTracePlan(1, trelays, 1, target, &p));
  uint8_t snrs[3] = {28, 46, 8};
  PingTrace tr;
  CHECK(parsePingTraceReply(p, 0x5566u, 0x5566u, 0, snrs, 3, p.path, p.pathBytes, "Target", nullptr,
                            nullptr, -60, true, &tr));
  CHECK(tr.valid);
  CHECK_EQ(tr.entries, 3);
  CHECK_EQ(tr.totalSegments, 4);
  CHECK_EQ(tr.count, 4);
  CHECK_STR(tr.seg[0].label, "us -> a1");
  CHECK_STR(tr.seg[1].label, "a1 -> Target");
  CHECK_STR(tr.seg[2].label, "Target -> a1");
  CHECK_STR(tr.seg[3].label, "a1 -> us");
  CHECK_EQ(tr.seg[0].snr4, 28);
  CHECK_EQ(tr.seg[3].snr4, -60);
  // Wrong tag / partial copy (fewer SNRs than entries) is refused.
  CHECK(!parsePingTraceReply(p, 0x5566u, 0x5567u, 0, snrs, 3, p.path, p.pathBytes, "Target",
                             nullptr, nullptr, -60, true, &tr));
  CHECK(!parsePingTraceReply(p, 0x5566u, 0x5566u, 0, snrs, 2, p.path, p.pathBytes, "Target",
                             nullptr, nullptr, -60, true, &tr));
}

// ---------------------------------------------------------------------------------- step machine
static PingConfig cfgDirect(bool saved, bool routeKnown = true, uint8_t pathLen = 0) {
  PingConfig c;
  memset(c.key, 0x42, sizeof(c.key));
  snprintf(c.name, sizeof(c.name), "RPT-Test");
  c.routeKnown = routeKnown;
  c.outPathLen = routeKnown ? pathLen : 0xFF;
  c.hasSavedPassword = saved;
  c.passwordSource = saved ? PingPasswordSource::Saved : PingPasswordSource::Blank;
  c.directHashBytes = 1;
  c.ourEpoch = 1750000000u;
  c.ourClockPlausible = true;
  c.ourClockTrustworthy = true;
  return c;
}
static LoginAnswer okLogin(bool admin, uint32_t clock = 1750000100u) {
  LoginAnswer a;
  a.ok = true;
  a.admin = admin;
  a.permissions = admin ? 3 : 0;
  a.fwLevel = 2;
  a.clock = clock;
  a.clockValid = clock >= kClockRealSince;
  return a;
}
static bool rowHas(const PingResult& r, const char* label, const char* value) {
  PingSheetRow row;
  const int n = pingSheetLineCount(r);
  for (int i = 0; i < n; ++i) {
    if (!pingSheetLineAt(r, i, &row)) continue;
    const bool l = label == nullptr || strcmp(row.label, label) == 0;
    const bool v = value == nullptr || strcmp(row.value, value) == 0;
    if (l && v) return true;
  }
  return false;
}

static void testFullFlowAndRows() {
  using namespace om::rptr;
  PingMachine m;
  PingConfig cfg = cfgDirect(true, true, 0);
  CHECK(m.start(cfg, 1000));
  CHECK(m.step() == PingStep::Login && m.needsSend() && !m.loginIsFlood());
  CHECK_EQ(m.result().stepTotal, 7);
  m.noteSent(0, 1000);
  CHECK(m.onLoginReply(okLogin(true), 20, true, 1500));
  CHECK(m.step() == PingStep::Status);
  CHECK_EQ(m.result().loginRttMs, 500);
  CHECK_STR(m.result().clock.text, "+100 s");
  m.noteSent(1002, 1500);
  Status st;
  st.valid = true;
  st.battMv = 4110;
  st.uptimeSec = 3600;
  st.noiseFloor = -117;
  st.lastSnr4 = 24;   // repeater heard us at 6.0 dB
  st.rxPackets = 10;
  st.txPackets = 20;
  CHECK(m.onStatusReply(st, 32, true, 1600));   // we heard it at 8.0 dB (direct neighbour)
  CHECK(m.step() == PingStep::Telemetry);
  m.noteSent(1003, 1600);
  PingTelemetry tel;
  tel.valid = true;
  tel.haveVoltage = true;
  tel.voltageMv = 4100;
  tel.haveTemp = true;
  tel.tempC = 29.5f;
  CHECK(m.onTelemetryReply(tel, 1700));
  CHECK(m.step() == PingStep::Neighbours);
  m.noteSent(1004, 1700);
  PingNeighbours nb;
  nb.valid = true;
  nb.total = 4;
  nb.results = 1;
  nb.count = 1;
  nb.items[0].prefixLen = 4;
  nb.items[0].snr4 = 44;
  nb.items[0].secsAgo = 14;
  snprintf(nb.items[0].name, sizeof(nb.items[0].name), "NEIGH-A");
  nb.items[0].named = true;
  CHECK(m.onNeighboursReply(nb, 1800));
  CHECK(m.step() == PingStep::OwnerInfo);
  m.noteSent(1005, 1800);
  PingOwnerInfo oi;
  oi.valid = true;
  snprintf(oi.firmware, sizeof(oi.firmware), "v1.18.0");
  snprintf(oi.name, sizeof(oi.name), "RPT-Test");
  snprintf(oi.owner, sizeof(oi.owner), "Owner One");
  CHECK(m.onOwnerInfoReply(oi, 1900));
  CHECK(m.step() == PingStep::AnonRegions);
  m.noteSent(1006, 1900);
  PingAnonRegions ar;
  ar.valid = true;
  ar.clock = 1750000101u;
  ar.clockValid = true;
  ar.count = 2;
  snprintf(ar.names[0], sizeof(ar.names[0]), "*");
  snprintf(ar.names[1], sizeof(ar.names[1]), "sisi-notsi");
  CHECK(m.onAnonRegionsReply(ar, 2000));
  CHECK(m.step() == PingStep::Trace);
  CHECK(m.prepareTrace(2000));
  CHECK(m.tracePlanReady());
  CHECK_EQ(m.tracePlan().entries, 1);
  m.noteSent(0x77u, 2000);
  PingTrace tr;
  tr.valid = true;
  tr.count = 2;
  tr.totalSegments = 2;
  tr.entries = 1;
  snprintf(tr.seg[0].label, sizeof(tr.seg[0].label), "us -> RPT-Test");
  tr.seg[0].haveSnr = true;
  tr.seg[0].snr4 = 20;
  snprintf(tr.seg[1].label, sizeof(tr.seg[1].label), "RPT-Test -> us");
  tr.seg[1].haveSnr = true;
  tr.seg[1].snr4 = -15;
  CHECK(m.onTraceReply(tr, 2500));
  CHECK(m.phase() == PingPhase::Done);
  CHECK_EQ(m.result().packets, 7);
  CHECK(m.result().loginOk && m.result().anyAnswered);
  CHECK_EQ(strlen(pingHonestResult(m.result())), 0);
  CHECK(!pingPasswordProminent(m.result()));

  // Rows: Reached, Login role+password source, battery V+%, uptime, SNR both ways (direct), noise,
  // packets, neighbours, owner, one row per region, trace hops, Password action quiet at the end.
  CHECK(rowHas(m.result(), "Reached", "admin, saved, 0.5 s"));
  CHECK(rowHas(m.result(), "Login", "admin, saved, 0.5 s"));
  CHECK(rowHas(m.result(), "Battery", "4.11 V (~90 %)"));
  CHECK(rowHas(m.result(), "Uptime", "1h 00m"));
  CHECK(rowHas(m.result(), "SNR", "SNR 6.00/8.00 dB"));
  CHECK(rowHas(m.result(), "Noise floor", "-117 dBm"));
  CHECK(rowHas(m.result(), "Packets", "rx 10 \xC2\xB7 tx 20"));
  CHECK(rowHas(m.result(), "Neighbours", "4 total"));
  CHECK(rowHas(m.result(), "NEIGH-A", "11.00 dB, 14 s ago"));
  CHECK(rowHas(m.result(), "Owner name", "RPT-Test"));
  CHECK(rowHas(m.result(), "Owner info", "Owner One"));
  CHECK(rowHas(m.result(), "sisi-notsi", ""));
  CHECK(rowHas(m.result(), "Trace", "1 hop \xC2\xB7 0.5 s"));
  CHECK(rowHas(m.result(), "us -> RPT-Test", "5.00 dB"));
  CHECK(rowHas(m.result(), "Password", "Enter"));
  const int pwRow = pingPasswordRowIndex(m.result());
  CHECK(pwRow > 0);   // quiet: last, never first

  // A multi-hop contact does NOT get the both-ways SNR row; it gets the repeater's own Last SNR.
  PingMachine m2;
  PingConfig c2 = cfgDirect(true, true, 0x01);   // 1 hop, 1-byte hashes
  CHECK(m2.start(c2, 0));
  m2.noteSent(0, 0);
  CHECK(m2.onLoginReply(okLogin(true), 20, true, 100));
  m2.noteSent(1, 100);
  CHECK(m2.onStatusReply(st, 32, true, 200));
  CHECK(rowHas(m2.result(), "Last SNR", "6.00 dB"));
  CHECK(!rowHas(m2.result(), "SNR", nullptr));
}

static void testNoAnswerAndFloodRetry() {
  using namespace om::rptr;
  PingMachine m;
  PingConfig cfg = cfgDirect(false, true, 0);
  CHECK(m.start(cfg, 1000));
  m.noteSent(0, 1000);
  CHECK(m.onTimeout(1000 + kPingStepTimeoutMs - 1) == false);
  CHECK(m.onTimeout(1000 + kPingStepTimeoutMs) == true);   // direct -> one flood retry
  CHECK(m.step() == PingStep::Login && m.needsSend() && m.loginIsFlood());
  m.noteSent(0, 7000);
  CHECK_EQ(m.result().packets, 2);
  CHECK(m.onTimeout(7000 + kPingStepTimeoutMs) == false);
  CHECK(m.step() == PingStep::AnonOwner && m.needsSend());
  CHECK_EQ(m.result().stepTotal, 4);
  m.noteSent(3, 13000);
  PingAnonOwner ao;
  ao.valid = true;
  ao.clock = 1750000200u;
  ao.clockValid = true;
  snprintf(ao.name, sizeof(ao.name), "RPT-Test");
  snprintf(ao.owner, sizeof(ao.owner), "Filip");
  CHECK(m.onAnonOwnerReply(ao, 13100));
  CHECK(m.result().anyAnswered);
  CHECK(m.step() == PingStep::AnonRegions);
  m.noteSent(4, 13100);
  PingAnonRegions ar;
  ar.valid = true;
  ar.clock = 1750000200u;
  ar.clockValid = true;
  ar.count = 1;
  snprintf(ar.names[0], sizeof(ar.names[0]), "slo");
  CHECK(m.onAnonRegionsReply(ar, 13200));
  CHECK(m.step() == PingStep::Trace);
  CHECK(m.prepareTrace(13200));
  m.noteSent(5, 13200);
  CHECK(m.onTimeout(13200 + m.tracePlan().timeoutMs) == false);
  CHECK(m.phase() == PingPhase::Done);
  CHECK_EQ(m.result().packets, 5);
  CHECK_STR(pingHonestResult(m.result()), kPingNoAnswerReachable);
  CHECK(rowHas(m.result(), "Login", "no answer"));
  CHECK(rowHas(m.result(), "Owner name", "RPT-Test"));
  CHECK(rowHas(m.result(), "slo", ""));
  // Blank guest login got no answer: the Password action is prominent, FIRST, with the prompt line.
  CHECK(pingPasswordProminent(m.result()));
  PingSheetRow row0;
  CHECK(pingSheetLineAt(m.result(), 0, &row0));
  CHECK(row0.passwordAction);
  CHECK_STR(row0.label, "Password");
  CHECK_STR(row0.value, kPingPasswordPrompt);
  CHECK_EQ(pingPasswordRowIndex(m.result()), 0);
  CHECK_STR(pingHonestResult(m.result()), kPingNoAnswerReachable);

  // Saved password silent: the saved-password wording.
  PingMachine m2;
  PingConfig c2 = cfgDirect(true, true, 0);
  CHECK(m2.start(c2, 0));
  m2.noteSent(0, 0);
  CHECK(m2.onTimeout(kPingStepTimeoutMs) == true);
  m2.noteSent(0, kPingStepTimeoutMs);
  CHECK(m2.onTimeout(2 * kPingStepTimeoutMs) == false);
  CHECK(m2.step() == PingStep::AnonOwner);
  m2.noteSent(3, 2 * kPingStepTimeoutMs);
  CHECK(m2.onTimeout(3 * kPingStepTimeoutMs) == false);   // owner no answer
  m2.noteSent(4, 3 * kPingStepTimeoutMs);
  CHECK(m2.onTimeout(4 * kPingStepTimeoutMs) == false);   // regions no answer
  CHECK(m2.step() == PingStep::Trace);
  CHECK(m2.prepareTrace(4 * kPingStepTimeoutMs));
  m2.noteSent(5, 4 * kPingStepTimeoutMs);
  CHECK(m2.onTimeout(4 * kPingStepTimeoutMs + m2.tracePlan().timeoutMs) == false);
  CHECK(m2.phase() == PingPhase::Done);
  CHECK_STR(pingHonestResult(m2.result()), kPingNoAnswerSaved);
  CHECK(rowHas(m2.result(), "Owner info", "no answer"));
  CHECK(rowHas(m2.result(), "Regions", "no answer"));
}

static void testRateLimitedAndNoRoute() {
  using namespace om::rptr;
  // Rate limited: login silent, both anonymous steps refused by the local 4/180 s budget.
  PingMachine m;
  PingConfig cfg = cfgDirect(false, true, 0);
  CHECK(m.start(cfg, 0));
  m.noteSent(0, 0);
  CHECK(m.onTimeout(kPingStepTimeoutMs) == true);
  m.noteSent(0, kPingStepTimeoutMs);
  CHECK(m.onTimeout(2 * kPingStepTimeoutMs) == false);
  CHECK(m.step() == PingStep::AnonOwner && m.needsSend());
  CHECK(m.onAnonRateLimited(176, 2 * kPingStepTimeoutMs));
  CHECK(m.step() == PingStep::AnonRegions && m.needsSend());
  CHECK(m.result().anonOwnerRateLimited && m.result().anonOwnerRetrySec == 176);
  CHECK(!m.result().anonOwnerTried);
  CHECK(m.onAnonRateLimited(175, 2 * kPingStepTimeoutMs));
  CHECK(m.result().anonRegionsRateLimited && m.result().anonRegionsRetrySec == 175);
  CHECK(m.step() == PingStep::Trace);
  CHECK(m.prepareTrace(2 * kPingStepTimeoutMs));
  m.noteSent(3, 2 * kPingStepTimeoutMs);
  CHECK(m.onTimeout(2 * kPingStepTimeoutMs + m.tracePlan().timeoutMs) == false);
  CHECK(m.phase() == PingPhase::Done);
  CHECK_STR(pingHonestResult(m.result()), kPingRateLimited);
  CHECK(rowHas(m.result(), "Owner info", "rate limited, try again in 176 s"));
  CHECK(rowHas(m.result(), "Regions", "rate limited, try again in 175 s"));
  // NOT prominent for a rate-limited result, even though the login got no answer; quiet row last.
  CHECK(!pingPasswordProminent(m.result()));
  CHECK_EQ(pingPasswordRowIndex(m.result()), pingSheetLineCount(m.result()) - 1);

  // No direct route: a flood login that times out skips every anonymous and trace step honestly.
  PingMachine m2;
  PingConfig c2 = cfgDirect(false, false);
  CHECK(m2.start(c2, 100));
  CHECK(m2.loginIsFlood());
  m2.noteSent(0, 100);
  CHECK(m2.onTimeout(100 + kPingStepTimeoutMs) == false);
  CHECK(m2.phase() == PingPhase::Done);
  CHECK_EQ(m2.result().packets, 1);
  CHECK_STR(pingHonestResult(m2.result()), kPingNoAnswerNothing);
  CHECK(rowHas(m2.result(), "Owner info", "skipped: no direct route"));
  CHECK(rowHas(m2.result(), "Regions", "skipped: no direct route"));
  CHECK(rowHas(m2.result(), "Trace", "skipped: no direct route"));
  CHECK(pingPasswordProminent(m2.result()));   // no answer, not rate limited -> prominent
}

static void testPasswordRulesAndClock() {
  using namespace om::rptr;
  // Save rule: only after LOGIN_OK, only typed, only when the remember rule allows.
  CHECK(pingShouldSavePassword(true, PingPasswordSource::Typed, true));
  CHECK(!pingShouldSavePassword(false, PingPasswordSource::Typed, true));
  CHECK(!pingShouldSavePassword(true, PingPasswordSource::Saved, true));
  CHECK(!pingShouldSavePassword(true, PingPasswordSource::Blank, true));
  CHECK(!pingShouldSavePassword(true, PingPasswordSource::Typed, false));
  CHECK(pingPasswordNotSavedNoAnswer(PingPasswordSource::Typed, false, false));
  CHECK(!pingPasswordNotSavedNoAnswer(PingPasswordSource::Typed, true, true));
  CHECK(!pingPasswordNotSavedNoAnswer(PingPasswordSource::Saved, false, false));
  CHECK(pingEmptyPasswordClearsSaved(true));
  CHECK(!pingEmptyPasswordClearsSaved(false));

  // A typed password that got no answer: not saved, sheet says so, password action prominent.
  PingMachine m;
  PingConfig cfg = cfgDirect(false, false);
  cfg.passwordSource = PingPasswordSource::Typed;
  CHECK(m.start(cfg, 0));
  m.noteSent(0, 0);
  CHECK(m.onTimeout(kPingStepTimeoutMs) == false);
  CHECK(m.phase() == PingPhase::Done);
  CHECK(m.result().passwordNotSavedNoAnswer);
  CHECK(rowHas(m.result(), "Password", kPingPasswordNotSaved));
  CHECK(pingPasswordProminent(m.result()));

  // Typed password that got LOGIN_OK: not marked not-saved, prominence gone.
  PingMachine m2;
  cfg = cfgDirect(false, true, 0);
  cfg.passwordSource = PingPasswordSource::Typed;
  CHECK(m2.start(cfg, 0));
  m2.noteSent(0, 0);
  CHECK(m2.onLoginReply(okLogin(false), 0, false, 100));
  CHECK(!m2.result().passwordNotSavedNoAnswer);
  CHECK(!rowHas(m2.result(), "Password", kPingPasswordNotSaved));
  CHECK(!pingPasswordProminent(m2.result()));

  // Clock offset at reply time: login arrives 6.25 s in, so our clock is 1750000006.
  PingMachine m3;
  PingConfig c3 = cfgDirect(true, true, 0);
  CHECK(m3.start(c3, 1000));
  m3.noteSent(0, 1000);
  CHECK(m3.onLoginReply(okLogin(true, 1750000100u), 0, false, 7250));
  CHECK_STR(m3.result().clock.text, "+94 s");

  // Anonymous 4-per-180-s budget sliding window.
  AnonBudget b;
  const uint8_t k1[32] = {1};
  const uint8_t k2[32] = {2};
  uint32_t wait = 0;
  CHECK(b.canSend(k1, 1000, &wait) && wait == 0);
  for (int i = 0; i < 4; ++i) {
    CHECK(b.canSend(k1, 1000u + (uint32_t)i * 1000u, &wait));
    b.noteSent(k1, 1000u + (uint32_t)i * 1000u);
  }
  CHECK(!b.canSend(k1, 5000, &wait));
  CHECK_EQ(wait, 176);   // 1000 + 180000 - 5000 = 176000 ms -> 176 s
  CHECK_EQ(b.waitSeconds(k1, 5000), 176);
  CHECK(b.canSend(k2, 5000, &wait));
  CHECK(!b.canSend(k1, 180999, &wait));
  CHECK_EQ(wait, 1);
  CHECK(b.canSend(k1, 181000, &wait));
}

// ---------------------------------------------------------------------------------- sheet layout
static void testSheetLayout() {
  using namespace om::rptr;
  PingMachine m;
  PingConfig cfg = cfgDirect(false, true, 0);
  CHECK(m.start(cfg, 0));
  m.noteSent(0, 0);
  CHECK(m.onLoginReply(okLogin(true), 0, false, 100));
  for (int step = 0; step < 4; ++step) {
    const uint32_t tag = 10u + (uint32_t)step;
    m.noteSent(tag, 100 + step);
    switch (m.step()) {
      case PingStep::Status: {
        Status st;
        st.valid = true;
        st.battMv = 4110;
        st.uptimeSec = 60;
        CHECK(m.onStatusReply(st, 0, false, 110));
        break;
      }
      case PingStep::Telemetry: {
        PingTelemetry t;
        t.valid = true;
        t.haveVoltage = true;
        t.voltageMv = 4100;
        t.haveTemp = true;
        t.tempC = 25.0f;
        CHECK(m.onTelemetryReply(t, 111));
        break;
      }
      case PingStep::Neighbours: {
        PingNeighbours n;
        n.valid = true;
        n.total = 0;
        CHECK(m.onNeighboursReply(n, 112));
        break;
      }
      case PingStep::OwnerInfo: {
        PingOwnerInfo oi;
        oi.valid = true;
        snprintf(oi.owner, sizeof(oi.owner), "owner");
        CHECK(m.onOwnerInfoReply(oi, 113));
        break;
      }
      default: break;
    }
  }
  CHECK(m.step() == PingStep::AnonRegions);
  m.noteSent(20, 200);
  PingAnonRegions ar;
  ar.valid = true;
  ar.count = kPingMaxRegions;
  for (int i = 0; i < kPingMaxRegions; ++i) {
    snprintf(ar.names[i], sizeof(ar.names[i]), "region-%d", i);
  }
  CHECK(m.onAnonRegionsReply(ar, 210));
  CHECK(m.step() == PingStep::Trace);
  CHECK(m.prepareTrace(210));
  m.noteSent(0x99u, 210);
  CHECK(m.onTimeout(210 + m.tracePlan().timeoutMs) == false);
  CHECK(m.phase() == PingPhase::Done);

  om::ui::Layout L;
  L.width = 320;
  L.height = 240;
  const om::ui::PingSheetLayout g = om::ui::pingSheetLayoutFor(L, m.result());
  CHECK(g.panel.y >= 0 && g.panel.h <= om::ui::kPingSheetMaxH);
  CHECK(g.contentH > g.body.h);
  CHECK(g.maxScroll > 0);
  CHECK(!g.passwordProminent);   // login answered OK -> the Password action stays quiet, last
  CHECK_EQ(g.passwordRow, g.totalRows - 1);
  CHECK_EQ(om::ui::pingSheetRowHeight(m.result(), 0), om::ui::kPingSheetRowH);
  CHECK_EQ(om::ui::pingSheetRowAt(g, m.result(), 20, g.body.y + 5, 0), 0);
  // A no-answer result makes the Password action literally the first, two-line row.
  PingResult na;
  na.finished = true;
  na.loginTried = true;
  na.loginAnswered = false;
  na.name[0] = 0;
  na.routeKnown = true;
  na.anonOwnerSkipped = true;
  na.anonRegionsSkipped = true;
  na.traceSkipped = true;
  snprintf(na.traceSkipReason, sizeof(na.traceSkipReason), "skipped: no direct route");
  na.anonRegionsAnswered = true;
  na.anonRegions.valid = true;
  na.anonRegions.count = 12;
  for (int i = 0; i < 12; ++i) snprintf(na.anonRegions.names[i], sizeof(na.anonRegions.names[i]), "rg-%d", i);
  const om::ui::PingSheetLayout gn = om::ui::pingSheetLayoutFor(L, na);
  CHECK(gn.passwordProminent);
  CHECK_EQ(gn.passwordRow, 0);
  CHECK_EQ(om::ui::pingSheetRowHeight(na, 0), om::ui::kPingPasswordRowH);
  CHECK_EQ(om::ui::pingSheetRowAt(gn, na, 20, gn.body.y + 5, 0), 0);
  // Scroll down: a row further in is reachable and the clamp obeys the max.
  const int scrolled = om::ui::pingSheetScrollClamp(80, g.maxScroll);
  CHECK(scrolled > 0 && scrolled <= g.maxScroll);
  const int lastRow = g.totalRows - 1;
  const om::ui::Rect last = om::ui::pingSheetRowRect(g, m.result(), lastRow, scrolled);
  CHECK(last.y >= g.body.y - 100);
  CHECK_EQ(om::ui::pingSheetScrollClamp(g.maxScroll + 50, g.maxScroll), g.maxScroll);
  CHECK_EQ(om::ui::pingSheetScrollClamp(-5, g.maxScroll), 0);
}

// S556 round P2: which keyboards hold a password (the [tap] log mask uses this rule). The RPTR
// console reuses WifiPassword's key table with secret off, so it is not a password keyboard.
static void testPasswordKeyboardFields() {
  using om::ui::KeyboardField;
  using om::ui::keyboardAccents;
  using om::ui::keyboardFieldPassword;
  CHECK(keyboardFieldPassword(KeyboardField::RptrPassword, true));
  CHECK(keyboardFieldPassword(KeyboardField::RptrPassword, false));
  CHECK(keyboardFieldPassword(KeyboardField::WifiPassword, true));   // Settings Wi-Fi passphrase
  CHECK(!keyboardFieldPassword(KeyboardField::WifiPassword, false));  // RPTR console command
  const KeyboardField others[] = {
      KeyboardField::Chat, KeyboardField::NodeName, KeyboardField::Base64Key,
      KeyboardField::RptrPosition, KeyboardField::RptrRegion, KeyboardField::NodeSearch};
  for (KeyboardField f : others) {
    CHECK(!keyboardFieldPassword(f, true));
    CHECK(!keyboardFieldPassword(f, false));
  }
  // A typed-character log (the accent hold) can never fire on a password keyboard.
  CHECK(!keyboardAccents(KeyboardField::RptrPassword));
  CHECK(!keyboardAccents(KeyboardField::WifiPassword));
  CHECK(keyboardAccents(KeyboardField::NodeName));
}

int main() {
  testLoginStrict();
  testParsers();
  testTrace();
  testFullFlowAndRows();
  testNoAnswerAndFloodRetry();
  testRateLimitedAndNoRoute();
  testPasswordRulesAndClock();
  testSheetLayout();
  testPasswordKeyboardFields();
  if (g_failures != 0) {
    printf("test_s556: %d of %d checks FAILED\n", g_failures, g_checks);
    return 1;
  }
  printf("test_s556: %d checks passed\n", g_checks);
  return 0;
}
