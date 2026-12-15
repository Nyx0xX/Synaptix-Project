---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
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

- `src/client/hooks/` (`D3D`, `DisplayConfigCodec.h`, `Grade`, `Input`, `NativeRectGateway.h`, `UI`, `Winsock`): MinHook detours dispatch to listeners; keep gameplay logic out of hooks.
- `src/client/nativefix/`: `CloakTooltipType`, `HTTP`, `PatternListUncap`, `WarRenderOptimizer` (+ its helpers `RfsAsyncCache.h`, `SynaptixThreadPool`, `WarFrameGovernor.h`); `FontStateBlock.h` auto-enables on D3D11 (needs `EngineReference.{capture,fontfix}` otherwise); `RefractionSurfaceLeak.h` is invoked from `FrontendDevice9::StretchRect`.
- **x86 RVAs:** `src/client/addresses/` (13 top-level headers + 25 `windows/CGUI*.h`), plus inline RVAs in `WarRenderOptimizer.cpp`, `FontStateBlock.h`, `RefractionSurfaceLeak.h`, and `hooks/D3D.cpp`. (Never reference nonexistent `addresses/Offsets.h`.)
