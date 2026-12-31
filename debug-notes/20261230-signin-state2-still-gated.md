# Debug notes — 2026-12-30 — signin_state=2 deployed, menus STILL greyed

## Symptom
- Both instances launch fine (6700 XT, `--d3d12_adapter=1`), reach main menu.
- Xbox Live / EA Nation options still greyed out. In-game dialog:
  "You need to be signed in to Xbox Live to access Xbox Live and gameplay features".

## What we KNOW works now (verified in logs skate2_009.log)
- `XamUserGetSigninState(0) -> 2` on both instances (fix from previous session loaded OK).
- `XamUserGetXUID(0, mask=7) -> 0, xuid=B13EBABEBABEBABE`.
- `XamUserGetSigninInfo(user=0 flags=1)` called once at startup; we fill signin_state=2.
- `XLiveBaseGetLogonId` (XNL msg 0x58004) called once at startup; we return 1.
- `NetDll_XNetGetTitleXnAddr first call (online=1)`.
- All 23 game call-sites of the sign-in wrapper (sub_823CEB40) compare against 0 or 2
  (parsed all of them) -> state=2 passes every sign-in check. No `==1` traps remain.

## What does NOT happen during menu navigation (negative evidence)
- Gate `sub_82C806B8` (sends XNL msg 252 -> app 0xFC "XLiveBase" msg 0x58009) is NEVER
  called during menu nav (no "Unimplemented XLIVEBASE ... msg=00058009" in log).
- No XGI session create/join/start messages (0x000B0010/12/14) during menu nav.
- `CXLiveFriends::Enumerate` (0x58020) called once at startup -> we return X_E_FAIL.

## Root-cause research (Firecrawl)
- NocturneRecomp (birabittoh) `src/xbox_live.cpp`: same recompile-runtime pattern.
  Their comment: game caches per-user LIVE state from XUSER_SIGNIN_INFO; they hook
  XamUserGetSigninState/GetSigninInfo/CheckPrivilege. We now match all three.
- Xenia Canary `xlivebase_app.cc` implements the full 0x58xxx message set:
  - 0x58003 XLiveBaseLogonGetHR (returns logon/connection state)
  - 0x58004 XOnlineGetLogonID
  - 0x58006 XOnlineGetNatType (X_ONLINE_E_LOGON_NOT_LOGGED_ON if not logged in)
  - 0x58009 XContentGetMarketplaceCounts  <-- the gate's message
  - 0x58019 XPresenceCreateEnumerator, 0x5801C XPresenceGetState,
    0x5801E XPresenceSubscribe, 0x58020 XFriendsCreateEnumerator
  - 0x58046 XPresenceInitialize ("required to succeed for title to detect signed-in profile")
- xliveless (virusek, siohaza/xliveless) = PC XNL replacement, different API surface.

## Current hypothesis
Menu enablement depends on an XNL/LIVE *session/logon state* the game polls or receives
as a notification (XNotifyGetNext x24 calls seen), or on messages we stub with X_E_FAIL
(0x58020 friends enum; 0x58009 marketplace counts; possibly 0x58003 logon HR).
Next: live-trace menu navigation (launch + screenshot + vision + SendKeys + log diff).

## Plan
1. Launch host instance, screenshot menu, verify visually (vision model).
2. Navigate to Xbox Live options; capture kernel log deltas (which XNL/XGI calls fire).
3. Implement missing XLiveBase handlers (0x58003/0x58009/0x58019/0x5801C/0x5801E/0x58020
   + presence state) in xlivebase_app.cpp; rebuild; redeploy; retest.
4. Keep backups; commit/push when green.