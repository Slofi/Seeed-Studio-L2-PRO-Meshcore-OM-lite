// SPDX-License-Identifier: MIT
// EST-358: the RPTR radio link. Everything that touches MeshCore lives here: upstream's own
// discovery (the control-data DISCOVER request), its login (BaseChatMesh::sendLogin), its status
// request (sendRequest REQ_TYPE_GET_STATUS) and its repeater CLI path (sendCommandData with
// TXT_TYPE_CLI_DATA). No lib/ file is edited: all four are public MeshCore calls, and the answers
// are caught in mesh_link.cpp's listener (the four hooks at the bottom of this header).
//
// The shell (main.cpp) never formats a packet and never parses one; it reads this facade and draws.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "rptr_model.h"
#include "rptr_ping.h"

#if defined(OM_ENABLE_MESH)
namespace mesh {
class Packet;
}
class ContactInfo;

namespace om {

// One queued answer from the radio, in the order it arrived. `kind` is a rptr::ReplyKind-like byte
// so the shell can tell a CLI answer from a status reply; `cmd` is the line the shell sent (copied
// when it was sent, so an answer always names its own control).
struct RptrReply {
  uint8_t kind = 0;
  char cmd[80] = "";
  char text[160] = "";
  uint32_t atMs = 0;
};

// EST-364: StatusWait is a status request that has not been answered (yet): the shell shows
// "Status  no answer yet" in dim ink instead of the red "Refused" line an Error produces.
enum class RptrReplyKind : uint8_t { Cli = 1, Status = 2, Login = 3, Error = 4, StatusWait = 5 };

bool rptrLinkBegin();   // NVS: the remembered repeaters and the auto-login switch
void rptrLinkLoop();    // the scan window and the login deadline

// --- scan (the companion's control-data DISCOVER request) ----------------------------------------
// Sends one zero-hop request with a random tag; every repeater in range answers once. Listening ends
// after rptr::kScanWindowMs. False when the mesh is not up or the packet pool is empty (nothing went
// on the air, and found().listening stays false).
bool rptrScanStart();
const rptr::FoundList& rptrScan();
uint32_t rptrScanSerial();

// --- the open repeater session -------------------------------------------------------------------
// `rptrLoginStart` looks the name up in MeshCore's contact table and sends upstream's login. On a
// successful answer the password is remembered for that repeater key (NVS), so the next visit can
// log in by itself; the password is never logged and never handed to a reply line.
bool rptrLoginStart(const char* name, const char* password);
// S556 P3-1: the key-exact path RPTR Manage uses; never resolves a duplicate contact name.
bool rptrLoginStartKey(const uint8_t key[rptr::kPubKeyBytes], const char* password);
// The plain reason the last rptrLoginStart* refused (e.g. kPingWaitingEarlierLogin), "" if none.
const char* rptrLoginRefusal();
void rptrLogout();
bool rptrLoggedIn();
const char* rptrCurrentName();
const rptr::LoginMachine& rptrLogin();
// The login sheet's one-line result: "admin · 1.2 s", "no answer (wrong password or out of range)".
void rptrLoginResultText(char* out, size_t cap);

// --- status after login -------------------------------------------------------------------------
bool rptrStatusRequest();
const rptr::Status& rptrStatus();
uint32_t rptrStatusSerial();
// The deadline of the request now in flight (upstream's est_timeout plus the margin, never under
// rptr::kStatusMinMs). EST-364: the old est + 2.5 s came to 3.2 s on Argus and cut a real answer off.
uint32_t rptrStatusDeadlineMs();

// --- nearby regions, anonymous, no login (EST-360) -----------------------------------------------
// The phone app's mechanism (OverMesh mesh_mc.py _mc_query_responder_regions): after the 0-hop
// discovery sweep, send an ANON_REQ "regions" request over the DIRECT route to each responder and
// read the reply, which is the repeater's clock (4 B LE) + a comma-separated name list ('*' = the
// unscoped wildcard). One query at a time, because the response is matched by sender and the first
// parseable binary answer after Sent wins (OverMesh's firmware quirk: the Sent-ack tag does not
// match the BINARY_RESPONSE tag, so a tag-based wait would time out). `rptrRegionsQuery` asks one
// row of the last scan; `rptrRegionsQueryAll` queues every direct one and returns how many.
bool rptrRegionsQuery(int foundIndex);
int rptrRegionsQueryAll();
bool rptrRegionsBusy();

// --- the repeater CLI ---------------------------------------------------------------------------
// One line, sent through upstream's CLI path (sendCommandData, TXT_TYPE_CLI_DATA). `tag` comes back
// in the answer, so the shell can route a `neighbors` reply to the neighbour list and a `region`
// reply to the region list. False when nothing went on the air.
bool rptrCliSend(const char* line, uint8_t tag);
// Upstream's est_timeout for the line just handed to the radio (0 when nothing went out). The shell
// sizes its own per-line deadline from it, so a slow repeater answer is not labelled "no answer".
uint32_t rptrCliEstimateMs();
// A line the shell gave up on: remove it from the reply-matching order, so the answer to the NEXT
// command cannot be matched to this one (EST-364; the Argus position bug).
void rptrForgetPending(const char* line);
const char* rptrLastCmd();
uint32_t rptrReplySerial();
// Oldest queued answer, or false when the queue is empty.
bool rptrReplyTake(RptrReply* out);

// --- remembered repeaters (NVS) ------------------------------------------------------------------
// S556 P3-1: up to four, keyed by the 32-byte public key; the name is display only. The name-based
// helpers resolve one contact and then use the key-exact store; no caller prints the password.
int rptrRememberedCount();
const char* rptrRememberedName(int i);
const char* rptrLastRemembered();
bool rptrRememberedForKey(const uint8_t key[rptr::kPubKeyBytes]);
bool rptrPasswordForKey(const uint8_t key[rptr::kPubKeyBytes], char* out, size_t cap);
bool rptrForgetKey(const uint8_t key[rptr::kPubKeyBytes]);
bool rptrPasswordFor(const char* name, char* out, size_t cap);
bool rptrForget(const char* name);
bool rptrAutoLogin();
void rptrSetAutoLogin(bool on);

// --- S556: the repeater Ping (one at a time, repeater contacts only) -----------------------------
// rptrPingStart uses the saved RPTR password for this contact when one exists, else a blank
// (guest) password. rptrPingStartTyped runs at once with an explicitly typed password (non-empty;
// the UI handles the empty "clear saved password" path with its one-line confirm). The sequence is
// guest/saved/typed login -> status, telemetry, neighbours, owner info -> anonymous owner/regions
// (direct only) -> out-and-back trace when a path is known. The saved password is only written
// after LOGIN_OK, with the same remember rule RPTR Manage uses; a typed password never appears in
// any log or reply line and is wiped when the login step ends.
bool rptrPingStart(const char* name);
bool rptrPingStartTyped(const char* name, const char* password);
// S556 P3-1: target the exact contact key (the Nodes row's own pub_key), so a duplicate name can
// never redirect the Ping or its saved password to another repeater.
bool rptrPingStartKey(const uint8_t key[rptr::kPubKeyBytes], const char* name);
bool rptrPingStartTypedKey(const uint8_t key[rptr::kPubKeyBytes], const char* name, const char* password);
bool rptrPingActive();
uint32_t rptrPingSerial();
const rptr::PingResult& rptrPingResult();
void rptrPingCancel();
// True when a non-empty saved RPTR password exists for that key (used by the sheet's rule).
bool rptrPingSavedPasswordForKey(const uint8_t key[rptr::kPubKeyBytes]);
// Forget the saved password for that key (same store RPTR Manage uses), then the caller starts a
// blank Ping. No password text is logged.
bool rptrPingForgetSavedPasswordKey(const uint8_t key[rptr::kPubKeyBytes]);

// --- listener hooks, called from mesh_link.cpp ---------------------------------------------------
// A control-data packet (the discovery answer). Returns true when it was ours (matched the tag), so
// the phone's frame path can leave it alone.
bool rptrOnControlData(const mesh::Packet* pkt);
// An unmatched response: the login answer, the status reply, or something else. `handled` is set
// true only for our own answers.
void rptrOnResponse(const ContactInfo& from, uint32_t tag, const uint8_t* data, uint8_t len,
                    bool* handled);
// A TXT_TYPE_CLI_DATA message: the repeater's CLI answer.
void rptrOnCliReply(const char* fromName, const char* text);
// S556: a TRACE answer; true only when it was the Ping's own out-and-back trace (consumed).
bool rptrOnTrace(uint32_t tag, uint8_t flags, const uint8_t* path_snrs, const uint8_t* path_hashes,
                 uint8_t path_len, int finalSnr4);

}  // namespace om
#endif  // OM_ENABLE_MESH
