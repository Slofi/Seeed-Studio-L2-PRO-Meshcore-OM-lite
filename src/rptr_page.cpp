// SPDX-License-Identifier: MIT
// EST-362: the RPTR interaction model's implementation. Plain arithmetic and text, host-tested.
#include "rptr_page.h"

#include "ui/age.h"   // EST-367: the one "is this stamp real" rule (neighbour times)

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace om {
namespace rptr {
namespace {

void copyText(char* dst, size_t cap, const char* src) {
  if (dst == nullptr || cap == 0) return;
  if (src == nullptr) src = "";
  size_t n = strlen(src);
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

void addRow(ScreenOut* out, const char* label, const char* value, Act act, bool on = false,
            uint8_t index = 0) {
  if (out == nullptr || out->count >= kUiRowCap) return;
  UiRow& r = out->rows[out->count++];
  copyText(r.label, sizeof(r.label), label);
  copyText(r.value, sizeof(r.value), value == nullptr ? "" : value);
  r.act = act;
  r.on = on;
  r.index = index;
}

// The region a row stands for: the wildcard region is shown as "*" like CommonCLI does.
const char* regionName(const Region& r) { return r.name[0] ? r.name : "*"; }

bool regionIsWildcard(const Region& r) { return r.wildcard || strcmp(regionName(r), "*") == 0; }

// "46.25000" from MeshCore's micro-degrees: five decimals (the store is a float) and always the same
// width. EST-364: the old "%05u" printed SIX digits whenever the fraction started with a digit, so
// Argus's "14.501452" and "46.05000" did not line up and the wrong field read as a real number.
void coordText(char* out, size_t cap, int32_t e6) {
  if (out == nullptr || cap == 0) return;
  const bool neg = e6 < 0;
  const int64_t micro = neg ? -(int64_t)e6 : (int64_t)e6;
  const int64_t five = (micro + 5) / 10;   // 1e-5 degrees, rounded
  snprintf(out, cap, "%s%lld.%05u", (neg && five != 0) ? "-" : "", (long long)(five / 100000),
           (unsigned)(five % 100000));
}

void positionText(char* out, size_t cap, const Facts& f) {
  if (out == nullptr || cap == 0) return;
  if (!f.posKnown) {
    copyText(out, cap, "not set");
    return;
  }
  char lat[20];
  char lon[20];
  coordText(lat, sizeof(lat), f.latE6);
  coordText(lon, sizeof(lon), f.lonE6);
  // EST-364: a repeater that shares no position answers two zeroes. "0.00000, 0.00000" looks like a
  // place in the Gulf of Guinea, so the row says what it means.
  if (positionNotShared(f.latE6, f.lonE6)) {
    copyText(out, cap, "not shared");
    return;
  }
  snprintf(out, cap, "%s, %s", lat, lon);
}

void regionSummary(char* out, size_t cap, const RegionList& list) {
  if (out == nullptr || cap == 0) return;
  out[0] = 0;
  if (!list.valid) {
    copyText(out, cap, "not read");
    return;
  }
  if (list.count == 0) {
    copyText(out, cap, "none");
    return;
  }
  size_t n = 0;
  for (int i = 0; i < list.count; ++i) {
    const char* name = regionName(list.rows[i]);
    const int w = snprintf(out + n, cap - n, "%s%s", i == 0 ? "" : ", ", name);
    if (w < 0) break;
    const size_t room = cap - n;
    n += (size_t)w < room ? (size_t)w : room - 1;
    if (n + 1 >= cap) break;
  }
}

void radioText(char* out, size_t cap, const RadioValues& v) {
  char f[16];
  char b[16];
  freqText(f, sizeof(f), v.freq_khz);
  bwText(b, sizeof(b), v.bw_hz);
  // EST-366 (rule 1): the CLI `set radio f,bw,sf,cr` has FOUR fields and Argus answers all four
  // ("869.6179809,62.5,8,8"); the row used to drop CR, so the page could not show the coding rate.
  snprintf(out, cap, "%s MHz, SF%u, BW %s, CR%u", f, (unsigned)v.sf, b, (unsigned)v.cr);
}

void advertText(char* out, size_t cap, const Facts& f) {
  if (f.advertLocalKnown && f.advertFloodKnown) {
    snprintf(out, cap, "local %u min, flood %u h", (unsigned)f.advertLocal,
             (unsigned)f.advertFlood);
  } else {
    copyText(out, cap, "not read");
  }
}

void moreText(char* out, size_t cap, const Facts& f) {
  if (f.floodMaxKnown && f.loopKnown) {
    snprintf(out, cap, "flood max %u, loop %s", (unsigned)f.floodMax, loopDetectText(f.loop));
  } else {
    copyText(out, cap, "not read");
  }
}

// "12 s ago" / "3 min ago": the neighbour page's fallback when the shell has no clock time.
void agoText(char* out, size_t cap, int32_t secs) {
  if (secs < 60) snprintf(out, cap, "%ds ago", (int)secs);
  else if (secs < 3600) snprintf(out, cap, "%d min ago", (int)(secs / 60));
  else snprintf(out, cap, "%d h ago", (int)(secs / 3600));
}

}  // namespace

// ---------------------------------------------------------------------------------------------- pages
const char* pageName(Page p) {
  switch (p) {
    case Page::List: return "Repeaters";
    case Page::Repeater: return "Repeater";
    case Page::Name: return "Name";
    case Page::Position: return "Position";
    case Page::Radio: return "Radio";
    case Page::Tx: return "TX power";
    case Page::Repeat: return "Repeat";
    case Page::Regions: return "Regions";
    case Page::AddRegion: return "Add region";
    case Page::HomePicker: return "Home region";
    case Page::DefaultPicker: return "Default scope";
    case Page::Neighbours: return "Neighbours";
    case Page::Advertising: return "Advertising";
    case Page::More: return "More";
    case Page::Console: return "Console";
    default: return "";
  }
}

// ------------------------------------------------------------------------------------------- facts
void Facts::reset() {
  *this = Facts();
  radio = RadioValues();
  clock = 0;
}

// ------------------------------------------------------------------------------------------ drafts
void Draft::reset(const Facts& f, const RegionList& regions, const char* homeName,
                  const char* defScope) {
  v.radio = f.radio;
  v.radio.tx = f.tx;
  v.repeat = f.repeat;
  v.advertLocal = f.advertLocal;
  v.advertFlood = f.advertFlood;
  v.floodMax = f.floodMax;
  v.loop = f.loop;
  v.pathHash = f.pathHash;
  copyText(name, sizeof(name), f.name);
  latE6 = f.latE6;
  lonE6 = f.lonE6;
  sharePos = f.posPolicyKnown ? (f.posPolicy != 0) : true;
  shareBase = sharePos;
  policyKnown = f.posPolicyKnown;
  v.posPolicy = f.posPolicy;
  v.posPolicyKnown = f.posPolicyKnown;
  for (int i = 0; i < kMaxRegions; ++i) {
    flood[i] = i < regions.count ? regions.rows[i].allow : false;
    floodChanged[i] = false;
  }
  hasAdd = false;
  addName[0] = 0;
  addParent[0] = 0;
  parentSel = -1;
  homeChanged = false;
  copyText(home, sizeof(home), homeName == nullptr ? "*" : homeName);
  defaultChanged = false;
  defaultNone = true;
  defaultScope[0] = 0;
  if (defScope != nullptr) {
    defaultNone = defScope[0] == 0;
    copyText(defaultScope, sizeof(defaultScope), defScope);
  }
  // EST-368: remember what the page was seeded with. Everything below is a copy of the values above,
  // never an independent default: a field that still equals its baseline is CLEAN, and only a clean
  // field may be updated by a late read-back answer.
  base = v;
  copyText(nameBase, sizeof(nameBase), name);
  latBase = latE6;
  lonBase = lonE6;
  for (int i = 0; i < kMaxRegions; ++i) floodBase[i] = flood[i];
  copyText(homeBase, sizeof(homeBase), home);
  defaultNoneBase = defaultNone;
  copyText(defaultScopeBase, sizeof(defaultScopeBase), defaultScope);
}

// EST-368 (Filip ~22:30): the first pick on a settings page used to vanish. The page asks for the
// repeater's current values when it opens, and every answer used to reset the WHOLE draft
// (rptrSyncDraft), so a value the finger had just chosen was thrown away by the next answer; the
// second pick stuck because by then the read-backs had finished. Now an answer updates only the
// fields whose draft is still clean.
void Draft::syncClean(const Facts& f, const RegionList& regions, const char* homeName,
                      const char* defScope) {
  auto takeU32 = [](uint32_t& dst, uint32_t& b, uint32_t got) {
    if (dst != b) return;   // touched: never overwritten by an answer
    dst = got;
    b = got;
  };
  auto takeU8 = [](uint8_t& dst, uint8_t& b, uint8_t got) {
    if (dst != b) return;
    dst = got;
    b = got;
  };
  auto takeBool = [](bool& dst, bool& b, bool got) {
    if (dst != b) return;
    dst = got;
    b = got;
  };
  takeU32(v.radio.freq_khz, base.radio.freq_khz, f.radio.freq_khz);
  takeU32(v.radio.bw_hz, base.radio.bw_hz, f.radio.bw_hz);
  takeU8(v.radio.sf, base.radio.sf, f.radio.sf);
  takeU8(v.radio.cr, base.radio.cr, f.radio.cr);
  if (v.radio.tx == base.radio.tx) {
    v.radio.tx = f.tx;
    base.radio.tx = f.tx;
  }
  takeBool(v.repeat, base.repeat, f.repeat);
  takeU8(v.advertLocal, base.advertLocal, f.advertLocal);
  takeU8(v.advertFlood, base.advertFlood, f.advertFlood);
  takeU8(v.floodMax, base.floodMax, f.floodMax);
  if (v.loop == base.loop) {
    v.loop = f.loop;
    base.loop = f.loop;
  }
  takeU8(v.pathHash, base.pathHash, f.pathHash);
  if (strcmp(name, nameBase) == 0) {
    copyText(name, sizeof(name), f.name);
    copyText(nameBase, sizeof(nameBase), f.name);
  }
  if (latE6 == latBase) {
    latE6 = f.latE6;
    latBase = f.latE6;
  }
  if (lonE6 == lonBase) {
    lonE6 = f.lonE6;
    lonBase = f.lonE6;
  }
  if (f.posPolicyKnown) {
    // A clean switch follows the policy the repeater reports; a switch the finger moved is kept.
    const bool factShare = f.posPolicy != 0;
    const bool wasShare = base.posPolicyKnown ? (base.posPolicy != 0) : sharePos;
    if (sharePos == wasShare) {
      sharePos = factShare;
      shareBase = factShare;   // a clean switch follows the answer, baseline and all
    }
    base.posPolicy = f.posPolicy;
    base.posPolicyKnown = true;
    v.posPolicy = f.posPolicy;
    v.posPolicyKnown = true;
    policyKnown = true;
  }
  for (int i = 0; i < regions.count && i < kMaxRegions; ++i) {
    if (floodChanged[i] || flood[i] != floodBase[i]) continue;
    flood[i] = regions.rows[i].allow;
    floodBase[i] = regions.rows[i].allow;
  }
  const char* wasHome = homeName == nullptr ? "*" : homeName;
  if (!homeChanged && strcmp(home, homeBase) == 0) {
    copyText(home, sizeof(home), wasHome);
    copyText(homeBase, sizeof(homeBase), wasHome);
  }
  if (!defaultChanged) {
    const char* wasDef = defScope != nullptr ? defScope : "";
    if (defaultNone == defaultNoneBase && strcmp(defaultScope, defaultScopeBase) == 0) {
      defaultNone = wasDef[0] == 0;
      copyText(defaultScope, sizeof(defaultScope), wasDef);
      defaultNoneBase = defaultNone;
      copyText(defaultScopeBase, sizeof(defaultScopeBase), defaultScope);
    }
  }
}

DirtyFields draftChanges(const Facts& f, const Draft& d, const RegionList& regions,
                         const char* home, const char* defScope) {
  DirtyFields out;
  // A value that was never read is not "changed" by the draft's own seed: the draft is seeded FROM
  // the same facts, so equality holds until the finger moves something. An unnamed/never-read field
  // therefore still shows Apply as soon as the draft carries a value the facts do not.
  out.name = strcmp(d.name, f.name) != 0;
  out.lat = d.latE6 != f.latE6;
  out.lon = d.lonE6 != f.lonE6;
  out.freq = d.v.radio.freq_khz != f.radio.freq_khz;
  out.bw = d.v.radio.bw_hz != f.radio.bw_hz;
  out.sf = d.v.radio.sf != f.radio.sf;
  out.cr = d.v.radio.cr != f.radio.cr;
  out.tx = d.v.radio.tx != f.tx;
  out.repeat = d.v.repeat != f.repeat;
  out.advertLocal = d.v.advertLocal != f.advertLocal;
  out.advertFlood = d.v.advertFlood != f.advertFlood;
  out.floodMax = d.v.floodMax != f.floodMax;
  out.loop = d.v.loop != f.loop;
  out.pathHash = d.v.pathHash != f.pathHash;
  for (int i = 0; i < regions.count && i < kMaxRegions; ++i) {
    if (d.floodChanged[i] || d.flood[i] != regions.rows[i].allow) {
      out.floodRegion = true;
      break;
    }
  }
  const char* wasHome = home != nullptr && home[0] ? home : "*";
  out.home = d.homeChanged || strcmp(d.home, wasHome) != 0;
  const char* wasDef = defScope != nullptr ? defScope : "";
  out.defScope = d.defaultChanged ||
                 (d.defaultNone ? wasDef[0] != 0 : strcmp(d.defaultScope, wasDef) != 0);
  out.addRegion = d.hasAdd && d.addName[0] != 0;
  // EST-368: the Position page's switch is a draft of its own; it differs from what the page seeded
  // (reset() puts the repeater's policy there), so Apply appears the moment it is flipped.
  out.sharePos = d.sharePos != d.shareBase;
  out.any = out.name || out.lat || out.lon || out.freq || out.bw || out.sf || out.cr || out.tx ||
            out.repeat || out.advertLocal || out.advertFlood || out.floodMax || out.loop ||
            out.pathHash || out.floodRegion || out.home || out.defScope || out.addRegion ||
            out.sharePos;
  return out;
}

// ----------------------------------------------------------------------------------------- the list
int unnamedText(const uint8_t* prefix6, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return 0;
  if (prefix6 == nullptr) {
    copyText(out, cap, "unnamed");
    return (int)strlen(out);
  }
  snprintf(out, cap, "unnamed %02x%02x%02x", prefix6[0], prefix6[1], prefix6[2]);
  return (int)strlen(out);
}

const char* signalWord(int8_t snr4) {
  // The dB value rounds to the nearest dB; the words are the ticket's own scale.
  const float db = (float)snr4 / 4.0f;
  if (db >= 12.0f) return "excellent";
  if (db >= 6.0f) return "good";
  if (db >= 0.0f) return "fair";
  if (db >= -4.0f) return "weak";
  return "poor";
}

bool signalText(bool has, int8_t snr4, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return false;
  out[0] = 0;
  if (!has) return false;
  const int db = (int)lround((double)snr4 / 4.0);
  snprintf(out, cap, "%s %d dB", signalWord(snr4), db);
  return true;
}

int listRows(const FoundList& found, const char* const* remembered, int rememberedCount,
             ListRow* out, int cap) {
  if (out == nullptr || cap <= 0) return 0;
  int n = 0;
  const int rememberedCap = rememberedCount < cap ? rememberedCount : cap;
  for (int i = 0; i < rememberedCap; ++i) {
    if (remembered[i] == nullptr || remembered[i][0] == 0) continue;
    ListRow& row = out[n++];
    copyText(row.name, sizeof(row.name), remembered[i]);
    row.saved = true;
    row.foundIndex = 255;
    for (int k = 0; k < found.count; ++k) {
      if (strcmp(found.rows[k].name, remembered[i]) == 0) {
        row.foundIndex = (uint8_t)k;
        row.inContacts = found.rows[k].inContacts;
        const Found& f = found.rows[k];
        signalText(f.hasSnrOut || f.hasSnrIn, f.hasSnrOut ? f.snrOut4 : f.snrIn4, row.signal,
                   sizeof(row.signal));
        break;
      }
    }
    if (n >= cap) return n;
  }
  for (int k = 0; k < found.count && n < cap; ++k) {
    bool already = false;
    for (int i = 0; i < rememberedCap; ++i) {
      if (remembered[i] != nullptr && strcmp(found.rows[k].name, remembered[i]) == 0) {
        already = true;
        break;
      }
    }
    if (already) continue;
    ListRow& row = out[n++];
    if (found.rows[k].name[0]) copyText(row.name, sizeof(row.name), found.rows[k].name);
    else unnamedText(found.rows[k].prefix, row.name, sizeof(row.name));
    row.foundIndex = (uint8_t)k;
    row.inContacts = found.rows[k].inContacts;
    const Found& f = found.rows[k];
    signalText(f.hasSnrOut || f.hasSnrIn, f.hasSnrOut ? f.snrOut4 : f.snrIn4, row.signal,
               sizeof(row.signal));
  }
  return n;
}

// --------------------------------------------------------------------------------------- the screen
void ScreenOut::reset() {
  // EST-363: in place, no temporary. Every member's default is zero or empty, so the bulk clear IS
  // the whole reset; the list of fields that are NOT zero is deliberately empty and must stay so.
  // The cast silences -Wclass-memaccess (the type has default member initialisers but is trivially
  // copyable, which is the property a bulk clear needs).
  memset(static_cast<void*>(this), 0, sizeof(*this));
}

// EST-363's size guard. The loop task's stack is 16,384 B (main.cpp kLoopStackSize); this model is a
// static (RptrView::screen inside g_rptrViewStore) and must never be copied wholesale again. Sizes
// measured on the EST-362 ELF's DWARF: ScreenOut 3,812 B, UiRow 98 B, ScreenIn 60 B. The caps leave a
// little room to grow but stop the kind of growth that forces a copy back onto the stack. EST-367
// added the neighbour scan pointer and the two clocks ScreenIn needs (the progress and the neighbours'
// heard times), 16 B on the host: the cap moved with it, and no copy was introduced.
static_assert(sizeof(ScreenOut) <= 4096, "ScreenOut over 4 KB: check the RPTR stack budget (EST-363)");
static_assert(sizeof(UiRow) <= 128, "UiRow over 128 B: 26 rows would no longer fit ScreenOut");
static_assert(sizeof(ScreenIn) <= 160, "ScreenIn over 160 B: it is passed by reference, keep it small");
// The row text buffers the drawing reads; a change here is a change to every row's fit.
static_assert(sizeof(UiRow::label) == 24, "row label buffer changed");
static_assert(sizeof(UiRow::value) == 64, "row value buffer changed");
static_assert(sizeof(ScreenOut::title) == 40, "page title buffer changed");
static_assert(sizeof(ScreenOut::banner) == 120, "page banner buffer changed");

int buildScreen(const ScreenIn& in, ScreenOut* out) {
  if (out == nullptr) return 0;
  out->reset();
  out->title[0] = 0;

  // EST-366 (rule 4): ONE draft-vs-read-back comparison for the whole page. It decides `hasApply`
  // and each row's dot below; no page keeps its own "changed" flag.
  const Facts emptyFacts;
  const Draft emptyDraft;
  const RegionList emptyRegions;
  const DirtyFields dirty =
      draftChanges(in.facts != nullptr ? *in.facts : emptyFacts,
                   in.draft != nullptr ? *in.draft : emptyDraft,
                   in.regions != nullptr ? *in.regions : emptyRegions, in.home, in.defaultScope);

  switch (in.page) {
    case Page::List:
      return 0;

    case Page::Repeater: {
      const char* name = in.name != nullptr && in.name[0] ? in.name : "Repeater";
      copyText(out->title, sizeof(out->title), name);
      if (!in.loggedIn) {
        copyText(out->subtitle, sizeof(out->subtitle), "repeater, not logged in");
        const AnonFacts* a = in.anon;
        char regions[64] = "not read";
        char clock[40] = "not read";
        char signal[32] = "not heard in the last scan";
        if (a != nullptr) {
          if (a->valid) {
            copyText(regions, sizeof(regions), a->regionCount > 0 ? a->regions : "none");
            clockStampText(clock, sizeof(clock), a->clock);
          } else if (a->rateLimited) {
            // S556 P3-6: nothing was transmitted; show the retry time, like the Ping's anon steps.
            char wait[40];
            snprintf(wait, sizeof(wait), "rate limited, try again in %u s", (unsigned)a->retrySec);
            copyText(regions, sizeof(regions), wait);
            copyText(clock, sizeof(clock), wait);
          } else if (a->asked) {
            copyText(regions, sizeof(regions), "reading...");
            copyText(clock, sizeof(clock), "reading...");
          }
          char s[24];
          if (signalText(a->signalKnown, a->snr4, s, sizeof(s))) {
            copyText(signal, sizeof(signal), s);
          }
        }
        addRow(out, "Regions", regions, Act::None);
        addRow(out, "Clock", clock, Act::None);
        addRow(out, "Signal", signal, Act::None);
        if (in.remembered) {
          addRow(out, "Forget password", "", Act::Forget);
          // S542 X2 (R12): opens the danger-red Forget popup, so the row is danger red too.
          out->rows[out->count - 1].danger = true;
        }
        out->bigButton = true;
        copyText(out->bigLabel, sizeof(out->bigLabel), in.busy ? "Logging in..." : "Log in");
        if (in.busy) copyText(out->banner, sizeof(out->banner), "Logging in to the repeater...");
        else if (in.remembered) copyText(out->banner, sizeof(out->banner),
                                         "Password remembered: Log in is one tap.");
        return out->count;
      }

      // EST-366 (rule 3): a LOGGED-IN page reads only the repeater's own CLI answers. `in.anon` is
      // the pre-login scan cache and is deliberately not consulted here: the anonymous list can be
      // minutes old (Filip removed "lj" on Argus and this page still had it), while the logged-in
      // `region` answer is the truth. `not read` is honest until that answer arrives.
      copyText(out->subtitle, sizeof(out->subtitle), "repeater, logged in");
      const Status* st = in.status;
      const Facts* f = in.facts != nullptr ? in.facts : nullptr;
      const Facts empty;
      if (f == nullptr) f = &empty;

      // The status card: battery, noise floor, uptime, airtime, clock.
      auto cell = [&](const char* label, const char* value) {
        if (out->cellCount >= 6) return;
        StatusCell& c = out->cells[out->cellCount++];
        copyText(c.label, sizeof(c.label), label);
        copyText(c.value, sizeof(c.value), value);
      };
      char v[40];
      if (st != nullptr && st->valid) {
        char volts[16];
        batteryVoltsText(volts, sizeof(volts), st->battMv);
        const int pct = batteryPercent(st->battMv);
        if (pct >= 0) snprintf(v, sizeof(v), "%s %d %%", volts, pct);
        else snprintf(v, sizeof(v), "%s", volts);
        cell("Battery", v);
        snprintf(v, sizeof(v), "%d dBm", (int)st->noiseFloor);
        cell("Noise", v);
        uptimeText(v, sizeof(v), st->uptimeSec);
        cell("Uptime", v);
        uptimeText(v, sizeof(v), st->airtimeSec);
        cell("Airtime", v);
      } else {
        // EST-364: a status request that has not been answered yet says exactly that, in dim ink
        // beside the refresh icon. It is not a refusal, so nothing here is red and nothing says
        // "Refused"; only an answered request fills the numbers in.
        cell("Status", in.statusWait ? "no answer yet" : "tap refresh");
        if (out->cellCount > 0) out->cells[out->cellCount - 1].dim = true;
        cell("Battery", "n/a");
        cell("Noise", "n/a");
        cell("Uptime", "n/a");
        cell("Airtime", "n/a");
      }
      clockText(v, sizeof(v), f->clock);
      cell("Clock", v);

      if (in.clockWrong) {
        char line[120];
        clockStampText(v, sizeof(v), f->clock);
        snprintf(line, sizeof(line), "Clock is wrong: %s", v);
        copyText(out->banner, sizeof(out->banner), line);
        out->bannerButton = true;
      }

      char pos[48];
      positionText(pos, sizeof(pos), *f);
      addRow(out, "Name", f->nameKnown ? f->name : "not read", Act::Open, false,
             (uint8_t)Page::Name);
      addRow(out, "Position", pos, Act::Open, false, (uint8_t)Page::Position);
      char radio[64];
      if (f->radioKnown) radioText(radio, sizeof(radio), f->radio);
      else copyText(radio, sizeof(radio), "not read");
      addRow(out, "Radio", radio, Act::Open, false, (uint8_t)Page::Radio);
      char tx[16];
      if (f->txKnown) snprintf(tx, sizeof(tx), "%d dBm", (int)f->tx);
      else copyText(tx, sizeof(tx), "not read");
      addRow(out, "TX power", tx, Act::Open, false, (uint8_t)Page::Tx);
      char regs[64];
      if (in.regions != nullptr) regionSummary(regs, sizeof(regs), *in.regions);
      else copyText(regs, sizeof(regs), "not read");
      addRow(out, "Regions", regs, Act::Open, false, (uint8_t)Page::Regions);
      char neigh[24];
      if (in.neighbours != nullptr && in.neighbours->valid) {
        snprintf(neigh, sizeof(neigh), "%d heard", in.neighbours->count);
      } else {
        copyText(neigh, sizeof(neigh), "not read");
      }
      addRow(out, "Neighbours", neigh, Act::Open, false, (uint8_t)Page::Neighbours);
      char adv[40];
      advertText(adv, sizeof(adv), *f);
      addRow(out, "Advertising", adv, Act::Open, false, (uint8_t)Page::Advertising);
      addRow(out, "Repeat", f->repeatKnown ? (f->repeat ? "on" : "off") : "not read", Act::Open,
             f->repeat, (uint8_t)Page::Repeat);
      char more[48];
      moreText(more, sizeof(more), *f);
      addRow(out, "More", more, Act::Open, false, (uint8_t)Page::More);
      if (out->count < kUiRowCap) {
        UiRow& restart = out->rows[out->count++];
        copyText(restart.label, sizeof(restart.label), "Restart repeater");
        restart.act = Act::Restart;
        restart.danger = true;
      }
      // S541 (Filip): "there needs to be a way to send out a RPTR ADV, local and flood", then, on
      // the glass: "Move those two buttons out of there [the Advertising page], to the main RPTR
      // menu, under the 'Restart RPTR' button". Admin-only, like every row on this page.
      if (in.loggedIn) {
        addRow(out, "Advert now", advertNowWord(0), Act::AdvertNow, false, 0);
        addRow(out, "Advert now", advertNowWord(1), Act::AdvertNow, false, 1);
      }
      // Power users only: the raw CLI log and the free line live at the very bottom.
      addRow(out, "Console", "raw command log", Act::Open, false, (uint8_t)Page::Console);
      return out->count;
    }

    case Page::Name: {
      copyText(out->title, sizeof(out->title), "Name");
      const Draft* d = in.draft;
      addRow(out, "Name", d ? d->name : "", Act::Edit, false, 0);
      out->rows[out->count - 1].changed = dirty.name;
      out->hasApply = in.draft != nullptr && dirty.name;
      return out->count;
    }

    case Page::Position: {
      copyText(out->title, sizeof(out->title), "Position");
      const Draft* d = in.draft;
      char lat[20] = "";
      char lon[20] = "";
      if (d != nullptr) {
        coordText(lat, sizeof(lat), d->latE6);
        coordText(lon, sizeof(lon), d->lonE6);
      }
      // EST-366 (rule 6): the map is the primary way to place the repeater; the two numeric fields
      // stay as the secondary option (a value typed here still applies the same two CLI lines).
      addRow(out, "Pick on map", "pan and zoom", Act::MapPick);
      out->rows[out->count - 1].arrow = true;
      addRow(out, "Latitude", lat, Act::Edit, false, 0);
      out->rows[out->count - 1].changed = dirty.lat;
      addRow(out, "Longitude", lon, Act::Edit, false, 1);
      out->rows[out->count - 1].changed = dirty.lon;
      // EST-368 (Filip): a repeater can stop sharing its position. Off is the repeater's own
      // `gps advert none` where its firmware has it, else lat/lon 0, and one advert so the other
      // nodes learn it at once. The page says plainly that others drop the point only when they hear
      // that advert, and that a node which stored it may keep showing the old one until then.
      addRow(out, "Share position", d && d->sharePos ? "on" : "off", Act::Toggle);
      out->rows[out->count - 1].on = d ? d->sharePos : true;
      out->rows[out->count - 1].changed = dirty.sharePos;
      // The sentence the ticket asks for is split where the layout can hold it: the banner is one
      // ellipsized line, so the first half is the banner and the second is a note row that wraps to
      // the page's width. Both are plain: nobody has to read the code to know when the point goes.
      if (out->banner[0] == 0) {
        copyText(out->banner, sizeof(out->banner),
                 "Off: others drop it when they hear the next advert.");
      }
      addRow(out, "Note", "A node that stored the old point may keep showing it.", Act::None);
      out->hasApply = in.draft != nullptr && (dirty.lat || dirty.lon || dirty.sharePos);
      return out->count;
    }

    case Page::Radio: {
      copyText(out->title, sizeof(out->title), "Radio");
      const Draft* d = in.draft;
      const RadioValues rv = d ? d->v.radio : RadioValues();
      char v[24];
      char f[16];
      freqText(f, sizeof(f), rv.freq_khz);
      snprintf(v, sizeof(v), "%s MHz", f);
      addRow(out, "Frequency", v, Act::Step, false, (uint8_t)RadioKey::Freq);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.freq;
      char b[12];
      bwText(b, sizeof(b), rv.bw_hz);
      snprintf(v, sizeof(v), "%s kHz", b);
      addRow(out, "Bandwidth", v, Act::Step, false, (uint8_t)RadioKey::Bw);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.bw;
      snprintf(v, sizeof(v), "SF%u", (unsigned)rv.sf);
      addRow(out, "Spread factor", v, Act::Step, false, (uint8_t)RadioKey::Sf);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.sf;
      // EST-366 (rule 1): the coding rate is one of the four fields `set radio f,bw,sf,cr` takes,
      // clamped 5..8 by radioStep(); it is editable here like SF and BW.
      snprintf(v, sizeof(v), "CR%u", (unsigned)rv.cr);
      addRow(out, "Coding rate", v, Act::Step, false, (uint8_t)RadioKey::Cr);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.cr;
      out->hasApply = in.draft != nullptr && (dirty.freq || dirty.bw || dirty.sf || dirty.cr);
      out->applyDanger = out->hasApply;
      copyText(out->banner, sizeof(out->banner),
               "The mesh radio the repeater uses. A change needs a restart to take effect.");
      return out->count;
    }

    case Page::Tx: {
      copyText(out->title, sizeof(out->title), "TX power");
      const Draft* d = in.draft;
      char v[16];
      snprintf(v, sizeof(v), "%d dBm", d ? (int)d->v.radio.tx : 14);
      addRow(out, "TX power", v, Act::Step, false, (uint8_t)RadioKey::Tx);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.tx;
      out->hasApply = in.draft != nullptr && dirty.tx;
      return out->count;
    }

    case Page::Repeat: {
      copyText(out->title, sizeof(out->title), "Repeat");
      const Draft* d = in.draft;
      addRow(out, "Repeat floods", d && d->v.repeat ? "on" : "off", Act::Toggle);
      out->rows[out->count - 1].on = d ? d->v.repeat : true;
      out->rows[out->count - 1].changed = dirty.repeat;
      out->hasApply = in.draft != nullptr && dirty.repeat;
      // S542 X2 (R12): turning Repeat off asks with the red key, so its Apply is red while the
      // draft turns it off (turning it on is the normal gold one).
      out->applyDanger = out->hasApply && d != nullptr && !d->v.repeat;
      copyText(out->banner, sizeof(out->banner),
               "Off means this repeater stops passing other nodes' floods on.");
      return out->count;
    }

    case Page::Regions: {
      copyText(out->title, sizeof(out->title), "Regions");
      const Draft* d = in.draft;
      const RegionList* list = in.regions;
      if (list == nullptr || !list->valid) {
        addRow(out, "Regions", "not read", Act::None);
      } else if (list->count == 0) {
        addRow(out, "Regions", "none", Act::None);
      } else {
        for (int i = 0; i < list->count && out->count < kUiRowCap - 4; ++i) {
          const Region& rg = list->rows[i];
          UiRow& r = out->rows[out->count++];
          copyText(r.label, sizeof(r.label), regionName(rg));
          copyText(r.value, sizeof(r.value), "Repeats floods here");
          r.act = Act::RegionToggle;
          r.index = (uint8_t)i;
          r.on = d != nullptr && i < kMaxRegions ? d->flood[i] : rg.allow;
          r.changed = d != nullptr && i < kMaxRegions && d->floodChanged[i];
          if (!regionIsWildcard(rg)) {
            copyText(r.key, sizeof(r.key), "x");
            r.keyDanger = true;   // S542 X2 (R12): the remove key opens a red popup
          }
        }
      }
      char v[32];
      if (in.home == nullptr) copyText(v, sizeof(v), "not read");
      else if (strcmp(in.home, "*") == 0) copyText(v, sizeof(v), "* (anywhere)");
      else copyText(v, sizeof(v), in.home);
      addRow(out, "Home region", v, Act::Pick, false, 0);
      out->rows[out->count - 1].arrow = true;
      out->rows[out->count - 1].changed = dirty.home;
      if (in.defaultScope == nullptr) copyText(v, sizeof(v), "not read");
      else if (in.defaultScope[0] == 0) copyText(v, sizeof(v), "none");
      else copyText(v, sizeof(v), in.defaultScope);
      addRow(out, "Default scope", v, Act::Pick, false, 1);
      out->rows[out->count - 1].arrow = true;
      out->rows[out->count - 1].changed = dirty.defScope;
      addRow(out, "Add region", "", Act::AddRegion);
      out->rows[out->count - 1].arrow = true;
      out->hasApply = in.draft != nullptr &&
                      (dirty.floodRegion || dirty.home || dirty.defScope || dirty.addRegion);
      return out->count;
    }

    case Page::AddRegion: {
      copyText(out->title, sizeof(out->title), "Add region");
      const Draft* d = in.draft;
      addRow(out, "Name", d ? d->addName : "", Act::Edit, false, 0);
      out->rows[out->count - 1].changed = dirty.addRegion;
      char parent[40] = "none";
      if (d != nullptr && d->parentSel >= 0 && in.regions != nullptr &&
          d->parentSel < in.regions->count) {
        copyText(parent, sizeof(parent), regionName(in.regions->rows[d->parentSel]));
      }
      addRow(out, "Parent", parent, Act::Toggle);
      out->rows[out->count - 1].on = d != nullptr && d->parentSel >= 0;
      out->hasApply = in.draft != nullptr && dirty.addRegion;
      copyText(out->banner, sizeof(out->banner), "Tap Parent to change it. New regions repeat floods.");
      return out->count;
    }

    case Page::HomePicker:
    case Page::DefaultPicker: {
      const bool home = in.page == Page::HomePicker;
      copyText(out->title, sizeof(out->title), home ? "Home region" : "Default scope");
      const Draft* d = in.draft;
      // EST-366 (rule 8): MeshCore always has a home; "*" is the unset state and it is offered
      // here, labelled "(anywhere)", exactly as the default scope offers "none".
      if (home) {
        addRow(out, "* (anywhere)", "no home region", Act::Toggle, false, 0);
        UiRow& wild = out->rows[out->count - 1];
        wild.on = d == nullptr || d->home[0] == 0 || strcmp(d->home, "*") == 0;
        wild.changed = wild.on && dirty.home;
      } else {
        addRow(out, "none", "no default scope", Act::Toggle, false, 0);
        UiRow& none = out->rows[out->count - 1];
        none.on = d != nullptr && d->defaultChanged && d->defaultNone;
        none.changed = none.on && dirty.defScope;
        addRow(out, "* (anywhere)", "the wildcard", Act::Toggle, false, 1);
        UiRow& wild = out->rows[out->count - 1];
        wild.on = d != nullptr && !d->defaultNone && strcmp(d->defaultScope, "*") == 0;
        wild.changed = wild.on && dirty.defScope;
      }
      const RegionList* list = in.regions;
      if (list != nullptr && list->valid) {
        for (int i = 0; i < list->count && out->count < kUiRowCap; ++i) {
          const Region& rg = list->rows[i];
          if (regionIsWildcard(rg)) continue;
          // 0 = anywhere / none, 1 = the wildcard choice, 2 + ordinal = one region.
          addRow(out, regionName(rg), "", Act::Toggle, false, (uint8_t)(2 + i));
          UiRow& r = out->rows[out->count - 1];
          if (home) r.on = d != nullptr && strcmp(d->home, regionName(rg)) == 0;
          else r.on = d != nullptr && !d->defaultNone &&
                      strcmp(d->defaultScope, regionName(rg)) == 0;
          r.changed = r.on && (home ? dirty.home : dirty.defScope);
        }
      }
      out->hasApply = in.draft != nullptr && (home ? dirty.home : dirty.defScope);
      copyText(out->banner, sizeof(out->banner), "Pick one, then Apply.");
      return out->count;
    }

    case Page::Neighbours: {
      copyText(out->title, sizeof(out->title), "Neighbours");
      // EST-367: the button now runs the repeater's own discovery (`discover.neighbors`, a real
      // simple_repeater command in v1.18.0: it sends a zero-hop discover and its table fills over
      // about 60 s), shows that window as a progress row, then reads the table with `neighbors`.
      // A repeater that does not know the command falls back to reading its table at once, and the
      // banner says so.
      addRow(out, "Scan neighbours", "discover, then read", Act::Discover);
      const NeighbourScan* scan = in.scan;
      if (scan != nullptr && scan->phase == NbrScanPhase::Discovering) {
        char v[32];
        snprintf(v, sizeof(v), "%d s left", scan->secondsLeft(in.nowMs));
        addRow(out, "Scanning", v, Act::None);
        out->rows[out->count - 1].progress = (uint8_t)scan->progressPercent(in.nowMs);
      } else if (scan != nullptr && scan->phase == NbrScanPhase::Reading) {
        addRow(out, "Scanning", "reading the table", Act::None);
        out->rows[out->count - 1].progress = 100;
      }
      if (scan != nullptr) copyText(out->banner, sizeof(out->banner), scan->note());
      const NeighbourList* list = in.neighbours;
      if (list == nullptr || !list->valid) {
        addRow(out, "Neighbours", "not read", Act::None);
      } else if (list->count == 0) {
        // A REAL empty answer: never a blank page. `-none-` and an empty table both mean the
        // repeater has not heard any zero-hop advert from a repeater yet.
        addRow(out, "Neighbours", "the repeater has heard no neighbours yet", Act::None);
      } else {
        for (int i = 0; i < list->count && out->count < kUiRowCap; ++i) {
          const Neighbour& nb = list->rows[i];
          char v[56];
          char snr[12];
          const int32_t ago = nb.secsAgo < 0 ? 0 : nb.secsAgo;
          snrText(snr, sizeof(snr), nb.snr4);
          // "heard ago as a time" (Filip's rule): the reply says how many seconds ago, so the page
          // shows the clock time when the clock is real and only falls back to an age otherwise.
          const uint32_t heardAt = in.nowWall - (uint32_t)ago;
          if (in.nowReal && in.nowWall > (uint32_t)ago && om::ui::stampIsReal(heardAt)) {
            char at[16];
            clockText(at, sizeof(at), heardAt);
            snprintf(v, sizeof(v), "SNR %s, %s", snr, at);
          } else {
            char txt[20];
            agoText(txt, sizeof(txt), ago);
            snprintf(v, sizeof(v), "SNR %s, %s", snr, txt);
          }
          addRow(out, nb.name[0] ? nb.name : "?", v, Act::None);
        }
      }
      return out->count;
    }

    case Page::Advertising: {
      copyText(out->title, sizeof(out->title), "Advertising");
      const Draft* d = in.draft;
      char v[24];
      snprintf(v, sizeof(v), "%u min", d ? (unsigned)d->v.advertLocal : 0);
      addRow(out, "Local advert", v, Act::Step, false, 0);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.advertLocal;
      snprintf(v, sizeof(v), "%u h", d ? (unsigned)d->v.advertFlood : 0);
      addRow(out, "Flood advert", v, Act::Step, false, 1);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.advertFlood;
      out->hasApply = in.draft != nullptr && (dirty.advertLocal || dirty.advertFlood);
      return out->count;
    }

    case Page::More: {
      copyText(out->title, sizeof(out->title), "More");
      const Draft* d = in.draft;
      char v[24];
      snprintf(v, sizeof(v), "%u hops", d ? (unsigned)d->v.floodMax : 0);
      addRow(out, "Flood max", v, Act::Step, false, 0);
      out->rows[out->count - 1].stepKeys = true;
      out->rows[out->count - 1].changed = dirty.floodMax;
      addRow(out, "Loop detect", d ? loopDetectText(d->v.loop) : "", Act::Toggle, d != nullptr, 10);
      out->rows[out->count - 1].changed = dirty.loop;
      addRow(out, "Path hash", d ? pathHashText(d->v.pathHash) : "", Act::Toggle, d != nullptr, 11);
      out->rows[out->count - 1].changed = dirty.pathHash;
      out->hasApply = in.draft != nullptr &&
                      (dirty.floodMax || dirty.loop || dirty.pathHash);
      return out->count;
    }

    case Page::Console: {
      copyText(out->title, sizeof(out->title), "Console");
      copyText(out->subtitle, sizeof(out->subtitle), "raw command and answer log");
      out->hasConsole = true;
      for (int i = 0; i < in.logCount && i < kConsoleLines; ++i) {
        if (in.log == nullptr || in.log[i] == nullptr) continue;
        copyText(out->logLines[out->logLineCount++], sizeof(out->logLines[0]), in.log[i]);
      }
      // The free command line is the page's only control (the layout's input + Send). The log
      // lines above are not rows at all: there is nothing to tap in an answer.
      copyText(out->consoleInput, sizeof(out->consoleInput),
               in.consoleInput == nullptr ? "" : in.consoleInput);
      return out->count;
    }

    default:
      return 0;
  }
}

// ---------------------------------------------------------------------------------------- the apply
namespace {

int pushLine(ApplyPlan* out, char* line, int n) {
  if (out == nullptr || n <= 0) return 0;
  if (out->count >= kApplyMax) return 0;
  copyText(out->line[out->count], sizeof(out->line[0]), line);
  return ++out->count;
}

}  // namespace

int applyPlan(Page page, const Draft& d, const RegionList& regions, ApplyPlan* out) {
  if (out == nullptr) return 0;
  *out = ApplyPlan();
  char line[96];
  switch (page) {
    case Page::Name:
      return pushLine(out, line, cliName(line, sizeof(line), d.name));
    case Page::Position:
      // EST-368: Off first turns the advert's position off (the repeater's own policy where the
      // firmware has it, else lat/lon 0 which MeshCore reads as "no position"), then ONE flood advert
      // so the other nodes drop the old point without waiting for the next scheduled one.
      if (!d.sharePos) {
        if (d.policyKnown) {
          pushLine(out, line, cliGpsAdvert(line, sizeof(line), false));   // "gps advert none"
        } else {
          pushLine(out, line, cliLat(line, sizeof(line), 0));              // 0 = no position
          pushLine(out, line, cliLon(line, sizeof(line), 0));
        }
        snprintf(line, sizeof(line), "%s", kCliAdvertFlood);   // "advert"
        pushLine(out, line, (int)strlen(line));
        return out->count;
      }
      if (d.policyKnown) {
        pushLine(out, line, cliGpsAdvert(line, sizeof(line), true));      // "gps advert prefs"
      }
      pushLine(out, line, cliLat(line, sizeof(line), d.latE6));
      pushLine(out, line, cliLon(line, sizeof(line), d.lonE6));
      return out->count;
    case Page::Radio:
      return pushLine(out, line, cliRadio(line, sizeof(line), d.v.radio));
    case Page::Tx:
      return pushLine(out, line, cliTx(line, sizeof(line), d.v.radio));
    case Page::Repeat:
      return pushLine(out, line, cliRepeat(line, sizeof(line), d.v.repeat));
    case Page::Advertising:
      pushLine(out, line, cliAdvertLocal(line, sizeof(line), d.v.advertLocal));
      pushLine(out, line, cliAdvertFlood(line, sizeof(line), d.v.advertFlood));
      return out->count;
    case Page::More:
      pushLine(out, line, cliFloodMax(line, sizeof(line), d.v.floodMax));
      pushLine(out, line, cliLoopDetect(line, sizeof(line), d.v.loop));
      pushLine(out, line, cliPathHash(line, sizeof(line), d.v.pathHash));
      return out->count;
    case Page::AddRegion: {
      const char* parent = nullptr;
      if (d.parentSel >= 0 && d.parentSel < regions.count) {
        parent = regionName(regions.rows[d.parentSel]);
      }
      if (cliRegionPut(line, sizeof(line), d.addName, parent) > 0) {
        pushLine(out, line, (int)strlen(line));
        copyText(line, sizeof(line), kCliRegionSave);
        pushLine(out, line, (int)strlen(line));
      }
      return out->count;
    }
    case Page::Regions: {
      for (int i = 0; i < regions.count && i < kMaxRegions; ++i) {
        if (!d.floodChanged[i]) continue;
        const char* name = regionName(regions.rows[i]);
        if (name[0] == 0) continue;
        pushLine(out, line, cliRegionFlood(line, sizeof(line), name, d.flood[i]));
      }
      if (d.homeChanged) {
        if (d.home[0] == 0 || strcmp(d.home, "*") == 0) {
          pushLine(out, line, cliRegionHomeNone(line, sizeof(line)));
        } else {
          pushLine(out, line, cliRegionHome(line, sizeof(line), d.home));
        }
      }
      if (d.defaultChanged) {
        if (d.defaultNone) pushLine(out, line, cliRegionDefaultNone(line, sizeof(line)));
        else pushLine(out, line, cliRegionDefault(line, sizeof(line), d.defaultScope));
      }
      if (d.hasAdd) {
        pushLine(out, line,
                 cliRegionPut(line, sizeof(line), d.addName,
                              d.addParent[0] ? d.addParent : nullptr));
      }
      // The ticket's rule: a region change is followed by the save in the same step. `set` lines need
      // no save (CommonCLI saves from every set handler); the region map is the one that does.
      if (out->count > 0) {
        copyText(line, sizeof(line), kCliRegionSave);
        pushLine(out, line, (int)strlen(line));
      }
      return out->count;
    }
    case Page::HomePicker:
      pushLine(out, line, d.home[0] == 0 || strcmp(d.home, "*") == 0
                               ? cliRegionHomeNone(line, sizeof(line))
                               : cliRegionHome(line, sizeof(line), d.home));
      copyText(line, sizeof(line), kCliRegionSave);
      pushLine(out, line, (int)strlen(line));
      return out->count;
    case Page::DefaultPicker:
      pushLine(out, line, d.defaultNone ? cliRegionDefaultNone(line, sizeof(line))
                                        : cliRegionDefault(line, sizeof(line), d.defaultScope));
      copyText(line, sizeof(line), kCliRegionSave);
      pushLine(out, line, (int)strlen(line));
      return out->count;
    default:
      return 0;
  }
}

int readBackLines(Page page, char out[kReadBackMax][24]) {
  const char* lines[kReadBackMax] = {};
  int n = 0;
  switch (page) {
    case Page::Repeater: lines[n++] = "clock"; break;
    case Page::Name: lines[n++] = "get name"; break;
    case Page::Position:
      lines[n++] = "get lat";
      lines[n++] = "get lon";
      // EST-368: does this firmware know the advert location policy? An "unknown command" leaves the
      // fact unset and Apply falls back to lat/lon 0.
      lines[n++] = "gps advert";
      break;
    case Page::Radio: lines[n++] = "get radio"; break;
    case Page::Tx: lines[n++] = "get tx"; break;
    case Page::Repeat: lines[n++] = "get repeat"; break;
    case Page::Regions:
    case Page::AddRegion:
    case Page::HomePicker:
    case Page::DefaultPicker:
      lines[n++] = "region";
      lines[n++] = "region home";
      lines[n++] = "region default";
      break;
    case Page::Neighbours: lines[n++] = "neighbors"; break;
    case Page::Advertising:
      lines[n++] = "get advert.interval";
      lines[n++] = "get flood.advert.interval";
      break;
    case Page::More:
      lines[n++] = "get flood.max";
      lines[n++] = "get loop.detect";
      lines[n++] = "get path.hash.mode";
      break;
    default: break;
  }
  for (int i = 0; i < n; ++i) copyText(out[i], sizeof(out[0]), lines[i]);
  return n;
}

// ----------------------------------------------------------------------- S542 X2: the Apply ask
// One confirmation rule for RPTR: every draft page's Apply (and the map picker's Apply) asks
// "Apply <page> changes to <repeater>?" in the app's one sheet. Radio and turning Repeat off are
// red (danger), every other page is the gold key.
bool applyIsDangerous(Page page, const Draft& d) {
  if (page == Page::Radio) return true;
  if (page == Page::Repeat && !d.v.repeat) return true;
  return false;
}

void applyConfirmValue(Page page, const char* repeater, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  snprintf(out, cap, "%s changes to %s", pageName(page),
           (repeater != nullptr && repeater[0]) ? repeater : "the repeater");
}

// S541: the Advertising page's two commands and the 30 s per-row guard. Plain arithmetic, so the
// host test proves the exact text sent and the "wait Ns" the shell shows.
const char* advertNowWord(uint8_t index) { return index == 1 ? "flood" : "local"; }
const char* advertNowCommand(uint8_t index) {
  return index == 1 ? kCliAdvertFlood : kCliAdvertLocal;
}
int advertNowWaitSec(uint32_t lastMs, bool lastValid, uint32_t nowMs) {
  if (!lastValid) return 0;
  const uint32_t elapsed = nowMs - lastMs;
  if (elapsed >= kAdvertNowGuardMs) return 0;
  return (int)((kAdvertNowGuardMs - elapsed + 999u) / 1000u);
}

}  // namespace rptr
}  // namespace om
