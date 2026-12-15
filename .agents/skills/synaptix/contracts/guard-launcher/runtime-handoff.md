---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/hooks/D3D.cpp
  - SynaptixGuard/src/client/hooks/DisplayConfigCodec.h
  - SynaptixGuard/src/client/nativefix/FontStateBlock.h
  - SynaptixGuard/src/shared/renderer/D3D11Renderer.cpp
  - SynaptixLauncher/src-tauri/src/settings_source.rs
  - SynaptixLauncher/crates/synaptix-core/src/config/renderer_settings.rs
---

# Guard ↔ Launcher Runtime Config & Flag Handoff

## Writer ↔ Reader Parity Matrix (Verified Across Tracks 1 & 2; Drift Tracked Under `CTR-008`)

| Artifact (`<game_dir>\...`) | Launcher (`Track 2`) | `Synaptix.dll` (`Track 1`) | Status |
|---|---|---|---|
| `Synaptix\Config\Renderer.dat` (DPAPI `SRC2` 21B hdr + JSON) | Writes (`renderer_settings.rs`, 4K/borderless) | Reads (`DisplayConfigCodec.h`, `D3D.cpp`; user/host-bound) | `IN SYNC` |
| `R3Engine.ini` | Writes (`settings_source.rs` sync) | Reads (`D3D.cpp`) | `IN SYNC` |
| `Synaptix\EngineReference.d3d11` | Toggles (`mod_flags.rs`) | Reads (`D3D.cpp`) | `IN SYNC` |
| `Synaptix\{upgrade_skip_anim,view_range_dots,war_multicore}.cfg` | Writes (`mod_flags.rs`) | Reads | `IN SYNC` |
| `SynaptixGraphics.ini` | Writes (`settings_source.rs`) | **0 readers** | `DEAD WRITE` |
| `Synaptix\EngineReference.resize` | Toggles (`mod_flags.rs`) | **0 readers** (Guard reads `Renderer.lua` `Resizable`) | `DEAD WRITE` |
| `Synaptix\EngineReference.fontfix` | Toggles alone (`mod_flags.rs`) | Non-D3D11 also needs `EngineReference.capture` (`FontStateBlock.h`) | `ASYMMETRIC` |
| `Synaptix\PostProcess.on` | Unmanaged | Reads CWD-relative (`D3D11Renderer.cpp`) | `UNMANAGED` |
| `SynAPI_SetHost` (export) | Unused by Tauri Launcher | `ModSyncClient` hardcodes `127.0.0.1:10005` | `UNWIRED` |
