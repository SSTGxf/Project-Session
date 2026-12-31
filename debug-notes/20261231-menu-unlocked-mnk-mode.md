# Debug notes — 2026-12-31 — MENU UNLOCKED: Xbox LIVE no longer greyed

## HEADLINE
Skate 2 main menu reached on BOTH instances; **Xbox LIVE item is ENABLED (bright),
not greyed out**. Verified with vision model on host (05:55) and join (06:34).
The signin_state=2 + priv-0xFFFFFFFF + XN_LIVE_SIGNINCHANGED heartbeat fixes work.

## The two blockers that were hiding this (both solved this session)
1. **mnk_mode**: SDK cvar `mnk_mode` (keyboard -> controller emulation) defaults
   false; launchers never set it, so ALL injected keys were invisible to the game.
   Fix: `--mnk_mode=true --input_diag=true` appended to both launchers
   (backups: `.bak-pre-mnk`). Verified: `[input_diag] key vk=13 applied=true`.
2. **Foreground stealing**: the session's WindowsTerminal (CASCADIA_HOSTING_WINDOW)
   kept the foreground; AppActivate/SetForegroundWindow silently failed (fg_pid
   stayed the terminal's). Fix sequence that works (pressfg2.ps1):
   minimize foreground window -> ShowWindow(game,9)+SetForegroundWindow ->
   if still not foreground: ALT-key trick (keybd_event VK_MENU down/up) ->
   SetForegroundWindow again -> keybd_event target key held ~500ms.
   PostMessage(WM_KEYDOWN) to the game hwnd does NOT work: SDL routes key events
   by keyboard-focus window and drops them when the game lacks OS focus.

## Title screen / attract loop mechanics (log-verified)
- Attract loop = ~109s video + ~32s gap, repeating.
- Log signals: `BroadcastNotification(id=0xa000003, data=0)` = video START;
  `data=1` = video END = **gap = title screen ("Press START to begin")**.
- Initial title window after launch: ~t+27..t+63 (right after the two intro
  videos end -> first data=1 event).
- Pressing START (held ~550ms, VK 13) during a gap opens the menu flow.
- Automated via watch_gap2.ps1: polls `Get-Content -Tail` (NOTE: File.OpenText
  fails with a sharing violation - the game holds the log; Get-Content works),
  on data=1 with age<30s: minimize thief -> ALT trick -> hold START -> check for
  `flags=0)` / `XamShowDeviceSelectorUI` in log tail -> exit on hit.
  Verified MENU-OPEN: host 05:48:57, join 06:28:44.

## Menu-open sign-in signature (both instances)
- 6-8x rapid `XamUserGetSigninInfo(user=0 flags=0)`
- `XamUserGetXUID(user=0 mask=7) -> result=0 xuid=B13EBABEBABEBABE`
- Later on A-press in menu: `XamUserCheckPrivilege(user=255 mask=0xf7)`
- Flow: title START -> autosave WARNING dialog ("> OK") -> A ->
  XamUserReadProfileSettings burst + rememcard_xenon/rmcsave: -> MAIN MENU
  (Continue Career / Xbox LIVE / Freeskate / Party Play / Downloadable Content /
  Options / Extras) -> A -> XamUserCheckPrivilege -> Loading ->
  "New to skate?" tutorial prompt -> career gameplay ("Meet Slappy",
  "Find the back entrance to Slappy's").

## Input binding gotcha (why menu nav failed)
- Bare arrows are bound to the RIGHT STICK (keybind_rstick_up="Up" etc).
- D-pad = SHIFT+arrow (keybind_dpad_up="Shift+Up", dpad_down="Shift+Down").
- Left stick = WASD. So menu navigation needs Shift+arrows or WASD - plain
  arrow taps do nothing in menus (chevron stayed on Continue Career).
- A="Semicolon,Space" (VK 32 used), B="Quote,Backspace", START="X,Return" (VK 13),
  BACK="Z,Tab" (VK 90).

## Patch/commit state
- Notification fix (XN_LIVE_SIGNINCHANGED heartbeat, param 0x200 = state 2/user 0,
  broadcast from XNotifyGetNext while polling; netcode-revival/Skate3 pattern)
  lives in src/kernel/xam/xam_notify.cpp (SDK working tree, uncommitted there).
- patches/rexglue-0.10.0-multiplayer-session-bridge.patch REGENERATED to include
  xam_notify.cpp (348 lines); `git apply --reverse --check --directory=tools/rexglue-sdk-source` OK.
- Backup: backups/rexglue-0.10.0-multiplayer-session-bridge.patch.bak-pre-notify-20261231
- Deployed DLLs on I:\ have .bak3-notify-20261231 backups.

## Multiplayer transport (unchanged, working)
- Host: `--skate2_mp_mode=host --skate2_mp_room=4541` (id 1, port 27020)
- Join: `--skate2_mp_mode=join --skate2_mp_peer=127.0.0.1 --skate2_mp_room=4541` (id 2)
- Both: "Multiplayer connected to peer id N in room 4541"; remote-pose lines in
  both logs continuously. NetDll_XNetGetTitleXnAddr first call (online=1).
- No XGISessionCreate/Join/XSessionStart messages observed yet - the game has
  not entered an in-game online session (menu-level only so far).

## Remaining / next
1. Navigate main menu with SHIFT+arrows to XBOX LIVE, select, capture what the
   sign-in/EA Nation flow does now (user's original complaint path).
2. Verify remote skater visibility between the two instances in-game.
3. Try Party Play / Freeskate for a real 2-instance session; watch for
   XGISession* messages in logs.
4. Commit regenerated patch + notes on bionic/multiplayer-runtime-bridge,
   push to project-session remote.

## Environment gotchas (repeat offenders)
- Git Bash eats `$var` inside double-quoted powershell -Command strings; write
  .ps1 files (printf '%s\n' ...) instead of heredocs (heredocs flaky here too).
- edit_file_tool/replace_file have NO write permission on I:\ - use shell sed/printf.
- Vision model is inconsistent on menu-highlight reads (±1-2 items); verify with
  crops + pixel analysis or by the RESULT of a selection.
- Log rotation at 5MB creates .1 files; watchers must re-resolve the log path.

## Addendum 2026-12-31 ~09:30 (continued session)

### EA Nation dialog progression
- Dialog changed from "Failed to sign in to EA Nation... check network connection"
  to "connect an ethernet cable to sign in to EA"; menu items re-greyed.
- Root cause confirmed via log: pressing A in Xbox LIVE menu triggers
  `CXLiveLogon::GetServiceInfo(0x45410004, <ptr>)` (0x4541="EA", title-specific
  service id) and `GetServiceInfo(0x00000016, ...)`. Our 0x58007 handler in
  xlivebase_app.cpp returns 0x80151802 (ERROR_CONNECTION_INVALID) for every
  service -> game concludes "no network" -> greyed menus + ethernet dialog.
- External corroboration: hells-gate-recomp docs (same XNL/EA engine family)
  call 0x58007 "the primary gate" - must return success with a valid
  XONLINE_SERVICE_INFO or the game never shows online menus.
- Xenia reference: XOnlineGetServiceInfo(service_id=arg1, out_ptr=arg2);
  X_ONLINE_SERVICE_INFO = { be<uint32_t> id; in_addr ip; } (xenia xsession.h).
- Also seen: msg 0x58009 unimplemented (+ __imp__XNetLogonGetTitleID STUB)
  at 07:11:29; NetDll_XNetUnregisterKey STUB x2. Only 7 stubs total this run.

### Input-focus bug (operational protocol)
- After two watchers fought for foreground at 07:00, the host stopped receiving
  keys entirely even when sole visible window + OS foreground. Key presses
  landed in the JOIN log instead. Fix protocol: drive instances SEQUENTIALLY,
  verify delivery with `grep "input_diag. key" <log>`; restart if unresponsive.

### Process reality check (09:08)
- Only ONE skate2.exe was running: pid 33536 = I:\skate2-join\skate2.exe
  (started 06:57). The instance that died ~08:30 was the one writing
  I:\skate2-host\logs\skate2_014.log. Multiplayer remote poses were still
  flowing into that log until its death.

### Next fix path (in progress)
1. xlivebase_app.cpp: 0x58007 -> X_E_SUCCESS + fill X_ONLINE_SERVICE_INFO
   (id=service_id, ip=0). Also 0x58003 logon-state, 0x58009 zero counts,
   0x58020 empty-but-success enumerator, presence msgs if needed.
2. Rebuild SDK stage, redeploy DLLs to I:\skate2-host + I:\skate2-join,
   relaunch both sequentially, press A at Xbox LIVE menu, expect menus to
   stay enabled and no ethernet dialog.
