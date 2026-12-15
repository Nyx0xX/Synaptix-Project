---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/ARCHITECTURE.md
  - SynaptixGuard/Synaptix.sln
---

# SynaptixGuard Overview

C++17 / MSBuild + Rust (`synaptix_engine`) + LuaJIT extension, security, and D3D9-to-D3D11 renderer layer for RF Online AoP 4.15.

## Solution Targets (`SynaptixGuard/Synaptix.sln` — 3 C++ Projects + 1 Rust Staticlib)

| Project | Binary | Arch | Host / Role |
|---|---|---|---|
| `Synaptix_Client` | `Synaptix.dll` | Win32 (x86) | Injected into `RF_Online.bin`; D3D9→D3D11 bridge, optimizer, hooks, mods, ImGui |
| `SynaptixBoot` | `SynaptixBoot.dll` | x64 | Early bootstrapper (`Synaptix_Wakeup` IAT anchor) for `ZoneServer_Regular_1_0_x64.exe` |
| `Synaptix_Core` | `Synaptix-core.dll` | x64 | Server extension in `ZoneServer`; LuaJIT, hooks, mods, `ModSyncServer`, Rust FFI |

- **Rust staticlib:** `SynaptixGuard/rust/synaptix_engine/` (`x86_64-pc-windows-msvc`, linked into `Synaptix-core.dll`).
- **4 standalone test projects (outside `.sln`):** `tests/renderer/{D3D9BridgeTests,D3D11PrototypeTests}.vcxproj`, `tests/ui/{ClientTests,ServerTests}.vcxproj` (+ `tests/ui/test_radar_landmarks.py`).
- **Shared contracts:** `SynaptixGuard/src/shared/{protocol,renderer}/` (22 files: 8 `protocol/`, 14 `renderer/`).
- **Third-party deps:** Git submodules `argon2`, `asio`; vendored `nanodbc` (local patch), `imgui` (`1.92.6` WIP `19255`), `luajit`, `lua-modules`, `mimalloc`, `minhook`.
- **`RFO_AoP_415/Client/d3d9.dll` ownership:** **NOT owned by Track 1** (external `d3d9_proxy.dll`, `11,264 B`). Track 1's own DXVK fallback (`prebuilt/client/raw_d3d9.dll`) is embedded in `src/client/res/RenderEngine.dat` and memory-loaded when neither `EngineReference.d3d11` nor `EngineReference.nodxvk` is set (`hooks/D3D.cpp`).
