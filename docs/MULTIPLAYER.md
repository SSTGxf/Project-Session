# Multiplayer (early prototype)

A first playable-networking layer for the DX12 port: two game instances can
host/join a private room over UDP with an authenticated, encrypted pose
exchange. The session layer is renderer-independent, so the same wire
protocol is intended for future DX11-backend interoperability.

**Status: EA Nation / Xbox LIVE sign-in completed on the host instance
(2027-01-02) — multiplayer is almost playable again for the first time.**
Two instances run side by side on one machine; the local pose bridge is
healthy (real pose exchange, not synthetic orbits). With a locally patched
Arcadia FESL server (`ForcePlaintext: true` plus a new `NuXBL360Login`
handler — see `patches/arcadia-fesl-xbl360-login.patch`) and the runtime's
WSA-error propagation fix in `NetDll_recv`, the host signs in and the
Xbox LIVE menu is fully usable. Milestone screenshots:
[`docs/screenshots/multiplayer-xbox-live-submenu.png`](screenshots/multiplayer-xbox-live-submenu.png)
and
[`docs/screenshots/multiplayer-custom-freeskate-join-public.png`](screenshots/multiplayer-custom-freeskate-join-public.png).
Write-up: [`debug-notes/20270102-xbl360-login-accepted.md`](../debug-notes/20270102-xbl360-login-accepted.md).
Remaining: join-instance sign-in test, cosmetic `PlasmaBlock` /
`PlasmaRecentPlayers` association warnings, then LAN / public play.
See [the gap analysis](../multiplayer-gap-analysis.md) for the full roadmap.

## Configuration

All settings are cvars; pass them on the command line or set them in the
saved configuration. They require a restart.

| Cvar | Default | Meaning |
| --- | --- | --- |
| `skate2_mp_mode` | `off` | `off`, `host`, or `join` |
| `skate2_mp_room` | `4541` | Room code. Both peers must match. |
| `skate2_mp_port` | `27020` | Session port. The host binds it; the joiner targets it on the host machine and binds its own ephemeral port. |
| `skate2_mp_key` | `skate2` | Shared passphrase. Wrong key or room = packets fail authentication and are dropped. |
| `skate2_mp_peer` | `127.0.0.1` | Host IPv4 address to join. |
| `skate2_mp_id` | `0` | Local player id. `0` auto-assigns (host 1, joiner 2). |

## Two-instance local test

From the repository root, after building (`scripts/Build-Skate2.ps1 -Stage Build`):

```powershell
# Terminal 1 (host)
.\skate2\out\build\win-amd64-release\skate2.exe --skate2_mp_mode=host --skate2_mp_room=777 --skate2_mp_key=localtest

# Terminal 2 (join)
.\skate2\out\build\win-amd64-release\skate2.exe --skate2_mp_mode=join --skate2_mp_peer=127.0.0.1 --skate2_mp_room=777 --skate2_mp_key=localtest
```

The session thread starts before the guest boots, so the connection is
established even while the game is still loading. Watch
`logs/skate2_NNN.log` next to the executable for `Multiplayer` lines:
`hosting ... waiting`, `connected to peer id N`, and periodic
`remote pose` entries confirm a live exchange. A mismatched key or room
silently fails to connect and times out after five seconds.

## Standalone session tests

```powershell
cmake --build .\skate2\out\build\win-amd64-release --config Release --target skate2_mp_tests
.\skate2\out\build\win-amd64-release\skate2_mp_tests.exe
```

The tests cover SHA-256/HMAC-SHA256/ChaCha20 RFC vectors, key derivation,
the encrypted handshake, bidirectional pose exchange, wrong-key and wrong-room
rejection, and leave handling over real loopback sockets.

## Wire protocol (v2)

Derived from [Project Session](https://github.com/SSTGxf/Project-Session)
(SSTGxf) and extended with authentication and encryption. Version word
`0x50530002`. Each packet is 52 bytes:

| Bytes | Content |
| --- | --- |
| 0..19 | Plaintext big-endian header: version, room, sender, type, sequence |
| 20..35 | HMAC-SHA256 tag (first 16 bytes) over header + ciphertext |
| 36..51 | ChaCha20-encrypted payload (4 big-endian words) |

- Keys derive from `SHA-256("skate2-mp-v2|" + passphrase + "|" + room)` into
  separate encryption and authentication keys.
- The packet sequence number is the ChaCha20 block counter, so every packet
  uses a fresh keystream; monotonic sequence checks reject replays.
- Message types: `hello` (joiner, 250 ms retry), `welcome` (host reply),
  `pose` (x, y, z, yaw floats at ~30 Hz), `leave`. Five seconds of silence
  times out the session.
- Trusted LAN only for now: there is no server authentication or identity
  beyond the shared passphrase. Do not forward the port to the internet yet.

## Code layout

| Path | Purpose |
| --- | --- |
| `skate2/src/multiplayer/mp_crypto.h` | SHA-256, HMAC-SHA256, ChaCha20, key derivation |
| `skate2/src/multiplayer/session_net.h` | UDP `Peer`: handshake, encryption, replay rules |
| `skate2/src/multiplayer/mp_service.h/.cpp` | cvars, network thread, logging, pose slots |
| `skate2/tests/test_mp.cpp` | Loopback test suite (`skate2_mp_tests`) |

The network thread is independent of guest state. `MultiplayerService::
SetLocalPose()` is the injection point for the real skater transform (the
vblank mid-assembly hook at `0x8232D4E8` is the intended sampling site), and
`RemotePose()` is the read side for remote skater rendering.

## Next steps

1. UI: relabel the EA Nation entry to Multiplayer; Host/Join/Leave in-game.
2. Runtime session emulation: replace the placeholder `XamSessionCreateHandle`
   and XGI session messages so the game's own lobby flow can drive this layer.
3. Real pose capture and remote skater spawning in Free Skate.
4. Shared protocol definition with the DX11 backend so both renderers can join
   the same rooms; bump the version word when the payload schema changes.