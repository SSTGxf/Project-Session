# Project Session

See [Windows relay self-test](SERVER.md) and [in-game diagnostic instructions](runtime/TEST.md). These are independent tests. Neither provides playable online Free Skate.
Two-player private Free Skate research for [Skate 2 Recomp](https://github.com/SSTGxf/Skate-2-DX11-Backend-/tree/d3d11-backend). The intended entry point is the existing EA Nation menu, relabeled Multiplayer. Host, Join and Leave should stay in-game across DX11 and DX12.

**Developer prototype only.** The C++20 library exchanges synthetic poses over UDP. It has no game hooks, original game protocol support, remote skater rendering, session discovery or internet relay. No game files are included. Room and player IDs filter packets but provide no authentication or encryption. Use loopback or an isolated trusted test LAN only. Do not forward ports.

## Run the loopback test

From a C++20 developer shell with CMake installed, run

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The test opens real UDP sockets on one machine. It checks room and identity mismatch, bidirectional movement, third-peer exclusion, invalid coordinates, leave and timeout. It does not launch Skate 2.

## Runtime findings

The fork's [bootstrap script](https://github.com/SSTGxf/Skate-2-DX11-Backend-/blob/d3d11-backend/scripts/Bootstrap-Skate2Sdk.ps1) pins [ReXGlue f5337cd](https://github.com/rexglue/rexglue-sdk/blob/f5337cdc947ff6d4c4196737e2c807a48f2a1fc2/src/kernel/xam/xam_net.cpp). Its XAM send/receive wrappers call socket methods. XNetGetTitleXnAddr returns loopback and XNetQosLookup is a stub. Whether either affects Free Skate requires a game trace.

Run this locally with the generated C++ directory and the SDK source root as arguments.

```sh
python audit.py GENERATED_DIRECTORY tools/rexglue-sdk-source
```

The report groups selected networking and user symbols by SDK export, stub or unknown. An export can be incomplete. Text matches include declarations and comments and miss indirect calls. Keep generated sources local.

## Integration plan

1. Trace the existing menu selection through sign-in, session requests and completion events. Check the static report against observed calls.
2. Test whether original private Free Skate can create a lobby and serialize a remote player. Prefer that path when available.
3. For independent transport tests, link the project_session CMake target and include session.hpp before Windows headers. Construct a Peer with local IPv4, port, room and unique player ID. Joiners also supply host IPv4 and port. Call tick on one thread each frame with x, y, z and yaw in radians. Read remote_pose only while connected. Handle exceptions at the game boundary and recreate the peer after disconnect.
4. Verify two separate Windows PCs, both renderers, clean leave and offline save integrity before a playable release. Internet testing also requires authenticated transport and a connectivity plan.

The test protocol uses nine big-endian 32-bit words (version, room, sender, type, sequence and four float bit patterns). It is independent of EA services. The host reserves a slot on hello. A welcome lets the joiner send poses. Join retries every 250 ms, pose sends are capped near 30 Hz and inactivity expires after five seconds. A dropped leave falls back to timeout.

## Locate possible callers in an existing Windows build

With Python 3.9+ installed, open PowerShell at the Skate 2 source root and adjust the sibling Project-Session path as needed.

```powershell
python ..\Project-Session\callers.py .\skate2\generated\default | Out-File -Encoding utf8 session-callers.tsv
python ..\Project-Session\audit.py .\skate2\generated\default .\tools\rexglue-sdk-source | Out-File -Encoding utf8 session-imports.tsv
```

These reports contain symbol names and locations. Neither command sends anything over the network. The first report lists candidate direct calls and possible parents across translation units. It recognizes common generated signatures and single-line calls with ctx and base. Macros, indirect calls, named wrappers and unusual formatting can hide edges. A parent is a possible trace point, never proof of a menu callback or gameplay behavior. Confirm candidates by comparing runtime events during offline Free Skate and selection of EA Nation.

Reference build layout comes from [the game manifest](https://github.com/SSTGxf/Skate-2-DX11-Backend-/blob/d3d11-backend/skate2/skate2_manifest.toml). The generated directory is ignored by the fork. The manifest's Skate2PresentationInterval hook is for rendering and is unrelated to multiplayer.

[Native session call map and runtime gaps](docs/session-map.md)
