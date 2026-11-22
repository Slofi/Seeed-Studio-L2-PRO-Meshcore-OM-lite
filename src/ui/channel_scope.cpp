// SPDX-License-Identifier: MIT
// The Region / scope model's one implementation (see channel_scope.h for what a scope IS).
#include "channel_scope.h"

namespace om {
namespace ui {

int scopeNameCanonical(const char* typed, char* out, int cap) {
  if (out == nullptr || cap <= 0) return -1;
  out[0] = 0;
  if (typed == nullptr) return -1;

  const char* p = typed;
  while (*p == ' ') ++p;      // a pasted name carries air; the keyboard itself cannot type it
  if (*p == '#') ++p;         // '#si' and 'si' are one region: MeshCore hashes '#name' either way
  while (*p == ' ') ++p;
  if (*p == '$') return -1;   // a private region's key cannot be derived from its name
  if (*p == 0) return -1;

  // The name ends at its last non-space character, so trailing air is trimmed, not refused.
  const char* end = p + strlen(p);
  while (end > p && end[-1] == ' ') --end;

  // Validate the WHOLE name before writing a byte: a refused name must leave `out` empty, or a
  // half-copied "si lj" would look like the region "si" to whoever reads the buffer.
  const int n = (int)(end - p);
  if (n <= 0 || n > kScopeNameMax || n + 1 > cap) return -1;
  for (int i = 0; i < n; ++i) {
    if (!om::rptr::regionNameChar(p[i])) return -1;
  }
  memcpy(out, p, (size_t)n);
  out[n] = 0;
  return n;
}

ScopePlan scopePlanFor(const char* stored, const char* nodeDefault) {
  ScopePlan p;
  p.mode = scopeModeFor(stored);

  if (p.mode == ScopeMode::Region) {
    // A stored value that is no longer a legal name (corrupt NVS, a hand-edited record) must not be
    // silently truncated into a DIFFERENT region: it falls back to Default, which is what an
    // unset channel does.
    if (scopeNameCanonical(stored, p.region, (int)sizeof(p.region)) > 0) return p;
    p.region[0] = 0;
    p.mode = ScopeMode::Default;
  }
  if (p.mode == ScopeMode::None) return p;

  p.mode = ScopeMode::Default;
  p.inheritsDefault = true;
  if (nodeDefault != nullptr && nodeDefault[0] != 0) {
    char canon[kScopeNameMax + 1];
    // The node default is whatever the phone app stored; a '$private' default keeps working because
    // the send path uses NodePrefs::default_scope_key for it, not a name-derived key.
    if (scopeNameCanonical(nodeDefault, canon, (int)sizeof(canon)) > 0) {
      snprintf(p.region, sizeof(p.region), "%s", canon);
    }
  }
  return p;
}

void scopeRegionText(const char* region, char* out, int cap) {
  if (out == nullptr || cap <= 0) return;
  if (region == nullptr || region[0] == 0) {
    snprintf(out, (size_t)cap, "not set");
    return;
  }
  snprintf(out, (size_t)cap, "#%s", region[0] == '#' ? region + 1 : region);
}

void scopeSettingText(const char* stored, char* out, int cap) {
  if (out == nullptr || cap <= 0) return;
  switch (scopeModeFor(stored)) {
    case ScopeMode::None:   snprintf(out, (size_t)cap, "none"); break;
    case ScopeMode::Region: scopeRegionText(stored, out, cap); break;
    default:                snprintf(out, (size_t)cap, "default"); break;
  }
}

void scopeDefaultText(const char* nodeDefault, char* out, int cap) {
  if (out == nullptr || cap <= 0) return;
  if (nodeDefault != nullptr && nodeDefault[0] != 0) scopeRegionText(nodeDefault, out, cap);
  else snprintf(out, (size_t)cap, "unscoped");
}

}  // namespace ui
}  // namespace om
