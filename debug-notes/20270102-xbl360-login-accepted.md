# 2027-01-02 — Xbox LIVE sign-in ACCEPTED: first time multiplayer is almost playable

**Branch:** `bionic/multiplayer-signin-working` (closest version to working
multiplayer so far — more updates will follow soon).

## What happened

For the first time, the host instance completed an EA Nation / Xbox LIVE
sign-in against local Arcadia and the Xbox LIVE menu options became fully
usable. Screenshots committed with this note:

- `docs/screenshots/multiplayer-xbox-live-submenu.png` — the Xbox LIVE
  submenu (Freeskate Online / skate.Reel / Create-a-Spot Browser / Ranked
  Match / Ranked Leaderboards / Unranked Match / skate.Profile: Online) is
  reachable and no longer gated.
- `docs/screenshots/multiplayer-custom-freeskate-join-public.png` — Custom
  Freeskate → **Join Public Game** at Cougar Mountain Lower with all
  activities listed and Accept/Back buttons live: "Work with Friends and
  other online skaters to complete them all."

## The three fixes that got us here

1. **Arcadia `ForcePlaintext: true`** (`I:\arcadia\appsettings.json`).
   The game's FESL first bytes were captured in plaintext (sniffed at
   22:05 on 2027-01-01):
   `fsys....TXN=Hello clientString=skate2-360 sku=0x4541087f
   locale=en_US clientPlatform=XBOX360 protocolVersion=2.0
   fragmentSize=8096` — no TLS. Arcadia must not force an SSL handshake.

2. **`NetDll_recv` WSA-error propagation** (`tools/rexglue-sdk-source/src/kernel/xam/xam_net.cpp`,
   `NetDll_recv_entry` / `NetDll_send_entry`). When the host `recv` returned
   -1 the guest's `WSAGetLastError` did not show `WSAEWOULDBLOCK` (10035),
   so the game treated its own non-blocking poll as a fatal error and
   closed the socket ~3 ms after Arcadia's first reply. Fix: propagate the
   host error with `XThread::SetLastError(WSAGetLastError())` on -1.
   Result: the FESL session became stable (13+ minutes of Hello/MemCheck
   heartbeats in the prior test, and still healthy during the sign-in test).

3. **Arcadia `HandleXbl360Login`** (patch:
   `patches/arcadia-fesl-xbl360-login.patch`, applied to
   `src/server/Handlers/FeslHandler.cs`). The 360 sends
   `acct/NuXBL360Login xuid=... gamertag=User macAddr=... consoleId=...`
   which Arcadia rejected ("Rejected pre-auth transaction") because it only
   had a PSN login handler (which requires a ticket). The new handler
   accepts the 360 login without a ticket, registers
   `acct/NuXBL360Login` + `acct/XBL360Login` in `_handlers` and
   `PreAuthTransactions`, creates the plasma connection with the supplied
   gamertag, sets `OnlinePlatformId="XBL"`, and answers with the same
   `acct` SinglePacketResponse shape as the PS3 handler (`TXN/lkey/userId`).

## Verified sign-in sequence (Arcadia log, 2027-01-02 01:15:22)

```
'acct' incoming:TXN=NuXBL360Login
XBL360 login accepted: gamertag=User xuid=-5674893152100631874
    -> UID=1000000000001 lkey=W5NyZzx767264124Cki6GQAAKDw.
Opening connection from 127.0.0.1 to port 18236        (Plasma/Theater)
'achi' incoming:TXN=GetOwnerAchievementsByGroup ...   (answered)
'pres' incoming:TXN=PresenceSubscribe / SetPresenceStatus (answered)
'fsys' incoming:TXN=MemCheck ...                      (heartbeats continue)
```

Game side: `NetDll_XNetDnsLookup('skate2-360.fesl.ea.com') -> OVERRIDE
127.0.0.1 via REX_EA_ONLINE_IP`, sockets created, `recv` polls continue at
`WSA=10035` with **no closesocket / XNetUnregisterKey** — the connection
survived.

## Reproduction

1. Arcadia with `ForcePlaintext: true`, built from
   `patches/arcadia-fesl-xbl360-login.patch` applied to its source
   (self-contained single-file publish; deployed at `I:\arcadia`,
   backup `I:\arcadia.bak-20270102`).
2. Two game copies with `set REX_EA_ONLINE_IP=127.0.0.1` in the launch
   cmd (`I:\skate2-host`, `I:\skate2-join`), DX12 adapter on the 6700 XT
   (`--d3d12_adapter=1`).
3. Boot the host instance; the EA Nation dialog fires ~2–4 minutes after
   boot. Accepting it triggers the FESL connect → `NuXBL360Login` →
   sign-in completes.
4. Runtime DLL with both xam_net.cpp changes (DNS override + WSA error
   propagation): rebuild via
   `cmake --build tools\rexglue-sdk-source\out\build\win-amd64 --config Release --target install --parallel 8`
   after `. .\tools\Enter-BuildEnvironment.ps1 -VisualStudioPath ...`.

## Known remaining gaps (non-blocking so far)

- `Unknown association type: PlasmaBlock` / `PlasmaRecentPlayers` warnings
  in Arcadia — cosmetic so far; the game continued past them.
- `Unimplemented XLIVEBASE app=000000FC msg=0005000E` and
  `CXLiveFriends::Enumerate unimplemented` — previously seen, not blocking.
- The join instance has not yet been sign-in tested against the new
  Arcadia build (was still at its title screen during the host test).
- LAN / playit.gg (public UDP) play still deferred; current goal is the
  two-applications-on-one-box case, which sign-in now unblocks.

## File map

- `patches/rexglue-0.10.0-multiplayer-session-bridge.patch` — re-synced
  with the current `xam_net.cpp` (DNS override + recv/send WSA-error
  propagation). Reverse-applies cleanly against the nested SDK worktree.
- `patches/arcadia-fesl-xbl360-login.patch` — the FeslHandler.cs change.
- `docs/screenshots/*.png` — the milestone screenshots.