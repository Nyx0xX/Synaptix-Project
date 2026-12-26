---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-17
source_paths:
  - SynaptixGuard/src/client/app/DllMain.cpp
  - SynaptixGuard/src/client/hooks
  - SynaptixGuard/src/client/nativefix
  - SynaptixGuard/src/client/addresses
---

# Client `DllMain`, Hooks, NativeFixes, and RVAs

## `DllMain` & Loader-Lock Discipline (`client/app/DllMain.cpp`)

- Under `DLL_PROCESS_ATTACH`: never call `LoadLibrary`; run `EnableDpiAwareness` → `CaptureMainThreadId` → `DisableThreadLibraryCalls` → `CreateThread(InitSynaptixClient)`.
- Under `DLL_PROCESS_DETACH`: **never join threads** (`RunCleanShutdown(true)` runs earlier in `hkExitProcess` via `s_shutdownStarted` CAS).
- Init sequence in `InitSynaptixClient`: `InitOsRuntime` → `WindowWatchdog` + `SynaptixCrashHandler` → `MH_Initialize` → `GetCommandLineW`/`ExitProcess` hooks → `NativeFont::InstallEarly` → `ItemFormat455Bridge::InstallEarly` → `Hooks::D3D::Init` → `ModRegistry::Register` (25 mods) → `Core::Network::Start` → `ModRegistry::InitAll` → `CooldownTimer::Init` → `Hooks::{Input,Winsock}::Init` → `NativeFix::{CloakTooltipType,HTTP,PatternListUncap,WarRenderOptimizer}::Init`.

## Hooks, NativeFixes & RVA Map

- `src/client/hooks/` (`D3D`, `DisplayConfigCodec.h`, `Grade`, `Input`, `NativeRectGateway.h`, `UI`, `Winsock`): MinHook detours dispatch to listeners; keep gameplay logic out of hooks. `Hooks::Winsock::Init()` hooks `recv`/`WSARecv` (with `t_BridgeBypassDepth` and `MSG_PEEK` guards) so `ProcessBuffer()` intercepts and strips incoming 8-byte `0xFFF8` ping/pong frames (`[0x08, 0x00, 0xF8, 0xFF, tick_ms: u32_le]`) into `Mods::Ping::OnPong(DWORD)`; `Mods::Ping` tracks `s_HasPong` atomically so `0 ms` RTT renders as `0 ms` instead of `-- ms` (verified live `0ms–15ms`).
- `src/client/nativefix/`: `CloakTooltipType`, `HTTP`, `PatternListUncap`, `WarRenderOptimizer` (+ its helpers `RfsAsyncCache.h`, `SynaptixThreadPool`, `WarFrameGovernor.h`); `FontStateBlock.h` auto-enables on D3D11 (needs `EngineReference.{capture,fontfix}` otherwise); `RefractionSurfaceLeak.h` is invoked from `FrontendDevice9::StretchRect`.
- **x86 RVAs & address traps (`CTR-018`):** `src/client/addresses/` (13 top-level headers + 25 `windows/CGUI*.h`), plus inline RVAs in `WarRenderOptimizer.cpp`, `FontStateBlock.h`, `RefractionSurfaceLeak.h`, and `hooks/D3D.cpp` (never reference nonexistent `addresses/Offsets.h`). Note `73` `#define RVA_*` macros actually hold **preferred VAs** (`ImageBase 0x00400000`), `OreWindow` is active on `CRemainOreInformBoard` (idx `49`), and `UI.h`/`Window.h` contain verified misidentifications (`CTR-018`).
- **Native heap & live hazards (`CTR-016`):** `RF_Online_415.bin` uses static `LIBCMT 8.0` (`_crtheap` `0x028E4BBC`) and `Dmalloc`/`Dfree` (`+4B` prefix) — never mix `SynaptixGuard` CRT `new`/`free` with native allocations. Track `CTR-016` for `D3DCREATE_MULTITHREADED` (`0x008D8292`) vs `D3D11_CREATE_DEVICE_SINGLETHREADED`, `WindowWatchdog` vs `sub_894E20` `Sleep(3000)` shutdown race, `0x0044FEE0` 8-bit args (`MountSystem.cpp:2231,2242`), and 3 hook collisions (`0x005E6AB0`, `0x009122A0`, `0x00ABAB94`).
