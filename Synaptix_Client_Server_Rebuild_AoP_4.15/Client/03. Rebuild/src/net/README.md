# net

Responsibility: Winsock2 TCP transport, native AES-192-CBC & framing, Login/Zone codecs, `DefaultSet` handoff, and Zone session state machine.

Allowed dependencies (R3): net, core

Vendored protocol includes (`protocol/...`) are allowed only in this module (R2).
R4: Direct3D, DXGI, D2D and DWrite headers are forbidden in this module.
R6: platform headers (windows.h, winsock2.h, ...) are allowed in this module.

Contents (`GM-3` offline complete; awaiting live ZoneServer gate):
- `VcAes`: native AES-192-CBC zero-IV with `InitNativeClientKeys()` (`MakeEncryptSchedule(kNativeClientDecKey)`, `MakeDecryptSchedule(kNativeServerEncKey)`) and `InitNativeServerKeys()`
- `CryptFrame`: `BuildPlainFrame`, `BuildEncryptedFrame`, `FrameStreamDecoder`, `CalcCodeKey` (`sub_896220`), `CryptStringInPlace` (`sub_553F30`)
- `DefaultSet`: 93-byte XOR `DefaultSet.tmp` codec
- `TcpTransport`: non-blocking Winsock2 TCP transport + `LoopbackChannel` test transports
- `WirePackets` & `PacketCodecs`: Vanilla 4.15 & `StatUncap` dual codecs (`[3,4]`, `[11,2/3/12/14/133]`, `[5,7]`, `[4,1]`/`[4,2]`/`[4,19]` `sub_553EB0` move obfuscation, `[3,16..36]`, `[4,3..22]`, `[85,17]` ItemLock, `[250,16]` MountSystem, `[2,10/11/105]` chat)
- `LoginClient`: `[21,13]->[21,3..8]` LoginServer state machine
- `ZoneSession`: `[98,1..4]->[1,1..15]->[3,1/4/5]` state machine, `[101,1]` 2500ms keepalive, `[102,2]->[102,3]` >=4850ms (default 5000ms) anti-speedhack gate, typed `ZoneEvent` queue
