#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""S509: the per-channel Region / scope is WIRED, not just modelled.

test_s509_scope.cpp proves the model (modes, names, resolution). This is the source half: the lines
that connect it, each of which could silently disappear in a refactor and leave a setting that does
nothing.

  * mesh_link.cpp: the glass send resolves the channel's scope, builds the group text through
    upstream's own createGroupDatagram(), computes the transport code with upstream's
    TransportKey::calcTransportCode and sends with sendFlood(pkt, codes, ...). The library's
    sendGroupMessage() (which can only use the node-global scope) must NOT be called there any more.
  * channels.cpp: the scope is stored under the channel HASH (`s%02x`), read at boot and written on
    change; an empty value REMOVES the record.
  * main.cpp: the Channel page has the "Region / scope" row, the choice page has the three dots and
    the name editor, and an empty name clears the region.
  * settings_actions.h / settings_layout.h: the five ids and the two pages exist.
  * screen_settings.cpp: the region editor is the SAME keyboard field as the RPTR region editor.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "src"


def read(rel: str) -> str:
    return (SRC / rel).read_text(encoding="utf-8")


def check(cond: bool, what: str) -> int:
    if not cond:
        print(f"FAIL {what}")
        return 1
    return 0


def main() -> int:
    fails = 0
    mesh = read("mesh_link.cpp")
    chans = read("channels.cpp")
    main_cpp = read("main.cpp")
    actions = read("ui/settings_actions.h")
    layout = read("ui/settings_layout.h")
    screen = read("ui/screen_settings.cpp")

    # ---- the send path
    fails += check("om::ui::scopePlanFor(" in mesh, "mesh_link resolves the channel's scope")
    fails += check("om::mcChannelScope(channelIdx, storedScope" in mesh,
                   "the scope comes from THIS channel")
    fails += check("createGroupDatagram(PAYLOAD_TYPE_GRP_TXT" in mesh,
                   "the group text is built through upstream's createGroupDatagram")
    fails += check("calcTransportCode" in mesh,
                   "the transport code is upstream's TransportKey::calcTransportCode")
    fails += check("the_mesh.sendFlood(pkt, codes," in mesh,
                   "the scoped send passes the codes to sendFlood")
    fails += check("the_mesh.sendFlood(pkt, 0," in mesh, "the unscoped send still sends plain flood")
    fails += check("getAutoKeyFor(0, tag," in mesh,
                   "the region key is MeshCore's own derivation (sha256('#name'))")
    # The one line that would silently bypass per-channel scope.
    fails += check("the_mesh.sendGroupMessage(" not in mesh,
                   "sendGroupMessage is gone from the glass path (it can only use the node-global scope)")

    # ---- storage
    fails += check('snprintf(key, sizeof(key), "s%02x"' in chans,
                   "the scope record is keyed by the channel hash")
    fails += check(chans.count('"s%02x"') >= 2, "and read as well as written")
    fails += check("s_prefs.remove(key)" in chans, "an empty scope removes the record")
    fails += check(chans.count("liveHash(idx, &hash)") >= 2,
                   "both directions use the LIVE hash, not the legacy copy's")
    fails += check("int mcChannelScope(int idx, char* out, size_t cap)" in chans,
                   "mcChannelScope fills a caller buffer")
    fails += check("bool mcChannelSetScope(int idx, const char* scope)" in chans,
                   "mcChannelSetScope exists and reports whether the flash kept it")

    # ---- the screens
    fails += check('"Region / scope"' in main_cpp, "the Channel page has the Region / scope row")
    fails += check("A_ChanScope" in main_cpp, "and it opens its own page")
    fails += check("om::ui::scopeSettingText(" in main_cpp,
                   "the row shows the SETTING, not a guess at the resolution")
    fails += check("om::ui::scopeDefaultText(" in main_cpp,
                   "the choice page shows what Default resolves to")
    fails += check("om::ui::scopeNameCanonical(g_editBuf" in main_cpp,
                   "the editor canonicalises the typed name")
    fails += check("om::ui::SettingsEditor::Region" in main_cpp, "the editor is the region field")
    fails += check('om::mcChannelSetScope(g_chanPage, "")' in main_cpp,
                   "an empty name clears the region")

    # The Region row IS the typed field (Filip: "make it possible to manually type in the region, not
    # just presets"): tapping it opens the keyboard, and there is no separate name row to hunt for.
    fails += check('snprintf(region, sizeof(region), "type a name")' in main_cpp,
                   "with no name the Region row says what to do, not \"not set\"")
    fails += check("A_ScopeName" not in main_cpp, "the separate 'Region name' row is gone")
    fails += check('snprintf(g_setTitle, sizeof(g_setTitle), "Region name")' in main_cpp,
                   "the editor itself is still titled Region name")
    fails += check(main_cpp.count("setGo(SetPage::ScopeEdit)") == 1,
                   "exactly one door into the region editor (the Region row)")
    for name in ("A_ChanScope", "A_ScopeDefault", "A_ScopeNone", "A_ScopeRegion"):
        fails += check(name in actions, f"{name} is declared")
    for name in ("ChanScope", "ScopeEdit"):
        fails += check(name in layout, f"SetPage::{name} exists")
    fails += check("case SettingsEditor::Region: return KeyboardField::RptrRegion;" in screen,
                   "one region-name rule: the editor IS the RPTR region field")

    if fails:
        print(f"S509 wiring: {fails} failure(s)")
        return 1
    print("OK test_s509_wiring")
    return 0


if __name__ == "__main__":
    sys.exit(main())
