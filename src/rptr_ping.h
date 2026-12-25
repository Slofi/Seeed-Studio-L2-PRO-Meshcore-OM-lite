// SPDX-License-Identifier: MIT
// S556: the repeater Ping's RULES — the parsers for every answer, the reply-routing rule, the
// atomic step machine, the anonymous 4-per-180-s budget, the honest top line and the sheet's rows.
//
// Protocol facts (verified in reference/meshcore-repeater-v1.18.0/MyMesh.cpp and lib/meshcore):
//   · handleLoginReq (MyMesh.cpp:90-145): blank password logs in when the sender is already in the
//     ACL, else compared to guest_password (empty by default). A refused login has NO reply.
//     The reply is 13 bytes (clock 4 + RESP_SERVER_LOGIN_OK | 0 | 0 | is_admin | permissions |
//     random 4 | FIRMWARE_VER_LEVEL) in one 16-byte AES block; MyMesh strips the clock (tag) and
//     hands the listener the other 12 bytes.
//   · handleRequest (211-377): STATUS 0x01 is RepeaterStats; TELEMETRY 0x03 is Cayenne-LPP;
//     NEIGHBOURS 0x06 is total(2)|results(2)|entries; OWNER_INFO 0x07 is firmware\nname\nowner.
//   · onAnonDataRecv (571-621): REGIONS 0x01 and OWNER 0x02 are answered ONLY to DIRECT requests,
//     carry {reply-path-len}{reply-path}, share anon_limiter(4, 180 s), and a denied request has
//     NO reply. The reply body (after MeshCore strips the reflected tag) starts with clock(4).
//   · LOGIN_OK has no request tag (its leading 4 bytes are the repeater clock), so two logins to
//     the same repeater must never be on the air together and a tag-bearing step must never treat
//     a login-shaped zero-filled answer as its own.
//
// Plain C++17, no Arduino / LVGL / MeshCore: host tests drive every rule with the system g++.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rptr_model.h"

namespace om {
namespace rptr {

// --------------------------------------------------------------------------------------- protocol
constexpr uint8_t kPingReqStatus     = 0x01;
constexpr uint8_t kPingReqTelemetry  = 0x03;
constexpr uint8_t kPingReqNeighbours = 0x06;
constexpr uint8_t kPingReqOwnerInfo  = 0x07;
constexpr uint8_t kPingAnonOwner     = 0x02;
constexpr uint8_t kPingAnonRegions   = 0x01;

constexpr int     kPingNeighbourCount  = 3;
constexpr uint8_t kPingNeighbourPrefix = 4;

constexpr uint32_t kPingStepTimeoutMs          = 6000;
constexpr uint32_t kPingTraceTimeoutMinMs      = 10000;
constexpr uint32_t kPingTraceTimeoutPerEntryMs = 2000;
constexpr uint32_t kPingTraceMaxEntries        = 63;
constexpr uint32_t kPingTraceMaxPathBytes      = 175;

constexpr int kPingMaxRegions        = 16;   // one row per region; extra names -> truncated
constexpr int kMaxPingTraceSegments  = 8;

// The three honest wordings (ported from the Tanmatsu reference):
constexpr const char* kPingNoAnswerSaved =
    "No answer to the login: the saved password may be wrong, or the repeater did not hear us.";
// S556 P3-7: the sentence follows the password that was actually tried.
constexpr const char* kPingNoAnswerTyped =
    "No answer to the login: the password may be wrong, or the repeater is out of range.";
constexpr const char* kPingNoAnswerReachable =
    "Reached, but it has a guest password: battery and status need a login (RPTR Manage).";
constexpr const char* kPingNoAnswerNothing =
    "No answer: the repeater did not hear us, or it has a guest password.";
constexpr const char* kPingRateLimited =
    "Rate limited: the repeater allows 4 anonymous requests per 180 s.";
constexpr const char* kPingPasswordPrompt =
    "Has a guest password? Enter it to read battery and status.";
constexpr const char* kPingPasswordNotSaved =
    "Not saved: no answer to this password.";

// --------------------------------------------------------------------------------- reply routing
enum class PingReplyOwner : uint8_t { None = 0, Ping, PingDropped, Session };

// A login answer still reaches the RPTR Manage session when that session is logging in to the same
// repeater (it has no tag to tell them apart); a tag-bearing answer whose reflected tag is the
// Ping's own goes to the Ping even when the session has a request out to the same key.
inline PingReplyOwner routePingReplyEx(bool ping_open, bool ping_cancelled, bool opens_with_ping_secret,
                                       bool matches_ping_step, bool is_login_answer, bool session_takes) {
  if (!opens_with_ping_secret) return session_takes ? PingReplyOwner::Session : PingReplyOwner::None;
  if (is_login_answer && session_takes) return PingReplyOwner::Session;
  if (matches_ping_step) {
    if (ping_open) return PingReplyOwner::Ping;
    if (ping_cancelled) return PingReplyOwner::PingDropped;
  }
  if (session_takes) return PingReplyOwner::Session;
  return PingReplyOwner::None;
}

// B-9: never two logins to the same repeater on the air together. S556 P3-2: the design the
// Tanmatsu got today: per repeater key remember when the last login went on the air and its real
// wait; a new Ping's Login stays unsent until that window is over, and RPTR Manage uses the same
// shared history. LOGIN_OK carries no request tag (reference/meshcore-repeater-v1.18.0/MyMesh.cpp:
// 137-144), so only waiting out the earlier window makes a new login safe.
constexpr int kPingLoginHistoryKeys = 8;
struct PingLoginHistory {
  struct Entry {
    uint8_t  key[kPubKeyBytes] = {};
    uint32_t sentMs = 0;
    uint32_t waitMs = 0;
    bool     used = false;
  };
  Entry entries[kPingLoginHistoryKeys];
  void noteSent(const uint8_t key[kPubKeyBytes], uint32_t nowMs, uint32_t waitMs);
  bool holdAt(const uint8_t key[kPubKeyBytes], uint32_t nowMs, uint32_t* untilMs = nullptr) const;
};
constexpr const char* kPingWaitingEarlierLogin = "Waiting for the earlier login to time out";

inline bool pingLoginMaySend(bool sameKeySessionLoginBusy) { return !sameKeySessionLoginBusy; }
inline bool sessionLoginMaySend(bool sameKeyPingLoginInFlight) { return !sameKeyPingLoginInFlight; }
// S556 P3-3: a cancelled Ping's reply drain consumes only its own matched, unexpired reply, and a
// session login in progress to the same key takes the untagged LOGIN_OK first.
inline bool pingCancelledReplyTaken(bool cancelled_match, bool session_login_same_key,
                                    bool is_login_answer) {
  return cancelled_match && !(session_login_same_key && is_login_answer);
}

// ---------------------------------------------------------------------------------------- parsers
// Strict LOGIN_OK parse of the 13-byte record inside its 16-byte padded block (or the raw 13 bytes):
//   clock(4 LE) | RESP_SERVER_LOGIN_OK(0) | keep-alive(0) | is_admin(0/1) | permissions(role 0..3) |
//   random(4) | FIRMWARE_VER_LEVEL. A longer plaintext (e.g. a 64-byte status) is never a login.
bool parseLoginReplyStrict(const uint8_t* plain, size_t len, LoginAnswer* out);
// Same check on the L2 Listener shape: `body` is the response after MeshCore stripped the 4-byte
// leading clock, which arrives here as `clock` (the tag). Rebuilds the padded plaintext.
bool parseLoginBodyStrict(const uint8_t* body, size_t len, uint32_t clock, LoginAnswer* out);

struct PingTelemetry {
  bool     valid       = false;
  bool     haveVoltage = false;
  uint16_t voltageMv   = 0;
  bool     haveTemp    = false;
  float    tempC       = 0.0f;
  bool     sawZeroTemp = false;
};
bool parsePingTelemetryBody(const uint8_t* body, size_t len, PingTelemetry* out);

struct PingNeighbour {
  uint8_t  prefix[6] = {};
  uint8_t  prefixLen = 0;
  uint32_t secsAgo   = 0;
  int8_t   snr4      = 0;
  char     name[32]  = "";
  bool     named     = false;
};
struct PingNeighbours {
  bool     valid   = false;
  uint16_t total   = 0;
  uint16_t results = 0;
  PingNeighbour items[kPingNeighbourCount];
  int      count   = 0;
};
using PingNamer = bool (*)(const uint8_t* hash, uint8_t hash_len, void* ctx, char* out, size_t cap);
bool parsePingNeighboursBody(const uint8_t* body, size_t len, uint8_t prefixLen, PingNamer namer,
                             void* namerCtx, PingNeighbours* out);

struct PingOwnerInfo {
  bool valid = false;
  char firmware[24] = "";
  char name[32]     = "";
  char owner[96]    = "";
};
bool parsePingOwnerInfoBody(const uint8_t* body, size_t len, PingOwnerInfo* out);

struct PingAnonOwner {
  bool     valid      = false;
  uint32_t clock      = 0;
  bool     clockValid = false;
  char     name[32]   = "";
  char     owner[96]  = "";
};
bool parsePingAnonOwnerBody(const uint8_t* body, size_t len, PingAnonOwner* out);

struct PingAnonRegions {
  bool     valid      = false;
  uint32_t clock      = 0;
  bool     clockValid = false;
  char     names[kPingMaxRegions][kRegionNameMax + 1] = {};
  int      count      = 0;
  bool     truncated  = false;
};
bool parsePingAnonRegionsBody(const uint8_t* body, size_t len, PingAnonRegions* out);

// ------------------------------------------------------------------------------------------- trace
struct PingTracePlan {
  uint8_t  path[64] = {};
  uint8_t  pathBytes = 0;
  uint8_t  entries   = 0;
  uint8_t  relays    = 0;
  uint8_t  hashSize  = 0;
  uint8_t  flags     = 0;
  uint32_t timeoutMs = kPingTraceTimeoutMinMs;
};
// relays are the stored out_path bytes (hops * hashSize); targetPub is the far repeater's key.
bool buildPingTracePlan(uint8_t hashSize, const uint8_t* relays, uint8_t relayHops,
                        const uint8_t targetPub[kPubKeyBytes], PingTracePlan* out);

// S556 P3: "%s -> %s" of two 31-byte names is 31 + 4 + 31 + NUL = 67 bytes, not 48.
constexpr int kPingTraceLabelMax = kNameMax * 2 + 5;
struct PingTraceSegment {
  char   label[kPingTraceLabelMax] = "";
  bool   haveSnr   = false;
  int8_t snr4      = 0;
  bool   dim       = false;
};
struct PingTrace {
  bool valid = false;
  int  count = 0;
  int  totalSegments = 0;
  PingTraceSegment seg[kMaxPingTraceSegments];
  uint8_t entries = 0;
  uint8_t hashSize = 0;
  uint32_t rttMs = 0;
  bool haveRtt = false;
};
bool parsePingTraceReply(const PingTracePlan& plan, uint32_t expectedTag, uint32_t tag, uint8_t flags,
                         const uint8_t* pathSnrs, uint8_t snrCount, const uint8_t* pathHashes,
                         uint8_t pathHashBytes, const char* targetName, PingNamer namer, void* namerCtx,
                         int finalSnr4, bool haveFinalSnr, PingTrace* out);

// --------------------------------------------------------------------------------- battery and clock
constexpr uint16_t kPingBatteryEmptyMv = 3300;
constexpr uint16_t kPingBatteryFullMv  = 4200;
int batteryApproxPercent(uint16_t milliVolts);
int batteryPingText(char* out, size_t cap, uint16_t milliVolts);

constexpr int32_t  kPingClockWrongSec = 300;
struct ClockOffset {
  bool     have     = false;
  bool     checked  = false;
  bool     wrong    = false;
  int32_t  deltaSec = 0;
  char     text[40] = "";
};
void pingClockInfo(uint32_t repeaterClock, uint32_t ourEpoch, bool ourClockPlausible,
                   bool ourClockTrustworthy, ClockOffset* out);

// ------------------------------------------------------------------------------------- step machine
enum class PingStep : uint8_t {
  Idle = 0, Login, Status, Telemetry, Neighbours, OwnerInfo, AnonOwner, AnonRegions, Trace, Done
};
enum class PingPhase : uint8_t { Idle = 0, Send, Wait, Done, Cancelled };

enum class PingPasswordSource : uint8_t { Blank = 0, Saved, Typed };
const char* pingPasswordSourceText(PingPasswordSource s);   // "blank" / "saved" / "typed"
const char* pingRoleText(const LoginAnswer& a);             // guest / read-only / read-write / admin

inline bool pingReplyMatchesStep(bool waiting, PingStep step, bool is_login, uint32_t tag,
                                 uint32_t expected) {
  if (!waiting) return false;
  if (step == PingStep::Login) return is_login;
  if (step == PingStep::Trace) return false;
  return !is_login && tag == expected;
}
inline bool pingReplyIsLoginForStep(bool is_login_strict, PingStep step, uint32_t tag, uint32_t expected,
                                    bool step_answer_parses) {
  if (step != PingStep::Login && step != PingStep::Trace && tag == expected && step_answer_parses)
    return false;
  return is_login_strict;
}

constexpr int      kAnonMaxRequests = 4;
constexpr uint32_t kAnonWindowMs    = 180000;
constexpr int      kAnonBudgetKeys  = 8;
struct AnonBudgetEntry {
  uint8_t  key[kPubKeyBytes] = {};
  uint8_t  count = 0;
  uint32_t stamps[kAnonMaxRequests] = {};
};
struct AnonBudget {
  AnonBudgetEntry entries[kAnonBudgetKeys];
  bool canSend(const uint8_t key[kPubKeyBytes], uint32_t nowMs, uint32_t* waitSec = nullptr) const;
  void noteSent(const uint8_t key[kPubKeyBytes], uint32_t nowMs);
  uint32_t waitSeconds(const uint8_t key[kPubKeyBytes], uint32_t nowMs) const;
};

struct PingConfig {
  uint8_t  key[kPubKeyBytes] = {};
  char     name[40]          = "";
  bool     routeKnown        = false;
  uint8_t  outPathLen        = 0xFF;
  uint8_t  outPath[64]       = {};
  bool     hasSavedPassword  = false;
  PingPasswordSource passwordSource = PingPasswordSource::Blank;
  uint8_t  directHashBytes   = 2;
  uint32_t ourEpoch          = 0;
  bool     ourClockPlausible = false;
  bool     ourClockTrustworthy = false;
};

struct PingResult {
  bool     active    = false;
  bool     cancelled = false;
  bool     finished  = false;
  uint8_t  packets   = 0;
  uint32_t startedMs = 0;
  uint32_t elapsedMs = 0;
  char     name[40]  = "";
  uint8_t  key[kPubKeyBytes] = {};
  bool     hasSavedPassword  = false;
  PingPasswordSource passwordSource = PingPasswordSource::Blank;
  bool     initialRouteKnown = false;
  bool     routeKnown        = false;
  uint8_t  routeLen          = 0xFF;
  uint8_t  initialHops       = 0;
  bool     passwordNotSavedNoAnswer = false;
  // S556 P3-2: the Login step is in Send waiting for the earlier login's window to pass.
  bool     waitEarlierLogin = false;
  // S556 P3-8: the route the Status request actually used (0 hops direct -> SNR both ways).
  bool     statusRouteKnown = false;
  uint8_t  statusHops       = 0;

  PingStep step = PingStep::Idle;
  uint8_t  stepIndex = 0;
  uint8_t  stepTotal = 0;
  char     stepText[16] = "";

  // Login
  bool     loginTried       = false;
  bool     loginAnswered    = false;
  bool     loginOk          = false;
  bool     loginAdmin       = false;
  bool     loginLegacy      = false;
  uint8_t  loginPermissions = 0;
  uint8_t  loginFwLevel     = 0;
  uint32_t loginClock       = 0;
  bool     loginClockValid  = false;
  bool     loginHaveRtt     = false;
  uint32_t loginRttMs       = 0;
  bool     loginHaveSignal  = false;
  int8_t   loginSignal4     = 0;
  bool     loginFloodRetried = false;
  ClockOffset clock;

  // Logged-in answers
  bool     statusTried      = false;
  bool     statusAnswered   = false;
  bool     statusHaveOurSnr = false;
  int8_t   statusOurSnr4    = 0;
  Status   status;
  bool     telemetryTried   = false;
  bool     telemetryAnswered = false;
  PingTelemetry telemetry;
  bool     neighboursTried    = false;
  bool     neighboursAnswered = false;
  PingNeighbours neighbours;
  bool     ownerInfoTried    = false;
  bool     ownerInfoAnswered = false;
  PingOwnerInfo ownerInfo;

  // Anonymous answers
  bool     anonOwnerTried = false;
  bool     anonOwnerAnswered = false;
  bool     anonOwnerRateLimited = false;
  bool     anonOwnerSkipped = false;
  uint32_t anonOwnerRetrySec = 0;
  PingAnonOwner anonOwner;
  bool     anonRegionsTried = false;
  bool     anonRegionsAnswered = false;
  bool     anonRegionsRateLimited = false;
  bool     anonRegionsSkipped = false;
  uint32_t anonRegionsRetrySec = 0;
  PingAnonRegions anonRegions;

  // Trace
  bool     traceTried    = false;
  bool     traceAnswered = false;
  bool     traceSkipped  = false;
  uint32_t traceTag      = 0;
  char     traceSkipReason[40] = "";
  PingTrace trace;

  bool anyAnswered = false;
};

const char* pingHonestResult(const PingResult& r);
bool pingPasswordProminent(const PingResult& r);

// S556 password rules (host-testable, and the device glue calls exactly these):
//   Save ONLY after LOGIN_OK with a typed password, and only when RPTR Manage's remember rule
//   allows it (today: a non-empty password after a successful login; there is no separate toggle).
constexpr bool pingShouldSavePassword(bool loginOk, PingPasswordSource src, bool rememberRuleAllows) {
  return loginOk && src == PingPasswordSource::Typed && rememberRuleAllows;
}
// A typed password that got no answer is NOT saved, and the sheet says so.
constexpr bool pingPasswordNotSavedNoAnswer(PingPasswordSource src, bool loginOk, bool loginAnswered) {
  return src == PingPasswordSource::Typed && !loginOk && !loginAnswered;
}
// Entering an empty password in the Ping field means "clear the saved password for this key,
// then Ping a blank guest login again" — after the one-line confirmation.
constexpr bool pingEmptyPasswordClearsSaved(bool typedEmpty) { return typedEmpty; }

class PingMachine {
 public:
  PingMachine() { reset(); }
  void reset();
  // S556 P3-2: `sharedHistory` is the per-key login history shared with RPTR Manage. nullptr uses
  // the machine's own history (host tests).
  bool start(const PingConfig& cfg, uint32_t nowMs, PingLoginHistory* sharedHistory = nullptr);
  bool running() const { return ph_ == PingPhase::Send || ph_ == PingPhase::Wait; }
  bool needsSend() const { return ph_ == PingPhase::Send; }
  bool waiting() const { return ph_ == PingPhase::Wait; }
  PingPhase phase() const { return ph_; }
  PingStep  step() const { return st_; }
  const PingResult& result() const { return r_; }
  uint32_t expectedTag() const { return expected_tag_; }
  uint32_t deadlineMs() const { return deadline_ms_; }
  bool routeKnown() const { return route_len_ != 0xFF; }
  uint8_t routeLen() const { return route_len_; }
  const uint8_t* routeBytes() const { return route_; }
  bool loginIsFlood() const { return login_flood_; }
  const PingTracePlan& tracePlan() const { return plan_; }
  bool tracePlanReady() const { return plan_ready_; }
  bool prepareTrace(uint32_t nowMs);

  // S556 P3-2: true while Login must stay unsent because an earlier login to this key may still be
  // answered; updates result().waitEarlierLogin for the sheet.
  bool heldForEarlierLogin(uint32_t nowMs);
  // S556 P3-4: true when this trace tag is the Ping's own (active Trace, cancelled drain, or the
  // trace it just finished/timed out).
  bool traceTagOwned(uint32_t tag, uint32_t nowMs) const;

  // S556 P3-5: `waitMs` is this step's real deadline from upstream's est (0 keeps the old constant
  // for host callers; the glue always passes the computed value except for Trace, which uses its
  // own plan timeout).
  void noteSent(uint32_t tag, uint32_t nowMs, uint32_t waitMs = 0);
  void noteSendFailed(uint32_t nowMs);

  bool onLoginReply(const LoginAnswer& a, int signalSnr4, bool haveSignal, uint32_t nowMs);
  bool onStatusReply(const Status& s, int ourSnr4, bool haveOurSnr, uint32_t nowMs);
  bool onTelemetryReply(const PingTelemetry& t, uint32_t nowMs);
  bool onNeighboursReply(const PingNeighbours& n, uint32_t nowMs);
  bool onOwnerInfoReply(const PingOwnerInfo& o, uint32_t nowMs);
  bool onAnonOwnerReply(const PingAnonOwner& o, uint32_t nowMs);
  bool onAnonRegionsReply(const PingAnonRegions& regs, uint32_t nowMs);
  bool onAnonRateLimited(uint32_t waitSec, uint32_t nowMs);
  bool onTraceReply(const PingTrace& tr, uint32_t nowMs);
  bool onBadReply(uint32_t nowMs);

  bool onTimeout(uint32_t nowMs);
  void onRouteLearned(const uint8_t* path, uint8_t pathLen, uint32_t nowMs);
  void cancel(uint32_t nowMs);
  // S556 P3-3: the cancelled reply drain ends at the cancelled step's own deadline.
  bool cancelledMatches(bool is_login, uint32_t tag, uint32_t nowMs) const;

 private:
  void enterStep(PingStep ns, uint32_t nowMs);
  void advance(uint32_t nowMs);
  void finish(uint32_t nowMs);
  void refreshProgress();
  void skipRouteDependent(const char* reason);
  uint32_t ourEpochAt(uint32_t nowMs) const;

  PingResult r_;
  PingPhase  ph_ = PingPhase::Idle;
  PingStep   st_ = PingStep::Idle;
  uint32_t   deadline_ms_ = 0;
  uint32_t   expected_tag_ = 0;
  uint8_t    route_[64] = {};
  uint8_t    route_len_ = 0xFF;
  bool       login_flood_ = false;
  bool       plan_ready_ = false;
  PingTracePlan plan_;
  uint8_t    started_count_ = 0;
  uint32_t   our_epoch_ = 0;
  bool       our_plausible_ = false;
  bool       our_trustworthy_ = false;
  uint8_t    direct_hash_bytes_ = 2;
  PingStep   cancelled_step_ = PingStep::Idle;
  uint32_t   cancelled_tag_ = 0;
  uint32_t   cancelled_deadline_ms_ = 0;
  uint32_t   attempt_sent_ms_ = 0;
  PingLoginHistory own_history_;
  PingLoginHistory* shared_history_ = nullptr;
  bool       login_held_ = false;
  uint32_t   login_hold_until_ = 0;
  uint32_t   last_trace_tag_ = 0;   // P3-4: survives start(), dropped if it comes back late
};

// --------------------------------------------------------------------------------------- sheet rows
struct PingSheetRow {
  char label[96] = "";
  char value[64] = "";
  bool dim = false;
  bool passwordAction = false;   // the one tappable Password row
};
int  pingSheetLineCount(const PingResult& r);
bool pingSheetLineAt(const PingResult& r, int index, PingSheetRow* out);
// Index of the Password action row, or -1 when there is none (never for a real result).
int  pingPasswordRowIndex(const PingResult& r);

}  // namespace rptr
}  // namespace om
