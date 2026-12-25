// SPDX-License-Identifier: MIT
// S556: the repeater Ping's rules; see rptr_ping.h for the protocol facts.
#include "rptr_ping.h"

#include <math.h>

namespace om {
namespace rptr {
namespace {

uint32_t le32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
uint16_t le16(const uint8_t* p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }

size_t textBeforeNul(const uint8_t* p, size_t len, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  size_t n = 0;
  while (n < len && p[n] != 0 && n + 1 < cap) {
    out[n] = (char)p[n];
    ++n;
  }
  out[n] = '\0';
  return n;
}

void trimInPlace(char* s) {
  if (s == nullptr) return;
  size_t n = strlen(s);
  size_t a = 0;
  while (a < n && (s[a] == ' ' || s[a] == '\r' || s[a] == '\n' || s[a] == '\t')) ++a;
  size_t b = n;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\r' || s[b - 1] == '\n' || s[b - 1] == '\t')) --b;
  if (a > 0) memmove(s, s + a, b - a);
  s[b - a] = '\0';
}

void trimCopy(const char* src, size_t len, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  size_t n = 0;
  while (n < len && n + 1 < cap) {
    char c = src[n];
    if (c == '\r') c = ' ';
    out[n++] = c;
  }
  out[n] = '\0';
  trimInPlace(out);
}

void hexBytes(const uint8_t* h, uint8_t len, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  size_t n = 0;
  for (uint8_t i = 0; i < len && n + 3 <= cap; ++i) {
    n += (size_t)snprintf(out + n, cap - n, "%02x", (unsigned)h[i]);
  }
  out[n] = '\0';
}

size_t lppTypeLen(uint8_t type) {
  switch (type) {
    case 0:
    case 1:
    case 102:
    case 104:
    case 120:
    case 142:
      return 1;
    case 2:
    case 3:
    case 101:
    case 103:
    case 115:
    case 116:
    case 117:
    case 121:
    case 125:
    case 128:
    case 132:
      return 2;
    case 135:
      return 3;
    case 100:
    case 118:
    case 130:
    case 131:
    case 133:
      return 4;
    case 113:
    case 134:
      return 6;
    case 136:
      return 9;
    default:
      return 0;
  }
}

bool regionTokenOk(const char* token, size_t len) {
  if (len == 0 || len > (size_t)kRegionNameMax) return false;
  if (len == 1 && token[0] == '*') return true;
  for (size_t i = 0; i < len; ++i) {
    const unsigned char c = (unsigned char)token[i];
    if (c < 0x20 || c > 0x7E) return false;
    if (c == ',') return false;
  }
  return true;
}

bool validPathLenByte(uint8_t path_len) {
  if (path_len == 0xFF) return false;
  const uint8_t hash_size = (uint8_t)((path_len >> 6) + 1);
  const uint8_t count = (uint8_t)(path_len & 63);
  if (hash_size == 4) return false;
  return (size_t)count * hash_size <= 64;
}

// A long value (owner_info) is split into rows of at most 63 bytes, keeping newlines as row breaks.
template <typename Add>
void addLongValue(Add&& add, const char* label, const char* text, bool dim) {
  const char* p = text != nullptr ? text : "";
  if (*p == '\0') {
    add(label, "", dim);
    return;
  }
  bool first = true;
  while (*p != '\0') {
    size_t n = 0;
    while (p[n] != '\0' && p[n] != '\n' && n < 63) ++n;
    if (n == 63 && p[n] != '\0' && p[n] != '\n') {
      while (n > 0 && ((unsigned char)p[n] & 0xC0) == 0x80) --n;
      if (n == 0) n = 1;
    }
    char chunk[64];
    memcpy(chunk, p, n);
    chunk[n] = '\0';
    add(first ? label : "", chunk, dim);
    first = false;
    p += n;
    if (*p == '\n') {
      ++p;
      if (*p == '\0') break;
    }
  }
}

}  // namespace

// --------------------------------------------------------------------------------------------- login
bool parseLoginReplyStrict(const uint8_t* plain, size_t len, LoginAnswer* out) {
  if (plain == nullptr || out == nullptr || len < 4) return false;
  if (len > 16) return false;   // the whole 13-byte record lives in one 16-byte AES block
  const uint32_t clock = le32(plain);
  LoginAnswer a;
  if (len >= 6 && plain[4] == 'O' && plain[5] == 'K') {
    a.ok = true;
    a.legacy = true;
    a.admin = true;
    a.clock = clock;
    a.clockValid = clock >= kClockRealSince;
    *out = a;
    return true;
  }
  if (len < 13) return false;
  if (plain[4] != 0 || plain[5] != 0) return false;
  if (plain[6] > 1) return false;
  if ((plain[7] & 0xFC) != 0) return false;   // low two bits are the ACL role
  a.ok = true;
  a.admin = plain[6] != 0;
  a.permissions = plain[7];
  a.fwLevel = plain[12];
  a.clock = clock;
  a.clockValid = clock >= kClockRealSince;
  *out = a;
  return true;
}

bool parseLoginBodyStrict(const uint8_t* body, size_t len, uint32_t clock, LoginAnswer* out) {
  if (body == nullptr || out == nullptr) return false;
  if (len > 12) return false;   // 12 = 13-byte record minus the 4-byte clock, block-aligned
  uint8_t plain[16] = {};
  plain[0] = (uint8_t)(clock & 0xFF);
  plain[1] = (uint8_t)((clock >> 8) & 0xFF);
  plain[2] = (uint8_t)((clock >> 16) & 0xFF);
  plain[3] = (uint8_t)((clock >> 24) & 0xFF);
  memcpy(&plain[4], body, len);
  return parseLoginReplyStrict(plain, 4 + len, out);
}

const char* pingRoleText(const LoginAnswer& a) {
  if (a.legacy) return "admin";
  switch (a.permissions & 0x03) {
    case 0: return "guest";
    case 1: return "read-only";
    case 2: return "read-write";
    default: return "admin";
  }
}

const char* pingPasswordSourceText(PingPasswordSource s) {
  switch (s) {
    case PingPasswordSource::Saved: return "saved";
    case PingPasswordSource::Typed: return "typed";
    default: return "blank";
  }
}

// ----------------------------------------------------------------------------------------- telemetry
bool parsePingTelemetryBody(const uint8_t* body, size_t len, PingTelemetry* out) {
  if (body == nullptr || out == nullptr) return false;
  *out = PingTelemetry();
  size_t i = 0;
  bool have_v = false, have_t = false;
  uint16_t mv = 0;
  float temp = 0.0f;
  bool saw_zero = false;
  bool parsed_any = false;
  while (i + 2 <= len) {
    const uint8_t channel = body[i];
    const uint8_t type = body[i + 1];
    if (channel == 0 && type == 0) break;
    const size_t dl = lppTypeLen(type);
    if (dl == 0 || i + 2 + dl > len) break;
    const uint8_t* d = body + i + 2;
    if (type == 116 && dl == 2) {
      const uint16_t raw = (uint16_t)(((uint16_t)d[0] << 8) | d[1]);
      if (!have_v || channel == 1) {
        mv = (uint16_t)(raw * 10u);
        have_v = true;
        parsed_any = true;
      }
    } else if (type == 103 && dl == 2) {
      const uint16_t raw_u = (uint16_t)(((uint16_t)d[0] << 8) | d[1]);
      const int32_t raw = (raw_u & 0x8000u) ? ((int32_t)raw_u - 65536) : (int32_t)raw_u;
      if (raw == 0) {
        saw_zero = true;
      } else if (!have_t || channel == 1) {
        temp = (float)raw / 10.0f;
        have_t = true;
        parsed_any = true;
      }
    } else {
      parsed_any = true;
    }
    i += 2 + dl;
  }
  out->valid = parsed_any || have_v || have_t || saw_zero;
  out->haveVoltage = have_v;
  out->voltageMv = mv;
  out->haveTemp = have_t;
  out->tempC = temp;
  out->sawZeroTemp = saw_zero;
  return out->valid;
}

// ---------------------------------------------------------------------------------------- neighbours
bool parsePingNeighboursBody(const uint8_t* body, size_t len, uint8_t prefixLen, PingNamer namer,
                             void* namerCtx, PingNeighbours* out) {
  if (body == nullptr || out == nullptr) return false;
  *out = PingNeighbours();
  if (prefixLen == 0 || prefixLen > sizeof(out->items[0].prefix)) return false;
  if (len < 4) return false;
  const uint16_t total = le16(body);
  const uint16_t results = le16(body + 2);
  const uint8_t* p = body + 4;
  const size_t remain = len - 4;
  const size_t entry = (size_t)prefixLen + 4 + 1;
  if ((size_t)results * entry > remain) return false;
  if (results == 0) {
    for (size_t i = 0; i < remain; ++i) {
      if (p[i] != 0) return false;
    }
  }
  out->valid = true;
  out->total = total;
  out->results = results;
  for (uint16_t i = 0; i < results && out->count < kPingNeighbourCount; ++i) {
    PingNeighbour& nb = out->items[out->count];
    nb.prefixLen = prefixLen;
    memcpy(nb.prefix, p, prefixLen);
    p += prefixLen;
    nb.secsAgo = le32(p);
    p += 4;
    nb.snr4 = (int8_t)*p++;
    nb.named = false;
    nb.name[0] = '\0';
    if (namer != nullptr) {
      char tmp[32] = "";
      if (namer(nb.prefix, nb.prefixLen, namerCtx, tmp, sizeof(tmp)) && tmp[0] != '\0') {
        snprintf(nb.name, sizeof(nb.name), "%s", tmp);
        nb.named = true;
      }
    }
    ++out->count;
  }
  return true;
}

// ---------------------------------------------------------------------------------------- owner info
bool parsePingOwnerInfoBody(const uint8_t* body, size_t len, PingOwnerInfo* out) {
  if (body == nullptr || out == nullptr) return false;
  *out = PingOwnerInfo();
  char text[196] = "";
  textBeforeNul(body, len, text, sizeof(text));
  const char* l1 = strchr(text, '\n');
  char fw[24] = "", nm[32] = "", ow[96] = "";
  if (l1 == nullptr) {
    trimCopy(text, strlen(text), nm, sizeof(nm));
  } else {
    const char* l2 = strchr(l1 + 1, '\n');
    if (l2 == nullptr) {
      trimCopy(l1 + 1, strlen(l1 + 1), ow, sizeof(ow));
      trimCopy(text, (size_t)(l1 - text), nm, sizeof(nm));
    } else {
      trimCopy(text, (size_t)(l1 - text), fw, sizeof(fw));
      trimCopy(l1 + 1, (size_t)(l2 - (l1 + 1)), nm, sizeof(nm));
      trimCopy(l2 + 1, strlen(l2 + 1), ow, sizeof(ow));
    }
  }
  snprintf(out->firmware, sizeof(out->firmware), "%s", fw);
  snprintf(out->name, sizeof(out->name), "%s", nm);
  snprintf(out->owner, sizeof(out->owner), "%s", ow);
  out->valid = out->firmware[0] != '\0' || out->name[0] != '\0' || out->owner[0] != '\0';
  return out->valid;
}

// ---------------------------------------------------------------------------------------- anon owner
bool parsePingAnonOwnerBody(const uint8_t* body, size_t len, PingAnonOwner* out) {
  if (body == nullptr || out == nullptr) return false;
  *out = PingAnonOwner();
  if (len < 4 + 1) return false;   // clock + at least the newline or a name byte
  out->clock = le32(body);
  out->clockValid = out->clock >= kClockRealSince;
  char text[196] = "";
  textBeforeNul(body + 4, len - 4, text, sizeof(text));
  const char* nl = strchr(text, '\n');
  if (nl == nullptr) {
    trimCopy(text, strlen(text), out->name, sizeof(out->name));
  } else {
    trimCopy(text, (size_t)(nl - text), out->name, sizeof(out->name));
    trimCopy(nl + 1, strlen(nl + 1), out->owner, sizeof(out->owner));
  }
  out->valid = true;
  return true;
}

// -------------------------------------------------------------------------------------- anon regions
bool parsePingAnonRegionsBody(const uint8_t* body, size_t len, PingAnonRegions* out) {
  if (body == nullptr || out == nullptr) return false;
  *out = PingAnonRegions();
  if (len < 4) return false;
  out->clock = le32(body);
  out->clockValid = out->clock >= kClockRealSince;
  char text[196] = "";
  textBeforeNul(body + 4, len - 4, text, sizeof(text));
  const char* p = text;
  while (*p != '\0') {
    const char* comma = strchr(p, ',');
    const size_t raw_len = comma != nullptr ? (size_t)(comma - p) : strlen(p);
    size_t a = 0, b = raw_len;
    while (a < b && (p[a] == ' ' || p[a] == '\r' || p[a] == '\n' || p[a] == '\t')) ++a;
    while (b > a && (p[b - 1] == ' ' || p[b - 1] == '\r' || p[b - 1] == '\n' || p[b - 1] == '\t')) --b;
    const size_t tlen = b - a;
    char token[kRegionNameMax + 1] = "";
    if (regionTokenOk(p + a, tlen)) {
      const size_t copy = tlen <= (size_t)kRegionNameMax ? tlen : (size_t)kRegionNameMax;
      memcpy(token, p + a, copy);
      token[copy] = '\0';
      bool dup = false;
      for (int i = 0; i < out->count; ++i) {
        if (strcmp(out->names[i], token) == 0) {
          dup = true;
          break;
        }
      }
      if (!dup) {
        if (out->count < kPingMaxRegions) {
          snprintf(out->names[out->count], sizeof(out->names[out->count]), "%s", token);
          ++out->count;
        } else {
          out->truncated = true;
        }
      }
    } else if (tlen > 0) {
      out->truncated = true;
    }
    if (comma == nullptr) break;
    p = comma + 1;
  }
  out->valid = true;
  return true;
}

// ---------------------------------------------------------------------------------------------- trace
bool buildPingTracePlan(uint8_t hashSize, const uint8_t* relays, uint8_t relayHops,
                        const uint8_t targetPub[kPubKeyBytes], PingTracePlan* out) {
  if (out == nullptr || targetPub == nullptr) return false;
  if (relays == nullptr && relayHops > 0) return false;
  if (hashSize != 1 && hashSize != 2) return false;
  const size_t entries = (size_t)relayHops * 2u + 1u;
  if (entries > (size_t)kPingTraceMaxEntries) return false;
  const size_t bytes = entries * hashSize;
  if (bytes > (size_t)kPingTraceMaxPathBytes || bytes > 64) return false;
  PingTracePlan p;
  p.entries = (uint8_t)entries;
  p.relays = relayHops;
  p.hashSize = hashSize;
  p.flags = (uint8_t)(hashSize - 1);
  p.pathBytes = (uint8_t)bytes;
  size_t at = 0;
  for (uint8_t i = 0; i < relayHops; ++i) {
    memcpy(&p.path[at], &relays[(size_t)i * hashSize], hashSize);
    at += hashSize;
  }
  memcpy(&p.path[at], targetPub, hashSize);
  at += hashSize;
  for (uint8_t i = relayHops; i > 0; --i) {
    memcpy(&p.path[at], &relays[(size_t)(i - 1) * hashSize], hashSize);
    at += hashSize;
  }
  uint32_t timeout = kPingTraceTimeoutMinMs + kPingTraceTimeoutPerEntryMs * (uint32_t)entries;
  if (timeout < kPingTraceTimeoutMinMs) timeout = kPingTraceTimeoutMinMs;
  if (timeout > 30000u) timeout = 30000u;
  p.timeoutMs = timeout;
  *out = p;
  return true;
}

bool parsePingTraceReply(const PingTracePlan& plan, uint32_t expectedTag, uint32_t tag, uint8_t flags,
                         const uint8_t* pathSnrs, uint8_t snrCount, const uint8_t* pathHashes,
                         uint8_t pathHashBytes, const char* targetName, PingNamer namer, void* namerCtx,
                         int finalSnr4, bool haveFinalSnr, PingTrace* out) {
  if (out == nullptr) return false;
  *out = PingTrace();
  if (tag != expectedTag) return false;
  if (plan.entries == 0 || plan.hashSize == 0 || plan.pathBytes == 0) return false;
  const uint8_t hashSize = (uint8_t)(1u << (flags & 0x03u));
  if (hashSize != plan.hashSize) return false;
  if (pathHashes == nullptr || pathHashBytes != plan.pathBytes) return false;
  if (memcmp(pathHashes, plan.path, plan.pathBytes) != 0) return false;
  if (snrCount < plan.entries) return false;   // a relay's partial copy is not the answer
  if (pathSnrs == nullptr) return false;

  auto entryName = [&](uint8_t idx, char* dst, size_t cap) {
    if (idx >= plan.entries) {
      snprintf(dst, cap, "?");
      return;
    }
    const uint8_t* h = &plan.path[(size_t)idx * plan.hashSize];
    if (idx == plan.relays && targetName != nullptr && targetName[0] != '\0') {
      snprintf(dst, cap, "%s", targetName);
      return;
    }
    if (namer != nullptr) {
      char tmp[32] = "";
      if (namer(h, plan.hashSize, namerCtx, tmp, sizeof(tmp)) && tmp[0] != '\0') {
        snprintf(dst, cap, "%s", tmp);
        return;
      }
    }
    hexBytes(h, plan.hashSize, dst, cap);
  };

  PingTrace t;
  t.valid = true;
  t.entries = plan.entries;
  t.hashSize = plan.hashSize;
  const int total = (int)plan.entries + 1;
  t.totalSegments = total;
  char prev[32] = "us";
  const uint8_t used = snrCount < plan.entries ? snrCount : plan.entries;
  for (uint8_t i = 0; i < used && t.count < kMaxPingTraceSegments; ++i) {
    char to[32] = "";
    entryName(i, to, sizeof(to));
    PingTraceSegment& s = t.seg[t.count];
    snprintf(s.label, sizeof(s.label), "%s -> %s", prev, to);
    s.haveSnr = true;
    s.snr4 = (int8_t)pathSnrs[i];
    s.dim = false;
    ++t.count;
    snprintf(prev, sizeof(prev), "%s", to);
  }
  if (t.count < kMaxPingTraceSegments) {
    PingTraceSegment& s = t.seg[t.count];
    snprintf(s.label, sizeof(s.label), "%s -> us", prev);
    s.haveSnr = haveFinalSnr;
    s.snr4 = (int8_t)finalSnr4;
    s.dim = !haveFinalSnr;
    ++t.count;
  }
  *out = t;
  return true;
}

// -------------------------------------------------------------------------------------- battery/clock
int batteryApproxPercent(uint16_t milliVolts) {
  if (milliVolts <= kPingBatteryEmptyMv) return 0;
  if (milliVolts >= kPingBatteryFullMv) return 100;
  const float pct = ((float)milliVolts - (float)kPingBatteryEmptyMv) * 100.0f /
                    (float)(kPingBatteryFullMv - kPingBatteryEmptyMv);
  int out = (int)(pct + 0.5f);
  if (out < 0) out = 0;
  if (out > 100) out = 100;
  return out;
}

int batteryPingText(char* out, size_t cap, uint16_t milliVolts) {
  if (out == nullptr || cap == 0) return 0;
  if (!batteryPlausible(milliVolts)) {
    snprintf(out, cap, "n/a");
    return (int)strlen(out);
  }
  const int n = snprintf(out, cap, "%u.%02u V (~%d %%)", (unsigned)(milliVolts / 1000),
                         (unsigned)((milliVolts % 1000) / 10), batteryApproxPercent(milliVolts));
  return n > 0 ? n : 0;
}

void pingClockInfo(uint32_t repeaterClock, uint32_t ourEpoch, bool ourClockPlausible,
                   bool ourClockTrustworthy, ClockOffset* out) {
  if (out == nullptr) return;
  *out = ClockOffset();
  if (repeaterClock < kClockRealSince) {
    snprintf(out->text, sizeof(out->text), "unknown");
    return;
  }
  out->have = true;
  if (!ourClockPlausible) {
    snprintf(out->text, sizeof(out->text), "unknown");
    return;
  }
  out->checked = true;
  out->deltaSec = (int32_t)(repeaterClock - ourEpoch);
  const int32_t absd = out->deltaSec < 0 ? -out->deltaSec : out->deltaSec;
  out->wrong = ourClockTrustworthy && absd > kPingClockWrongSec;
  if (out->wrong)
    snprintf(out->text, sizeof(out->text), "%+ld s (wrong)", (long)out->deltaSec);
  else
    snprintf(out->text, sizeof(out->text), "%+ld s", (long)out->deltaSec);
}

const char* pingHonestResult(const PingResult& r) {
  if (r.loginOk) return "";
  if (!r.finished) return "";
  // S556 P3-7: the sentence follows the password actually tried, never an old saved record.
  const char* login_no_answer = kPingNoAnswerNothing;
  if (r.passwordSource == PingPasswordSource::Saved) login_no_answer = kPingNoAnswerSaved;
  else if (r.passwordSource == PingPasswordSource::Typed) login_no_answer = kPingNoAnswerTyped;
  else if (r.anyAnswered) login_no_answer = kPingNoAnswerReachable;
  if (r.anyAnswered) return login_no_answer;
  if (r.anonOwnerRateLimited || r.anonRegionsRateLimited) return kPingRateLimited;
  return login_no_answer;
}

bool pingPasswordProminent(const PingResult& r) {
  if (!r.finished || r.cancelled) return false;
  if (r.loginOk) return false;
  if (r.anonOwnerRateLimited || r.anonRegionsRateLimited) return false;
  return r.loginTried && !r.loginAnswered;
}

// ------------------------------------------------------------------------------------- anonymous budget
namespace {
int pruneStamps(const AnonBudgetEntry& e, uint32_t nowMs, uint32_t* live) {
  int n = 0;
  for (int i = 0; i < (int)e.count && i < kAnonMaxRequests; ++i) {
    if ((uint32_t)(nowMs - e.stamps[i]) < kAnonWindowMs) live[n++] = e.stamps[i];
  }
  return n;
}
const AnonBudgetEntry* findBudgetKey(const AnonBudget& b, const uint8_t key[kPubKeyBytes]) {
  if (key == nullptr) return nullptr;
  for (int i = 0; i < kAnonBudgetKeys; ++i) {
    if (b.entries[i].count > 0 && memcmp(b.entries[i].key, key, kPubKeyBytes) == 0) return &b.entries[i];
  }
  return nullptr;
}
AnonBudgetEntry& slotFor(AnonBudget& b, const uint8_t key[kPubKeyBytes]) {
  int free_slot = -1;
  int oldest_slot = 0;
  uint32_t oldest_newest = 0;
  bool have_oldest = false;
  for (int i = 0; i < kAnonBudgetKeys; ++i) {
    AnonBudgetEntry& e = b.entries[i];
    if (e.count > 0 && memcmp(e.key, key, kPubKeyBytes) == 0) return e;
    if (e.count == 0) {
      if (free_slot < 0) free_slot = i;
      continue;
    }
    const uint32_t newest = e.stamps[e.count - 1];
    if (!have_oldest || (int32_t)(newest - oldest_newest) < 0) {
      oldest_newest = newest;
      oldest_slot = i;
      have_oldest = true;
    }
  }
  return b.entries[free_slot >= 0 ? free_slot : oldest_slot];
}
}  // namespace

uint32_t AnonBudget::waitSeconds(const uint8_t key[kPubKeyBytes], uint32_t nowMs) const {
  const AnonBudgetEntry* e = findBudgetKey(*this, key);
  if (e == nullptr) return 0;
  uint32_t live[kAnonMaxRequests];
  const int n = pruneStamps(*e, nowMs, live);
  if (n < kAnonMaxRequests) return 0;
  const uint32_t elapsed = (uint32_t)(nowMs - live[0]);
  const uint32_t remain = kAnonWindowMs > elapsed ? kAnonWindowMs - elapsed : 1;
  return (remain + 999u) / 1000u;
}

bool AnonBudget::canSend(const uint8_t key[kPubKeyBytes], uint32_t nowMs, uint32_t* waitSec) const {
  const uint32_t wait = waitSeconds(key, nowMs);
  if (waitSec != nullptr) *waitSec = wait;
  return wait == 0;
}

void AnonBudget::noteSent(const uint8_t key[kPubKeyBytes], uint32_t nowMs) {
  if (key == nullptr) return;
  AnonBudgetEntry& e = slotFor(*this, key);
  if (e.count == 0 || memcmp(e.key, key, kPubKeyBytes) != 0) {
    e = AnonBudgetEntry();
    memcpy(e.key, key, kPubKeyBytes);
  }
  uint32_t live[kAnonMaxRequests];
  const int n = pruneStamps(e, nowMs, live);
  // S556 P3-6: only an allowed send spends a slot. A call made when the 4-per-180-s budget is
  // already full is ignored instead of dropping the oldest stamp and sliding the local window past
  // the repeater's own; the caller also checks canSend() before transmitting.
  if (n >= kAnonMaxRequests) return;
  memcpy(e.stamps, live, (size_t)n * sizeof(uint32_t));
  e.stamps[n] = nowMs;
  e.count = (uint8_t)(n + 1);
}

// S556 P3-2: remember when each repeater's last login went out and its real wait. The record is
// shared by the Ping and RPTR Manage and survives a Ping cancel/start.
void PingLoginHistory::noteSent(const uint8_t key[kPubKeyBytes], uint32_t nowMs, uint32_t waitMs) {
  if (key == nullptr || waitMs == 0) return;
  int match = -1, free_slot = -1, oldest = 0;
  for (int i = 0; i < kPingLoginHistoryKeys; ++i) {
    Entry& e = entries[i];
    if (!e.used) {
      if (free_slot < 0) free_slot = i;
      continue;
    }
    if (memcmp(e.key, key, kPubKeyBytes) == 0) {
      match = i;
      break;
    }
    if ((int32_t)(e.sentMs - entries[oldest].sentMs) < 0) oldest = i;
  }
  const int idx = match >= 0 ? match : (free_slot >= 0 ? free_slot : oldest);
  Entry& e = entries[idx];
  memcpy(e.key, key, kPubKeyBytes);
  e.sentMs = nowMs;
  e.waitMs = waitMs;
  e.used = true;
}

bool PingLoginHistory::holdAt(const uint8_t key[kPubKeyBytes], uint32_t nowMs,
                              uint32_t* untilMs) const {
  if (key == nullptr) return false;
  for (int i = 0; i < kPingLoginHistoryKeys; ++i) {
    const Entry& e = entries[i];
    if (!e.used || memcmp(e.key, key, kPubKeyBytes) != 0) continue;
    const uint32_t until = e.sentMs + e.waitMs;
    if ((int32_t)(until - nowMs) <= 0) return false;
    if (untilMs != nullptr) *untilMs = until;
    return true;
  }
  return false;
}

// ------------------------------------------------------------------------------------------ machine
void PingMachine::reset() {
  r_ = PingResult();
  ph_ = PingPhase::Idle;
  st_ = PingStep::Idle;
  deadline_ms_ = 0;
  expected_tag_ = 0;
  memset(route_, 0, sizeof(route_));
  route_len_ = 0xFF;
  login_flood_ = false;
  plan_ready_ = false;
  plan_ = PingTracePlan();
  started_count_ = 0;
  our_epoch_ = 0;
  our_plausible_ = false;
  our_trustworthy_ = false;
  direct_hash_bytes_ = 2;
  cancelled_step_ = PingStep::Idle;
  cancelled_tag_ = 0;
  cancelled_deadline_ms_ = 0;
  attempt_sent_ms_ = 0;
  login_held_ = false;
  login_hold_until_ = 0;
  // own_history_ and last_trace_tag_ deliberately survive a start(): an old untagged LOGIN_OK or
  // a late TRACE reply from the previous Ping must never be credited to the new one.
}

bool PingMachine::start(const PingConfig& cfg, uint32_t nowMs, PingLoginHistory* sharedHistory) {
  reset();
  shared_history_ = sharedHistory;
  r_.startedMs = nowMs;
  r_.active = true;
  memcpy(r_.key, cfg.key, sizeof(r_.key));
  snprintf(r_.name, sizeof(r_.name), "%s", cfg.name);
  r_.hasSavedPassword = cfg.hasSavedPassword;
  r_.passwordSource = cfg.passwordSource;
  r_.initialRouteKnown = cfg.routeKnown && cfg.outPathLen != 0xFF && validPathLenByte(cfg.outPathLen);
  r_.routeKnown = r_.initialRouteKnown;
  r_.initialHops = r_.initialRouteKnown ? (uint8_t)(cfg.outPathLen & 63) : 0;
  our_epoch_ = cfg.ourEpoch;
  our_plausible_ = cfg.ourClockPlausible;
  our_trustworthy_ = cfg.ourClockTrustworthy;
  direct_hash_bytes_ = cfg.directHashBytes >= 1 && cfg.directHashBytes <= 3 ? cfg.directHashBytes : 2;
  if (r_.initialRouteKnown) {
    route_len_ = cfg.outPathLen;
    const uint8_t hs = (uint8_t)((route_len_ >> 6) + 1);
    const uint8_t hops = (uint8_t)(route_len_ & 63);
    if (hops > 0) memcpy(route_, cfg.outPath, (size_t)hops * hs);
    r_.routeLen = route_len_;
  } else {
    route_len_ = 0xFF;
    r_.routeLen = 0xFF;
  }
  login_flood_ = (route_len_ == 0xFF);
  // S556 P3-2: a restarted Ping (or one to the same repeater inside the earlier login's wait)
  // keeps its Login step in Send until the earlier login could no longer be the one answering.
  PingLoginHistory& hist = shared_history_ != nullptr ? *shared_history_ : own_history_;
  if (hist.holdAt(r_.key, nowMs, &login_hold_until_)) {
    login_held_ = true;
    r_.waitEarlierLogin = true;
  }
  enterStep(PingStep::Login, nowMs);
  return true;
}

void PingMachine::skipRouteDependent(const char* reason) {
  if (!r_.anonOwnerTried && !r_.anonOwnerAnswered && !r_.anonOwnerRateLimited && !r_.ownerInfoAnswered)
    r_.anonOwnerSkipped = true;
  if (!r_.anonRegionsTried && !r_.anonRegionsAnswered && !r_.anonRegionsRateLimited)
    r_.anonRegionsSkipped = true;
  if (!r_.traceTried && !r_.traceAnswered && !r_.traceSkipped) {
    r_.traceSkipped = true;
    snprintf(r_.traceSkipReason, sizeof(r_.traceSkipReason), "%s",
             reason != nullptr ? reason : "skipped: no direct route");
  }
}

void PingMachine::enterStep(PingStep ns, uint32_t nowMs) {
  st_ = ns;
  r_.step = ns;
  expected_tag_ = 0;
  deadline_ms_ = 0;
  if (ns == PingStep::Done) {
    finish(nowMs);
    return;
  }
  ph_ = PingPhase::Send;
  ++started_count_;
  if (ns == PingStep::Trace) {
    plan_ready_ = false;
    plan_ = PingTracePlan();
  }
  if (ns == PingStep::Login) login_flood_ = (route_len_ == 0xFF);
  switch (ns) {
    case PingStep::Login:      snprintf(r_.stepText, sizeof(r_.stepText), "login"); break;
    case PingStep::Status:     snprintf(r_.stepText, sizeof(r_.stepText), "status"); break;
    case PingStep::Telemetry:  snprintf(r_.stepText, sizeof(r_.stepText), "telemetry"); break;
    case PingStep::Neighbours: snprintf(r_.stepText, sizeof(r_.stepText), "neighbours"); break;
    case PingStep::OwnerInfo:  snprintf(r_.stepText, sizeof(r_.stepText), "owner info"); break;
    case PingStep::AnonOwner:  snprintf(r_.stepText, sizeof(r_.stepText), "owner"); break;
    case PingStep::AnonRegions: snprintf(r_.stepText, sizeof(r_.stepText), "regions"); break;
    case PingStep::Trace:      snprintf(r_.stepText, sizeof(r_.stepText), "trace"); break;
    default:                   r_.stepText[0] = '\0'; break;
  }
  refreshProgress();
}

void PingMachine::refreshProgress() {
  r_.stepIndex = started_count_;
  const bool rk = route_len_ != 0xFF;
  uint8_t after = 0;
  switch (st_) {
    case PingStep::Login:      after = (uint8_t)(4 + (rk ? 2 : 0)); break;
    case PingStep::Status:     after = (uint8_t)(3 + (rk ? 2 : 0)); break;
    case PingStep::Telemetry:  after = (uint8_t)(2 + (rk ? 2 : 0)); break;
    case PingStep::Neighbours: after = (uint8_t)(1 + (rk ? 2 : 0)); break;
    case PingStep::OwnerInfo:  after = (uint8_t)(rk ? 2 : 0); break;
    case PingStep::AnonOwner:  after = (uint8_t)(1 + (rk ? 1 : 0)); break;
    case PingStep::AnonRegions: after = (uint8_t)(rk ? 1 : 0); break;
    default: after = 0; break;
  }
  uint8_t total = (uint8_t)(started_count_ + after);
  if (total < r_.stepIndex) total = r_.stepIndex;
  r_.stepTotal = total;
}

bool PingMachine::prepareTrace(uint32_t nowMs) {
  if (st_ != PingStep::Trace || ph_ != PingPhase::Send) return false;
  if (plan_ready_) return true;
  if (route_len_ == 0xFF) {
    r_.traceTried = false;
    r_.traceSkipped = true;
    snprintf(r_.traceSkipReason, sizeof(r_.traceSkipReason), "skipped: no direct route");
    advance(nowMs);
    return false;
  }
  const uint8_t hops = (uint8_t)(route_len_ & 63);
  uint8_t hs = (hops == 0) ? direct_hash_bytes_ : (uint8_t)((route_len_ >> 6) + 1);
  PingTracePlan p;
  bool ok = false;
  if (hs == 1 || hs == 2) ok = buildPingTracePlan(hs, route_, hops, r_.key, &p);
  if (!ok) {
    r_.traceTried = true;
    r_.traceSkipped = true;
    snprintf(r_.traceSkipReason, sizeof(r_.traceSkipReason), "%s",
             (hs != 1 && hs != 2) ? "skipped: 3-byte path hashes" : "skipped: route too long");
    advance(nowMs);
    return false;
  }
  plan_ = p;
  plan_ready_ = true;
  return true;
}

void PingMachine::noteSent(uint32_t tag, uint32_t nowMs, uint32_t waitMs) {
  if (ph_ != PingPhase::Send) return;
  // S556 P3-2: never accept a Login send while the earlier login's answer window is still open.
  if (st_ == PingStep::Login && heldForEarlierLogin(nowMs)) return;
  const uint32_t step_wait =
      (st_ == PingStep::Trace && plan_ready_) ? plan_.timeoutMs
      : (waitMs > 0 ? waitMs : kPingStepTimeoutMs);
  expected_tag_ = tag;
  if (st_ == PingStep::Login) {
    r_.loginTried = true;
    PingLoginHistory& hist = shared_history_ != nullptr ? *shared_history_ : own_history_;
    hist.noteSent(r_.key, nowMs, step_wait);
    login_held_ = false;
    login_hold_until_ = 0;
    r_.waitEarlierLogin = false;
  } else if (st_ == PingStep::Status) {
    r_.statusTried = true;
    // S556 P3-8: snapshot the route this Status request actually uses.
    r_.statusRouteKnown = route_len_ != 0xFF;
    r_.statusHops = r_.statusRouteKnown ? (uint8_t)(route_len_ & 63) : 0;
  } else if (st_ == PingStep::Telemetry) r_.telemetryTried = true;
  else if (st_ == PingStep::Neighbours) r_.neighboursTried = true;
  else if (st_ == PingStep::OwnerInfo) r_.ownerInfoTried = true;
  else if (st_ == PingStep::AnonOwner) r_.anonOwnerTried = true;
  else if (st_ == PingStep::AnonRegions) r_.anonRegionsTried = true;
  else if (st_ == PingStep::Trace) {
    r_.traceTried = true;
    r_.traceTag = tag;
  }
  attempt_sent_ms_ = nowMs;
  deadline_ms_ = nowMs + step_wait;
  ph_ = PingPhase::Wait;
  ++r_.packets;
}

bool PingMachine::heldForEarlierLogin(uint32_t nowMs) {
  if (ph_ != PingPhase::Send || st_ != PingStep::Login) {
    r_.waitEarlierLogin = false;
    login_held_ = false;
    login_hold_until_ = 0;
    return false;
  }
  if (!login_held_) {
    r_.waitEarlierLogin = false;
    return false;
  }
  if ((int32_t)(nowMs - login_hold_until_) >= 0) {
    login_held_ = false;
    login_hold_until_ = 0;
    r_.waitEarlierLogin = false;
    return false;
  }
  r_.waitEarlierLogin = true;
  return true;
}

bool PingMachine::traceTagOwned(uint32_t tag, uint32_t nowMs) const {
  if (tag == 0) return false;
  if (waiting() && st_ == PingStep::Trace && expected_tag_ == tag) return true;
  if (ph_ == PingPhase::Cancelled && cancelledMatches(false, tag, nowMs)) return true;
  if (last_trace_tag_ != 0 && tag == last_trace_tag_) return true;
  return false;
}

void PingMachine::noteSendFailed(uint32_t nowMs) {
  if (ph_ != PingPhase::Send) return;
  if (st_ == PingStep::Login) {
    r_.loginTried = true;
    login_held_ = false;
    login_hold_until_ = 0;
    r_.waitEarlierLogin = false;
  } else if (st_ == PingStep::Status) r_.statusTried = true;
  else if (st_ == PingStep::Telemetry) r_.telemetryTried = true;
  else if (st_ == PingStep::Neighbours) r_.neighboursTried = true;
  else if (st_ == PingStep::OwnerInfo) r_.ownerInfoTried = true;
  else if (st_ == PingStep::AnonOwner) r_.anonOwnerTried = true;
  else if (st_ == PingStep::AnonRegions) r_.anonRegionsTried = true;
  else if (st_ == PingStep::Trace) r_.traceTried = true;
  advance(nowMs);
}

uint32_t PingMachine::ourEpochAt(uint32_t nowMs) const {
  const uint32_t elapsed = nowMs >= r_.startedMs ? nowMs - r_.startedMs : 0;
  return our_epoch_ + elapsed / 1000u;
}

bool PingMachine::onLoginReply(const LoginAnswer& a, int signalSnr4, bool haveSignal, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::Login) return false;
  // S556 P3-2: a reply can only answer a login this Ping actually sent, never an earlier one.
  if (login_held_) return false;
  r_.loginAnswered = true;
  r_.loginOk = a.ok;
  r_.loginAdmin = a.admin;
  r_.loginLegacy = a.legacy;
  r_.loginPermissions = a.permissions;
  r_.loginFwLevel = a.fwLevel;
  r_.loginClock = a.clock;
  r_.loginClockValid = a.ok && a.clockValid;
  if (r_.loginOk) {
    r_.loginHaveRtt = true;
    r_.loginRttMs = attempt_sent_ms_ != 0 && nowMs >= attempt_sent_ms_ ? nowMs - attempt_sent_ms_ : 0;
    r_.loginHaveSignal = haveSignal && signalSnr4 != 0;
    r_.loginSignal4 = (signalSnr4 >= -128 && signalSnr4 <= 127) ? (int8_t)signalSnr4 : 0;
    if (r_.loginClockValid) {
      pingClockInfo(r_.loginClock, ourEpochAt(nowMs), our_plausible_, our_trustworthy_, &r_.clock);
    }
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onStatusReply(const Status& s, int ourSnr4, bool haveOurSnr, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::Status) return false;
  r_.statusTried = true;
  r_.statusAnswered = s.valid;
  if (s.valid) {
    r_.status = s;
    r_.statusHaveOurSnr = haveOurSnr && ourSnr4 != 0;
    r_.statusOurSnr4 = (ourSnr4 >= -128 && ourSnr4 <= 127) ? (int8_t)ourSnr4 : 0;
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onTelemetryReply(const PingTelemetry& t, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::Telemetry) return false;
  r_.telemetryTried = true;
  r_.telemetryAnswered = t.valid;
  if (t.valid) {
    r_.telemetry = t;
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onNeighboursReply(const PingNeighbours& n, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::Neighbours) return false;
  r_.neighboursTried = true;
  r_.neighboursAnswered = n.valid;
  if (n.valid) {
    r_.neighbours = n;
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onOwnerInfoReply(const PingOwnerInfo& o, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::OwnerInfo) return false;
  r_.ownerInfoTried = true;
  r_.ownerInfoAnswered = o.valid;
  if (o.valid) {
    r_.ownerInfo = o;
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onAnonOwnerReply(const PingAnonOwner& o, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::AnonOwner) return false;
  r_.anonOwnerTried = true;
  r_.anonOwnerAnswered = o.valid;
  if (o.valid) {
    r_.anonOwner = o;
    r_.anyAnswered = true;
    if (o.clockValid && (!r_.clock.have || !r_.loginClockValid)) {
      pingClockInfo(o.clock, ourEpochAt(nowMs), our_plausible_, our_trustworthy_, &r_.clock);
    }
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onAnonRegionsReply(const PingAnonRegions& regs, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::AnonRegions) return false;
  r_.anonRegionsTried = true;
  r_.anonRegionsAnswered = regs.valid;
  if (regs.valid) {
    r_.anonRegions = regs;
    r_.anyAnswered = true;
    if (regs.clockValid && (!r_.clock.have || !r_.loginClockValid)) {
      pingClockInfo(regs.clock, ourEpochAt(nowMs), our_plausible_, our_trustworthy_, &r_.clock);
    }
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onAnonRateLimited(uint32_t waitSec, uint32_t nowMs) {
  if (ph_ != PingPhase::Send) return false;
  if (st_ != PingStep::AnonOwner && st_ != PingStep::AnonRegions) return false;
  if (waitSec < 1) waitSec = 1;
  if (st_ == PingStep::AnonOwner) {
    r_.anonOwnerRateLimited = true;
    r_.anonOwnerRetrySec = waitSec;
  } else {
    r_.anonRegionsRateLimited = true;
    r_.anonRegionsRetrySec = waitSec;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onTraceReply(const PingTrace& tr, uint32_t nowMs) {
  if (ph_ != PingPhase::Wait || st_ != PingStep::Trace) return false;
  last_trace_tag_ = expected_tag_;
  r_.traceTried = true;
  r_.traceAnswered = tr.valid;
  if (tr.valid) {
    r_.trace = tr;
    r_.trace.haveRtt = true;
    r_.trace.rttMs = attempt_sent_ms_ != 0 && nowMs >= attempt_sent_ms_ ? nowMs - attempt_sent_ms_ : 0;
    r_.anyAnswered = true;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onBadReply(uint32_t nowMs) {
  if (ph_ != PingPhase::Wait) return false;
  if (st_ == PingStep::Login) {
    r_.loginAnswered = false;
    r_.loginOk = false;
  }
  advance(nowMs);
  return true;
}

bool PingMachine::onTimeout(uint32_t nowMs) {
  if (ph_ != PingPhase::Wait) return false;
  if ((int32_t)(nowMs - deadline_ms_) < 0) return false;
  if (st_ == PingStep::Login) {
    if (!login_flood_ && !r_.loginFloodRetried) {
      r_.loginFloodRetried = true;
      login_flood_ = true;
      ph_ = PingPhase::Send;
      deadline_ms_ = 0;
      expected_tag_ = 0;
      refreshProgress();
      return true;
    }
    r_.loginAnswered = false;
    r_.loginOk = false;
    advance(nowMs);
    return false;
  }
  if (st_ == PingStep::Trace) last_trace_tag_ = expected_tag_;   // S556 P3-4: a late copy is dropped
  advance(nowMs);
  return false;
}

void PingMachine::advance(uint32_t nowMs) {
  switch (st_) {
    case PingStep::Login:
      if (r_.loginOk) enterStep(PingStep::Status, nowMs);
      else if (route_len_ != 0xFF) enterStep(PingStep::AnonOwner, nowMs);
      else {
        skipRouteDependent("skipped: no direct route");
        enterStep(PingStep::Done, nowMs);
      }
      break;
    case PingStep::Status:     enterStep(PingStep::Telemetry, nowMs); break;
    case PingStep::Telemetry:  enterStep(PingStep::Neighbours, nowMs); break;
    case PingStep::Neighbours: enterStep(PingStep::OwnerInfo, nowMs); break;
    case PingStep::OwnerInfo:
      if (route_len_ != 0xFF) enterStep(PingStep::AnonRegions, nowMs);
      else {
        if (!r_.anonRegionsTried && !r_.anonRegionsAnswered && !r_.anonRegionsRateLimited)
          r_.anonRegionsSkipped = true;
        if (!r_.traceTried && !r_.traceAnswered && !r_.traceSkipped) {
          r_.traceSkipped = true;
          snprintf(r_.traceSkipReason, sizeof(r_.traceSkipReason), "skipped: no direct route");
        }
        enterStep(PingStep::Done, nowMs);
      }
      break;
    case PingStep::AnonOwner: enterStep(PingStep::AnonRegions, nowMs); break;
    case PingStep::AnonRegions:
      if (route_len_ != 0xFF) enterStep(PingStep::Trace, nowMs);
      else {
        if (!r_.traceTried && !r_.traceAnswered && !r_.traceSkipped) {
          r_.traceSkipped = true;
          snprintf(r_.traceSkipReason, sizeof(r_.traceSkipReason), "skipped: no direct route");
        }
        enterStep(PingStep::Done, nowMs);
      }
      break;
    case PingStep::Trace: enterStep(PingStep::Done, nowMs); break;
    default: enterStep(PingStep::Done, nowMs); break;
  }
}

void PingMachine::onRouteLearned(const uint8_t* path, uint8_t pathLen, uint32_t nowMs) {
  (void)nowMs;
  if (path == nullptr || !validPathLenByte(pathLen)) return;
  const uint8_t hash_size = (uint8_t)((pathLen >> 6) + 1);
  const uint8_t hops = (uint8_t)(pathLen & 63);
  route_len_ = pathLen;
  memset(route_, 0, sizeof(route_));
  if (hops > 0) memcpy(route_, path, (size_t)hops * hash_size);
  r_.routeKnown = true;
  r_.routeLen = pathLen;
  if (st_ == PingStep::Login) refreshProgress();
}

void PingMachine::finish(uint32_t nowMs) {
  st_ = PingStep::Done;
  r_.step = PingStep::Done;
  ph_ = PingPhase::Done;
  r_.active = false;
  r_.finished = true;
  r_.elapsedMs = nowMs >= r_.startedMs ? nowMs - r_.startedMs : 0;
  r_.stepIndex = started_count_;
  r_.stepTotal = started_count_;
  r_.passwordNotSavedNoAnswer =
      pingPasswordNotSavedNoAnswer(r_.passwordSource, r_.loginOk, r_.loginAnswered);
  r_.waitEarlierLogin = false;
  login_held_ = false;
  login_hold_until_ = 0;
}

void PingMachine::cancel(uint32_t nowMs) {
  if (!running()) return;
  cancelled_step_ = (ph_ == PingPhase::Wait) ? st_ : PingStep::Idle;
  cancelled_tag_ = (ph_ == PingPhase::Wait) ? expected_tag_ : 0;
  // S556 P3-3: the cancelled reply drain ends at the cancelled step's own deadline. A reply that
  // arrives after that deadline is no longer this Ping's.
  cancelled_deadline_ms_ = (ph_ == PingPhase::Wait) ? deadline_ms_ : 0;
  if (cancelled_step_ == PingStep::Trace) last_trace_tag_ = cancelled_tag_;
  r_.active = false;
  r_.cancelled = true;
  r_.finished = true;
  r_.elapsedMs = nowMs >= r_.startedMs ? nowMs - r_.startedMs : 0;
  r_.waitEarlierLogin = false;
  login_held_ = false;
  login_hold_until_ = 0;
  ph_ = PingPhase::Cancelled;
}

bool PingMachine::cancelledMatches(bool is_login, uint32_t tag, uint32_t nowMs) const {
  if (ph_ != PingPhase::Cancelled || cancelled_step_ == PingStep::Idle) return false;
  if (cancelled_deadline_ms_ == 0 || (int32_t)(nowMs - cancelled_deadline_ms_) >= 0) return false;
  if (cancelled_step_ == PingStep::Login) return is_login;
  return !is_login && tag == cancelled_tag_;
}

// ------------------------------------------------------------------------------------------- sheet
namespace {
LoginAnswer makeLoginAnswer(const PingResult& r) {
  LoginAnswer a;
  a.ok = r.loginOk;
  a.admin = r.loginAdmin;
  a.legacy = r.loginLegacy;
  a.permissions = r.loginPermissions;
  a.fwLevel = r.loginFwLevel;
  a.clock = r.loginClock;
  a.clockValid = r.loginClockValid;
  return a;
}

template <typename F>
void emitPingRows(const PingResult& r, F&& add) {
  if (!r.active && !r.finished) return;
  const bool prominent = pingPasswordProminent(r);

  auto addRow = [&](const char* label, const char* value, bool dim, bool action = false) {
    add(label != nullptr ? label : "", value != nullptr ? value : "", dim, action);
  };

  // Prominent Password action is literally the FIRST row of the result sheet.
  if (prominent) addRow("Password", kPingPasswordPrompt, false, true);

  // 0. Top line: progress while running, or the honest result when finished.
  if (r.active) {
    if (r.waitEarlierLogin) {
      // S556 P3-2: the Login step stays unsent until the earlier login's window is over.
      addRow(kPingWaitingEarlierLogin, "", false);
    } else {
      char label[96];
      snprintf(label, sizeof(label), "step %u/%u: %s...", (unsigned)r.stepIndex, (unsigned)r.stepTotal,
               r.stepText[0] ? r.stepText : "ping");
      addRow(label, "", false);
    }
  } else if (r.finished && !r.cancelled) {
    if (r.loginOk) {
      char val[64];
      char rtt[24] = "";
      if (r.loginHaveRtt) snprintf(rtt, sizeof(rtt), ", %.1f s", (double)r.loginRttMs / 1000.0);
      snprintf(val, sizeof(val), "%s, %s%s", pingRoleText(makeLoginAnswer(r)),
               pingPasswordSourceText(r.passwordSource), rtt);
      addRow("Reached", val, false);
    } else {
      const char* w = pingHonestResult(r);
      if (w != nullptr && w[0] != '\0') addRow(w, "", false);
    }
  } else if (r.cancelled) {
    addRow("Cancelled", "stopped waiting", true);
  }

  if (r.passwordNotSavedNoAnswer) addRow("Password", kPingPasswordNotSaved, true);

  // 1. Login
  const bool login_done = r.loginOk || r.loginAnswered || !r.active || r.step != PingStep::Login;
  if (r.loginTried && login_done) {
    if (r.loginOk) {
      char val[64];
      char rtt[24] = "";
      if (r.loginHaveRtt) snprintf(rtt, sizeof(rtt), ", %.1f s", (double)r.loginRttMs / 1000.0);
      snprintf(val, sizeof(val), "%s, %s%s", pingRoleText(makeLoginAnswer(r)),
               pingPasswordSourceText(r.passwordSource), rtt);
      addRow("Login", val, false);
    } else if (r.loginAnswered) {
      addRow("Login", "refused", true);
    } else {
      addRow("Login", "no answer", true);
    }
  }
  if (r.ownerInfoAnswered && r.ownerInfo.firmware[0] != '\0') {
    char val[64];
    if (r.loginOk && r.loginFwLevel > 0)
      snprintf(val, sizeof(val), "%s (level %u)", r.ownerInfo.firmware, (unsigned)r.loginFwLevel);
    else
      snprintf(val, sizeof(val), "%s", r.ownerInfo.firmware);
    addRow("Firmware", val, false);
  } else if (r.loginOk && r.loginFwLevel > 0) {
    char val[24];
    snprintf(val, sizeof(val), "level %u", (unsigned)r.loginFwLevel);
    addRow("Firmware", val, false);
  }
  if (r.clock.have || (r.loginOk && r.loginClock != 0) ||
      (r.anonOwnerAnswered && r.anonOwner.clock != 0)) {
    addRow("Clock", r.clock.text[0] ? r.clock.text : "unknown", r.clock.wrong);
  }

  // 2. Status
  const bool status_known = r.statusAnswered || !r.active || r.step != PingStep::Status;
  bool batt_shown = false;
  if (r.statusTried && status_known) {
    if (r.statusAnswered && r.status.valid) {
      char val[64];
      if (batteryPingText(val, sizeof(val), r.status.battMv) > 0 && strcmp(val, "n/a") != 0) {
        addRow("Battery", val, false);
        batt_shown = true;
      }
      char up[24];
      uptimeText(up, sizeof(up), r.status.uptimeSec);
      addRow("Uptime", up, false);
      // SNR both ways ONLY for a direct neighbour (0 hops): the repeater's last_snr is how it heard
      // us, our reply's SNR is how we heard it. S556 P3-8: decide from the route the Status request
      // actually used (a flood login can teach the direct route before Status is sent).
      const bool direct = r.statusRouteKnown && r.statusHops == 0;
      if (direct) {
        char snr[32];
        snrBothText(snr, sizeof(snr), true, (int8_t)r.status.lastSnr4, r.statusHaveOurSnr,
                    r.statusOurSnr4);
        addRow("SNR", snr, false);
      } else {
        char snr[24];
        snrText(snr, sizeof(snr), (int8_t)r.status.lastSnr4);
        addRow("Last SNR", snr, false);
      }
      snprintf(val, sizeof(val), "%d dBm", (int)r.status.noiseFloor);
      addRow("Noise floor", val, false);
      snprintf(val, sizeof(val), "rx %lu \xC2\xB7 tx %lu", (unsigned long)r.status.rxPackets,
               (unsigned long)r.status.txPackets);
      addRow("Packets", val, false);
    } else {
      addRow("Status", "no answer", true);
    }
  }

  // 3. Telemetry
  const bool telem_known = r.telemetryAnswered || !r.active || r.step != PingStep::Telemetry;
  if (r.telemetryTried && telem_known) {
    if (r.telemetryAnswered) {
      bool tel_row = false;
      if (!batt_shown && r.telemetry.haveVoltage) {
        char val[64];
        if (batteryPingText(val, sizeof(val), r.telemetry.voltageMv) > 0 && strcmp(val, "n/a") != 0) {
          addRow("Battery", val, false);
          batt_shown = true;
          tel_row = true;
        }
      }
      if (r.telemetry.haveTemp) {
        char val[24];
        snprintf(val, sizeof(val), "%.1f \xC2\xB0" "C", (double)r.telemetry.tempC);
        addRow("MCU temp", val, false);
        tel_row = true;
      }
      if (!tel_row) {
        const bool readings = r.telemetry.haveVoltage || r.telemetry.haveTemp;
        addRow("Telemetry", readings ? "ok" : "no readings", !readings);
      }
    } else {
      addRow("Telemetry", "no answer", true);
    }
  }

  // 4. Neighbours
  const bool nb_known = r.neighboursAnswered || !r.active || r.step != PingStep::Neighbours;
  if (r.neighboursTried && nb_known) {
    if (r.neighboursAnswered) {
      char val[64];
      snprintf(val, sizeof(val), "%u total", (unsigned)r.neighbours.total);
      addRow("Neighbours", val, false);
      for (int i = 0; i < r.neighbours.count; ++i) {
        const PingNeighbour& nb = r.neighbours.items[i];
        char who[32] = "";
        if (nb.named && nb.name[0] != '\0') snprintf(who, sizeof(who), "%s", nb.name);
        else hexBytes(nb.prefix, nb.prefixLen, who, sizeof(who));
        char snr[24];
        snrText(snr, sizeof(snr), nb.snr4);
        snprintf(val, sizeof(val), "%s, %lu s ago", snr, (unsigned long)nb.secsAgo);
        addRow(who[0] ? who : "?", val, false);
      }
    } else {
      addRow("Neighbours", "no answer", true);
    }
  }

  // 5. Owner info 0x07 (logged in)
  const bool owner_known = r.ownerInfoAnswered || !r.active || r.step != PingStep::OwnerInfo;
  if (r.ownerInfoTried && owner_known) {
    if (r.ownerInfoAnswered) {
      addRow("Owner name", r.ownerInfo.name[0] ? r.ownerInfo.name : "(empty)", !r.ownerInfo.name[0]);
      if (r.ownerInfo.owner[0]) addLongValue(addRow, "Owner info", r.ownerInfo.owner, false);
      else addRow("Owner info", "(none)", true);
    } else {
      addRow("Owner info", "no answer", true);
    }
  }

  // 6. Anonymous OWNER (only when login failed and the route is direct)
  const bool anon_owner_known = r.anonOwnerAnswered || r.anonOwnerRateLimited || r.anonOwnerSkipped ||
                                !r.active || r.step != PingStep::AnonOwner;
  if ((r.anonOwnerTried || r.anonOwnerRateLimited || r.anonOwnerSkipped) && anon_owner_known) {
    if (r.anonOwnerSkipped) {
      addRow("Owner info", "skipped: no direct route", true);
    } else if (r.anonOwnerRateLimited) {
      char val[64];
      snprintf(val, sizeof(val), "rate limited, try again in %u s", (unsigned)r.anonOwnerRetrySec);
      addRow("Owner info", val, true);
    } else if (r.anonOwnerAnswered) {
      addRow("Owner name", r.anonOwner.name[0] ? r.anonOwner.name : "(empty)", !r.anonOwner.name[0]);
      if (r.anonOwner.owner[0]) addLongValue(addRow, "Owner info", r.anonOwner.owner, false);
      else addRow("Owner info", "(none)", true);
    } else {
      addRow("Owner info", "no answer", true);
    }
  }

  // 7. Anonymous REGIONS: one row per name
  const bool reg_known = r.anonRegionsAnswered || r.anonRegionsRateLimited || r.anonRegionsSkipped ||
                         !r.active || r.step != PingStep::AnonRegions;
  if ((r.anonRegionsTried || r.anonRegionsRateLimited || r.anonRegionsSkipped) && reg_known) {
    if (r.anonRegionsSkipped) {
      addRow("Regions", "skipped: no direct route", true);
    } else if (r.anonRegionsRateLimited) {
      char val[64];
      snprintf(val, sizeof(val), "rate limited, try again in %u s", (unsigned)r.anonRegionsRetrySec);
      addRow("Regions", val, true);
    } else if (r.anonRegionsAnswered) {
      char val[24];
      if (r.anonRegions.count == 0) snprintf(val, sizeof(val), "none");
      else snprintf(val, sizeof(val), "%d", r.anonRegions.count);
      addRow("Regions", val, false);
      for (int i = 0; i < r.anonRegions.count; ++i) addRow(r.anonRegions.names[i], "", false);
      if (r.anonRegions.truncated) addRow("Regions", "more...", true);
    } else {
      addRow("Regions", "no answer", true);
    }
  }

  // 8. Trace: each hop labelled by WHO HEARD WHOM, out and back.
  const bool trace_known = r.traceAnswered || r.traceSkipped || !r.active || r.step != PingStep::Trace;
  if (trace_known && (r.traceTried || r.traceSkipped)) {
    if (r.traceSkipped) {
      addRow("Trace", r.traceSkipReason[0] ? r.traceSkipReason : "skipped: no direct route", true);
    } else if (r.traceAnswered) {
      char val[64];
      if (r.trace.haveRtt)
        snprintf(val, sizeof(val), "%u hop%s \xC2\xB7 %.1f s", (unsigned)r.trace.entries,
                 r.trace.entries == 1 ? "" : "s", (double)r.trace.rttMs / 1000.0);
      else
        snprintf(val, sizeof(val), "%u hop%s", (unsigned)r.trace.entries,
                 r.trace.entries == 1 ? "" : "s");
      addRow("Trace", val, false);
      for (int i = 0; i < r.trace.count; ++i) {
        const PingTraceSegment& s = r.trace.seg[i];
        char value[24] = "";
        bool dim = s.dim;
        if (s.haveSnr) {
          snrText(value, sizeof(value), s.snr4);
        } else {
          snprintf(value, sizeof(value), "no reading");
          dim = true;
        }
        addRow(s.label[0] ? s.label : "?", value, dim);
      }
      if (r.trace.totalSegments > r.trace.count) {
        char more[32];
        snprintf(more, sizeof(more), "+%d more", r.trace.totalSegments - r.trace.count);
        addRow("Trace", more, true);
      }
    } else if (r.traceTried) {
      addRow("Trace", "no answer", true);
    }
  }

  // Quiet Password action at the end when it is not the prominent first row.
  if (!prominent) addRow("Password", "Enter", false, true);
}

struct SheetCounter { int n = 0; };
struct SheetAt {
  int target = 0;
  int seen = 0;
  bool found = false;
  PingSheetRow* out = nullptr;
};
}  // namespace

int pingSheetLineCount(const PingResult& r) {
  SheetCounter c;
  emitPingRows(r, [&](const char* l, const char* v, bool d, bool) {
    (void)l;
    (void)v;
    (void)d;
    ++c.n;
    return true;
  });
  return c.n;
}

bool pingSheetLineAt(const PingResult& r, int index, PingSheetRow* out) {
  if (out == nullptr || index < 0) return false;
  *out = PingSheetRow();
  SheetAt a;
  a.target = index;
  a.out = out;
  emitPingRows(r, [&](const char* l, const char* v, bool d, bool action) {
    if (a.found) return false;
    if (a.seen == a.target) {
      snprintf(out->label, sizeof(out->label), "%s", l);
      snprintf(out->value, sizeof(out->value), "%s", v);
      out->dim = d;
      out->passwordAction = action;
      a.found = true;
      return false;
    }
    ++a.seen;
    return true;
  });
  return a.found;
}

int pingPasswordRowIndex(const PingResult& r) {
  const int total = pingSheetLineCount(r);
  PingSheetRow row;
  for (int i = 0; i < total; ++i) {
    if (pingSheetLineAt(r, i, &row) && row.passwordAction) return i;
  }
  return -1;
}

}  // namespace rptr
}  // namespace om
