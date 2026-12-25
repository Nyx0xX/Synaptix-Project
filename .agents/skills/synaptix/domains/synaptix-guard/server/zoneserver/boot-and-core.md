---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixGuard/src/boot/BootMain.cpp
  - SynaptixGuard/src/server/app/DllMain.cpp
  - SynaptixGuard/src/server/addresses/RVA.h
  - SynaptixGuard/src/server/core/Core.cpp
  - SynaptixGuard/src/server/core/LicenseManager.cpp
  - SynaptixGuard/src/server/mods/AuctionHouse.cpp
  - SynaptixGuard/src/server/mods/NpcBuffer.cpp
  - SynaptixGuard/src/server/mods/ItemCollection.cpp
---

# ZoneServer Boot, Core, Mods, and Loader-Lock Hazards

## Components (`src/boot/`, `src/server/`)

- `SynaptixBoot.dll` (`BootMain.cpp`): exports `Synaptix_Wakeup` (IAT anchor), loops `Sleep(60000)` if `IsDebuggerPresent()` (**NO-GO under debugger**), and calls `LoadLibraryExA` in `DLL_PROCESS_ATTACH`.
- `Synaptix-core.dll`: links `winhttp.lib` (`WINHTTP.dll`) for localhost/LAN `SynaptixAuthServer` Cash Wallet REST integration ([../../../../contracts/guard-auth/cash-wallet-rest.md](../../../../contracts/guard-auth/cash-wallet-rest.md)); contains `app/DllMain.cpp`, `addresses/RVA.h`, `core/*` (`LicenseManager`), `res/*`, `hooks/{Hooks,Patches}`, `nativefix/{DQSPerformance,LogBypass,MapCollisionLimit,MapLimit,SkillTableLimit,ZoneEngine,ZoneEngineABI.h}`.
- **`src/server/mods/` (`38` files = `19` pairs):** `AuctionHouse`, `AutoLoot`, `AutoReconnect`, `BuffExtension` (replaced retired `ContEffect`: expands help buffs `8 → 16` with shadow slots `8..15` + DB persistence), `ClassEvolution`, `DiscordRPC`, `ItemCollection`, `ItemLock`, `MasterSkillForce`, `MaxStackSize`, `MoneyLimit`, `MountItem455Bridge`, `MountSystem`, `NpcBuffer`, `PartySizeExpansion`, `RightClickBuff`, `StatUncap`, `UpgradeRateAndProtection`, `WarSimulationBots`.

## Critical Server NO-GOs & Verified ZoneServer Pitfalls

- **Post-`DllMain` licensing & safe teardown (`LicenseManager.cpp`, `Core.cpp:589-626`, `DllMain.cpp:430-435`):** `LicenseManager` verifies strictly inside `SynaptixCore::Start()` (via `hkCMainThread_Init`, NEVER inside `DllMain`) with detached 6h refresh, gating hooks/mods fail-closed. Never hold a worker mutex or `.join()` in `LicenseManager::Shutdown()` under `DLL_PROCESS_DETACH`.
- **`DLL_PROCESS_DETACH` loader-lock hazard:** `Synaptix-core.dll` boots synchronously in `DLL_PROCESS_ATTACH` (`WindowWatchdog` terminates if GUI absent 5s) and joins threads in `ZoneEngine::Shutdown()`, `SynaptixLogger::Shutdown()`, and `AsyncDbLifecycleGuard` (`Core.cpp`).
- **RVA traps (`RVA.h`):** **NEVER** call `RVA::LoadSendMsg` (`0x3CA0B0`, inside `RecvThread`) — use `LoadSendMsg_Raw` (`0x3CACB0`) or `LoadSendMsg_Wrapper` (`0x3CB2E0`). `RVA::SendMsg_DelEffect` (`RVA.h:387`) is **`0x0A4540`** (corrected from `0xA44B0`).
- **Verified native ZoneServer struct/API pitfalls:**
  1. `CPlayerDB::GetRaceCode` (`RVA 0x00F650`) **already returns race group `0=Bellato, 1=Cora, 2=Accretia`** — NEVER divide by 2 (`NpcBuffer.cpp:219`).
  2. `CStorageList::m_nUsedNum` is the **occupied item count**, NOT slot capacity (`m_nListNum = 100`), and visual `(bag * 20 + slot)` is not guaranteed to match server storage index — always resolve bag items by `m_wSerial` across `0..min(100, max(m_nListNum, m_nUsedNum))-1` (`ItemCollection.cpp:1058-1151`).
  3. `RightClickBuff::HandleCancelRequest` (`RightClickBuff.cpp:171-295`) MUST use 2-pass matching (Pass 1 exact across native `0..7` + `BuffExtension` shadow `8..15`; Pass 2 fuzzy fallback) so loose native rules never hijack shadow buff #9+ removals.
  4. Online `CPlayer*` account serial lives at `*(CUserDB**)(pPlayer + 0x790)` → `*(uint32_t*)(pUserDB + 0x58)` (`ItemCollection.cpp:55-62`, `AuctionHouse.cpp:90-91`).
- **ODBC & 4.55 mount allocator:** Use dedicated ODBC connections / `Core.cpp` async worker (never borrow `m_pWorldDB->m_hDbc` or hold mutexes across ODBC). `MountItem455Bridge.cpp` allocates table-7 rows via `kRvaZoneNewArray` (`0x4208A0`) / `kRvaZoneDeleteArray` (`0x420BD6`).
