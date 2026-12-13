# SYNAPTIX_MOD_PARITY.md — `GM-9` (`SynaptixGuard` Server Mod & Client UX Parity)

> **Milestone:** `GM-9` — **🟢 VERIFIED** (2026-11-23, Track 02)
> **Scope:** `SYN-01..SYN-13` (Protocol & Runtime Mod State) and `SYX-01..SYX-08` (Single-Pass HUD & UX Polish)

---

## 1. Architecture & Vendored Protocol Contracts

All wire constants, opcodes, and packed structs are vendored read-only from `SynaptixGuard/src/shared/protocol/` into `03. Rebuild/vendor/SynaptixGuard/shared/protocol/` (verified `14/14 IN_SYNC` via `tools/check_vendor_sync.py`):
- `Opcodes.h`, `Protocol.h`, `UIConfigProtocol.h`, `ModNames.h`
- `ItemLockProtocol.h`, `MountSystemProtocol.h`, `StatUncapProtocol.h`

### Control-Plane Codec (`src/net/ControlPlaneCodec.{h,cpp}`)
- `ControlPlaneStreamDecoder`: `[uint32_t bodySize][uint32_t opcode][payload...]` stream framing (`kControlPlaneMaxPacketSize = 65536`).
- `EncodeControlPlanePacket` & `EncodeUIConfigRequest`.
- Decoders for `CreditsReply(301)`, `MapCountReply(501)`, `AnimusRankReply(601)`, `ClientConfigReply(701)`, `HideLootNameReply(801)`, `DiscordRpcReply(901)`, `CameraConfigReply(1001)`, `MaxStackConfigReply(1101)`, and `UIConfigReply(1201)` (`UIConfigProtocol::LobbyText`).

### In-Band Zone Mod Extensions (`src/net/WirePackets.h`, `PacketCodecs.{h,cpp}`, `ZoneSession.{h,cpp}`)
- **`RightClickBuff` (`[17, 110]`):** `EncodeEffectCancelRequest` (8 B), `ZoneSession::SendCancelContinuousEffect(...)`.
- **`ItemLock` (`[85, 17]`):** `EncodeItemLockQueryRequest` (7 B), `ZoneSession::SendItemLockQuery(...)`.
- **`StatUncap` (`[5, 25]`):** `DecodeAttackSelfDestructResult` (10 B header + 10/14 B damage list).

### Unified Runtime Mod State (`src/world/SynaptixMods.{h,cpp}`, `RpgSystems.{h,cpp}`, `NetWorldSync.{h,cpp}`)
- `SynaptixMods` tracks `maxStackSize`, `moneyLimitDalant`, `cameraMaxDistance`, `hideLootNames`, `mapCount`, `discordRpc`, `credits`, `animusRanks`, `lobbyTexts`, `MountSystem` (`[250, 16]`), `ItemLock` (`[85, 17]`), `PingMs`, and `Watermark`.
- Syncs lock states into `RpgSystems::SetItemLocked(...)` (blocking `DropItem` on locked slots until unlock timer expires).

### Single-Pass HUD & UX Polish (`src/ui/UiSystem.{h,cpp}`)
- `HudSnapshot::mods` exposes `SynaptixMods*` to `UiSystem::BuildFrame`.
- **`SYX-02`:** `BorderGradeIcon` (gold border for `+4..+7` upgraded items) + red `ItemLock` badge in 5-bag Inventory.
- **`SYX-04`:** Numeric `CooldownTimer` on hotbar slots.
- **`SYX-07`:** `FPS / PING / ENT` performance strip (`FPS 119  PING  2MS  ENT 501`).
- **`SYX-08`:** `SYNAPTIX x64` watermark.

---

## 2. Verification Summary (2026-11-23)

- **Build (`/W4 /WX`):** `Release|x64` & `Debug|x64` 0 warnings / 0 errors; `check_module_deps.py`: `132` files, `814` includes, `0` violations; `check_vendor_sync.py`: `14/14 IN_SYNC`.
- **Automated Tests (`--assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client" --require-assets`):**
  - `SynaptixModsTests.cpp` (`SynaptixMods.ControlPlaneFramingAndAllModOpcodesRoundTrip`, `SynaptixMods.MountItemLockRightClickBuffAndStatUncapSelfDestruct`) + full `222/222` suite (`failed=0, skipped=0`) in Release & Debug.
- **Live 500-Bot + `SynaptixMods` HUD Benchmarks (`ZoneServer_Regular_1_0_x64.exe`, `1920x1080`, `300` frames):**
  - `--d3d-debug` (`evidence/GM-9/bench_500bots_synmods_d3ddebug.json`): **`168.49 FPS`**, `entitiesCount=501`, `shapeRepliesReceived=500`, `invenItemsLoaded=39`, `d3dDebugErrors=0`, `d3dDebugWarnings=0`.
  - Release (`evidence/GM-9/bench_500bots_synmods_release.json`, `visual/live_500bots_synaptix_mods.png`): **`119.63 FPS`** (`avgFrameMs=8.36`, `p95FrameMs=12.62`, `avgUiBuildMs=0.082`, `avgDrawCalls=11.0`), `entitiesCount=501`, `combatPacketsReceived=1900`, `vfxSpawned=1974`, `d3dDebugErrors=0`, `d3dDebugWarnings=0`.
