---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/hooks/D3D.cpp
  - SynaptixGuard/src/client/diagnostics
  - SynaptixGuard/src/client/renderer/FrontendDevice9.cpp
---

# Client Runtime Flags, Configs, and Diagnostics

## Marker Files (`<exe_dir>\Synaptix\`) & Env Overrides

- `EngineReference.d3d11` (`SYNAPTIX_D3D11=1`) — enables D3D11 backend (verified `0 B` present `2026-12-16`).
- `EngineReference.nodxvk` (`SYNAPTIX_NODXVK=1`) — disables embedded DXVK `RenderEngine.dat` fallback.
- `EngineReference.capture` — activates `EngineReferenceProbe.h` (writes `Synaptix\EngineReference-runtime-<pid>-<tick>.log`, 4096-line cap) and `ResetEvidence.h` (checks PE32 DXVK `Reset` at `base+0x2F9D0` + 3 byte patterns).
- `EngineReference.backendlog` — sets `DXVK_LOG_LEVEL=warn` + `DXVK_LOG_PATH`.
- `EngineReference.fontfix` — enables `FontStateBlock.h` on non-D3D11 (requires `EngineReference.capture` too; auto-enabled on D3D11).
- `PostProcess.on` — CWD-relative post-processing toggle (unmanaged by Launcher; verified absent `2026-12-16`).

## Config Files Read by `Synaptix.dll`

- `Synaptix\Config\Renderer.dat` (DPAPI `SRC1`/`SRC2` 21B header + JSON, user-bound — never copy across accounts/hosts), `Synaptix\Config\Renderer.lua` (`Resizable`), `R3Engine.ini`, and `Synaptix\{war_multicore,view_range_dots,upgrade_skip_anim}.cfg`.
- **Dead Launcher writes (0 Guard readers):** `SynaptixGraphics.ini` and `Synaptix\EngineReference.resize`. See [../../../../contracts/guard-launcher/runtime-handoff.md](../../../../contracts/guard-launcher/runtime-handoff.md).

## Diagnostic Hotkeys

- **F9** (`WarRenderOptimizer.cpp`): appends 60-frame average to `RFO_AoP_415/Client/Synaptix_WarProfile.log`.
- **F10** (`FrontendDevice9.cpp`): 1-frame 3D draw dump to `Synaptix_DrawDump.log`.
- **F6** (`hooks/D3D.cpp`): diagnostic trigger (opcode `0xFFF9`).
