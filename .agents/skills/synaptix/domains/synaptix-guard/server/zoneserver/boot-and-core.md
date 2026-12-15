---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/boot/BootMain.cpp
  - SynaptixGuard/src/server/app/DllMain.cpp
  - SynaptixGuard/src/server/addresses/RVA.h
  - SynaptixGuard/src/server/core/Core.cpp
---

# ZoneServer Boot, Core, Mods, and Loader-Lock Hazards

## Components (`src/boot/`, `src/server/`)

- `SynaptixBoot.dll` (`BootMain.cpp`): exports `Synaptix_Wakeup` (IAT anchor), loops `Sleep(60000)` if `IsDebuggerPresent()` (**NO-GO under debugger**), and calls `LoadLibraryExA` in `DLL_PROCESS_ATTACH`.
- `Synaptix-core.dll`: `app/DllMain.cpp`, `addresses/RVA.h`, `core/*`, `res/*`, `hooks/{Hooks,Patches}`, `nativefix/{DQSPerformance,LogBypass,MapCollisionLimit,MapLimit,SkillTableLimit,ZoneEngine,ZoneEngineABI.h}`.
- **`src/server/mods/` (28 files = 14 pairs):** `AutoLoot`, `ClassEvolution`, `ContEffect`, `DiscordRPC`, `ItemLock`, `MasterSkillForce`, `MaxStackSize`, `MoneyLimit`, `MountItem455Bridge`, `MountSystem`, `RightClickBuff`, `StatUncap`, `UpgradeRateAndProtection`, `WarSimulationBots`.

## Critical Server NO-GOs

- **`DLL_PROCESS_DETACH` loader-lock deadlock hazard:** `Synaptix-core.dll` boots synchronously in `DLL_PROCESS_ATTACH` (`WindowWatchdog` terminates if GUI absent 5s) and has `.join()` calls during detach across `ZoneEngine::Shutdown()`, `SynaptixLogger::Shutdown()`, and `AsyncDbLifecycleGuard` (`Core.cpp`) — contrast `ModSyncServer::Stop()`, which detaches safely.
- **Send-message RVA trap (`RVA.h`):** **NEVER** call `RVA::LoadSendMsg` (`0x3CA0B0`, inside `RecvThread`). Use `LoadSendMsg_Raw` (`0x3CACB0`) or `LoadSendMsg_Wrapper` (`0x3CB2E0`).
- **ODBC isolation:** Server mods MUST use dedicated ODBC connections / `Core.cpp` async worker — never borrow `m_pWorldDB->m_hDbc` and never hold mutexes across ODBC calls (`ItemLock.cpp`).
- **4.55 mount bridge allocator:** `MountItem455Bridge.cpp` MUST allocate appended table-7 rows via `kRvaZoneNewArray` (`0x4208A0`) / `kRvaZoneDeleteArray` (`0x420BD6`).
