---
owner: synaptix-guard
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/shared/protocol/Protocol.h
  - SynaptixGuard/src/shared/protocol/Opcodes.h
  - SynaptixGuard/src/server/net/ModSyncServer.cpp
  - SynaptixGuard/src/client/net/ModSyncClient.cpp
---

# Control-Plane Wire Contract (`SynPacketHeader`)

## Framing & Transport (Verified Across Tracks 1 & 5)

- Packed (`#pragma pack(push, 1)`), `static_assert(sizeof == 8)`: `uint16_t magic = 0x5359` (`'SY'`), `uint16_t opcode`, `uint32_t length` (body length excluding header; Rebuild `ControlPlaneCodec.h` enforces `1 MiB` max body).
- Transport: plaintext TCP on port `10005` (`ModSyncServer` binds `0.0.0.0:10005`; `ModSyncClient` hardcodes `127.0.0.1:10005`).
- **Naming & doc traps:** `client/hooks/Winsock.cpp` defines an unrelated legacy 10B `SynaptixPacketHeader`. Rebuild's `03. Rebuild/docs/net/SYNAPTIX_MOD_PARITY.md` is stale doc drift (`ControlPlaneCodec.{h,cpp}` uses `0x5359`, `1 MiB` max).

## Opcodes (`Opcodes.h`) & Session Quirks (`CTR-009`)

- Auth/session: `100..102` Auth (`100 -> 101 AuthSuccess` preserved even when unlicensed so clients fetch filtered `701`), `103` `SessionAuthRequest` (64B zero-padded token; server currently stubs `{"User_Native", 0, 0, false, false}` keyed by `remoteIP_`), `104` `SessionAuthSuccess` (**44B wire total** = `8B` hdr `length=36` + `36B` body: `char[32]` accountID + `int32` grade).
- `200` `Heartbeat` — **no server handler** in `ModSyncServer.cpp`.
- Features (`300..1201`, no session-auth enforcement; license-gated via `products.guard_server.allowed_mods`): Credits `300/301`, Strings `400/401`, MapCount `500/501`, AnimusRank `600/601`, ClientConfig `700/701` (filters disallowed mods & omits `@UIConfig/1`), HideLootName `800/801`, DiscordRpc `900/901`, CameraConfig `1000/1001`, MaxStackConfig `1100/1101`, UIConfig `1200/1201` (MUST use one-shot `SessionRole::UIContent` socket). Disallowed feature opcodes return framing-compliant empty (`length=0`) replies with zero wire-format changes.

## Native Game Extension, Struct Sizes & Track 5 Status (`CTR-011`)

- `C2S [17, 110]`: `_effect_cancel_request_zocl` (`8B`, `Protocol.h`).
- **0/7 vendored `protocol/*` headers changed since `2026-11-22`:** `ItemLockProtocol.h` (`[85,17]`: `ActionRequest=7B`, `LockEntry=11B`, `StateNotifyHeader=3B`, `ErrorNotify=5B`), `MountSystemProtocol.h` (`[250,16]`: `State=29B`), `StatUncapProtocol.h` (`_max_hfsp_zocl_32=12B`, `_recover_zocl_32=16B`, 5 single-stat `=4B`, `_attack_dam_list_t_32=14B`, headers `11/19/15/10B`), `UIConfigProtocol.h` (`Version=1`, `MaxBody=16384`, `MaxRecords=64`, `Request=4B`, `Reply=12B`, `Record=36B`), `ModNames.h` (39 constants). (`MountItem455.h` is an EDF converter, not a wire header.)
- **Track 5 (`03. Rebuild`) wiring gap:** `ControlPlaneCodec` + `SynaptixMods::ApplyControlPlaneFrame` are unit-tested only — **no live TCP `10005` client is wired in `03. Rebuild/src/` yet**, and handlers for `101..104`, `401`, `"@UIConfig/1"` capability filter on `701`, `StatUncap` `[17,13..14]`, and `ItemLock` slot remapping are not yet implemented.
