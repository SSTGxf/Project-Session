# 2027-01-01 — +24 force implemented & verified; sign-in still fails but the failure mode changed (resolver race)

## What was done
- Implemented the handoff's fix plan: force session-object `+24` (XNet connection
  handle) to 1 from `rex_mp_session_tick()` (32-bit store_and_swap, only when it
  reads 0), next to the existing `+752`/`+757` forces.
  - Live source: `tools/rexglue-sdk-source/src/kernel/xam/xam_net.cpp`
  - Patch file: `patches/rexglue-0.10.0-multiplayer-session-bridge.patch`
    (hunk `@@ -435,12 +443,266 @@`; verified in sync via `git apply --reverse --check`)
- Verified `sub_82C611C0`'s nonzero path is safe before forcing: it zeroes
  +712..+751, copies +24 to +720, and calls `sub_82C65BE0` twice with message
  ids (0x786D6170 / 0x77646E73) that match none of its dispatch constants, so
  both calls fall through the chain and return without side effects. Caller
  ignores the return values. No crash observed.
- Rebuilt incrementally (`Build-Skate2.ps1 -Stage SDK` flow; Enter-BuildEnvironment
  needs an explicit `-VisualStudioPath 'C:\Program Files\Microsoft Visual Studio\2022\Community'`
  when dot-sourced from this shell — vswhere auto-discovery binds a null Path).
- Deployed new DLL (md5 640adb7ba0f748d3dd6b0f89df6c70f5) to I:\skate2-host and
  I:\skate2-join; backups `rexruntime.dll.bak11-force752-20270101` in both.
- Deleted the stray `nul` file in repo root.

## Verified working (host log skate2_024.log, join log skate2_023.log)
- Boot: `session force-word +24 = 1 (XNet connection handle; un-traps '-svc', session=41174E90)`
  on BOTH instances; telemetry now shows `h24=00000001` (was 00000000 every
  session before).
- The force is re-applied every 10 ms and actually fires again during sign-in:
  join log 09:29:27.615 `session force-word +24 = 1` — 7 ms after
  `CXLiveLogon::GetServiceInfo(45410004) -> ok` at 09:29:27.608.

## NEW FINDING — the game zeroes +24 during sign-in prep (the race)
Timeline of the join instance's sign-in attempt (09:29:25–09:30+):
1. 09:29:26.305 `XamShowDeviceSelectorUI` (our stub defers/completes as before).
2. 09:29:27.608 t73656 `GetServiceInfo(45410004) -> ok`.
3. 09:29:27.615 our tick re-forces +24=1 → **the game had zeroed +24 in the
   window since the last 10 ms tick** (likely part of GetServiceInfo's
   service-info fetch / disconnect-reset).
4. State machine telemetry: state 1 "+isp" → **state 4 sub=2D737663 ("-svc")**
   for ~48 ticks (~12 s), then failure-reset back to state 1 "+isp" (889 ticks),
   then a second attempt (GetServiceInfo 09:33:26) repeats: state 4 "-svc" ~47
   ticks → back to state 1.
5. The sign-in caller still times out → same "Failed to sign in" dialog the user
   sees.

Interpretation: the `-svc` latch still forms, but only because the resolver
(sub_82C61680 → sub_82C611C0) runs in the few-ms window after the game zeroes
+24 and before our next tick re-forces it. Once latched, states 2/4 with a '-'
substate skip resolution (AFC) and B20 only acts on "+xbl", so the trap holds
until the caller's failure reset recovers the machine to state 1. The trap is
no longer permanent (it recovers now), but it still fires on every attempt.

## Next fix candidates (not yet implemented)
1. **Trap-breaker (preferred)**: in the session tick, if state ∈ {2,4} and
   `(sub >> 24) == 0x2D` ('-'), force `+688 = "+xbl"` (0x2B78626C). Then B20
   takes the connect path: f754=1 → XNetConnect(1,+24) stub → 0 → state 5 →
   GetConnectStatus stub → 2 → f757=1 → state 6 → sub_82C613C8 → "+onl".
   The trap lasts ~12 s, so reacting at the 250 ms dump cadence is enough.
2. **f754=0 lever**: force byte +754 to 0 (cvar or hardcode). The resolver then
   skips the sub_82C611C0 gate entirely → "+xbl" regardless of the +24 race,
   and B20 goes straight to state 6. Changes more behaviour (skips
   XNetConnect/state-5) but removes the race completely.
3. Find WHERE the game zeroes +24 (grep for stores to +24 in the decompiled
   sources, e.g. near the GetServiceInfo/CXLiveLogon path) and whether a small
   additional force (e.g. re-force on a different cadence or right after
   GetServiceInfo) can close the window.

## UPDATE (same day, ~10:20): trap-breaker + f754=0 lever — machine reaches "+onl"
- Trap-breaker (state 2/4 + '-' substate -> force +688 "+xbl") fired 47x on the
  join instance but the resolver kept re-latching: the game zeroes +24 every
  machine tick during sign-in prep (two force-word re-fires 220 ms apart), and
  the resolver runs inside that window. The trap-breaker alone is not enough.
- Added the f754 lever: force byte +754 to 0 every tick (rate-limited log).
  The resolver then skips the sub_82C611C0 gate entirely and answers '+xbl'.
- Result (join log skate2_025.log, build md5 d0b0f2031bfdc459e2e9f2196b1926bd):
  - 10:22:19 sign-in attempt (XamShowDeviceSelectorUI) ->
  - 10:22:20.9 machine at **state 0 sub=2B6F6E6C ('+onl')**, f756=1 — FIRST
    time the session machine ever reached the online state.
  - Then it cycles: '+onl' ~15 s -> XGIUserSetContextEx burst ->
    XNetUnregisterKey -> state 1 '+isp' (f756 stays 1) -> '+xbl' -> '+onl'
    again (observed twice: 10:22:36/10:23:08 resets, then 62+62 ticks of
    0/1 cycling). The reset cycle is likely the sign-in caller's timeout/retry
    or a periodic re-sign; needs one more look at what posts the reset.
- Host instance: still state 1 '+isp' f756=0 — its machine never resolved
  because no sign-in attempt was made on the host instance.
- UI check (screenshot 10:33): both instances at main menu, Start Skate /
  Options / Exit all active, no error dialogs visible.
- Deployed backups: .bak12-force24 (trap-breaker build bd8f85f8), 
  .bak13-trapbreak (current f754 build d0b0f203) in both I:\ dirs.

## Environment notes
- Launch both instances detached with
  `powershell Start-Process -FilePath 'I:\skate2-host\Launch Multiplayer Host.cmd'`
  (Git Bash `cmd //c start` hung the shell and the 120 s timeout killed the
  process tree — that cost one launch cycle).
- Host log numbering increments per launch (skate2_024.log for the 09:22 host).
- The old host's mp thread had exited at 03:01:33 ("Multiplayer session timed
  out after 5 s without peer traffic", status=5) because the join instance was
  dead — telemetry silence in logs after 03:21 was that, not a regression.
