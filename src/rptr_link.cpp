// SPDX-License-Identifier: MIT
// EST-358: the RPTR radio link, see rptr_link.h. Every call into MeshCore here is a public API:
//   discovery   Mesh::createControlData() + Mesh::sendZeroHop()  (the companion's own
//               CMD_SEND_CONTROL_DATA handler is exactly createControlData(&frame[1], len-1) +
//               sendZeroHop, MyMesh.cpp)
//   login       BaseChatMesh::sendLogin()   (the CMD_SEND_LOGIN handler's own call)
//   status      BaseChatMesh::sendRequest(REQ_TYPE_GET_STATUS)   (the CMD_SEND_STATUS_REQ call)
//   CLI         BaseChatMesh::sendCommandData(..., TXT_TYPE_CLI_DATA, line)   (the CMD_SEND_TXT_MSG
//               path for a CLI text frame)
// No lib/ file is edited. The answers are caught by mesh_link.cpp's listener.
#include "rptr_link.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#include <Mesh.h>
#include <helpers/BaseChatMesh.h>

#include "MyMesh.h"   // the_mesh (declared extern there) and ContactInfo
#include "mesh_link.h"   // meshLinkReady()
#include "mesh_path.h"  // decodeOutPathLen: the encoded route byte
#include "timekeeper.h"  // the heard stamp a scan row shows

namespace om {

// mesh_link.cpp owns the one MyMesh and keeps it file-local; this is its only door out (defined in
// mesh_link.cpp next to meshLinkBegin).
MyMesh& rptrMesh();

namespace {

using namespace rptr;

// The discovery control-data types (MyMesh.h of the companion and every MeshCore example).
constexpr uint8_t kCtlDiscoverReq = 0x80;
constexpr uint8_t kCtlDiscoverResp = 0x90;
// The request's filter byte: bit N asks nodes of ADV_TYPE_N.
constexpr uint8_t kDiscoverFilterRepeater = (uint8_t)(1u << ADV_TYPE_REPEATER);

FoundList s_found;
LoginMachine s_login;
// S556 P3-2: one shared per-key login history for both the Ping and RPTR Manage, so no two logins
// to the same repeater are ever on the air together. s_loginRefusal is the plain reason the last
// rptrLoginStart* refused (shown as the Manage toast, never a password).
rptr::PingLoginHistory s_loginHistory;
char s_loginRefusal[64] = "";
Status s_status;
uint32_t s_statusSerial = 0;
uint32_t s_statusTag = 0;
bool s_statusPending = false;
uint32_t s_statusSentMs = 0;
uint32_t s_statusDeadlineMs = 0;
bool s_statusRetried = false;   // EST-364: one automatic retry before the card says "no answer yet"
bool s_statusLogged = false;   // EST-360: the raw status bytes are logged once for Claude

// --- the anonymous nearby-regions read (EST-360) -------------------------------------------------
// One query on the air at a time. The response is matched by the sender's full key and the first
// parseable reply wins; the Sent-ack tag is deliberately not used (OverMesh's firmware quirk).
bool s_regionsPending = false;
uint8_t s_regionsKey[PUB_KEY_SIZE] = {};
int s_regionsRow = -1;
uint32_t s_regionsSentMs = 0;
uint32_t s_regionsDeadlineMs = 0;
int s_regionsQueue[kMaxFound] = {};
int s_regionsQueueLen = 0;
int s_regionsQueuePos = 0;

// --- EST-365: the anonymous owner/name read ------------------------------------------------------
// A discovery answer carries a key, not a name. simple_repeater answers ANON_REQ type 0x02 with
// "<node_name>\n<owner_info>" (handleAnonOwnerReq), so an unnamed direct responder is asked the same
// way the regions read does it: one 0-hop DIRECT request, matched on the sender's full key and the
// tag. One anonymous request is on the air at a time (regions or owner), never during a login.
bool s_namePending = false;
uint8_t s_nameKey[PUB_KEY_SIZE] = {};
uint32_t s_nameTag = 0;
int s_nameRow = -1;
uint32_t s_nameSentMs = 0;
uint32_t s_nameDeadlineMs = 0;
int s_nameQueue[kMaxFound] = {};
int s_nameQueueLen = 0;
int s_nameQueuePos = 0;
// S556: the anonymous 4-per-180-s budget per repeater key. Shared by the Ping and RPTR Manage's
// own anonymous regions/name reads, because both spend the same upstream anon_limiter slots.
rptr::AnonBudget s_pingAnonBudget;

char s_pendingPassword[kPasswordMax + 1] = "";   // held only until the answer, never logged
char s_currentName[kNameMax + 1] = "";
uint8_t s_currentKey[PUB_KEY_SIZE] = {};
bool s_haveCurrent = false;

// The reply queue: the radio is asynchronous and the shell draws once per frame, so answers are
// queued and taken by the draw. Four is more than one admin action can produce at once.
constexpr int kReplyQueue = 4;
RptrReply s_replies[kReplyQueue];
int s_replyHead = 0;
int s_replyCount = 0;
uint32_t s_replySerial = 0;
char s_lastCmd[80] = "";
uint32_t s_cliEstMs = 0;   // upstream's est_timeout for the last line sent (EST-364)
// The CLI reply carries no tag, so the only link to the command is ORDER: every line sent is kept
// here and the answer takes the oldest one. A multi-line action (silent mode, apply, or a region
// change plus its follow-up read) then names the right line for each reply. EST-364: an entry leaves
// this order when it is answered OR when the shell gives up on it (rptrForgetPending), so a lost
// answer cannot shift every later one onto the wrong command.
constexpr int kPendingCmds = 8;
char s_pending[kPendingCmds][80];
int s_pendingHead = 0;
int s_pendingCount = 0;

void pushPending(const char* line) {
  snprintf(s_pending[(s_pendingHead + s_pendingCount) % kPendingCmds], sizeof(s_pending[0]), "%s",
           line);
  if (s_pendingCount < kPendingCmds) {
    ++s_pendingCount;
  } else {
    s_pendingHead = (s_pendingHead + 1) % kPendingCmds;   // drop the oldest
  }
}

bool popPending(char* out, size_t cap) {
  if (s_pendingCount <= 0) return false;
  snprintf(out, cap, "%s", s_pending[s_pendingHead]);
  s_pendingHead = (s_pendingHead + 1) % kPendingCmds;
  --s_pendingCount;
  return true;
}

void queueReply(uint8_t kind, const char* cmd, const char* text, uint32_t nowMs) {
  RptrReply& r = s_replies[(s_replyHead + s_replyCount) % kReplyQueue];
  r.kind = kind;
  snprintf(r.cmd, sizeof(r.cmd), "%s", cmd == nullptr ? "" : cmd);
  snprintf(r.text, sizeof(r.text), "%s", text == nullptr ? "" : text);
  r.atMs = nowMs;
  if (s_replyCount < kReplyQueue) {
    ++s_replyCount;
  } else {
    s_replyHead = (s_replyHead + 1) % kReplyQueue;   // drop the oldest
  }
  ++s_replySerial;
}

// --- the remembered repeaters (NVS) --------------------------------------------------------------
// S556 P3-1: four slots "e0".."e3", now { magic "RPT2", key[32], name[32], password[16] }. The
// password is stored because auto-login needs it; no log line and no USB reply ever prints it.
// An old firmware's "RPT1" { magic, name[32], password[16] } record is the only other accepted
// shape; it is migrated only when exactly one repeater contact carries that name.
RememberedBook s_mem;
bool s_autoLogin = false;
Preferences s_prefs;
bool s_prefsOk = false;

void saveRemembered(int i) {
  if (!s_prefsOk || i < 0 || i >= kRememberedMax) return;
  char key[4] = {'e', (char)('0' + i), 0, 0};
  s_prefs.putBytes(key, &s_mem.slots[i], sizeof(RememberedV2));
}

// S556 P3-1: count repeater contacts whose name matches each old record's name in one pass over
// the contact table (no second copy of the table on the stack).
void migrateLegacyRemembered(const RememberedV1* legacy, const int* legacySlot, int legacyCount) {
  if (legacyCount <= 0) return;
  LegacyKeyMatcher matchers[kRememberedMax];
  const int total = rptrMesh().getTotalContactSlots();
  for (int idx = MAX_ANON_CONTACTS; idx < total; ++idx) {
    ContactInfo ci;
    if (!rptrMesh().getContactByIdx((uint32_t)idx, ci)) continue;
    if (ci.type != ADV_TYPE_REPEATER || ci.name[0] == 0) continue;
    for (int j = 0; j < legacyCount; ++j) {
      if (strcmp(ci.name, legacy[j].name) == 0) matchers[j].add(ci.id.pub_key);
    }
  }
  int moved = 0, kept = 0;
  for (int j = 0; j < legacyCount; ++j) {
    uint8_t key[kPubKeyBytes] = {};
    const LegacyKeyResult r = matchers[j].result(key);
    if (r != LegacyKeyResult::Unique) {
      ++kept;
      // Never guess: the old record stays in NVS unused until a later save replaces the slot. Log
      // the contact count only, never the name or the password.
      Serial.printf("[rptr] saved-password migration: old record kept unused (%d repeater contacts with that name)\n",
                    matchers[j].matches);
      continue;
    }
    bool wrote = false;
    const RememberedMigration m = s_mem.migrateLegacyWithKey(legacySlot[j], legacy[j], key, &wrote);
    if (m == RememberedMigration::Migrated && wrote) {
      saveRemembered(legacySlot[j]);
      ++moved;
    } else if (m == RememberedMigration::Full) {
      ++kept;
      Serial.println("[rptr] saved-password migration: old record kept unused (all four slots full)");
    } else {
      // Already saved by key: leave the old record untouched; it is never read.
      ++kept;
    }
  }
  Serial.printf("[rptr] saved-password migration: %d moved to key, %d kept unused\n", moved, kept);
}

void loadRemembered() {
  s_mem.clear();
  if (!s_prefsOk) return;
  RememberedV1 legacy[kRememberedMax];
  int legacySlot[kRememberedMax] = {};
  int legacyCount = 0;
  for (int i = 0; i < kRememberedMax; ++i) {
    char key[4] = {'e', (char)('0' + i), 0, 0};
    const size_t len = s_prefs.getBytesLength(key);
    if (len != sizeof(RememberedV1) && len != sizeof(RememberedV2)) continue;
    uint8_t raw[sizeof(RememberedV2)] = {};
    if (s_prefs.getBytes(key, raw, len) != (int)len) continue;
    RememberedV1 v1;
    if (s_mem.loadRaw(i, raw, len, &v1) == RememberedLoad::V1 && legacyCount < kRememberedMax) {
      legacy[legacyCount] = v1;
      legacySlot[legacyCount] = i;
      ++legacyCount;
    }
  }
  s_autoLogin = s_prefs.getBool("auto", false);
  migrateLegacyRemembered(legacy, legacySlot, legacyCount);
}

// S556 P3-1: the one save rule shared by RPTR Manage's login and the Ping's typed-password login.
// Only a non-empty password after LOGIN_OK is stored under the repeater's public key; the name is
// display only and the text never reaches a log line.
void rememberRepeaterPassword(const uint8_t key[kPubKeyBytes], const char* name,
                              const char* password) {
  if (key == nullptr || name == nullptr || name[0] == 0 || password == nullptr || password[0] == 0)
    return;
  int slot = -1;
  if (!s_mem.remember(key, name, password, &slot)) return;
  saveRemembered(slot);
  Serial.printf("[rptr] remembered key slot %d (password saved, never printed)\n", slot);
}

// --- contact lookup ------------------------------------------------------------------------------
bool findRepeater(const char* name, ContactInfo* out) {
  if (name == nullptr || name[0] == 0 || out == nullptr) return false;
  const int total = rptrMesh().getTotalContactSlots();
  for (int idx = MAX_ANON_CONTACTS; idx < total; ++idx) {
    ContactInfo ci;
    if (!rptrMesh().getContactByIdx((uint32_t)idx, ci)) continue;
    if (ci.type == ADV_TYPE_NONE || ci.name[0] == 0) continue;
    if (strcmp(ci.name, name) == 0) {
      *out = ci;
      return true;
    }
  }
  return false;
}

// S556 P3-1: the only safe identity for a saved password / Ping target is the 32-byte key.
bool findRepeaterByKey(const uint8_t key[kPubKeyBytes], ContactInfo* out) {
  if (key == nullptr || out == nullptr) return false;
  const int total = rptrMesh().getTotalContactSlots();
  for (int idx = MAX_ANON_CONTACTS; idx < total; ++idx) {
    ContactInfo ci;
    if (!rptrMesh().getContactByIdx((uint32_t)idx, ci)) continue;
    if (ci.type == ADV_TYPE_NONE || ci.name[0] == 0) continue;
    if (memcmp(ci.id.pub_key, key, PUB_KEY_SIZE) == 0) {
      *out = ci;
      return true;
    }
  }
  return false;
}

// The name of the contact whose public key starts with these bytes, or "" when none does.
const char* contactNameForKey(const uint8_t* key, int keyLen, bool* inContacts) {
  static char s_name[kNameMax + 1];
  s_name[0] = 0;
  if (inContacts) *inContacts = false;
  if (key == nullptr || keyLen <= 0) return s_name;
  const int total = rptrMesh().getTotalContactSlots();
  for (int idx = MAX_ANON_CONTACTS; idx < total; ++idx) {
    ContactInfo ci;
    if (!rptrMesh().getContactByIdx((uint32_t)idx, ci)) continue;
    if (ci.type == ADV_TYPE_NONE || ci.name[0] == 0) continue;
    if (memcmp(ci.id.pub_key, key, (size_t)keyLen) == 0) {
      snprintf(s_name, sizeof(s_name), "%s", ci.name);
      if (inContacts) *inContacts = true;
      return s_name;
    }
  }
  return s_name;
}

void hexPrefix(const uint8_t* key, int n, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  size_t at = 0;
  out[0] = 0;
  for (int i = 0; i < n && at + 3 < cap; ++i) {
    at += (size_t)snprintf(out + at, cap - at, "%02x", key[i]);
  }
}

// True when this response is one of ours: the sender is the open repeater. A login answer and a
// status reply both come from that contact.
bool fromCurrent(const ContactInfo& from) {
  return s_haveCurrent && memcmp(from.id.pub_key, s_currentKey, PUB_KEY_SIZE) == 0;
}

bool fromRegionsTarget(const ContactInfo& from) {
  return s_regionsPending && memcmp(from.id.pub_key, s_regionsKey, PUB_KEY_SIZE) == 0;
}

// Start one anonymous regions query on `idx` of the last scan. Only a 0-hop answer can be asked: the
// request travels DIRECT with an empty path, and the repeater's reply (reply-path-len 0 in the
// request payload) is a zero-hop DIRECT back to us. That is exactly why OverMesh queries only the
// 0-hop responders. The contact record is needed so MeshCore can match and decrypt the response; a
// repeater that is not in our table gets MeshCore's own temporary anon slot, as the companion's
// CMD_SEND_ANON_REQ handler does.
bool regionsStartOne(int idx) {
  // The page's anonymous regions read has priority over a background name query: both are one
  // request on the same air, and the regions answer is what the open page is waiting for. The name
  // queue stays; nameNext() resumes it once the regions answer or timeout clears the flag.
  if (s_namePending) {
    if (s_nameRow >= 0 && s_nameRow < s_found.count) {
      s_found.rows[s_nameRow].nameAsked = false;   // a later pass may ask again
    }
    s_namePending = false;
    s_nameRow = -1;
    Serial.println("[rptr] regions needs the air, the name query is dropped");
  }
  if (s_regionsPending || idx < 0 || idx >= s_found.count) return false;
  if (!meshLinkReady()) return false;
  if (s_login.busy() || s_login.loggedIn()) return false;   // the answer must not be mistaken for a login
  Found& f = s_found.rows[idx];
  if (f.keyLen < kPubKeyBytes || f.hops != 0) return false;
  // S556 P3-6: check the shared 4-per-180-s budget BEFORE transmitting. When refused, nothing goes
  // on the air and no slot is recorded; the page shows the retry time.
  uint32_t retry = 0;
  const uint32_t now = millis();
  if (!s_pingAnonBudget.canSend(f.key, now, &retry)) {
    f.regionsRateLimited = true;
    f.regionsRetrySec = retry;
    ++s_found.serial;
    char hex[16];
    hexPrefix(f.prefix, 6, hex, sizeof(hex));
    Serial.printf("[rptr] regions -> %s: not sent (anonymous rate limit, try again in %lu s)\n", hex,
                  (unsigned long)retry);
    return false;
  }

  ContactInfo ci;
  ContactInfo* known = rptrMesh().lookupContactByPubKey(f.key, PUB_KEY_SIZE);
  if (known != nullptr) {
    ci = *known;
  } else {
    memset(&ci, 0, sizeof(ci));
    memcpy(ci.id.pub_key, f.key, PUB_KEY_SIZE);
    ci.type = ADV_TYPE_NONE;      // the transient/anon kind
    ci.lastmod = rptrMesh().getRTCClock()->getCurrentTime();
    if (!rptrMesh().addContact(ci)) {
      // EST-399: the repeater's ID, never its name (rule 9).
      char id[16];
      hexPrefix(f.prefix, 6, id, sizeof(id));
      Serial.printf("[rptr] regions: no contact slot (id %s)\n", id);
      return false;
    }
    ci.out_path_len = 0;
  }
  // Always a zero-hop direct: a stored multi-hop out_path would carry the request there but the
  // repeater would answer with a zero-hop reply (reply-path-len 0), which would never come back.
  ci.out_path_len = 0;
  memset(ci.out_path, 0, sizeof(ci.out_path));

  // ANON_REQ payload: type 0x01 (ANON_REQ_TYPE_REGIONS, simple_repeater MyMesh.cpp) + reply path
  // length 0. sendAnonReq() prefixes its own 4-byte tag.
  uint8_t data[2] = {0x01, 0x00};
  uint32_t tag = 0;
  uint32_t est = 0;
  const int rc = rptrMesh().sendAnonReq(ci, data, sizeof(data), tag, est);
  if (rc == MSG_SEND_FAILED) {
    char id[16];
    hexPrefix(f.prefix, 6, id, sizeof(id));
    Serial.printf("[rptr] regions: send failed (id %s)\n", id);
    return false;
  }
  memcpy(s_regionsKey, f.key, PUB_KEY_SIZE);
  s_regionsRow = idx;
  s_regionsSentMs = now;
  s_regionsDeadlineMs = now + est + kRegionsExtraMs;
  s_regionsPending = true;
  f.regionsAsked = true;
  f.regionsRateLimited = false;
  f.regionsRetrySec = 0;
  s_pingAnonBudget.noteSent(f.key, now);
  ++s_found.serial;
  char hex[16];
  hexPrefix(f.prefix, 6, hex, sizeof(hex));
  Serial.printf("[rptr] regions -> %s: 0-hop anon request sent, deadline %lu ms\n", hex,
                (unsigned long)(est + kRegionsExtraMs));
  return true;
}

void regionsNext() {
  while (s_regionsQueuePos < s_regionsQueueLen) {
    const int idx = s_regionsQueue[s_regionsQueuePos++];
    if (regionsStartOne(idx)) return;
  }
  s_regionsQueueLen = 0;
  s_regionsQueuePos = 0;
}

// One owner/name request on a scan row. Mirrors regionsStartOne: only a full-key, 0-hop answer can
// be asked (the request is a zero-hop DIRECT and the reply must come straight back).
bool nameStartOne(int idx) {
  if (s_namePending || idx < 0 || idx >= s_found.count) return false;
  if (!meshLinkReady()) return false;
  if (s_login.busy() || s_login.loggedIn()) return false;   // not while a session is open
  if (s_regionsPending) return false;                       // one anonymous request at a time
  Found& f = s_found.rows[idx];
  if (f.keyLen < kPubKeyBytes || f.hops != 0 || f.name[0] != 0) return false;
  // S556 P3-6: the same shared budget check before an anonymous name request goes on the air.
  uint32_t retry = 0;
  const uint32_t now = millis();
  if (!s_pingAnonBudget.canSend(f.key, now, &retry)) {
    char hex[16];
    hexPrefix(f.prefix, 6, hex, sizeof(hex));
    Serial.printf("[rptr] name -> unnamed %s: not sent (anonymous rate limit, try again in %lu s)\n",
                  hex, (unsigned long)retry);
    return false;
  }

  ContactInfo ci;
  ContactInfo* known = rptrMesh().lookupContactByPubKey(f.key, PUB_KEY_SIZE);
  if (known != nullptr) {
    ci = *known;
  } else {
    memset(&ci, 0, sizeof(ci));
    memcpy(ci.id.pub_key, f.key, PUB_KEY_SIZE);
    ci.type = ADV_TYPE_NONE;
    ci.lastmod = rptrMesh().getRTCClock()->getCurrentTime();
    if (!rptrMesh().addContact(ci)) {
      Serial.printf("[rptr] name: no contact slot for %s\n", "?");
      return false;
    }
  }
  ci.out_path_len = 0;
  memset(ci.out_path, 0, sizeof(ci.out_path));

  // ANON_REQ payload: type 0x02 (owner/name) + reply path length 0.
  uint8_t data[2] = {kAnonReqOwner, 0x00};
  uint32_t tag = 0;
  uint32_t est = 0;
  const int rc = rptrMesh().sendAnonReq(ci, data, sizeof(data), tag, est);
  if (rc == MSG_SEND_FAILED) {
    Serial.println("[rptr] name: send failed");
    return false;
  }
  memcpy(s_nameKey, f.key, PUB_KEY_SIZE);
  s_nameTag = tag;
  s_nameRow = idx;
  s_nameSentMs = now;
  s_nameDeadlineMs = now + est + kRegionsExtraMs;
  s_namePending = true;
  f.nameAsked = true;
  s_pingAnonBudget.noteSent(f.key, now);
  ++s_found.serial;
  char hex[16];
  hexPrefix(f.prefix, 6, hex, sizeof(hex));
  Serial.printf("[rptr] name -> unnamed %s: owner request sent, deadline %lu ms\n", hex,
                (unsigned long)(est + kRegionsExtraMs));
  return true;
}

void nameNext() {
  if (s_namePending) return;
  while (s_nameQueuePos < s_nameQueueLen) {
    const int idx = s_nameQueue[s_nameQueuePos++];
    if (nameStartOne(idx)) return;
  }
  s_nameQueueLen = 0;
  s_nameQueuePos = 0;
}

// Queue one unnamed direct responder. Called from the discovery answer, when the row is full-key
// and 0-hop; a second answer for the same row does not queue it twice.
void nameQueueAdd(int idx) {
  if (idx < 0 || idx >= s_found.count) return;
  if (s_found.rows[idx].nameAsked) return;
  for (int i = 0; i < s_nameQueueLen; ++i) {
    if (s_nameQueue[i] == idx) return;
  }
  if (s_nameQueueLen >= kMaxFound) return;
  s_nameQueue[s_nameQueueLen++] = idx;
}

// ------------------------------------------------------------------------------------------- S556 Ping
// The one Ping device state (one Ping at a time, result kept after Done for the sheet). The radio
// calls are upstream MeshCore's own: sendLogin(), sendRequest(), sendAnonReq(), createTrace() +
// sendDirect(). No lib/ file is edited and no frame is hand-built here.
rptr::PingMachine s_ping;
uint32_t s_pingSerial = 0;
uint8_t s_pingKey[PUB_KEY_SIZE] = {};
bool s_pingHasTarget = false;
char s_pingPw[kPasswordMax + 1] = "";   // RAM only, never logged; wiped when the login step ends
bool s_pingTypedPw = false;
bool s_pingWaitingSessionLogin = false;
bool s_pingWaitingEarlierLogin = false;   // S556 P3-2: log the hold once per Ping
bool s_pingFinishLogged = false;

// A relay prefix -> a contact name ONLY when exactly one full-key contact matches.
bool pingNamer(const uint8_t* hash, uint8_t len, void* ctx, char* out, size_t cap) {
  (void)ctx;
  if (hash == nullptr || len < 1 || len > 6 || out == nullptr || cap == 0) return false;
  int matches = 0;
  char found[kNameMax + 1] = "";
  const int total = rptrMesh().getTotalContactSlots();
  for (int idx = MAX_ANON_CONTACTS; idx < total; ++idx) {
    ContactInfo ci;
    if (!rptrMesh().getContactByIdx((uint32_t)idx, ci)) continue;
    if (ci.type == ADV_TYPE_NONE || ci.name[0] == 0) continue;
    if (memcmp(ci.id.pub_key, hash, len) == 0) {
      ++matches;
      snprintf(found, sizeof(found), "%s", ci.name);
    }
  }
  if (matches != 1) return false;
  snprintf(out, cap, "%s", found);
  return true;
}

void pingWipePassword() {
  memset(s_pingPw, 0, sizeof(s_pingPw));
  s_pingTypedPw = false;
}

void pingClearPasswordIfLoginOver() {
  if (s_ping.step() != rptr::PingStep::Login || !s_ping.running()) pingWipePassword();
}

void pingFinishLog(uint32_t now) {
  (void)now;
  if (s_ping.phase() != rptr::PingPhase::Done || s_pingFinishLogged) return;
  s_pingFinishLogged = true;
  const rptr::PingResult& r = s_ping.result();
  Serial.printf("[rptr] ping: %u packet(s), %lu s\n", (unsigned)r.packets,
                (unsigned long)(r.elapsedMs / 1000u));
  pingWipePassword();
}

// Ring a step's body through the step's own parser (used only to keep a 16-byte zero-filled
// neighbour answer from being reclassified as a login answer by pingReplyIsLoginForStep).
bool pingBodyIsStepAnswer(rptr::PingStep step, const uint8_t* data, uint8_t len) {
  switch (step) {
    case rptr::PingStep::Status: {
      Status st;
      return statusParse(data, (int)len, &st);
    }
    case rptr::PingStep::Telemetry: {
      rptr::PingTelemetry t;
      return rptr::parsePingTelemetryBody(data, len, &t);
    }
    case rptr::PingStep::Neighbours: {
      rptr::PingNeighbours nb;
      return rptr::parsePingNeighboursBody(data, len, rptr::kPingNeighbourPrefix, nullptr, nullptr, &nb);
    }
    case rptr::PingStep::OwnerInfo: {
      rptr::PingOwnerInfo o;
      return rptr::parsePingOwnerInfoBody(data, len, &o);
    }
    case rptr::PingStep::AnonOwner: {
      rptr::PingAnonOwner o;
      return rptr::parsePingAnonOwnerBody(data, len, &o);
    }
    case rptr::PingStep::AnonRegions: {
      rptr::PingAnonRegions r;
      return rptr::parsePingAnonRegionsBody(data, len, &r);
    }
    default:
      return false;
  }
}

bool pingTakeResponse(const ContactInfo& from, uint32_t tag, const uint8_t* data, uint8_t len,
                      bool* handled) {
  if (!s_pingHasTarget || data == nullptr || len == 0) return false;
  if (memcmp(from.id.pub_key, s_pingKey, PUB_KEY_SIZE) != 0) return false;
  const bool active = s_ping.waiting();
  const bool cancelled = s_ping.phase() == rptr::PingPhase::Cancelled;
  if (!active && !cancelled) return false;

  rptr::LoginAnswer la;
  bool is_login = rptr::parseLoginBodyStrict(data, len, tag, &la);
  const uint32_t now = millis();
  const bool same_session = s_haveCurrent && memcmp(s_currentKey, from.id.pub_key, PUB_KEY_SIZE) == 0;

  if (cancelled) {
    // S556 P3-3: the cancelled drain is bounded by its own deadline, and a RPTR Manage login in
    // progress to the same key gets the untagged LOGIN_OK first.
    const bool session_login = is_login && same_session && s_login.busy();
    const bool match = s_ping.cancelledMatches(is_login, tag, now);
    if (rptr::pingCancelledReplyTaken(match, session_login, is_login)) {
      if (handled) *handled = true;
      return true;
    }
    return false;
  }

  const rptr::PingStep step = s_ping.step();
  const uint32_t expected = s_ping.expectedTag();
  bool step_answer_parses = false;
  if (is_login && step != rptr::PingStep::Login && step != rptr::PingStep::Trace && tag == expected) {
    step_answer_parses = pingBodyIsStepAnswer(step, data, len);
  }
  is_login = rptr::pingReplyIsLoginForStep(is_login, step, tag, expected, step_answer_parses);
  const bool want = rptr::pingReplyMatchesStep(true, step, is_login, tag, expected);

  const bool session_takes =
      same_session && (is_login ? s_login.busy() : (s_statusPending && tag == s_statusTag));
  const rptr::PingReplyOwner owner =
      rptr::routePingReplyEx(true, false, true, want, is_login, session_takes);
  if (owner == rptr::PingReplyOwner::PingDropped) {
    if (handled) *handled = true;
    return true;
  }
  if (owner != rptr::PingReplyOwner::Ping) return false;

  int8_t ourSnr4 = 0;
  const bool haveOurSnr = meshLastRxSnr4(&ourSnr4);
  bool ok = false;
  Status st;
  rptr::PingTelemetry tm;
  rptr::PingNeighbours nb;
  rptr::PingOwnerInfo oi;
  rptr::PingAnonOwner ao;
  rptr::PingAnonRegions ar;
  if (want) {
    switch (step) {
      case rptr::PingStep::Login:
        ok = is_login;
        break;
      case rptr::PingStep::Status:
        if (len >= rptr::kRepeaterStatsBytes) {
          ok = statusParse(data, (int)len, &st);
          if (ok) st.atMs = now;
        }
        break;
      case rptr::PingStep::Telemetry:
        ok = rptr::parsePingTelemetryBody(data, len, &tm);
        break;
      case rptr::PingStep::Neighbours:
        ok = rptr::parsePingNeighboursBody(data, len, rptr::kPingNeighbourPrefix, pingNamer, nullptr, &nb);
        break;
      case rptr::PingStep::OwnerInfo:
        ok = rptr::parsePingOwnerInfoBody(data, len, &oi);
        break;
      case rptr::PingStep::AnonOwner:
        ok = rptr::parsePingAnonOwnerBody(data, len, &ao);
        break;
      case rptr::PingStep::AnonRegions:
        ok = rptr::parsePingAnonRegionsBody(data, len, &ar);
        break;
      default:
        ok = false;
        break;
    }
    switch (step) {
      case rptr::PingStep::Login:
        if (ok) {
          s_ping.onLoginReply(la, (int)ourSnr4, haveOurSnr, now);
          // Save ONLY after LOGIN_OK, and only when this Ping used a typed password. The store is
          // RPTR Manage's own saved-password store and its remember rule (non-empty + logged in).
          if (rptr::pingShouldSavePassword(la.ok, s_ping.result().passwordSource, s_pingPw[0] != 0)) {
            rememberRepeaterPassword(s_pingKey, s_ping.result().name, s_pingPw);
          }
        } else {
          s_ping.onBadReply(now);
        }
        break;
      case rptr::PingStep::Status:
        if (ok) s_ping.onStatusReply(st, (int)ourSnr4, haveOurSnr, now);
        else s_ping.onBadReply(now);
        break;
      case rptr::PingStep::Telemetry:
        if (ok) s_ping.onTelemetryReply(tm, now);
        else s_ping.onBadReply(now);
        break;
      case rptr::PingStep::Neighbours:
        if (ok) s_ping.onNeighboursReply(nb, now);
        else s_ping.onBadReply(now);
        break;
      case rptr::PingStep::OwnerInfo:
        if (ok) s_ping.onOwnerInfoReply(oi, now);
        else s_ping.onBadReply(now);
        break;
      case rptr::PingStep::AnonOwner:
        if (ok) s_ping.onAnonOwnerReply(ao, now);
        else s_ping.onBadReply(now);
        break;
      case rptr::PingStep::AnonRegions:
        if (ok) s_ping.onAnonRegionsReply(ar, now);
        else s_ping.onBadReply(now);
        break;
      default:
        break;
    }
  } else {
    s_ping.onBadReply(now);
  }
  pingClearPasswordIfLoginOver();
  ++s_pingSerial;
  if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
  if (handled) *handled = true;
  return true;
}

void pingSendStep(uint32_t now) {
  if (!s_ping.needsSend()) return;
  if (!meshLinkReady()) {
    s_ping.noteSendFailed(now);
    pingClearPasswordIfLoginOver();
    ++s_pingSerial;
    if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
    return;
  }
  const rptr::PingStep step = s_ping.step();

  // S556 P3-2: LOGIN_OK has no request tag, so the Login stays unsent until the earlier login to
  // this key has timed out; the sheet shows "Waiting for the earlier login to time out".
  if (step == rptr::PingStep::Login && s_ping.heldForEarlierLogin(now)) {
    if (!s_pingWaitingEarlierLogin) {
      s_pingWaitingEarlierLogin = true;
      ++s_pingSerial;
      Serial.println("[rptr] ping: login waits for the earlier login to time out");
    }
    return;
  }
  if (step == rptr::PingStep::Login) s_pingWaitingEarlierLogin = false;

  // B-9: the Ping's login also waits while RPTR Manage is logging in to the same repeater.
  if (step == rptr::PingStep::Login && s_haveCurrent && s_login.busy() &&
      memcmp(s_currentKey, s_pingKey, PUB_KEY_SIZE) == 0) {
    if (!s_pingWaitingSessionLogin) {
      s_pingWaitingSessionLogin = true;
      Serial.println("[rptr] ping: login waits for the RPTR Manage login to this repeater");
    }
    return;
  }

  if (step == rptr::PingStep::Trace && !s_ping.tracePlanReady()) {
    if (!s_ping.prepareTrace(now)) {
      Serial.printf("[rptr] ping: trace skipped (%s)\n",
                    s_ping.result().traceSkipReason[0] ? s_ping.result().traceSkipReason : "no route");
      ++s_pingSerial;
      pingClearPasswordIfLoginOver();
      if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
      return;
    }
  }

  ContactInfo ci;
  if (!findRepeaterByKey(s_pingKey, &ci)) {
    Serial.println("[rptr] ping: contact gone; step not sent");
    s_ping.noteSendFailed(now);
    pingClearPasswordIfLoginOver();
    ++s_pingSerial;
    if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
    return;
  }
  const bool known = s_ping.routeKnown();
  if (known) {
    ci.out_path_len = s_ping.routeLen();
    memset(ci.out_path, 0, sizeof(ci.out_path));
    const uint8_t hs = (uint8_t)((ci.out_path_len >> 6) + 1);
    const uint8_t hops = (uint8_t)(ci.out_path_len & 63);
    if (hops > 0) memcpy(ci.out_path, s_ping.routeBytes(), (size_t)hops * hs);
  } else {
    ci.out_path_len = OUT_PATH_UNKNOWN;
  }

  uint32_t tag = 0;
  uint32_t est = 0;
  int rc = MSG_SEND_FAILED;
  bool flood = !known;

  switch (step) {
    case rptr::PingStep::Login: {
      if (s_ping.loginIsFlood()) {
        ci.out_path_len = OUT_PATH_UNKNOWN;   // the one flood retry
        flood = true;
      } else {
        flood = false;
      }
      rc = rptrMesh().sendLogin(ci, s_pingPw, est);
      tag = 0;   // LOGIN_OK carries no request tag; its leading 4 bytes are the repeater clock
      break;
    }
    case rptr::PingStep::Status:
      rc = rptrMesh().sendRequest(ci, rptr::kPingReqStatus, tag, est);
      break;
    case rptr::PingStep::Telemetry:
      rc = rptrMesh().sendRequest(ci, rptr::kPingReqTelemetry, tag, est);
      break;
    case rptr::PingStep::Neighbours: {
      uint8_t req[11] = {};
      req[0] = rptr::kPingReqNeighbours;
      req[1] = 0;                                  // request_version
      req[2] = (uint8_t)rptr::kPingNeighbourCount; // count
      req[3] = 0; req[4] = 0;                      // offset
      req[5] = 2;                                  // strongest first
      req[6] = rptr::kPingNeighbourPrefix;
      rptrMesh().getRNG()->random(&req[7], 4);     // packet uniqueness blob
      rc = rptrMesh().sendRequest(ci, req, (uint8_t)sizeof(req), tag, est);
      break;
    }
    case rptr::PingStep::OwnerInfo:
      rc = rptrMesh().sendRequest(ci, rptr::kPingReqOwnerInfo, tag, est);
      break;
    case rptr::PingStep::AnonOwner:
    case rptr::PingStep::AnonRegions: {
      if (!known) break;   // never flooded
      uint32_t retry = 0;
      if (!s_pingAnonBudget.canSend(s_pingKey, now, &retry)) {
        Serial.printf("[rptr] ping: step %s not sent (anonymous rate limit, try again in %lu s)\n",
                      s_ping.result().stepText, (unsigned long)retry);
        s_ping.onAnonRateLimited(retry, now);
        ++s_pingSerial;
        pingClearPasswordIfLoginOver();
        if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
        return;
      }
      uint8_t data[128] = {};
      const uint8_t hs = (uint8_t)((ci.out_path_len >> 6) + 1);
      const uint8_t hops = (uint8_t)(ci.out_path_len & 63);
      const size_t bytes = (size_t)hops * hs;
      data[0] = ci.out_path_len;   // reply path: reversed route back to us (same encoded length)
      for (uint8_t i = 0; i < hops; ++i) {
        memcpy(&data[1 + (size_t)i * hs], &ci.out_path[(size_t)(hops - 1 - i) * hs], hs);
      }
      const uint8_t type = step == rptr::PingStep::AnonOwner ? rptr::kPingAnonOwner
                                                             : rptr::kPingAnonRegions;
      // The anonymous request shape simple_repeater expects: type + {reply-path-len}{reply-path}.
      uint8_t req[130] = {};
      req[0] = type;
      memcpy(&req[1], data, 1 + bytes);
      rc = rptrMesh().sendAnonReq(ci, req, (uint8_t)(2 + bytes), tag, est);
      flood = false;
      break;
    }
    case rptr::PingStep::Trace: {
      const rptr::PingTracePlan& plan = s_ping.tracePlan();
      rptrMesh().getRNG()->random((uint8_t*)&tag, sizeof(tag));
      if (tag == 0) tag = 1;
      mesh::Packet* pkt = rptrMesh().createTrace(tag, 0, plan.flags);
      if (pkt != nullptr) {
        rptrMesh().sendDirect(pkt, plan.path, plan.pathBytes);
        rc = MSG_SEND_SENT_DIRECT;
      }
      flood = false;
      break;
    }
    default:
      break;
  }

  if (rc == MSG_SEND_FAILED) {
    Serial.printf("[rptr] ping: step %s not queued\n", s_ping.result().stepText);
    s_ping.noteSendFailed(now);
    pingClearPasswordIfLoginOver();
    ++s_pingSerial;
    if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
    return;
  }
  if (step == rptr::PingStep::AnonOwner || step == rptr::PingStep::AnonRegions) {
    s_pingAnonBudget.noteSent(s_pingKey, now);
  }
  if (step == rptr::PingStep::Login) s_pingWaitingSessionLogin = false;
  const rptr::PingResult& res = s_ping.result();
  const char* pw_src = "";
  if (step == rptr::PingStep::Login) {
    switch (res.passwordSource) {
      case rptr::PingPasswordSource::Saved: pw_src = ", saved password"; break;
      case rptr::PingPasswordSource::Typed: pw_src = ", typed password"; break;
      default: pw_src = ", blank password"; break;
    }
  }
  // S556 P3-5: upstream's est_timeout plus the same margins RPTR Manage uses (kLoginExtraMs for a
  // login, the request floor for requests), never the old fixed 6 s.
  uint32_t waitMs = 0;
  if (step == rptr::PingStep::Login) {
    waitMs = rptr::loginDeadlineMs(est);
  } else if (step == rptr::PingStep::Status || step == rptr::PingStep::Telemetry ||
             step == rptr::PingStep::Neighbours || step == rptr::PingStep::OwnerInfo ||
             step == rptr::PingStep::AnonOwner || step == rptr::PingStep::AnonRegions) {
    waitMs = rptr::requestDeadlineMs(est, rptr::kLoginExtraMs, rptr::kStatusMinMs);
  }
  s_ping.noteSent(tag, now, waitMs);
  ++s_pingSerial;
  Serial.printf("[rptr] ping: step %u/%u %s queued (%s%s)\n", (unsigned)res.stepIndex,
                (unsigned)res.stepTotal, res.stepText, flood ? "flood" : "direct", pw_src);
  Serial.printf("[rptr] ping: tag %08lx\n", (unsigned long)tag);
}

bool pingOnTraceInternal(uint32_t tag, uint8_t flags, const uint8_t* path_snrs,
                         const uint8_t* path_hashes, uint8_t path_len, int finalSnr4) {
  if (!s_pingHasTarget) return false;
  const uint32_t now = millis();
  // S556 P3-4: a trace carrying the Ping's active, cancelled or just-finished tag belongs to the
  // Ping: consume or drop it, never let it fall through to the Nodes trace sheet.
  if (!s_ping.traceTagOwned(tag, now)) return false;
  if (!s_ping.waiting() || s_ping.step() != rptr::PingStep::Trace || !s_ping.tracePlanReady())
    return true;
  if (tag != s_ping.expectedTag()) return true;
  const rptr::PingTracePlan& plan = s_ping.tracePlan();
  const uint8_t hashBytes = (uint8_t)(1u << (flags & 0x03));
  if (hashBytes != plan.hashSize) return true;
  uint8_t snrCount = hashBytes != 0 ? (uint8_t)(path_len / hashBytes) : 0;
  if (snrCount > plan.entries) snrCount = plan.entries;
  rptr::PingTrace tr;
  if (!rptr::parsePingTraceReply(plan, s_ping.expectedTag(), tag, flags, path_snrs, snrCount,
                                 path_hashes, path_len, s_ping.result().name, pingNamer, nullptr,
                                 finalSnr4, finalSnr4 != 0, &tr)) {
    return true;   // a partial/stale copy with our tag is dropped; keep waiting for the real one
  }
  s_ping.onTraceReply(tr, now);
  pingClearPasswordIfLoginOver();
  ++s_pingSerial;
  if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
  return true;
}

void pingTick(uint32_t now) {
  // A flood login can teach us the route (MeshCore's PATH_RETURN updates the contact); feed it to
  // the machine before the next send so the following requests go direct.
  if (s_ping.running() && !s_ping.routeKnown()) {
    ContactInfo ci;
    if (findRepeaterByKey(s_pingKey, &ci) && ci.out_path_len != OUT_PATH_UNKNOWN &&
        decodeOutPathLen(ci.out_path_len).known) {
      s_ping.onRouteLearned(ci.out_path, ci.out_path_len, now);
    }
  }
  if (s_ping.waiting()) {
    if (s_ping.onTimeout(now)) {
      // one flood retry: needsSend() is now true
    } else if (!s_ping.running()) {
      pingClearPasswordIfLoginOver();
      ++s_pingSerial;
      if (s_ping.phase() == rptr::PingPhase::Done) pingFinishLog(now);
    }
  }
  if (s_ping.needsSend()) pingSendStep(now);
  if (s_ping.phase() == rptr::PingPhase::Done && !s_pingFinishLogged) pingFinishLog(now);
}

bool pingBeginKey(const uint8_t key[kPubKeyBytes], const char* name, const char* typedPassword) {
  if (!meshLinkReady() || key == nullptr || name == nullptr || name[0] == 0) return false;
  if (s_ping.running()) return false;   // one Ping at a time
  ContactInfo ci;
  if (!findRepeaterByKey(key, &ci)) return false;
  if (ci.type != ADV_TYPE_REPEATER) return false;   // other node types keep the old Ping

  char localPw[kPasswordMax + 1] = "";
  rptr::PingPasswordSource src = rptr::PingPasswordSource::Blank;
  bool typed = false;
  if (typedPassword != nullptr) {
    if (typedPassword[0] == 0) return false;
    if (rptr::passwordFilter(typedPassword, localPw, sizeof(localPw)) <= 0) return false;
    src = rptr::PingPasswordSource::Typed;
    typed = true;
  } else {
    char saved[kPasswordMax + 1] = "";
    // S556 P3-1: read the saved password by this repeater's key only; a same-named contact can
    // never supply another repeater's password.
    if (rptrPasswordForKey(ci.id.pub_key, saved, sizeof(saved)) && saved[0] != 0) {
      snprintf(localPw, sizeof(localPw), "%s", saved);
      src = rptr::PingPasswordSource::Saved;
    }
    memset(saved, 0, sizeof(saved));
  }

  rptr::PingConfig cfg;
  memcpy(cfg.key, ci.id.pub_key, sizeof(cfg.key));
  snprintf(cfg.name, sizeof(cfg.name), "%s", ci.name);
  const PathSpec spec = decodeOutPathLen(ci.out_path_len);
  cfg.routeKnown = spec.known;
  cfg.outPathLen = ci.out_path_len;
  if (spec.known && spec.count > 0) {
    const size_t bytes = (size_t)spec.count * spec.hashSize;
    if (bytes <= sizeof(cfg.outPath)) memcpy(cfg.outPath, ci.out_path, bytes);
    else cfg.routeKnown = false;
  }
  cfg.hasSavedPassword = rptrPingSavedPasswordForKey(ci.id.pub_key);
  cfg.passwordSource = src;
  cfg.directHashBytes = meshPathHashBytes();
  cfg.ourEpoch = timeKeeper().now();
  cfg.ourClockPlausible = timeKeeper().realSinceBoot();
  cfg.ourClockTrustworthy = timeKeeper().realSinceBoot() && timeKeeper().source() == TimeSource::Gps;

  const uint32_t now = millis();
  // S556 P3-2: all Ping logins share the per-key history with RPTR Manage.
  s_ping.start(cfg, now, &s_loginHistory);
  memcpy(s_pingKey, ci.id.pub_key, PUB_KEY_SIZE);
  s_pingHasTarget = true;
  s_pingWaitingSessionLogin = false;
  s_pingWaitingEarlierLogin = false;
  s_pingFinishLogged = false;
  pingWipePassword();
  if (localPw[0] != 0) snprintf(s_pingPw, sizeof(s_pingPw), "%s", localPw);
  s_pingTypedPw = typed;
  memset(localPw, 0, sizeof(localPw));
  ++s_pingSerial;
  Serial.printf("[rptr] ping: started (%s password, %s route)\n",
                rptr::pingPasswordSourceText(src), cfg.routeKnown ? "direct" : "flood");
  pingSendStep(now);   // queue the first login now; the rest is driven by rptrLinkLoop
  return true;
}

bool pingBegin(const char* name, const char* typedPassword) {
  if (!meshLinkReady() || name == nullptr || name[0] == 0) return false;
  ContactInfo ci;
  if (!findRepeater(name, &ci)) return false;
  return pingBeginKey(ci.id.pub_key, ci.name, typedPassword);
}

void loginRefuse(const char* reason, uint32_t now) {
  snprintf(s_loginRefusal, sizeof(s_loginRefusal), "%s", reason != nullptr ? reason : "");
  queueReply((uint8_t)RptrReplyKind::Error, "login", reason != nullptr ? reason : "", now);
}

}  // namespace

bool rptrLinkBegin() {
  s_prefsOk = s_prefs.begin("rptr", false);
  if (!s_prefsOk) {
    Serial.println("[rptr] NVS not available: the remembered repeaters will not survive a reboot");
  }
  loadRemembered();
  Serial.printf("[rptr] ready: %d remembered repeater(s), auto-login %s\n", s_mem.count(),
                s_autoLogin ? "on" : "off");
  return true;
}

void rptrLinkLoop() {
  const uint32_t now = millis();
  s_found.tick(now);
  nameNext();   // EST-365: one unnamed responder at a time; guarded against login/regions
  if (s_namePending && (int32_t)(now - s_nameDeadlineMs) >= 0) {
    const int idx = s_nameRow;
    s_namePending = false;
    s_nameRow = -1;
    if (idx >= 0 && idx < s_found.count) {
      char hex[16];
      hexPrefix(s_found.rows[idx].prefix, 6, hex, sizeof(hex));
      Serial.printf("[rptr] name <- unnamed %s: no answer within %lu ms, keeping the hex name\n",
                    hex, (unsigned long)(now - s_nameSentMs));
    }
    ++s_found.serial;
    nameNext();
  }
  if (s_login.tick(now)) {
    Serial.printf("[rptr] login: no answer within %lu ms\n",
                  (unsigned long)(now - s_login.sentMs));
    queueReply((uint8_t)RptrReplyKind::Error, "login",
               "no answer (wrong password, or out of range)", now);
  }
  pingTick(now);   // S556: the repeater Ping deadlines and step driver
  if (s_statusPending && (int32_t)(now - s_statusDeadlineMs) >= 0) {
    s_statusPending = false;
    // EST-364: one automatic retry before the page gives up. The ticket's rule: a request without an
    // answer is NOT a refusal, so a silence reports StatusWait ("no answer yet", drawn dim) rather
    // than an Error the shell paints red as "Refused: no answer".
    const uint32_t waitedMs = now - s_statusSentMs;
    bool retried = false;
    if (!s_statusRetried && s_login.loggedIn()) {
      // rptrStatusRequest() sets its own deadline (est_timeout plus the margin, never under the
      // floor) and clears the flag, so the once-only rule is re-armed right after it.
      if (rptrStatusRequest()) {
        s_statusRetried = true;
        retried = true;
        // EST-399: the session is the one repeater the page was opened on; its name stays off the
        // wire (rule 9). The reply lines carry its ID.
        Serial.printf("[rptr] status: no answer in %lu ms, asked once more (deadline %lu ms)\n",
                      (unsigned long)waitedMs, (unsigned long)rptrStatusDeadlineMs());
      }
    }
    if (!retried) {
      queueReply((uint8_t)RptrReplyKind::StatusWait, "status", "no answer yet", now);
      Serial.printf("[rptr] status: no answer yet after %lu ms\n", (unsigned long)waitedMs);
    }
  }
  if (s_regionsPending && (int32_t)(now - s_regionsDeadlineMs) >= 0) {
    const int idx = s_regionsRow;
    s_regionsPending = false;
    s_regionsRow = -1;
    if (idx >= 0 && idx < s_found.count) {
      char hex[16];
      hexPrefix(s_found.rows[idx].prefix, 6, hex, sizeof(hex));
      Serial.printf("[rptr] regions <- %s: no answer within %lu ms\n", hex,
                    (unsigned long)(now - s_regionsSentMs));
    }
    ++s_found.serial;   // the "Reading" chip goes back to "Regions" on the glass
    regionsNext();      // ask the next queued repeater
  }
}

// ----------------------------------------------------------------------------------------------- scan
bool rptrScanStart() {
  if (!meshLinkReady()) return false;
  uint32_t tag = 0;
  rptrMesh().getRNG()->random((uint8_t*)&tag, sizeof(tag));
  uint8_t data[10];
  data[0] = kCtlDiscoverReq;   // prefix_only = 0: ask for the whole public key
  data[1] = kDiscoverFilterRepeater;
  memcpy(&data[2], &tag, 4);
  uint32_t since = 0;
  memcpy(&data[6], &since, 4);
  auto pkt = rptrMesh().createControlData(data, sizeof(data));
  if (pkt == nullptr) {
    Serial.println("[rptr] scan: no packet (pool empty)");
    return false;
  }
  rptrMesh().sendZeroHop(pkt);
  s_found.begin(tag, millis());
  // A new scan invalidates the old rows, so any regions query in flight (or queued) is dropped.
  s_regionsPending = false;
  s_regionsRow = -1;
  s_regionsQueueLen = 0;
  s_regionsQueuePos = 0;
  // EST-365: the same for the owner/name queue; the new rows start unnamed.
  s_namePending = false;
  s_nameRow = -1;
  s_nameQueueLen = 0;
  s_nameQueuePos = 0;
  Serial.printf("[rptr] scan: discover request tag %08lx, listening %lu ms\n", (unsigned long)tag,
                (unsigned long)kScanWindowMs);
  return true;
}

const FoundList& rptrScan() { return s_found; }
uint32_t rptrScanSerial() { return s_found.serial; }

bool rptrRegionsBusy() {
  return s_regionsPending || s_regionsQueuePos < s_regionsQueueLen;
}

int rptrRegionsQueryAll() {
  if (s_regionsPending || s_regionsQueuePos < s_regionsQueueLen) return 0;
  int len = 0;
  for (int i = 0; i < s_found.count && len < kMaxFound; ++i) {
    const Found& f = s_found.rows[i];
    if (f.keyLen < kPubKeyBytes || f.hops != 0) continue;   // only a direct responder can answer
    s_regionsQueue[len++] = i;
  }
  if (len == 0) return 0;
  s_regionsQueueLen = len;
  s_regionsQueuePos = 0;
  regionsNext();
  Serial.printf("[rptr] regions: asking %d direct repeater(s), one at a time\n", len);
  return len;
}

bool rptrRegionsQuery(int foundIndex) {
  if (rptrRegionsBusy()) return false;
  if (foundIndex < 0 || foundIndex >= s_found.count) return false;
  s_regionsQueueLen = 0;
  s_regionsQueuePos = 0;
  return regionsStartOne(foundIndex);
}

bool rptrOnControlData(const mesh::Packet* pkt) {
  if (pkt == nullptr || pkt->payload_len < 6) return false;
  const uint8_t* p = pkt->payload;
  if ((p[0] & 0xF0) != kCtlDiscoverResp) return false;
  const uint8_t nodeType = (uint8_t)(p[0] & 0x0F);
  if (nodeType != ADV_TYPE_REPEATER) return false;
  uint32_t tag = 0;
  memcpy(&tag, &p[2], 4);
  if (!s_found.listening || tag != s_found.tag) return false;   // another scan's answer
  const int keyLen = pkt->payload_len - 6;
  if (keyLen < 6) return false;
  const uint8_t* key = &p[6];
  const int usable = keyLen >= 6 ? 6 : keyLen;   // the row is keyed on six bytes
  bool inContacts = false;
  const char* name = contactNameForKey(key, keyLen, &inContacts);
  const bool hasIn = true;                      // the response always carries it (x4)
  const int8_t snrIn4 = (int8_t)p[1];
  const bool hasOut = true;
  const int8_t snrOut4 = (int8_t)lroundf(pkt->getSNR() * 4.0f);
  uint8_t hops = 0;
  if (pkt->getPathHashCount() > 0) hops = pkt->getPathHashCount();
  const int at = s_found.addAnswer(key, keyLen, name, inContacts, hasIn, snrIn4, hasOut, snrOut4,
                                   hops, millis());
  if (at >= 0) {
    s_found.rows[at].heardWall = timeKeeper().now();
    s_found.rows[at].heardReal = timeKeeper().realSinceBoot();
    // EST-365: a discovery answer has no name. Ask this 0-hop responder for its owner/name line
    // (ANON_REQ 0x02) once the scan machinery is free; the row keeps the hex until it answers.
    if (name[0] == 0 && keyLen >= kPubKeyBytes && hops == 0) nameQueueAdd(at);
  }
  char hex[16];
  hexPrefix(key, usable, hex, sizeof(hex));
  if (at >= 0) {
    Serial.printf("[rptr] answer %s: snr in %d/4 out %d/4, key %u B, %d found\n", hex,
                  (int)snrIn4, (int)snrOut4, (unsigned)keyLen, s_found.count);
  } else {
    Serial.printf("[rptr] answer %s dropped: the list is full\n", hex);
  }
  return true;
}

// ---------------------------------------------------------------------------------------------- login
const char* rptrLoginRefusal() { return s_loginRefusal; }

bool rptrLoginStartKey(const uint8_t key[kPubKeyBytes], const char* password) {
  s_loginRefusal[0] = 0;
  const uint32_t now = millis();
  if (!meshLinkReady()) {
    loginRefuse("mesh not ready", now);
    return false;
  }
  ContactInfo ci;
  if (!findRepeaterByKey(key, &ci)) {
    loginRefuse("no such repeater contact", now);
    return false;
  }
  if (password == nullptr || password[0] == 0) {
    loginRefuse("password required", now);
    return false;
  }
  // S556 P3-2: the same rule as the Ping's Login step. LOGIN_OK has no request tag, so a login to
  // this key is not sent while an earlier login's answer window is still open (Ping or Manage).
  uint32_t until = 0;
  if (s_loginHistory.holdAt(ci.id.pub_key, now, &until)) {
    loginRefuse(kPingWaitingEarlierLogin, now);
    Serial.printf("[rptr] login not sent: %s\n", kPingWaitingEarlierLogin);
    return false;
  }
  uint32_t est = 0;
  const int rc = rptrMesh().sendLogin(ci, password, est);
  if (rc == MSG_SEND_FAILED) {
    loginRefuse("send failed (packet pool full)", now);
    return false;
  }
  // A login cancels any anonymous regions read: the login answer's first four bytes are a clock, so
  // a stale regions reply must never be mistaken for it (and vice versa).
  s_regionsPending = false;
  s_regionsRow = -1;
  s_regionsQueueLen = 0;
  s_regionsQueuePos = 0;
  snprintf(s_currentName, sizeof(s_currentName), "%s", ci.name);
  snprintf(s_pendingPassword, sizeof(s_pendingPassword), "%s", password);
  memcpy(s_currentKey, ci.id.pub_key, PUB_KEY_SIZE);
  s_haveCurrent = true;
  s_login.begin(now, est);
  s_loginHistory.noteSent(ci.id.pub_key, now, loginDeadlineMs(est));
  s_status = Status();
  s_statusPending = false;
  s_statusRetried = false;
  s_pendingHead = 0;
  s_pendingCount = 0;
  Serial.printf("[rptr] login sent (%s), deadline %lu ms\n",
                rc == MSG_SEND_SENT_FLOOD ? "flood" : "direct",
                (unsigned long)loginDeadlineMs(est));
  return true;
}

bool rptrLoginStart(const char* name, const char* password) {
  if (!meshLinkReady()) {
    s_loginRefusal[0] = 0;
    loginRefuse("mesh not ready", millis());
    return false;
  }
  ContactInfo ci;
  if (!findRepeater(name, &ci)) {
    s_loginRefusal[0] = 0;
    loginRefuse("no such repeater contact", millis());
    return false;
  }
  return rptrLoginStartKey(ci.id.pub_key, password);
}

void rptrLogout() {
  s_login.reset();
  s_loginRefusal[0] = 0;
  s_pendingPassword[0] = 0;
  s_haveCurrent = false;
  s_currentName[0] = 0;
  memset(s_currentKey, 0, sizeof(s_currentKey));
  s_statusPending = false;
  s_statusRetried = false;
  s_status = Status();
  s_pendingHead = 0;
  s_pendingCount = 0;
  s_lastCmd[0] = 0;
  Serial.println("[rptr] session closed");
}

bool rptrLoggedIn() { return s_haveCurrent && s_login.loggedIn(); }
const char* rptrCurrentName() { return s_currentName; }
const LoginMachine& rptrLogin() { return s_login; }

void rptrLoginResultText(char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  switch (s_login.state) {
    case LoginState::Idle:
      snprintf(out, cap, "not logged in");
      break;
    case LoginState::Sending:
      snprintf(out, cap, "sending...");
      break;
    case LoginState::Admin:
    case LoginState::Guest: {
      char rtt[24] = "";
      if (s_login.haveRtt) snprintf(rtt, sizeof(rtt), " \\xC2\\xB7 %lu.%01lu s",
                                    (unsigned long)(s_login.rttMs / 1000),
                                    (unsigned long)((s_login.rttMs % 1000) / 100));
      snprintf(out, cap, "%s%s", loginStateText(s_login.state), rtt);
      break;
    }
    case LoginState::Refused:
      snprintf(out, cap, "refused by the repeater");
      break;
    case LoginState::NoAnswer:
      snprintf(out, cap, "no answer (wrong password, or out of range)");
      break;
    default:
      break;
  }
}

// --------------------------------------------------------------------------------------------- status
bool rptrStatusRequest() {
  if (!s_haveCurrent || !rptrLoggedIn()) return false;
  ContactInfo ci;
  if (!findRepeater(s_currentName, &ci)) return false;
  uint32_t tag = 0;
  uint32_t est = 0;
  const int rc = rptrMesh().sendRequest(ci, REQ_TYPE_GET_STATUS, tag, est);
  if (rc == MSG_SEND_FAILED) return false;
  s_statusTag = tag;
  s_statusPending = true;
  s_statusSentMs = millis();
  // EST-364: upstream's own estimate plus the margin, but never under kStatusMinMs. On Argus the
  // estimate plus 2.5 s was 3.2 s and cut off an answer that arrived a moment later.
  const uint32_t deadline = rptr::requestDeadlineMs(est, kLoginExtraMs, rptr::kStatusMinMs);
  s_statusDeadlineMs = s_statusSentMs + deadline;
  s_statusRetried = false;   // a fresh request (or the one retry) starts its own count
  Serial.printf("[rptr] status request, est %lu ms, deadline %lu ms\n", (unsigned long)est,
                (unsigned long)deadline);
  return true;
}

const Status& rptrStatus() { return s_status; }
uint32_t rptrStatusSerial() { return s_statusSerial; }
uint32_t rptrStatusDeadlineMs() {
  return s_statusPending ? (uint32_t)(s_statusDeadlineMs - s_statusSentMs) : 0;
}

// ------------------------------------------------------------------------------------------------ CLI
bool rptrCliSend(const char* line, uint8_t tag) {
  if (!s_haveCurrent || !rptrLoggedIn()) return false;
  if (line == nullptr || line[0] == 0) return false;
  ContactInfo ci;
  if (!findRepeater(s_currentName, &ci)) return false;
  uint32_t est = 0;
  // MeshCore's own CLI timestamp rule (MyMesh's CMD_SEND_TXT_MSG for a CLI type): the node's RTC,
  // unique, so the repeater's replay guard accepts each command.
  const uint32_t ts = rptrMesh().getRTCClock()->getCurrentTimeUnique();
  const int rc = rptrMesh().sendCommandData(ci, ts, 0, TXT_TYPE_CLI_DATA, line, est);
  if (rc == MSG_SEND_FAILED) return false;
  snprintf(s_lastCmd, sizeof(s_lastCmd), "%s", line);
  s_cliEstMs = est;
  pushPending(line);
  (void)tag;   // the CLI frame carries no tag; the pending ring above is how a reply names it
  Serial.printf("[rptr] cli -> %s (est %lu ms)\n", line, (unsigned long)est);
  return true;
}

uint32_t rptrCliEstimateMs() { return s_cliEstMs; }

void rptrForgetPending(const char* line) {
  // EST-364: the shell gave up on this line. Its entry has to leave the order too, or every answer
  // after it is matched one command too early (that is how Argus's `get lon` answer became its
  // `get lat`). Only the OLDEST entry can be the one in flight: one line is on the air at a time.
  if (s_pendingCount <= 0) return;
  if (line != nullptr && line[0] != 0 && strcmp(s_pending[s_pendingHead], line) != 0) {
    // A late call for an entry that is no longer the oldest: it already left, nothing to do.
    return;
  }
  s_pendingHead = (s_pendingHead + 1) % kPendingCmds;
  --s_pendingCount;
  Serial.printf("[rptr] gave up on %s, reply order re-synced\n", line == nullptr ? "?" : line);
}

const char* rptrLastCmd() { return s_lastCmd; }
uint32_t rptrReplySerial() { return s_replySerial; }

bool rptrReplyTake(RptrReply* out) {
  if (out == nullptr || s_replyCount <= 0) return false;
  *out = s_replies[s_replyHead];
  s_replyHead = (s_replyHead + 1) % kReplyQueue;
  --s_replyCount;
  return true;
}

// ----------------------------------------------------------------------------------- listener hooks
void rptrOnResponse(const ContactInfo& from, uint32_t tag, const uint8_t* data, uint8_t len,
                    bool* handled) {
  if (handled) *handled = false;
  if (data == nullptr || len == 0) return;
  // S556: the repeater Ping answers come first; the tag/step decides, and a login answer still
  // reaches the RPTR Manage session while it is logging in to the same key.
  if (pingTakeResponse(from, tag, data, len, handled)) return;

  // EST-365: the anonymous owner/name answer. It starts at the repeater's clock (MyMesh stripped the
  // 4-byte tag) and its first line is the node name; matched by tag and by the sender's full key.
  if (s_namePending && tag == s_nameTag && memcmp(from.id.pub_key, s_nameKey, PUB_KEY_SIZE) == 0) {
    char name[kNameMax + 1] = "";
    char owner[kOwnerMax + 1] = "";
    const bool ok = anonOwnerParse(data, (int)len, name, sizeof(name), owner, sizeof(owner));
    const int idx = s_nameRow;
    s_namePending = false;
    s_nameRow = -1;
    if (ok && idx >= 0 && idx < s_found.count) {
      snprintf(s_found.rows[idx].name, sizeof(s_found.rows[idx].name), "%s", name);
      ++s_found.serial;
      // EST-399: the LENGTHS of the answer's two strings, not the repeater's own labels (rule 9).
      Serial.printf("[rptr] name answer: %u B name, %u B owner\n", (unsigned)strlen(name),
                    (unsigned)strlen(owner));
    } else {
      Serial.printf("[rptr] name answer did not parse (%d bytes), keeping the hex name\n", (int)len);
      ++s_found.serial;
    }
    if (handled) *handled = true;
    nameNext();
    return;
  }

  // The login answer. sendLogin() does not set MyMesh's own pending_login (that path belongs to the
  // phone's CMD_SEND_LOGIN), so the answer arrives here. Its first four bytes are the repeater's
  // clock, which the login sheet shows.
  if (s_login.busy() && fromCurrent(from)) {
    LoginAnswer a;
    if (loginParse(data, (int)len, &a)) {
      a.clock = tag;
      a.clockValid = a.clock >= kClockRealSince;   // 2024 is the MeshCore restart clock, not real
      s_login.succeed(a, millis());
      Serial.printf("[rptr] login: %s (%lu ms), fw level %u, permissions %u\n",
                    loginStateText(s_login.state), (unsigned long)s_login.rttMs,
                    (unsigned)a.fwLevel, (unsigned)a.permissions);
      queueReply((uint8_t)RptrReplyKind::Login, "login", loginStateText(s_login.state), millis());
      if (handled) *handled = true;
      if (s_login.loggedIn() && s_pendingPassword[0]) {
        // Remember this repeater and its password: the next visit logs in by itself. The password
        // is written to NVS and never printed anywhere.
        rememberRepeaterPassword(s_currentKey, s_currentName, s_pendingPassword);
      }
      s_pendingPassword[0] = 0;
      return;
    }
  }

  // The status reply. sendRequest() gives us a tag; the repeater echoes it as the response's first
  // four bytes (simple_repeater onContactRequest prefixes reply with sender_timestamp), MyMesh strips
  // that tag, and the listener hands us the RepeaterStats alone. EST-360: the length check is the
  // stats size, not 4 + stats (the old double skip); a longer newer reply is fine.
  if (s_statusPending && tag == s_statusTag && fromCurrent(from) && len >= kRepeaterStatsBytes) {
    Status st;
    if (statusParse(data, (int)len, &st)) {
      st.atMs = millis();
      st.rttMs = st.atMs - s_statusSentMs;
      st.haveRtt = true;
      st.fwLevel = s_login.answer.fwLevel;
      st.clock = s_login.answer.clock;
      st.clockValid = s_login.answer.clockValid;
      s_status = st;
      s_statusPending = false;
      s_statusRetried = false;
      ++s_statusSerial;
      if (!s_statusLogged) {
        // Once, for the reviewer: exactly the bytes the Listener handed over (no tag). EST-360's
        // offset bug was only visible by comparing these with the RepeaterStats struct.
        s_statusLogged = true;
        Serial.printf("[rptr] status raw (%u B):", (unsigned)len);
        for (int i = 0; i < len; ++i) Serial.printf(" %02x", data[i]);
        Serial.println();
      }
      char text[64];
      char volts[16];
      batteryVoltsText(volts, sizeof(volts), st.battMv);
      snprintf(text, sizeof(text), "up %lu s, %s", (unsigned long)st.uptimeSec, volts);
      queueReply((uint8_t)RptrReplyKind::Status, "status", text, st.atMs);
      Serial.printf("[rptr] status: up %lu s, batt %u mV, air %lu s, rx %lu tx %lu, noise %d\n",
                    (unsigned long)st.uptimeSec, (unsigned)st.battMv,
                    (unsigned long)st.airtimeSec, (unsigned long)st.rxPackets,
                    (unsigned long)st.txPackets, (int)st.noiseFloor);
      if (handled) *handled = true;
      return;
    }
  }

  // The anonymous regions answer. No tag match: OverMesh's firmware quirk is that the Sent-ack tag
  // does not match the BINARY_RESPONSE tag, so this takes the first parseable answer from the
  // repeater we asked. `data` starts at the repeater's clock (MyMesh stripped the tag).
  if (fromRegionsTarget(from)) {
    AnonRegions ar;
    // "First parseable answer": a regions reply is clock + a clean name list, or exactly 4 bytes for a
    // real "none". A stray status/login reply that happens to be >= 4 bytes is not clean, and an
    // empty body of any other length is not this answer, so it is skipped and the wait continues.
    const bool shape = anonRegionsParse(data, (int)len, &ar) && ar.clean &&
                       (ar.count > 0 || len == 4);
    if (shape) {
      const int idx = s_regionsRow;
      if (idx >= 0 && idx < s_found.count) {
        s_found.setRegions(idx, ar);
        char hex[16];
        hexPrefix(s_found.rows[idx].prefix, 6, hex, sizeof(hex));
        char clk[24];
        if (ar.clockValid) snprintf(clk, sizeof(clk), "real");
        else clockText(clk, sizeof(clk), ar.clock);   // "not set" / "not set (2024)"
        // EST-399: the counts and the clock, never the repeater's name or its region list (rule 9).
        Serial.printf(
            "[rptr] regions <- %s: clock=%lu (%s) regions=%d chars, count=%d clean=%d\n", hex,
            (unsigned long)ar.clock, clk, (int)strlen(ar.text), ar.count, ar.clean ? 1 : 0);
      }
      s_regionsPending = false;
      s_regionsRow = -1;
      if (handled) *handled = true;
      regionsNext();
      return;
    }
    // Not this answer (too short to be a regions reply): keep waiting for the first parseable one.
  }
}

void rptrOnCliReply(const char* fromName, const char* text) {
  if (!s_haveCurrent) return;
  if (fromName != nullptr && fromName[0] && strcmp(fromName, s_currentName) != 0) {
    // A CLI answer from another node (a DM with a repeater we are not managing): not ours.
    return;
  }
  char cmd[48] = "";
  // EST-364: with nothing outstanding, this answer has no command: it is labelled "" (the shell
  // logs it in the console and parses nothing from it) instead of being pinned on the last line
  // sent, which is how a late "OK - clock set" used to become a `get radio` answer.
  popPending(cmd, sizeof(cmd));
  queueReply((uint8_t)RptrReplyKind::Cli, cmd, text, millis());
  Serial.printf("[rptr] cli <- %s: %s%s\n", s_currentName, text == nullptr ? "" : text,
                cmd[0] ? "" : " (no command outstanding)");
}

// ---------------------------------------------------------------------------------- remembered list
int rptrRememberedCount() { return s_mem.count(); }

const char* rptrRememberedName(int i) { return s_mem.nameAt(i); }

const char* rptrLastRemembered() {
  const int n = rptrRememberedCount();
  return n > 0 ? rptrRememberedName(0) : "";
}

bool rptrRememberedForKey(const uint8_t key[kPubKeyBytes]) { return s_mem.hasKey(key); }

bool rptrPasswordForKey(const uint8_t key[kPubKeyBytes], char* out, size_t cap) {
  return s_mem.passwordForKey(key, out, cap);
}

bool rptrForgetKey(const uint8_t key[kPubKeyBytes]) {
  int at = -1;
  if (!s_mem.forget(key, &at)) return false;
  if (s_prefsOk) {
    char nvsKey[4] = {'e', (char)('0' + at), 0, 0};
    s_prefs.remove(nvsKey);
  }
  // EST-399: the stored slot's index, not the repeater's name (rule 9).
  Serial.printf("[rptr] forgot index %d\n", at);
  return true;
}

bool rptrPasswordFor(const char* name, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return false;
  out[0] = 0;
  ContactInfo ci;
  if (!findRepeater(name, &ci)) return false;
  return rptrPasswordForKey(ci.id.pub_key, out, cap);
}

bool rptrForget(const char* name) {
  ContactInfo ci;
  if (!findRepeater(name, &ci)) return false;
  return rptrForgetKey(ci.id.pub_key);
}

bool rptrAutoLogin() { return s_autoLogin; }

void rptrSetAutoLogin(bool on) {
  s_autoLogin = on;
  if (s_prefsOk) s_prefs.putBool("auto", on);
  Serial.printf("[rptr] auto-login %s\n", on ? "on" : "off");
}

// --------------------------------------------------------------------------------- S556 Ping facade
bool rptrPingStartKey(const uint8_t key[kPubKeyBytes], const char* name) {
  return pingBeginKey(key, name, nullptr);
}

bool rptrPingStartTypedKey(const uint8_t key[kPubKeyBytes], const char* name, const char* password) {
  if (password == nullptr || password[0] == 0) return false;
  return pingBeginKey(key, name, password);
}

bool rptrPingStart(const char* name) { return pingBegin(name, nullptr); }

bool rptrPingStartTyped(const char* name, const char* password) {
  if (password == nullptr || password[0] == 0) return false;
  return pingBegin(name, password);
}

bool rptrPingActive() { return s_ping.running(); }
uint32_t rptrPingSerial() { return s_pingSerial; }
const rptr::PingResult& rptrPingResult() { return s_ping.result(); }

void rptrPingCancel() {
  if (!s_ping.running()) return;
  const uint32_t now = millis();
  s_ping.cancel(now);
  pingWipePassword();
  ++s_pingSerial;
  const rptr::PingResult& r = s_ping.result();
  Serial.printf("[rptr] ping: stopped waiting; %u packets already sent cannot be recalled, %lu s\n",
                (unsigned)r.packets, (unsigned long)(r.elapsedMs / 1000u));
}

bool rptrPingSavedPasswordForKey(const uint8_t key[kPubKeyBytes]) { return s_mem.hasKey(key); }

bool rptrPingForgetSavedPasswordKey(const uint8_t key[kPubKeyBytes]) {
  return rptrForgetKey(key);
}

bool rptrOnTrace(uint32_t tag, uint8_t flags, const uint8_t* path_snrs, const uint8_t* path_hashes,
                 uint8_t path_len, int finalSnr4) {
  return pingOnTraceInternal(tag, flags, path_snrs, path_hashes, path_len, finalSnr4);
}

}  // namespace om
