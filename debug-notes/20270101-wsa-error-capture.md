# 2027-01-01 — WSA error capture deployed; sign-in trigger still pending

## What was done
- Added `WSAGetLastError()` logging to `XSocket::Connect` and `XSocket::Bind`
  (`tools/rexglue-sdk-source/src/system/xsocket.cpp`), appended to the bridge
  patch (`patches/rexglue-0.10.0-multiplayer-session-bridge.patch`, verified
  forward-apply + reverse-sync in the nested SDK repo).
- Rebuilt (had to delete stale `cmake_pch.hxx.pch` — PCH was compiled with an
  older MSVC target 19.36 vs current 19.50; deleting it forces regeneration).
- New runtime DLL md5 `5402f189519fde0caf07b7965f84c088`, deployed to
  `I:\skate2-host` + `I:\skate2-join`; previous DLL kept as
  `rexruntime.dll.bak13-trapbreak-wsa-pre` in both dirs.
- Relaunched both instances (host pid 73256 → `logs/skate2_027.log`,
  join pid 79268 → `logs/skate2_026.log`).

## Observed
- Both instances boot into the world; MP transport healthy ("Multiplayer
  remote pose" every ~2 s both ways).
- Session machine: `state=1 "+isp"`, forces active (`h24=1 f754=0`).
- **No EA sign-in attempt has fired this session** (no `XNetLogonGetTitleID`
  / `XNetDnsLookup` in either log after ~50 min). In the previous session the
  attempts (join 10:22:20, host 11:37:45) were user-triggered via the UI —
  the old logs show no automatic trigger event preceding them.

## UI-automation findings (for driving the game without the user)
- mnk keybinds (`src/input/mnk/mnk_input_driver.cpp`): A=Space/Semicolon,
  B=Quote/Backspace, X=L, Y=P, Start=Return/X, Back=Z/Tab, D-pad=Shift+arrows.
- Both skate2 windows report rect 0,0,1920,1080 (primary monitor); a third
  fullscreen window ("Icarus", pid varies) sits on top and keeps stealing
  foreground, so plain `SetForegroundWindow`/`keybd_event` from a background
  script does not reach the game.
- Capture helpers live in the session scratchpad `cap/` (cap.ps1 full screen,
  pwwin.ps1 per-window PrintWindow, drive3.ps1 click+keys+capture). PrintWindow
  on these D3D12 windows can return stale frames; full-screen CopyFromScreen
  is the reliable source.

## Next
1. Get a sign-in attempt to fire (user clicks, or automate menu navigation).
2. Read the new `XSocket::Connect(...) FAILED: WSA error N` line → identify
   why the instant connect to 10.72.188.179:18820 fails while PowerShell
   TCP/UDP to the same endpoint succeeds (suspects: per-process firewall
   block → WSAEACCES 10013, bad namelen → WSAEINVAL 10022, already-connected
   → WSAEISCONN 10056, non-blocking semantics).
3. Apply the minimal fix, retest, watch the dialog change from "could not be
   made to EA nation" toward success.

## UPDATE (same day) — async-connect fix deployed; root cause is a network-level TCP failure

### What the WSA capture found
- The logged error was **10035 WSAEWOULDBLOCK** on `XSocket::Connect` to
  `10.72.188.179:18820`. The game sets the socket **non-blocking** (FIONBIO via
  `ioctlsocket`, passed through by `rex::net::socket_ioctl`), so the runtime
  was misreading the in-progress connect as an instant failure.

### Fix implemented (`src/system/xsocket.cpp`, in the bridge patch)
- Win32 branch: on `WSAEWOULDBLOCK`/`WSAEINPROGRESS`, wait for writability with
  `select()` (15 s cap) then `getsockopt(SO_ERROR)`; succeed only if
  `SO_ERROR == 0`, otherwise log it and fail. POSIX branch mirrors with
  `EINPROGRESS` + `SO_ERROR`. Failures now log `async connect did not complete:
  select=0` (timeout) or the real `SO_ERROR`.
- Rebuilt, deployed to both `I:\skate2-*` dirs (new DLL md5
  `09f90fdb2fc87b6560f30206da0a3755`; previous kept as
  `rexruntime.dll.bak14-wsaerr-20270101`). Patch re-synced (forward + reverse
  apply verified).

### What the fix revealed
- With correct non-blocking handling the sign-in now shows a real
  **"EA Nation — Connecting to EA Nation… [Cancel]"** dialog before failing —
  visible user-facing progress (previously it jumped straight to the error).
- But the TCP connect **never completes**: after the 15 s select cap,
  `XSocket::Connect(handle=…) async connect did not complete: select=0` →
  `sock connect-FAIL` → `XNetUnregisterKey` → failure dialog. The old "instant
  fail" was WSAEWOULDBLOCK masking a hanging SYN.

### Host-side network tests (this box)
- TCP `10.72.188.179:18820` → **TIMEOUT** at 5 s (one earlier run completed
  fast but with **WSAEACCES 10013** — flaky).
- Control TCP `1.1.1.1:443` → **WSAEACCES** ⇒ not EA-endpoint-specific;
  general outbound TCP is intermittently rejected locally.
- UDP `10.72.188.179:18820` → connect OK (UDP path healthy).
- Windows Firewall **OFF** on Domain/Private/Public ⇒ suspect third-party WFP
  filter (AV, Tailscale, radmin/playit adapters), proxy/WinHTTP config, or
  flaky network state.
- DNS: `skate2-360.fesl.ea.com` → `10.72.188.179` (private IP, not on any
  local subnet — likely a local appliance the user's radmin/playit setup
  emulates). No explicit route; goes via default route.

### UI-driving recipe (works without touching the user's monitor)
- `leftdrive.ps1`: move game window to left monitor (`SetWindowPos -1920,0`),
  click its center, verify `GetForegroundWindow`, then `keybd_event` keys —
  real key events with focus land; PostMessage does not reliably.
- Repro sequence: title "Press START to continue" → WARNING autosave dialog →
  confirm with **Space (A)** → EA Nation connect attempt fires.
- `pwcap.ps1` PrintWindow capture is fresh and does not disturb z-order — use
  it to observe while the user is on the primary monitor.

### Next
1. Diagnose the TCP block: third-party WFP filters (`netsh wfp show state`,
   `fltmc`), `netsh winhttp show proxy`, IE proxy registry; retest TCP to
   `1.1.1.1:443` and `10.72.188.179:18820` repeatedly to characterize flakiness.
2. If TCP is unusable to the resolved FESL IP: either override the DNS answer
   used by the `NetDll_XNetDnsLookup` stub (xam_net.cpp) to a reachable EA
   FESL endpoint, or synthesize successful FESL responses so the session
   latches `+onl` without live EA auth (MP bridge already works locally).
3. Trigger sign-in on **both** instances; watch for `SO_ERROR=0` then any new
   protocol gates (possible `Unimplemented XLIVEBASE app=000000FC msg=0005000E`,
   `CXLiveFriends::Enumerate`).