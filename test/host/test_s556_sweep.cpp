// SPDX-License-Identifier: MIT
// S556 P3: permanent host checks from the L2-P/L2-P2 bug sweep (findings 1-9 plus the trace label
// size). Plain C++ against the real rptr_ping.cpp, rptr_model.cpp, rptr_page.cpp and the UI layout
// helper, exactly as the device glue uses them.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rptr_model.h"
#include "rptr_page.h"
#include "rptr_ping.h"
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

static void fillKey(uint8_t key[kPubKeyBytes], uint8_t byte) {
  memset(key, byte, kPubKeyBytes);
}

static PingConfig cfg(bool routeKnown, uint8_t pathLen, PingPasswordSource src, bool hasSaved) {
  PingConfig c;
  memset(c.key, 0x42, sizeof(c.key));
  snprintf(c.name, sizeof(c.name), "RPT-Test");
  c.routeKnown = routeKnown;
  c.outPathLen = routeKnown ? pathLen : 0xFF;
  c.hasSavedPassword = hasSaved;
  c.passwordSource = src;
  c.directHashBytes = 1;
  c.ourEpoch = 1750000000u;
  c.ourClockPlausible = true;
  c.ourClockTrustworthy = true;
  return c;
}

static LoginAnswer okLogin() {
  LoginAnswer a;
  a.ok = true;
  a.admin = false;
  a.permissions = 0;
  a.fwLevel = 2;
  a.clock = 1750000100u;
  a.clockValid = true;
  return a;
}

static bool rowHas(const PingResult& r, const char* label, const char* value) {
  PingSheetRow row;
  for (int i = 0; i < pingSheetLineCount(r); ++i) {
    if (!pingSheetLineAt(r, i, &row)) continue;
    if (strcmp(row.label, label) == 0 && (value == nullptr || strcmp(row.value, value) == 0))
      return true;
  }
  return false;
}

// ------------------------------------------------------------------------------------------- P3-1
static void testP31SavedPasswordStore() {
  static_assert(sizeof(RememberedV1) == 52, "old RPT1 record layout changed");
  static_assert(sizeof(RememberedV2) == 84, "new RPT2 record layout changed");
  static_assert(kPingTraceLabelMax >= kNameMax * 2 + 5, "trace label must fit two 31-byte names");

  uint8_t kA[kPubKeyBytes], kB[kPubKeyBytes];
  fillKey(kA, 0xA1);
  fillKey(kB, 0xB2);

  // Migration rule: exactly one repeater contact with the old record's name, else never guess.
  RepeaterNameKey contacts[2];
  memset(contacts, 0, sizeof(contacts));
  snprintf(contacts[0].name, sizeof(contacts[0].name), "RPTR");
  memcpy(contacts[0].key, kA, kPubKeyBytes);
  snprintf(contacts[1].name, sizeof(contacts[1].name), "RPTR");
  memcpy(contacts[1].key, kB, kPubKeyBytes);
  uint8_t out[kPubKeyBytes] = {};
  CHECK(rememberedLegacyKey("RPTR", contacts, 2, out) == LegacyKeyResult::Ambiguous);
  CHECK(rememberedLegacyKey("RPTR", contacts, 1, out) == LegacyKeyResult::Unique);
  CHECK_EQ(memcmp(out, kA, kPubKeyBytes), 0);
  CHECK(rememberedLegacyKey("OTHER", contacts, 2, out) == LegacyKeyResult::NoContact);
  CHECK(rememberedLegacyKey(nullptr, contacts, 2, out) == LegacyKeyResult::None);

  // Versioned NVS bytes: old v1 and new v2 exact sizes/magics only; no cross-misread.
  RememberedV1 v1;
  memset(&v1, 0, sizeof(v1));
  v1.magic = kRememberedMagicV1;
  snprintf(v1.name, sizeof(v1.name), "RPTR");
  snprintf(v1.password, sizeof(v1.password), "PA");
  uint8_t raw1[sizeof(RememberedV1)];
  memcpy(raw1, &v1, sizeof(raw1));
  RememberedV1 p1;
  RememberedV2 p2;
  CHECK(rememberedParseSlot(raw1, sizeof(raw1), &p1, &p2) == RememberedLoad::V1);
  CHECK_STR(p1.name, "RPTR");
  CHECK_STR(p1.password, "PA");
  CHECK(rememberedParseSlot(raw1, sizeof(raw1) - 1, &p1, &p2) == RememberedLoad::None);

  RememberedV2 v2;
  memset(&v2, 0, sizeof(v2));
  v2.magic = kRememberedMagicV2;
  memcpy(v2.key, kB, kPubKeyBytes);
  snprintf(v2.name, sizeof(v2.name), "RPTR");
  snprintf(v2.password, sizeof(v2.password), "PB");
  uint8_t raw2[sizeof(RememberedV2)];
  memcpy(raw2, &v2, sizeof(raw2));
  CHECK(rememberedParseSlot(raw2, sizeof(raw2), &p1, &p2) == RememberedLoad::V2);
  CHECK_STR(p2.password, "PB");
  // Wrong magic for the size is never accepted.
  uint32_t badMagic = kRememberedMagicV1;
  memcpy(raw2, &badMagic, sizeof(badMagic));
  CHECK(rememberedParseSlot(raw2, sizeof(raw2), &p1, &p2) == RememberedLoad::None);
  uint32_t badMagic1 = kRememberedMagicV2;
  memcpy(raw1, &badMagic1, sizeof(badMagic1));
  CHECK(rememberedParseSlot(raw1, sizeof(raw1), &p1, &p2) == RememberedLoad::None);

  // Book keyed only by key: same display name, two independent passwords.
  RememberedBook book;
  RememberedV1 old;
  CHECK(book.loadRaw(0, raw1 + 0, 0, &old) == RememberedLoad::None);   // garbage/empty slot
  uint8_t rawOld[sizeof(RememberedV1)];
  memcpy(rawOld, &v1, sizeof(rawOld));
  CHECK(book.loadRaw(0, rawOld, sizeof(rawOld), &old) == RememberedLoad::V1);
  CHECK_EQ(book.count(), 0);   // a v1 record is NOT usable until migrated
  bool wrote = false;
  CHECK(book.migrateLegacyWithKey(0, old, kA, &wrote) == RememberedMigration::Migrated);
  CHECK(wrote);
  char pw[16] = "";
  CHECK(book.passwordForKey(kA, pw, sizeof(pw)));
  CHECK_STR(pw, "PA");
  CHECK(!book.passwordForKey(kB, pw, sizeof(pw)));
  CHECK(book.remember(kB, "RPTR", "PB"));
  CHECK(book.passwordForKey(kA, pw, sizeof(pw)));
  CHECK_STR(pw, "PA");
  CHECK(book.passwordForKey(kB, pw, sizeof(pw)));
  CHECK_STR(pw, "PB");
  CHECK_EQ(book.count(), 2);
  // Re-loading a saved v2 record restores by key.
  RememberedBook reload;
  const int slotB = book.findKey(kB);
  CHECK(slotB >= 0);
  const RememberedV2 saved = book.slots[slotB];
  CHECK(reload.loadRaw(2, (const uint8_t*)&saved, sizeof(saved)) == RememberedLoad::V2);
  CHECK(reload.passwordForKey(kB, pw, sizeof(pw)));
  CHECK_STR(pw, "PB");
  // Forget one key only; the other still has its own password.
  int slot = -1;
  CHECK(book.forget(kA, &slot));
  CHECK(!book.hasKey(kA));
  CHECK(book.hasKey(kB));
  CHECK(!book.forget(kA));
  // Migrating a second old record to an already-saved key does not overwrite it.
  bool wrote2 = true;
  CHECK(book.migrateLegacyWithKey(3, old, kB, &wrote2) == RememberedMigration::AlreadySaved);
  CHECK(!wrote2);
  CHECK(book.passwordForKey(kB, pw, sizeof(pw)));
  CHECK_STR(pw, "PB");
}

// ------------------------------------------------------------------------------------------- P3-2
static void testP32LoginHistory() {
  PingLoginHistory h;
  uint8_t k1[kPubKeyBytes], k2[kPubKeyBytes];
  fillKey(k1, 0x55);
  fillKey(k2, 0x66);
  h.noteSent(k1, 0xFFFFFF00u, 6000);
  uint32_t until = 0;
  CHECK(h.holdAt(k1, 0xFFFFFFF0u, &until));
  CHECK_EQ(until, 0x00001670u);
  CHECK(!h.holdAt(k1, 0x00001670u));
  CHECK(!h.holdAt(k2, 0xFFFFFFF0u));
  CHECK(!h.holdAt(nullptr, 0));
  h.noteSent(k1, 2000, 6000);
  h.noteSent(k1, 5000, 6000);   // same key replaces its window
  CHECK(h.holdAt(k1, 10999));
  CHECK(!h.holdAt(k1, 11000));

  // A restarted Ping to the same key keeps Login in Send and never accepts the old LOGIN_OK.
  PingMachine m;
  PingConfig a = cfg(true, 0, PingPasswordSource::Blank, false);
  CHECK(m.start(a, 1000));
  m.noteSent(0, 1000, loginDeadlineMs(6000));   // until 9500
  CHECK(m.step() == PingStep::Login && m.waiting());
  m.cancel(1100);
  PingConfig b = a;
  b.passwordSource = PingPasswordSource::Typed;
  b.hasSavedPassword = false;
  CHECK(m.start(b, 1200));
  CHECK(m.phase() == PingPhase::Send);
  CHECK(m.needsSend());
  CHECK(m.result().waitEarlierLogin);
  CHECK(m.heldForEarlierLogin(1200));
  PingSheetRow row;
  CHECK(pingSheetLineAt(m.result(), 0, &row));
  CHECK_STR(row.label, kPingWaitingEarlierLogin);
  CHECK(strstr(row.label, "\xE2\x80\x94") == nullptr);   // plain text, no em dash
  // A send reported while still held is refused, and the old reply cannot be credited.
  m.noteSent(0, 1200, loginDeadlineMs(6000));
  CHECK(m.phase() == PingPhase::Send);
  CHECK_EQ(m.result().packets, 0);
  CHECK(!m.onLoginReply(okLogin(), 0, false, 1300));
  CHECK(!m.result().loginOk);
  CHECK(m.heldForEarlierLogin(9499));
  CHECK(!m.heldForEarlierLogin(9500));
  CHECK(!m.onLoginReply(okLogin(), 0, false, 9499));
  // Its own login sent after the window is accepted.
  m.noteSent(0, 9500, loginDeadlineMs(6000));
  CHECK(m.waiting());
  CHECK_EQ(m.result().packets, 1);
  CHECK(m.onLoginReply(okLogin(), 0, false, 9600));
  CHECK(m.result().loginOk);

  // The shared history is the one RPTR Manage uses too: the Ping records its real wait, and a
  // Manage login to the same key sees the same hold.
  PingLoginHistory shared;
  PingMachine m2;
  PingConfig c = cfg(true, 0, PingPasswordSource::Saved, true);
  CHECK(m2.start(c, 1000, &shared));
  m2.noteSent(0, 1000, loginDeadlineMs(6500));
  CHECK(shared.holdAt(c.key, 9999, &until));
  CHECK_EQ(until, 10000);
  CHECK(!shared.holdAt(c.key, 10000));
  CHECK(!shared.holdAt(k2, 2000));
  CHECK_EQ(m2.deadlineMs(), 1000u + loginDeadlineMs(6500));
}

// ------------------------------------------------------------------------------------------- P3-3
static void testP33CancelledDrain() {
  PingMachine m;
  PingConfig c = cfg(true, 0, PingPasswordSource::Blank, false);
  CHECK(m.start(c, 1000));
  m.noteSent(0, 1000, loginDeadlineMs(6000));   // deadline 9500
  m.cancel(1100);
  // The drain covers the cancelled step's own deadline, then stops.
  CHECK(m.cancelledMatches(true, 0, 1100));
  CHECK(m.cancelledMatches(true, 0, 9499));
  CHECK(!m.cancelledMatches(true, 0, 9500));
  CHECK(!m.cancelledMatches(false, 0, 2000));
  // A cancelled Ping cancelled during Send has nothing in flight to drain.
  PingMachine m2;
  CHECK(m2.start(c, 1000));
  m2.cancel(1100);
  CHECK(!m2.cancelledMatches(true, 0, 1200));

  // A RPTR Manage login in progress to the same key gets the untagged LOGIN_OK first.
  CHECK(!pingCancelledReplyTaken(true, true, true));
  CHECK(pingCancelledReplyTaken(true, false, true));
  CHECK(pingCancelledReplyTaken(true, true, false));
  CHECK(!pingCancelledReplyTaken(false, false, true));
}

// ------------------------------------------------------------------------------------------- P3-4
static void advanceToTrace(PingMachine& m, uint32_t t0) {
  PingConfig c = cfg(true, 0, PingPasswordSource::Blank, false);
  m.start(c, t0);
  m.noteSent(0, t0, loginDeadlineMs(3000));
  m.onLoginReply(okLogin(), 0, false, t0 + 10);
  m.noteSent(11, t0 + 10, 8000);
  Status st;
  st.valid = true;
  st.battMv = 4110;
  st.uptimeSec = 60;
  st.lastSnr4 = 24;
  m.onStatusReply(st, 32, true, t0 + 20);
  m.noteSent(12, t0 + 20, 8000);
  PingTelemetry tm;
  tm.valid = true;
  tm.haveVoltage = true;
  tm.voltageMv = 4100;
  m.onTelemetryReply(tm, t0 + 30);
  m.noteSent(13, t0 + 30, 8000);
  PingNeighbours nb;
  nb.valid = true;
  m.onNeighboursReply(nb, t0 + 40);
  m.noteSent(14, t0 + 40, 8000);
  PingOwnerInfo oi;
  oi.valid = true;
  m.onOwnerInfoReply(oi, t0 + 50);
  m.noteSent(15, t0 + 50, 8000);
  PingAnonRegions ar;
  ar.valid = true;
  m.onAnonRegionsReply(ar, t0 + 60);
  m.prepareTrace(t0 + 60);
  m.noteSent(0xABCDu, t0 + 60, 0);
}

static void testP34TraceTags() {
  PingMachine m;
  advanceToTrace(m, 1000);
  CHECK(m.step() == PingStep::Trace && m.waiting());
  CHECK(m.traceTagOwned(0xABCDu, 1070));
  CHECK(!m.traceTagOwned(0x1111u, 1070));
  PingTrace tr;
  tr.valid = true;
  CHECK(m.onTraceReply(tr, 1100));
  CHECK(m.phase() == PingPhase::Done);
  // A duplicate after a normal finish is still the Ping's and is dropped.
  CHECK(m.traceTagOwned(0xABCDu, 1200));
  CHECK(!m.traceTagOwned(0x2222u, 1200));

  // Cancelled during Trace: the tag stays the Ping's (consumer drops it).
  PingMachine m2;
  advanceToTrace(m2, 1000);
  m2.cancel(1100);
  CHECK(m2.phase() == PingPhase::Cancelled);
  CHECK(m2.traceTagOwned(0xABCDu, 1101));
  CHECK(!m2.traceTagOwned(0x9999u, 1101));

  // Timed out Trace: a late reply is still dropped by the Ping tag.
  PingMachine m3;
  advanceToTrace(m3, 1000);
  const uint32_t deadline = m3.deadlineMs();
  CHECK(!m3.onTimeout(deadline - 1));
  CHECK(!m3.onTimeout(deadline));
  CHECK(m3.phase() == PingPhase::Done);
  CHECK(m3.traceTagOwned(0xABCDu, deadline + 100));
  CHECK(!m3.traceTagOwned(0x3333u, deadline + 100));
}

// ------------------------------------------------------------------------------------------- P3-5
static void testP35Deadlines() {
  CHECK_EQ(loginDeadlineMs(0), kLoginExtraMs);
  CHECK_EQ(loginDeadlineMs(6000), 8500);
  CHECK_EQ(requestDeadlineMs(1000, kLoginExtraMs, kStatusMinMs), kStatusMinMs);
  CHECK_EQ(requestDeadlineMs(6000, kLoginExtraMs, kStatusMinMs), 8500);

  // A login through one relay answered after 8.8 s by flood: est 6500 + 2500 = 9000 ms.
  PingMachine m;
  PingConfig c = cfg(true, 0, PingPasswordSource::Saved, true);
  CHECK(m.start(c, 1000));
  m.noteSent(0, 1000, loginDeadlineMs(6500));
  CHECK_EQ(m.deadlineMs(), 10000);
  CHECK(!m.onTimeout(9799));
  CHECK(m.onLoginReply(okLogin(), 0, false, 9800));   // 8.8 s after 1000
  CHECK(m.result().loginOk);
  CHECK(m.step() == PingStep::Status);
  // A request step uses upstream's est plus kLoginExtraMs, never under the 8 s floor.
  m.noteSent(11, 9800, requestDeadlineMs(2000, kLoginExtraMs, kStatusMinMs));
  CHECK_EQ(m.deadlineMs(), 9800 + 8000);
  m.noteSent(0, 9800, 0);   // wrong phase: ignored
  // A request with a long upstream est gets est + kLoginExtraMs.
  Status st;
  st.valid = true;
  st.battMv = 4110;
  m.onStatusReply(st, 0, false, 9900);
  m.noteSent(12, 9900, requestDeadlineMs(7000, kLoginExtraMs, kStatusMinMs));
  CHECK_EQ(m.deadlineMs(), 9900 + 9500);

  // The Login step timeout is the same value recorded in the P3-2 history window.
  PingMachine m2;
  PingLoginHistory shared;
  CHECK(m2.start(c, 1000, &shared));
  m2.noteSent(0, 1000, loginDeadlineMs(6200));
  CHECK_EQ(m2.deadlineMs(), 9700);
  CHECK(shared.holdAt(c.key, 9699));
  CHECK(!shared.holdAt(c.key, 9700));
  CHECK(m2.onTimeout(9699) == false);
  CHECK(m2.onTimeout(9700) == true);   // direct -> one flood retry, still in Login
  // The flood retry records its own new window.
  m2.noteSent(0, 9700, loginDeadlineMs(6300));
  CHECK(shared.holdAt(c.key, 18499));
  CHECK(!shared.holdAt(c.key, 18500));
}

// ------------------------------------------------------------------------------------------- P3-6
static void testP36AnonBudget() {
  AnonBudget b;
  uint8_t k[kPubKeyBytes];
  fillKey(k, 7);
  const uint32_t t[5] = {1000, 2000, 3000, 4000, 5000};
  // Five noteSent calls: the fifth is ignored because the budget is full, so the repeater's own
  // window at t1 + 180 s is not slid forward by a refused send (the sweep proof check).
  for (int i = 0; i < 5; ++i) b.noteSent(k, t[i]);
  CHECK(b.canSend(k, 1000 + kAnonWindowMs));
  CHECK(!b.canSend(k, 1000 + kAnonWindowMs - 1));
  CHECK_EQ(b.waitSeconds(k, 1000 + kAnonWindowMs - 1), 1);

  // Only an allowed send spends a slot: four allowed sends fill it; the fifth is refused and not
  // recorded, and the oldest expires at exactly 180 s.
  AnonBudget c;
  for (int i = 0; i < 4; ++i) {
    uint32_t wait = 0;
    CHECK(c.canSend(k, t[i], &wait));
    CHECK_EQ(wait, 0);
    c.noteSent(k, t[i]);
  }
  uint32_t wait = 0;
  CHECK(!c.canSend(k, 5000, &wait));
  CHECK(wait > 0);
  c.noteSent(k, 5000);   // ignored
  CHECK(!c.canSend(k, 1000 + kAnonWindowMs - 1));
  CHECK(c.canSend(k, 1000 + kAnonWindowMs));

  // RPTR Manage's pre-login page shows the honest retry text when the shared budget refuses.
  AnonFacts a;
  a.rateLimited = true;
  a.retrySec = 42;
  ScreenIn in;
  in.page = Page::Repeater;
  in.loggedIn = false;
  in.anon = &a;
  ScreenOut out;
  buildScreen(in, &out);
  bool found = false;
  for (int i = 0; i < out.count; ++i) {
    if (strcmp(out.rows[i].label, "Regions") == 0 &&
        strcmp(out.rows[i].value, "rate limited, try again in 42 s") == 0) {
      found = true;
    }
  }
  CHECK(found);
}

// ------------------------------------------------------------------------------------------- P3-7
static void loginNoAnswerToAnon(PingMachine& m, uint32_t t0) {
  const uint32_t t1 = t0 + kPingStepTimeoutMs;
  const uint32_t t2 = t1 + kPingStepTimeoutMs;
  m.noteSent(0, t0);
  CHECK(m.onTimeout(t1));   // direct -> one flood retry
  m.noteSent(0, t1);
  CHECK(!m.onTimeout(t2));
  CHECK(m.step() == PingStep::AnonOwner);
  m.noteSent(3, t2);
  PingAnonOwner ao;
  ao.valid = true;
  ao.name[0] = '\0';
  snprintf(ao.name, sizeof(ao.name), "RPT");
  CHECK(m.onAnonOwnerReply(ao, t2 + 100));
  m.noteSent(4, t2 + 100);
  PingAnonRegions ar;
  ar.valid = true;
  CHECK(m.onAnonRegionsReply(ar, t2 + 200));
  CHECK(m.step() == PingStep::Trace);
  CHECK(m.prepareTrace(t2 + 200));
  m.noteSent(5, t2 + 200);
  CHECK(!m.onTimeout(t2 + 200 + m.tracePlan().timeoutMs));
  CHECK(m.phase() == PingPhase::Done);
}

static void testP37NoAnswerWording() {
  // Typed password with an old saved record for the same contact: the sheet follows the password
  // actually tried, never the old saved one.
  PingMachine m;
  PingConfig c = cfg(true, 0, PingPasswordSource::Typed, true);
  c.hasSavedPassword = true;
  CHECK(m.start(c, 1000));
  loginNoAnswerToAnon(m, 1000);
  CHECK(m.result().anyAnswered);
  CHECK_STR(pingHonestResult(m.result()), kPingNoAnswerTyped);
  CHECK(strcmp(pingHonestResult(m.result()), kPingNoAnswerSaved) != 0);

  PingMachine saved;
  PingConfig cs = cfg(true, 0, PingPasswordSource::Saved, true);
  CHECK(saved.start(cs, 1000));
  loginNoAnswerToAnon(saved, 1000);
  CHECK_STR(pingHonestResult(saved.result()), kPingNoAnswerSaved);

  PingMachine guest;
  PingConfig cg = cfg(true, 0, PingPasswordSource::Blank, false);
  CHECK(guest.start(cg, 1000));
  loginNoAnswerToAnon(guest, 1000);
  CHECK_STR(pingHonestResult(guest.result()), kPingNoAnswerReachable);

  // No anonymous answer at all.
  PingMachine typedNone;
  PingConfig ct = cfg(false, 0, PingPasswordSource::Typed, true);
  CHECK(typedNone.start(ct, 1000));
  typedNone.noteSent(0, 1000);
  CHECK(!typedNone.onTimeout(1000 + kPingStepTimeoutMs));
  CHECK_STR(pingHonestResult(typedNone.result()), kPingNoAnswerTyped);

  PingMachine blankNone;
  PingConfig cb = cfg(false, 0, PingPasswordSource::Blank, false);
  CHECK(blankNone.start(cb, 1000));
  blankNone.noteSent(0, 1000);
  CHECK(!blankNone.onTimeout(1000 + kPingStepTimeoutMs));
  CHECK_STR(pingHonestResult(blankNone.result()), kPingNoAnswerNothing);
}

// ------------------------------------------------------------------------------------------- P3-8
static void testP38StatusRoute() {
  // A route learned from the flood login (0-hop PATH_RETURN) makes Status direct, so the sheet
  // shows SNR both ways.
  PingMachine m;
  PingConfig c = cfg(false, 0, PingPasswordSource::Blank, false);
  CHECK(m.start(c, 1000));
  m.noteSent(0, 1000);
  const uint8_t empty[1] = {0};
  m.onRouteLearned(empty, 0, 1050);
  CHECK(m.routeKnown());
  CHECK(m.onLoginReply(okLogin(), 0, false, 1100));
  m.noteSent(11, 1100);
  Status st;
  st.valid = true;
  st.battMv = 4110;
  st.uptimeSec = 60;
  st.lastSnr4 = 24;
  CHECK(m.onStatusReply(st, 32, true, 1200));
  CHECK(rowHas(m.result(), "SNR", "SNR 6.00/8.00 dB"));

  // If the route is learned only after Status was sent, Status really went flood/unknown, so the
  // sheet keeps Last SNR.
  PingMachine m2;
  CHECK(m2.start(c, 1000));
  m2.noteSent(0, 1000);
  CHECK(m2.onLoginReply(okLogin(), 0, false, 1100));
  m2.noteSent(11, 1100);
  m2.onRouteLearned(empty, 0, 1150);
  CHECK(m2.onStatusReply(st, 32, true, 1200));
  CHECK(rowHas(m2.result(), "Last SNR", "6.00 dB"));
  CHECK(!rowHas(m2.result(), "SNR", nullptr));
}

// ------------------------------------------------------------------------------ trace label size
static bool longRelayNamer(const uint8_t* hash, uint8_t len, void* ctx, char* out, size_t cap) {
  (void)hash;
  (void)len;
  if (cap == 0 || ctx == nullptr) return false;
  snprintf(out, cap, "%s", (const char*)ctx);
  return true;
}

static void testTraceLabelFitsTwoNames() {
  const char* relay = "abcdefghijklmnopqrstuvwxyzABCDE";   // 31 chars
  const char* target = "ZYXWVUTSRQPONMLKJIHGFEDCBA98765"; // 31 chars
  CHECK_EQ(strlen(relay), (size_t)kNameMax);
  CHECK_EQ(strlen(target), (size_t)kNameMax);
  uint8_t targetKey[kPubKeyBytes];
  fillKey(targetKey, 0x77);
  const uint8_t relays[1] = {0xA1};
  PingTracePlan plan;
  CHECK(buildPingTracePlan(1, relays, 1, targetKey, &plan));
  const uint8_t snrs[3] = {10, 20, 30};
  PingTrace tr;
  CHECK(parsePingTraceReply(plan, 0x1234u, 0x1234u, 0, snrs, 3, plan.path, plan.pathBytes, target,
                            longRelayNamer, (void*)relay, -60, true, &tr));
  char want[96];
  snprintf(want, sizeof(want), "%s -> %s", relay, target);
  CHECK_EQ(strlen(want), (size_t)(2 * kNameMax + 4));
  CHECK_EQ(tr.count, 4);
  CHECK_STR(tr.seg[1].label, want);   // relay -> target, full 66 characters
  CHECK_EQ(strlen(tr.seg[1].label), (size_t)(2 * kNameMax + 4));
  char wantBack[96];
  snprintf(wantBack, sizeof(wantBack), "%s -> %s", target, relay);
  CHECK_STR(tr.seg[2].label, wantBack);
}

int main() {
  testP31SavedPasswordStore();
  testP32LoginHistory();
  testP33CancelledDrain();
  testP34TraceTags();
  testP35Deadlines();
  testP36AnonBudget();
  testP37NoAnswerWording();
  testP38StatusRoute();
  testTraceLabelFitsTwoNames();
  if (g_failures != 0) {
    printf("test_s556_sweep: %d of %d checks FAILED\n", g_failures, g_checks);
    return 1;
  }
  printf("test_s556_sweep: %d checks passed\n", g_checks);
  return 0;
}
