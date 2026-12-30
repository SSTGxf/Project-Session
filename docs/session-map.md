# Native session call map

Static analysis of the Windows x64 build with SHA-256
`66da102f7450766f8ccf5e2f153dffe36103c7b2ec7de8c0f9f46bcad62fa97b`.
Guest addresses below apply to this build. No game files are included.

The executable imports 49 NetDll symbols from rexruntime.dll. The four wrappers below load XGI message IDs and call the same XMsgStartIORequest import thunk. The create path also calls XamSessionCreateHandle. Direct caller edges were checked against native call instructions, PE unwind boundaries and the guest-to-native mapping table. Indirect callers may also exist.

| Operation | XGI message | Guest wrapper | Direct guest callers |
|---|---|---|---|
| Create | 0x000B0010 | 0x82C814E8 | 0x829160A0, 0x82915A30 |
| Join (likely local) | 0x000B0012 | 0x82C81800 | 0x82915CB8, 0x829161F8 |
| Join (likely remote) | 0x000B0012 | 0x82C818A8 | 0x829164D0 |
| Delete | 0x000B0011 | 0x82C81750 | 0x828C0308 |

The join labels follow the [XGI dispatcher](https://github.com/rexglue/rexglue-sdk/blob/f5337cdc947ff6d4c4196737e2c807a48f2a1fc2/src/kernel/xam/apps/xgi_app.cpp). Both wrappers submit a 20-byte request. The first clears the XUID array field at offset 8, the second clears the local index array at offset 12. Confirm the distinction at runtime. A remote join request does not establish that a remote skater has spawned.

## Runtime gap

In the fork's [pinned SDK](https://github.com/rexglue/rexglue-sdk/blob/f5337cdc947ff6d4c4196737e2c807a48f2a1fc2/src/kernel/xam/xam_user.cpp) session handle creation and lookup return fixed placeholders. The XGI cases above log arguments and return success without maintaining a peer roster. The [network layer](https://github.com/rexglue/rexglue-sdk/blob/f5337cdc947ff6d4c4196737e2c807a48f2a1fc2/src/kernel/xam/xam_net.cpp) also stubs XNetQosLookup, imported by this build. The installed runtime was checked separately below.

## Validation before integration

Compare an offline Free Skate run with EA Nation selection. Record timestamp, message ID, result, slot counts, join kind and completion order without recording user IDs. If create never fires, identify the preceding sign-in or service error first. If it fires, verify the session roster changes on join and is cleared on delete. Confirm the remote entity separately in both clients. No menu callback, EA service protocol or remote skater factory has been identified by this static analysis.

## Installed runtime verification

Static inspection of rexruntime.dll with SHA-256
`9b8c4564adfd31d6e6523aee934ccaf5213b00e87840614afec5354b0c47f2db`.
The embedded build label is rexglue-v0.10.0-win-amd64-Release@20261228_0331.
All 292 distinct guest import names with the __imp__ prefix from the examined executable appear in the DLL export table. This verifies name coverage only.

The compiled guest wrappers write 0xCAFEDEAD for session creation and 0xDEADF00D for object lookup in guest byte order. Title address lookup supplies 127.0.0.1. The QoS lookup export references its own name and a stub log format. These observations agree with the pinned source, but do not prove an identical source revision or which path blocks EA Nation. Session message behavior above is based on SDK source. No live game run was performed.

The standalone registry models one local seat and one remote seat. Its handles are process-local generations scoped to a single registry instance. An adapter must map guest objects, handle completion and reconcile disconnects before the runtime can use it. Do not return internal IDs as guest addresses.
