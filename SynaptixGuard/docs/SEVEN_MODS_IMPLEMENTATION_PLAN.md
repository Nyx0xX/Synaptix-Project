# SynaptixGuard — Unified 7-Mod Implementation Plan

> **Status:** Wave 0 Ground-Truth Audit Complete · Contract Freeze v1 Active · Wave 1A/1B Execution Underway  
> **Target Binaries:** Native `ZoneServer_Regular_1_0_x64.exe` (x64, `ImageBase = 0x140000000`) & `RF_Online.bin` / `RF_Online_415.bin` (Win32 x86, `ImageBase = 0x00400000`)  
> **Governance:** `SynaptixGuard/docs/conventions.md`, `Tools/Test-Repository.ps1`, `CTR-009` (no state mutations on TCP `10005`), UI-Craft `v1` Ether of Heaven (`EtherKit.h`, `RenderBridgeImGuiDrawDataFast`)

---

## 1. Executive Overview & Preserved Uncommitted Work

This document is the single authoritative engineering specification and integration contract for implementing **seven** new/upgraded systems inside `SynaptixGuard/`:

1. **`NpcButtonHook`** — Always-on client infrastructure hook (`src/client/hooks/NpcButtonHook.{h,cpp}`) routing custom NPC menu button IDs `156..255`.
2. **`BuffExtension`** — Dual (`type = 2`) 8→16 continuous buff/debuff slot expansion replacing the defunct legacy `ContEffect` mod.
3. **`NpcBuffer`** — Dual (`type = 2`) NPC Buff Shop (Button `156`, Ether of Heaven ImGui UI, server-authoritative catalog, currency, and buff application).
4. **`ItemCollection`** — Dual (`type = 2`) 2,238-entry RF 4.55 Item Collection Codex with full 36-effect stat engine, binary catalog compiler, atomic anti-dupe registration, and Ether of Heaven ImGui UI (`Ctrl+J`, `/collection`, Button `158`).
5. **`AuctionHouse`** — Dual (`type = 2`) Cross-Race, configurable-currency (`gold` / `racial` / config-gated `cash`), zero-tax, portable (`Ctrl+H`, `/ah`, Button `157`) native Auction House overhaul with offline pending-payout ledger.
6. **`PartySizeExpansion`** — Dual (`type = 2`) 8→12 native party expansion across ZoneServer (`s_MemberSlots[2532][13]` sidecar, `_GetPartyMemberInCircle` safety) and Client (`CGUIPartyWindow` 11-slot external buffer + Ether chrome skin).
7. **`AutoReconnect`** — Dual (`type = 2`, shipped disabled by default) retained-native-loopback Schannel TLS 1.2+ transport bridge with ordered replay journals, applied-byte fences, and Ether of Heaven "Severed Signal" ImGui overlay.

### Preserved 11 Uncommitted Files in `SynaptixGuard/` (DO NOT CLOBBER)

All waves and integrators MUST preserve existing uncommitted edits in:
- `src/client/addresses/UI.h`
- `src/client/hooks/Grade.cpp`
- `src/client/hooks/UI.h` & `src/client/hooks/UI.cpp`
- `src/client/mods/BorderGradeIcon.cpp` & `src/client/mods/BorderGradeTooltip.cpp`
- `src/client/mods/GradeVisuals.h` & `src/client/mods/GradeVisuals.cpp`
- `src/client/mods/ItemLock.cpp`
- `src/client/mods/RecreateWindowChrome.cpp`
- `tests/ui/ClientTests.cpp`

---

## 2. Shared Contract Freeze (v1)

### 2.1 `ModNames` & `ModConfig.lua` Entries

Added **only** by `proto-integrator` / `content-sql-integrator` in Wave 2:

| ModName (`src/shared/protocol/ModNames.h`) | `ModConfig.lua` `type` | Default `mode` | Notes |
|---|---|---|---|
| `BuffExtension` | `2` (Dual) | `"enable"` | Replaces legacy `ContEffect` (`type = 0`), which is retired atomically in Wave 2 |
| `NpcBuffer` | `2` (Dual) | `"enable"` | Consumes `NpcButtonHook` ID `156` |
| `ItemCollection` | `2` (Dual) | `"enable"` | Consumes `NpcButtonHook` ID `158` |
| `AuctionHouse` | `2` (Dual) | `"enable"` | Consumes `NpcButtonHook` ID `157` |
| `PartySizeExpansion` | `2` (Dual) | `"enable"` | Client capability-negotiated (`[85,20]`) so unpatched clients stay at 8 |
| `AutoReconnect` | `2` (Dual) | `"disable"` | Shipped disabled (`mode = "disable"`, `AutoReconnect.ini` `Enabled=0`) until operator provisions TLS cert & SPKI pin |
| *(Infra)* `NpcButtonHook` | *(None)* | Always-on | Client infrastructure in `src/client/hooks/`, NOT a toggleable `IClientMod` (MinHook detours cannot be safely disabled at runtime; `<= 155` native passthrough, unregistered `156..255` returns `0`) |

> **Fail-Closed License Gating:** Every server mod installs in `SynaptixExtension::InstallAll()` (`src/server/core/Extension.cpp`) strictly behind `isEntitled(ModNames::...)` (`LicenseManager::IsModAllowed`). Every new client/dual mod MUST also be appended to `ModSyncServer::BuildDisabledClientConfigPayload()`'s `kKnownClientMods[]` (`src/server/net/ModSyncServer.cpp:587-616`) so unlicensed servers fail closed. `SynaptixLicenseResult` ABI size remains frozen at **1320 bytes**, `align 8` (`ZoneEngineABI.h:141-164`).

### 2.2 NPC Button IDs (`Hooks::NpcButtonHook`)

| Button ID | Constant | Consumer |
|---|---|---|
| `1..155` | `CcrMaxButtonId = 155` | Native CCR passthrough |
| `156` | `ButtonIdNpcBuffer` | `NpcBuffer` |
| `157` | `ButtonIdAuctionHouse` | `AuctionHouse` |
| `158` | `ButtonIdItemCollection` | `ItemCollection` |
| `159..255` | Reserved | Unregistered returns `0` (safe no-op) |

### 2.3 Native Game-Socket Packet Allocation & Single-Hook Ownership (`CTR-009`)

**All gameplay/economy/state mutations MUST travel over the authenticated native RF game socket** — NEVER over TCP `10005`. Every custom packet uses `#pragma pack(push, 1)` + `static_assert(sizeof(...) == N)` and a 1-byte `subOpcode` as body byte 0 (matching `ItemLock` `[85, 17]`).

| Pair `(byType0, byType1)` | Owner | Direction | Native Collision Proof |
|---|---|---|---|
| `[17, 110]` | `RightClickBuff` *(existing)* | C2S | Existing custom cancel request |
| `[17, 115]` | `NpcBuffer` | C2S | Verified free: `ClientLineAnalysis (0x16EE90)` case `16` (type 17) handles only `1,4,7,18,20,27,34,38,40,41,42,99,102` |
| `[17, 116]` | `NpcBuffer` | S2C | Verified free: client `CNetMsgProcessor_Assist (0x57E470)` has no case `116`; swallowed in `sub_553FA0` |
| `[85, 17]` | `ItemLock` *(existing)* | C2S / S2C | Existing custom item lock |
| `[85, 18]` | `ItemCollection` | C2S / S2C | Verified free: `ClientLineAnalysis` has no `case 85`; client `sub_554000` has no `case 85` |
| `[85, 19]` | `AuctionHouse` | C2S / S2C | Verified free (same `byType0 == 85` proof) |
| `[85, 20]` | `PartySizeExpansion` | C2S / S2C | Verified free (same `byType0 == 85` proof) |
| `[85, 21]` | `BuffExtension` *(reserved)* | C2S / S2C | Verified free (reserved for optional sidecar sync) |
| `[250, 16]` | `MountSystem` *(existing)* | S2C | Existing `>100` extension channel (`sub_896FE0`) |

**Single-Hook Dispatch Rules (No Duplicate MinHooks):**
- **Server C2S (`0x16EE90` `ClientLineAnalysis`)**: The **only** MinHook lives in `src/server/mods/RightClickBuff.cpp`. New mods export `bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType, const uint8_t* body, uint32_t bodyLen)` returning `true` = swallowed, validating `bodyLen` against exact packed struct sizes before reading. `server-integrator` chains them in Wave 2 (plus non-consuming `[1,6]`/`[3,41]` observer for `AutoReconnect`).
- **Server S2C**: Send via `LoadSendMsg_Raw` (`0x3CACB0`) / `LoadSendMsg_Wrapper` (`0x3CB2E0`) or `SynaptixNetwork::InjectPacket` (**NEVER** `0x3CA0B0`).
- **Client S2C (`0x00553FA0` `sub_553FA0`)**: The **only** MinHook lives in `src/client/mods/ItemLock.cpp`. `client-integrator` routes `[17, 116]` and `[85, 18..21]` to `ModRegistry::OnPacketAll` and swallows them before native parsers.
- **Client C2S**: Send via `Hooks::Winsock::EnqueueGameSend` or the native sender pattern (`RightClickBuff.cpp:38`).

### 2.4 Control Plane TCP `10005` Read-Only Opcodes (`src/shared/protocol/Opcodes.h`)

All replies are license-gated via `ModSyncServer::IsFeatureEntitled(ModNames::...)` (returning `length = 0` when unentitled), capped at `<= 1 MiB` per frame, and strictly **read-only config/catalog**:

| Request / Reply | Name | Payload Summary |
|---|---|---|
| `1300 / 1301` | `ItemCollectionCatalogRequest / Reply` | Client sends CRC32 (4B) → Server replies `UpToDate` or compact `ItemCollection.bin` (`~180–220 KB`) |
| `1400 / 1401` | `NpcBufferConfigRequest / Reply` | Enabled flag, NPC button ID (`156`), `/buffer` command toggle, UI display defaults |
| `1500 / 1501` | `AuctionHouseConfigRequest / Reply` | `enabled`, `crossRace`, `currencyMode (0/1/2)`, `zeroTax`, `allowPortable`, `npcButtonId=157`, `currencyLabel[16]` |
| `1600 / 1601` | `PartySizeConfigRequest / Reply` | `maxPartySize` (`8..12`, default `12`) |
| `1700 / 1701` | `BuffExtensionConfigRequest / Reply` | `{ u8 ver, u8 helpMax, u8 dmgMax }` (3B) |
| `1800 / 1801` | `AutoReconnectConfigRequest / Reply` | Read-only client reconnect policy hint (transport itself uses dedicated TLS port `27880`, completely isolated from `10005` / `CTR-009`) |

### 2.5 Client Hotkeys, Shared Chat Commands & Server GM Commands

- **Occupied Client Hotkeys (DO NOT TOUCH):** `F1..F10` (`ItemLock`), `F6` (`D3D`), `F9` (`WarRenderOptimizer`), `F10` (`FrontendDevice9` forensic dumper), `Insert`/`Space`/`Esc` (`GameCredits`), `Ctrl+C`/`Ctrl+V`/`Ctrl+Shift+H` (`RecreateWindowChrome`).
- **New Client Hotkeys (gated on `dword_FEF950 == 20`, foreground window, chat edit NOT focused `*(DWORD*)(*(DWORD*)0x27B16BC + 12912) == 0`, wired into `src/client/hooks/Input.cpp`):**
  - `Ctrl+J` → `ItemCollection`
  - `Ctrl+H` → `AuctionHouse` (also gated on no AH request in flight & no trade/shop board open; swallows matching `WM_CHAR`/`WM_KEYUP`)
  - `Ctrl+Shift+F11` → `AutoReconnect` synthetic disconnect test (**compiled/active ONLY under `SYNAPTIX_AUTORECONNECT_TEST`**)
- **Shared Client Slash-Command Hook (`0x00438CE0` `sub_438CE0`):**
  - Individual mods MUST NOT MinHook `0x00438CE0` directly. Each exports `bool HandleChatCommand(const char* line)`; `client-integrator` installs **one** shared hook dispatching `/collection`, `/ah`, and `/buffer`.
- **Shared Server GM Command Dispatcher (`0x20DB80` `ProcessCheatCommand`):**
  - Individual mods MUST NOT add a second MinHook on `0x20DB80`. Each exports `bool HandleGmCommand(void* pPlayer, const char* cmdLine)` (checking `CPlayer::m_bOper` / `m_byUserDgr` inside) for `%collection`, `%npcbuff`, `%ah`, `%party`, `%buffext`. `server-integrator` wires them into the existing hook chain in `WarSimulationBots.cpp`.

### 2.6 Server Persistence (Raw Win32 ODBC) & SQL Conventions

- **Zero `nanodbc`:** The repository uses raw Win32 ODBC (`odbc32.lib`, `SQLHDBC`) via `SynaptixCore::SubmitAsyncDbTask([](void* hdbc){...})` (`src/server/core/Core.cpp:53-245`, `BoundedMpscQueue<AsyncDbTaskFn, 4096>`, persistent connection with 2s..30s exponential backoff reading live `m_pWorldDB` credentials).
- **SQL Script Standards (`content/server/Synaptix/Database/Synaptix_DB_Mod<Name>{,_Rollback}.sql`):**
  - Header: `USE [RF_WORLD]` + `GO`, metadata comment banner, `SET NOCOUNT ON; SET XACT_ABORT ON;`.
  - Wrapped in `BEGIN TRY BEGIN TRANSACTION ... COMMIT TRANSACTION; END TRY BEGIN CATCH ... ROLLBACK ... RAISERROR END CATCH;`.
  - Strictly **idempotent**: `IF OBJECT_ID(N'[dbo].[tbl_Synaptix_DB_Mod<Name>...]', N'U') IS NULL CREATE TABLE ...` (never `DROP TABLE` on install scripts!).
  - Cleanup triggers on `dbo.tbl_base` for hard delete (`AFTER DELETE`) and soft delete (`DCK 0 -> 1` where appropriate), plus dedicated stored procedures `sp_Synaptix_DB_Mod<Name>_*`.

### 2.7 UI Craft & `RenderBridgeImGuiDrawDataFast` Invariants

All new ImGui overlays (`NpcBuffer`, `ItemCollection`, `AutoReconnect`) MUST obey:
1. **Theme `v1` Ether of Heaven (`EtherKit.h`, `v1-ether-of-heaven.md`, `core-craft-and-anti-slop.md`, `brand-emblems.md`)**:
   - Surfaces: `Ink900 (#04070d)` → `Ink800 (#070c15)` → `#0b1220` → `Ink600 (#101a2b)`, razor-thin `1px` low-opacity borders, `#eef5fd` frost text, `#d8b065` gold primary CTA (1 primary CTA per modal), `#8fc9ea` ice / `#a98fd4` violet accents, race colors Bellato `#e3c27a` / Cora `#a98fd4` / Accretia `#d9606c`.
   - Crisp `2px–6px` radii, `tabular-nums` for all numbers/timers/prices, reuse `UI::Ether::Star` / Synaptix Hex Seal.
   - **Hard NO-GOs:** No neon/rainbow/purple-cyan SaaS cards, no rounded-2xl pill soup, no raw Unicode emojis in chrome, no flat one-gray stacking, no gold-on-gold contrast collisions.
2. **Font Index Contract (`src/client/hooks/D3D.cpp:823-845`)**: Preserve `Fonts[0]` (`bahnschrift.ttf` 14px) and `Fonts[1]` (36px), `Fonts[2]` (`Cinzel.ttf` 44px). ASCII English display strings only (zero Korean tofu in `Fonts[0]`/`Fonts[1]`).
3. **`RenderBridgeImGuiDrawDataFast` Safety (`D3D.cpp:79-176`, `FrontendDevice9.cpp:3870-3939`)**:
   - Render 100% through `ModRegistry::RenderAll` → `ImDrawList` / `EtherKit.h`.
   - **Zero** `UserCallback`s in `ImDrawList`, **zero** custom D3D9 offscreen render targets or raw shaders, **zero** untracked D3D9 textures (20B `ImDrawVert`, 16-bit `ImDrawIdx`, `ImTextureStatus_OK`).

---

## 3. Dependency Waves & Execution Schedule

| Wave | Scope | Owners & Parallelism |
|---|---|---|
| **Wave 0** | Read-only binary RE, spec audits, shared contract freeze, unified plan authoring | 7 leads + `contract-scout` *(Complete)* |
| **Wave 1A** | Core infrastructure & foundational mods (disjoint files + `docs/_wiring/<Mod>.md` manifests + header-only unit tests) | `npcbtn-lead` (`NpcButtonHook`), `buffext-lead` (`BuffExtension`), `itemcol-lead` (catalog compiler + protocol) |
| **Wave 1B** | Feature mods consuming Wave 1A APIs (disjoint files + `_wiring/` manifests + standalone compile/test checks) | `npcbuf-lead` (`NpcBuffer`), `itemcol-lead` (`ItemCollection`), `auction-lead` (`AuctionHouse`), `party-lead` (`PartySizeExpansion`), `recon-lead` (`AutoReconnect` + standalone `AutoReconnectTests`) |
| **Wave 2** | **Single-Writer Integrators** (zero merge conflicts on shared files) | `proto-integrator` (`ModNames.h`, `Opcodes.h`, `ModSyncServer/Client`), `server-integrator` (`RVA.h`, `Extension.cpp`, `Core.cpp`, `Hooks.cpp`, `RightClickBuff.cpp`, `LuaManager.cpp`, `WarSimulationBots.cpp`, `Synaptix.Server.vcxproj`), `client-integrator` (`addresses/UI.h`, `DllMain.cpp`, `Adapters.h`, `Input.cpp`, `ItemLock.cpp` recv router, shared `0x00438CE0` chat hook, `Synaptix.Client.vcxproj`), `content-sql-integrator` (`ModConfig.lua`, legacy `ContEffect` removal, SQL/Lua verification) |
| **Wave 3** | Full Solution Build (Release+Debug x64/Win32 + Rust), 5 C++ Test Suites, CI Hygiene (`Test-Repository.ps1`), Vendor Sync (`check_vendor_sync.py`), Adversarial QA | Verification & QA leads |

---

## 4. Detailed Per-Mod Technical Specifications

### 4.1 `NpcButtonHook` (Client Infrastructure — Wave 1A)
- **IDA-Verified Client VAs (`RF_Online_415.bin`):**
  - Target: `sub_4613A0` (`VA 0x004613A0`, `RVA 0x613A0`, `int __thiscall(void* pNpc, uint8_t buttonIndex)`).
  - **24-byte Prologue Guard:** `55 8B EC 81 EC 70 02 00 00 A1 90 1D BD 00 33 C5 89 45 FC 53 56 57 89 4D F8` (fail-safe skip + log on mismatch).
  - Single caller: `sub_4F87A0` (`call @ 0x004F8AD6`). Return `1` triggers native auto-close via `CGUINpcSelectWindow` (`*(void**)0x027BBA78`, vtable `0x00AB222C` `[43]` = `sub_631A20`).
  - `CNpc*` (`this`) offsets: `+0x08` `npcSerial`, `+0x248` `npcStoreId`, `+0x11C8` `pStoreRecord` (`NPCClass[buttonIndex]` at `+0x71C + buttonIndex`).
- **Spec Bugs Fixed:**
  1. **Dirty upper 24 bits on stack arg:** Caller does `mov al, [ebp+arg_C]; push eax`. Detour MUST take `uint8_t buttonIndex` (not `unsigned int`).
  2. `this` is `CNpc*`, NOT `CGUINpcSelectWindow*`.
  3. **MSVC C2712:** Isolate `__try/__except` in a POD helper; protect handler map with `SRWLOCK` (copy callback out under lock, invoke outside lock).
- **Files:** `src/client/hooks/NpcButtonHook.{h,cpp}`, `tests/ui/NpcButtonHookTests.h`, `docs/_wiring/NpcButtonHook.md`.

### 4.2 `BuffExtension` (Dual `type = 2`, Replacing `ContEffect` — Wave 1A)
- **IDA-Verified Server RVAs (`ZoneServer_Regular_1_0_x64`, `.text`/`.rdata`/`.data` byte-identical to prebuilt):**
  - `InsertSFContEffect (0x11A7B0)` *(spec's `0x162790` was a `.c` line number!)*, `RemoveSFContEffect (0x11B350)`, `RemoveSFContHelpByEffect (0x11B5F0)`, `UpdateSFCont (0x11B800)` *(already hooked by `Hooks.cpp`)*, `_set_sf_cont (0x11BAF0)`, `SFContInit (0x11BF20)`, `RemoveAllContinousEffectGroup (0x11F250)`, `SFContInsertMessage (0x2B360)`, `SFContDelMessage (0x2B5A0)`, `SendMsg_AddEffect (0xA4410)`, `SendMsg_DelEffect (0xA4540)`, `SendMsg_StartContSF (0xA4340)`, `_set_db_sf_effect (0x255C0)`, `GetSFContCurTime (0xF730)`, `GetRecord (0xF5F0)`, `SetEff_Rate/Plus/State (0x4E840/0x4E8E0/0x4E990)`.
  - **`_cont_param_list` Fix:** Real offsets are **skill/ClassSkill/Bullet `+0x3A8`**, **force `+0x36C`** (spec's `+0x4B0`/`+0x460` read past 0x490B record!). Effect table base = `exeBase + RVA::EffectRecordTables (0x397E0380) + code * 0xB0`.
  - Wire layouts: `[17,10]` = 26B (`{u8 byLv, u16 wEffectCode, u16 wDurSec, u32 casterSerial, char name[17]}`), `[17,11]` = 6B (`{u16 wEffectCode, u32 playerSerial}`), `[17,25]` = 5B. None carry slot index.
- **IDA-Verified Client Patch (`RF_Online.bin`):**
  - `C6 40 1E 08` at `VA 0x004472D3`; cap immediate byte `08` is at **`VA 0x004472D6` / `RVA 0x472D6`** *(spec's `0x4472DC` was wrong)*.
  - Timing guard: Patch **once** during `Init()` after TCP `1700/1701` (`BuffExtensionProtocol.h`, 3B `{u8 ver, u8 helpMax, u8 dmgMax}`), ONLY if enabled, `cap > 8`, and `*(DWORD*)0x027BB9A0 == 0` (before `CPlayer`/`CGP_MainGame` construction). Fail-closed if no reply.
- **Server Architecture & DB:**
  - Flat `ShadowTable[2532]` indexed by `m_ObjID.m_wIndex (+0x12)` + `charSerial (+0x14)` validation (main-thread only). Ticks at 1 Hz via `SynaptixCore::OnMainLoopTick()`, saves on `Detour_NetClose` before native teardown.
  - Exposes `GetShadowSlot()` / `RemoveShadow()` for `RightClickBuff` second-pass cancellation.
  - **DB Deviation Approved:** Row-per-effect `tbl_Synaptix_DB_ModBuffExtension(CharSerial, ContCode, Slot, EffectCode, EffectIndex, Lv, LeftSec, SavedAt)` via `SubmitAsyncDbTask` (eliminates native 4095s/0-based-Lv bit-packing traps and `CUserDB::Update_SFCont*` `"SlotIndex OVER"` rejection). Retires legacy `ContEffect` (`ModConfig`, `Mod_ContEffect.lua`, `Hooks.cpp` legacy block, `Synaptix_DB_ModContEffect.sql` which had `DROP TABLE`).
- **Lua Config (`Mod_BuffExtension.lua`):** `Enabled`, `MaxHelpSlots (8..16)`, `MaxDmgSlots (8..16, default 8)`, `UnremoveableList`, `LogExpansion`, `Persist`.

### 4.3 `NpcBuffer` (Dual `type = 2` — Wave 1B)
- **IDA-Verified Server RVAs:**
  - `InsertSFContEffect (0x11A7B0)` (returns `0` on success; automatically emits `[17,10]` and transparently overflows into `BuffExtension` shadow slots).
  - Duration array `m_nContEffectSec[Lv-1]` at `+0x420` (Force) or `+0x45C` (Skill); server clamps `Lv` to `1..7`.
  - `g_NPC` at `RVA 0xEA4118` (stride `0x768`, `idx < 500`), `StoreList::m_nNpc_Class[10]` at `+0x150` (server verifies NPC store carries class `156` + proximity check).
  - Currency: `SubDalant (0x2D280)` / `SubGold (0x2D4B0)` + mandatory `SendMsg_AlterMoneyInform (0xA2A00)` (native sub functions do not notify client!). `PvpCash` supported (with native Lv40/grade 1 caveat); `CashCoin` marked `BLOCKED` (not present in ZoneServer).
  - State checks: combat = `CPlayer::m_byBattleMode (+0xC3F8)`, premium = PC-bang billing (`CUserDB + 0x13670`), verify `m_bCorpse` / `bDTradeMode` offsets.
- **Spec Bugs Fixed:**
  1. Native `CGUIBuffShopWindow (0x654F00)` in 4.15 is dead code (never constructed, no click handler, no add-row routine). **Decision:** Primary UI is an **Ether of Heaven ImGui window** (`RenderBridgeImGuiDrawDataFast`-safe, `EtherKit.h`, Button `156` + optional `/buffer` via shared `0x00438CE0` chat hook).
  2. Fixed wrong Force/Skill indices: Bellato `Agility=18, Velocity=17, Aegis=19`; Cora `Celerity=0, Velocity=5, Acuity=6`; Nimble Joint = `ClassSkill.dat` idx `471` (`byEffectCode=2`, `wBuffKey=0x21D7`, flat `1080s`).
  3. EDF edits deferred to `NPC_BUFFER_EDF_SETUP.md` (respects `RFO_AoP_415/Client/DataTable/*` protected boundary).
- **Protocol (`NpcBufferProtocol.h`):** C2S `[17,115]` (12B `{byOp, rsv, wNpcIndex, dwNpcSerial, wBuffKey, byLevel, rsv}`), S2C `[17,116]` (8B header + up to 16 × 8B entries, result codes `0..11`). TCP `1400/1401` for read-only config.

### 4.4 `ItemCollection` (Dual `type = 2` — Wave 1A/1B)
- **Codex & 4.55 Ground Truth (`Docs/RF455_ITEM_COLLECTION_CODEX_FULL.csv`):**
  - 3,214 total rows → **2,238 active (`use=1`)**: `2,194` Normal, `31` Special, `13` Event; 2,237 `ALL_MATCH` + 1 grade-only mismatch (`0002500` `iwsta35`, works natively) + 0 missing.
  - All 5 active item rewards (`0103192..0103196` → `iytpe62..iytpe66`) verified present in both server `BootyItem.dat` and client `NDItem.edf` (`tbl=20, idx=7761..7765`).
  - **Critical 4.55 Traps Fixed:**
    1. `period_type == -1` MUST ignore `period_raw` (4 active rows have `period_raw=2592000` with `-1`).
    2. `m_nCount` is 6-star voucher tier, NOT stack quantity — **every slot consumes exactly 1 unit**; track duplicate slots individually via 6-bit mask `0..63`.
    3. `m_strUpgrade` (`TTLL`): `TT=00` any talic, `TT>0` talic `TT-1`, `LL` minimum upgrade (`>=` by default, configurable `RequireExactUpgrade` / `AllowHigherUpgrade` Lua toggles).
    4. Effect units: CSV stores percentage points (`1.25`); catalog compiler converts Rate/Have `%` codes to native fractional floats (`CSV / 100`), keeping Flat codes & `Plus[28/29]` (`28/32/51`) as percentage points.
- **Deterministic Catalog Compiler (`Tools/build_item_collection_catalog.py`):**
  - Emits identical `ItemCollection.bin` (`magic "SYIC"`, `u16 ver`, `u32 crc32`, pre-resolved `(u8 tbl, u16 idx)`, `u8 talicType`, `u8 minUpg`, `u8 tier`, native units, clean ASCII English display names) into both `content/server/Synaptix/Data/` and `content/client/Synaptix/Data/`.
- **Server Engine (`src/server/mods/ItemCollection.{h,cpp}`):**
  - Full **36-effect** support (`CCharacter::m_EP @ +0x708`): N14 via `apply_normal_item_std_effect (0x3AAF0)`, direct `SetEff_Plus/Rate`, post-`SetHaveEffect (0x28040)` hook, dedicated detours for Flat HP/FP/SP/Atk/Def & OnAttackRecovery, and documented graceful handling for code `57` (MAU repair discount).
  - **Atomic Anti-Dupe Registration (`[85,18]`):** Validate item serial, `(tbl, idx)`, upgrade (`TTLL`), `!ItemLock::IsSerialLocked && !IsItemLocked`, race, not already filled, not expired, free bag slot BEFORE granting `reward_type=1` via `pc_GiveItem`, safe 1-unit consume, deterministic per-player applied-delta tracking (zero stat drift on login/register/expiry/logout).
  - **DB (`Synaptix_DB_ModItemCollection{,_Rollback}.sql`):** `Slots`, `Completed`, `Audit` tables + `tbl_base` hard/soft delete triggers + SPs via `SubmitAsyncDbTask`.
  - **Lua (`Mod_ItemCollection.lua`):** `Scope ("account_race" | "character")`, `GlobalStatScale`, per-effect enable/scale/cap, `RequireExactUpgrade`, `AllowHigherUpgrade`, `EnablePeriodExpiry`, `AllowInactiveRows`, `AllowMismatch0002500`, `EnableNpcButton`, GM `%collection status|reset|complete|reload`.
- **Client UI (`src/client/ui/ItemCollectionWindow.{h,cpp}`):**
  - Ether of Heaven (`v1`, `EtherKit.h`, 100% `RenderBridgeImGuiDrawDataFast`-safe): `ImGuiListClipper` for 2,238+ rows, category/state tabs, live search + race/stat/upgrade filters, live bag-match scanner (`ADDR_BOARD_MANAGER 0x028A0128` → `GetBoard(0)` → `GetItem`, rejecting `VT_CSFITEM`), `GradeVisuals::GetGradeColor` tinting, item-consume confirmation modal, cumulative 36-stat panel, `tabular-nums` expiry timers, `Ctrl+J`, `/collection`, NPC Button `158`.

### 4.5 `AuctionHouse` (Dual `type = 2` — Wave 1B)
- **IDA-Verified Server RVAs (`ZoneServer_Regular_1_0_x64`):**
  - **Cross-Race (3 SQL Hooks):** `CRFWorldDatabase::Select_UnmannedTraderSearchGroupTotalRowCount (0x402D00)`, `Select_UnmannedTraderSearchPageInfo (0x403040)`, `Select_UnmannedTraderSellInfo (0x4019A0)` omit `s.race = %u` when `CrossRace=true` while preserving `tbl_utsellinfo.race` for audit/rollback. `CUnmannedTraderGroupItemInfoTable` version cache (`0x2C20E0`/`0x2CB7E0`) is already race-agnostic.
  - **Currency & Zero-Tax:** Default `Currency = "gold"` (`GetGold 0xF720`, `AddGold 0x2D370`, `SubGold 0x2D4B0`, `CanAddMoneyForMaxLimGold 0x19C20`, `SendMsg_AlterMoneyInform 0xA2A00`), plus `"racial"` (`Dalant`) and config-gated `"cash"` (`BillingDSN` → `RF_BILLING.tbl_UserStatus`, fail-closed with startup warning if unconfigured; AuthServer PG vs MSSQL `RF_BILLING` split-brain caveat documented). `ZeroTax=true` hooks `calcTaxRate (0x24AAB0)` / `SubCompleteBuyProcBuy (0x2C6420)` + `[30,24]`/`[30,39]` tax informs to `0%`.
  - **Anti-Dupe & Rollback:** Native `CUnmannedTraderRequestLimiter` + per-`dwRegistSerial` in-flight lock + `ItemLock` defensive check + authoritative DB price verification (`UpdateBuy 0x2B0CB0`). Order: validate lock/slot/balance → deduct buyer → `Emb_AddStorage` (refund + `UpdateBuyRollBack` DQS 66 on failure) → credit online seller (within `CanAddMoneyForMaxLim*`) OR persist to `tbl_Synaptix_DB_ModAuctionHouse_PendingPay` (`UNIQUE (RegistSerial, Currency)`, `UPDLOCK, READPAST` atomic claim on login via `SubmitAsyncDbTask`).
- **Client Hooks (`RF_Online_415.bin`):**
  - Caller-scoped `sub_748C90` currency label override + string `0x78F`.
  - `sub_4BE440` (balance check) + `sub_41A6B0` (money-sync interceptor so AH S2C `[30,26/28/31]` never overwrites Dalant in Gold/Cash modes).
  - Clean `bUseNpcLink` reset on close/hide.
  - Triggers: `NpcButtonHook` ID `157`, `Ctrl+H` (gated on `gameState==20`, no edit focus, no trade/shop open, no AH in-flight), `/ah` via shared `0x00438CE0` hook.
- **Protocol:** TCP `1500/1501` read-only config + native `[85,19]` (`ConfigAndBalanceSync`, `RequestOpenPortable`, `PendingPayClaimedNotice`).

### 4.6 `PartySizeExpansion` (Dual `type = 2` — Wave 1B)
- **IDA-Verified Server Architecture (`ZoneServer_Regular_1_0_x64`, `/Od` non-optimized build → zero inlined `[8]` loops):**
  - `CPartyPlayer` (`sizeof = 0x80`, `g_PartyPlayer[2532]` at `RVA 0xEA4170`, `m_pPartyMember[8]` at `+0x28..+0x67` with zero slack).
  - **Contiguous Sidecar:** `CPartyPlayer* s_MemberSlots[2532][13]` (null-terminated, mirroring `[0..7]` into native `m_pPartyMember[0..7]`) + `GetPtrPartyMember (0x1CB70)` detour → automatically enables all 8 native `SendData_PartyMember*` S2C senders and Type-A callers with zero extra hooks.
  - **Targeted Hooks/Patches (~42 sites):** 11 `CPartyPlayer` core methods + 10 `wa_*`/joiner/loot-inform detours (incl. `SendMsg_PartyJoinJoinerResult 0xA0750` with 11-slot stack struct) + 2 `KillMonsterExpNotify` spill hooks + 10 byte-guarded `cmp ..., 8 -> 12` patches (`IsTakeRight 0x10EEF0`, `pc_ChatPartyRequest 0x615A0`, HSK quest, DarkHole, group target/ping, GM recall) + `_GetPartyMemberInCircle (0x35FE0)` strictly honoring `nMax` (crash-safe!) + 10 caller detours with `CPlayer* pMember[12]` stack arrays and `s_fExpDivUnderParty_Kill` clamped at index `7` (`CalcExp 0x322D0` exposed as wiring snippet for `Hooks.cpp` rather than duplicate MinHook).
  - **Client Capability Gate (`[85,20]`):** `C2S_ClientCapHello (1)` ensures unpatched clients are never sent >8 members; TCP `1600/1601` pushes configured `maxPartySize` (`8..12`).
- **IDA-Verified Client Architecture (`RF_Online_415.bin`):**
  - External `CGUIPartyMemberInfo[11]` + `uint8_t[11]` sidecar + 17 `CGUIPartyWindow` detours + 3 byte-guarded patches (`0x4A1441`, `0x4CFBF7`, `0x6B8EC0/6B8EE0`).
  - Exclusive update to `CGUIPartyWindow` Ether chrome skin (`src/client/{addresses,ui,mods}/windows/CGUIPartyWindow.*`, lifting `MaxMembers` `7 -> 11`, `extraGauges[33]`, `memberBoards[11]`).
  - Native `[16,7]` unpacker (`sub_55FF80`, 255B max = `2 + 11*23`) and Radar (`g_radarMarkerMemo[4096]`) work natively without changes.

### 4.7 `AutoReconnect` (Dual `type = 2`, Shipped Disabled — Wave 1B)
- **Transport Architecture:** Retained-native-loopback sockets + in-process Schannel/SSPI TLS 1.2+ bridge (`Secur32.lib`, `Crypt32.lib`, `Bcrypt.lib`, `ws2_32.lib`; default TLS port `27880` → native `127.0.0.1:27780`). Dedicated 32-byte framed envelope (`magic = 0x52435441` `"ATCR"`, v1, kinds `1..24`). Completely isolated from `ModSyncServer (10005)` / `CTR-009` and `SynaptixAuthServer` (direct redirect `[21,8]`).
- **Shared Core (`src/shared/protocol/AutoReconnectProtocol.h`, `src/shared/net/AutoReconnect.{h,cpp}`):**
  - Explicit `ObjectFileName=$(IntDir)AutoReconnectTransport.obj` in both `.vcxproj`s to avoid collision with `mods/AutoReconnect.cpp`.
  - Streaming `RecordAssembler` + `EnvelopeParser`, bounded `Journal` / `Receiver` (S2C `8 MiB`, C2S `1 MiB`, hard `16 MiB`, server aggregate `256 MiB`, `100` global / `4` per-IP provisional handshakes), persistent single-record `InnerWriter` surviving outer reconnect, `Episode` state machine (30s monotonic fixed deadline, CAS epoch ownership, single-use challenge nonce, constant-time compare, `Applied → Ready → ReadyAck → Open → OpenAck → Commit` fence barrier, terminal secret zeroization).
- **Critical ZoneEngine Conflict Resolved:**
  - Because `ZoneEngine.cpp` hooks `OnLoop (0x3C98D0)`, `_PopRecvMsg (0x3CA2A0)`, and bypasses `AddPushPos (0x3CD920)` via Rust AES-NI (`ringbuf.rs`), `AutoReconnect` uses clean observer callbacks inside `ZoneEngine.cpp` (zero behavior change when disabled) and reads authoritative S2C produced bytes directly from `_NET_BUFFER` `(m_dwPushRot * m_dwMaxSize + m_dwPushPnt)` under `m_csPush`.
  - `Network.cpp` handles loopback tuple lookup / IPv4 translation; `RightClickBuff.cpp` gets a non-consuming `[1,6]`/`[3,41]` observer; `DTradeInit (0x2AEF0)` cancels open trades on loss and post-drain.
- **Client Hooks & Visual Overlay:**
  - 7 verified client VAs (`0x8953C0`, `0x894A90`, `0x897B40`, `0x54CBB0`, `0x54DD90`, `0x54EDA0`, `0x553850`) + `Winsock.cpp` loopback bridge + `Input.cpp` (`WM_CANCELMODE`, keeping HUD/ImGui/OS close responsive).
  - **Overlay Decision:** 100% procedural **Ether of Heaven "Severed Signal"** via `ImDrawList` + `EtherKit.h` inside `ModRegistry::RenderAll` (zero custom D3D9 offscreen RT, zero `UserCallback`, zero WIC/PNG dependencies, `<0.2ms` GPU cost, 8 states, tabular countdown, `Exit Game` button with Enter/Space/Esc, Reduced Motion).
  - **Security:** Production uses Windows cert store thumbprint + `SCH_CRED_MANUAL_CRED_VALIDATION` + exact SHA-256 DER SPKI pin (fail-closed, zero plaintext fallback). Ephemeral `CertCreateSelfSignCertificate` in-memory store used for automated `AutoReconnectTests` and explicit SPKI-pinned dev mode only. Zero `.join()` under `DLL_PROCESS_DETACH`; never log tokens.

---

## 5. Verification Matrix (Wave 3 Gate)

Every item below MUST pass before closing Wave 3:

| Gate | Command / Target | Pass Criteria |
|---|---|---|
| **Rust Engine** | `cargo test` + `cargo build --release --target x86_64-pc-windows-msvc` | 0 failures, `synaptix_engine.lib` staged (ABI v1 unchanged) |
| **Solution Builds** | `SynaptixGuard\build.bat -Configuration Release -Platform x64`, `... -Platform x86`, plus `Debug` x64 & x86 | 0 errors across `Synaptix_Core`, `SynaptixBoot`, `Synaptix_Client` |
| **ClientTests (Win32)** | `msbuild tests\ui\ClientTests.vcxproj /p:Configuration=Release /p:Platform=Win32` → `ClientTests.exe tests\ui\vectors.tsv .` | Exit 0 (includes existing + new `NpcButtonHook`, `BuffExtension`, `NpcBuffer`, `ItemCollection`, `AuctionHouse`, `PartySizeExpansion` unit tests) |
| **ServerTests (x64)** | `msbuild tests\ui\ServerTests.vcxproj /p:Configuration=Release /p:Platform=x64` → `ServerTests.exe tests\ui\vectors.tsv .` (with `lua51.dll` on `PATH`) | Exit 0 (entitlements, `kKnownClientMods`, packet bounds, pure server logic) |
| **Renderer Tests (Win32)** | `D3D9BridgeTests.vcxproj` & `D3D11PrototypeTests.vcxproj` | Exit 0 (`RenderBridgeImGuiDrawDataFast` invariants preserved) |
| **AutoReconnectTests** | `tests\autoreconnect\AutoReconnectTests.vcxproj` (Win32 **and** x64) | Exit 0 (13 ported replay/fence/epoch tests + real SChannel loopback + SPKI pin rejection + fragmentation + partial writes) |
| **Catalog Determinism** | `python -B SynaptixGuard\Tools\build_item_collection_catalog.py` (run twice) | Byte-identical `ItemCollection.bin` in server & client `Data/`, 2,238 active entries, 0 missing |
| **Repository Hygiene** | `powershell -NoProfile -File SynaptixGuard\Tools\Test-Repository.ps1` | All 6 gates PASS (0 `../` includes, `Test-Naming.ps1` PASS, 0 dirty artifacts in `src/`, build PASS, `dumpbin /exports` PASS, unit tests PASS) |
| **Vendor Sync** | `python -B ...check_vendor_sync.py` (if applicable to shared protocol/headers) | Clean / zero drift |
| **Adversarial & Static Security QA** | Audit every `OnClientPacket` length check, `ItemLock` guard, `IsModAllowed` gate, SQL `UPDLOCK`/`UNIQUE`, `DLL_PROCESS_DETACH` non-blocking shutdown, and `git diff` of the 11 preserved files | Zero regressions, zero unguarded packet reads, zero secrets committed |

### Owner Live-Runtime Smoke Checklist (Post-Wave 3)
1. **NpcButtonHook + NpcBuffer (156) + AuctionHouse (157) + ItemCollection (158):** Verify all 3 custom buttons open their windows and vanilla buttons `1..155` remain intact.
2. **BuffExtension:** Apply 9–16 buffs, verify client queue displays 9–16 without OOB, right-click cancel a shadow slot (`>= 8`), relog and confirm DB persistence, die and confirm cleanup.
3. **ItemCollection:** Register an item via `Ctrl+J` / `/collection`, verify 1-unit consume, `ItemLock` refusal on locked items, stat delta applied immediately and persisted across relog, and `reward_type=1` bag-full protection.
4. **AuctionHouse:** List/buy cross-race in `gold` mode with `ZeroTax=true`, verify Dalant is untouched, test offline seller pending-pay claim on login, verify `Ctrl+H` / `/ah` gating.
5. **PartySizeExpansion:** Form 9–12 member party, verify party chat, shared loot pickup (`IsTakeRight`), EXP share, `CGUIPartyWindow` Ether chrome 11-slot rendering, and unpatched-client cap at 8.
6. **AutoReconnect (Staging w/ `SYNAPTIX_AUTORECONNECT_TEST` + TLS cert):** Trigger `Ctrl+Shift+F11` mid-combat/trade, confirm `DTradeInit` cancel, Ether "Severed Signal" overlay, seamless restore-to-Commit, and SPKI pin mismatch fail-closed.
