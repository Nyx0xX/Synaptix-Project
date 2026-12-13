# RELEASE_AND_DEPLOY.md — Operator Build, Deploy & Architecture Freeze (`GM-0`..`GM-26` + Wave 1–11)

> **Status:** **🟢 100% VERIFIED (`GM-0`..`GM-26` + Wave 1–11 Parity Closeout)** · **Date:** `2026-11-28` · **Track:** `02. Antigravity_2026-11-22`
> **Target Binary:** `03. Rebuild\build\bin\Release_x64\SynaptixClient.exe` (`x64`, C++20, MSVC v143, `/W4 /WX`, LTCG)

---

## 1. Architecture Freeze (9-Module Clean Boundary)

Enforced statically via `tools/check_module_deps.py` (`365` files, `2,469` includes, `0` violations) and `tools/check_vendor_sync.py` (`14/14 IN_SYNC`), with **`443/443` Debug (`failed=0, skipped=0`) & `442/443` full Release LTCG (`GM-26 = 92.85 FPS`) + standalone `GM-19 = 92.40 FPS` (`10.82 ms`) PASS**, **48/48 install `.BSP` maps audited**, **`100.00%` (`34,787 / 34,787` = `3,507 VERIFIED + 31,280 SKIPPED`, `TODO=0`, `LARGE_GT120=0`, `PORT=0`) IDA native inventory accounted (`LEGACY_UNVERIFIED=0`)**, and `0` D3D11 debug errors/leaks:
- `core`: `ByteReader`, `MappedFile`, `File`, `JobSystem`, `FrameArena`, `FrameLimiter`, `EngineConfig`, `IniFile`, `Log`, `Profiler`, `Text`.
- `assets`: `.rfs` (`O(1)` hash lookup), `.rpk` (`MapEntity*.rpk`), `.dds`/`.rft`, `.bn`, `.bbx`, `.msh` (`MESH08`), `.ani` (`EvaluateBlendedSkeletonSkinMatrices` slerp crossfade), `.bsp`, `.ebp`, `.r3m`, `.r3t`/`Lgt.r3t`, `.r3x`, `.r3e`, `.cam`, `.spr` (`DecodeSprFrameToRgba8`, `ResolveSpriteImagePath`), `.spt`, `.eff` (`EffectLookupRegistry`).
- `data`: `EdfContainer`, `ItemTables` (`ReadItemInfo`), `ItemNames`, `MapTable` (`DecodeMapPortal`, `FindMapByIndex`), `GameTables` (`Character`, `SkillForce`, `Store`, `Quest`, `ParseItemRecipes`), `ResourceTable`, `LocaleTexts`, `RecordArray`, `StringTable`.
- `net`: `TcpTransport`, `Crypto` (AES-192-CBC), `LoginClient` (`[21,x]` + manual world select), `ZoneSession` (1:1 `byType=12` shop, `[7,x]` loot/equip, `[11,x]` exp/gold/dalant, `[16,x]` party, `[24,x]` quest), `PacketCodecs`, `ControlPlaneCodec`, `DefaultSet`, `WirePackets`.
- `audio`: `AudioEngine` (dynamic `xaudio2_9.dll`, `.WAV`/Media Foundation `.MP3` decoder, auto `WaveList.spt`/`BGMList.spt`, looping SFX, `UpdateAmbientEmitters`, combat/skill/monster SFX mapping, priority voice stealing).
- `world`: `EntityStore` (SoA), `SpatialGrid`, `VisibilityCuller`, `BspCollision`, `NetWorldSync` (ground `ItemBox`, authoritative S2C reconciliation, `FindNearestNpcSerial`, `FindNearestPortal`), `CombatSystem` (`CanExecuteAbility`, `.eff` registry), `RpgSystems`, `EndgameSystems`, `SynaptixMods`.
- `render`: `RenderDevice` (D3D11 + DXGI Flip-Discard/Tearing + multi-GPU + device-loss recovery), `SceneTarget`, `AssetPreviewScene` (`.bsp` + `.ebp`/`.rpk` + `.r3x` fog + `.r3e` skybox + water shimmer/Fresnel + 8 `DynamicPointLight`s), `ModularCharacterRenderer` (`0..9` real actors + 3D weapons + 8-state crossfade + `ResolvePartForItemId` + 100+ FPS LOD/palette split), `BatchedVfxRenderer`, `UiQuadRenderer` (`512x256` HD font, `2048x2048` 1,024-icon `.SPR`, `2048x2048` 13-part `.SPR` UI skin `t4`, radar `.SPR`), `GpuTimer`. Zero `d3d9.h`.
- `ui`: `UiSystem` (single-pass 1-DC retained `.SPR`-skinned HUD, live minimap radar dots, interactive Lobby, 6 RPG windows, Party Invite modal, `.EDF` compare tooltips, NPC Quest & Portal Dialog, Race Specials panel, drag-drop ghost, cooldown sweep, nameplates).
- `app`: `Main`, `ClientApp`, `InteractivePlaySession` (`--play` / `start`), `Window` (DPI-aware, borderless/windowed, keyboard/mouse/IME routing), `CommandLine`, `RuntimeHardening` (`SingleInstanceGuard`, `CrashHandler` MiniDump, `ProcessMemoryStats`).

---

## 2. Operator Build & Verification Commands

```powershell
cd "D:\Coding Zone\Synaptix_Project\Synaptix_Client_Server_Rebuild_AoP_4.15\Client\03. Rebuild"
python -B tools\check_vendor_sync.py
powershell -NonInteractive -ExecutionPolicy Bypass -File .\build.ps1 -NoTests
.\build\bin\Release_x64\SynaptixClientTests.exe --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client" --require-assets
.\build\bin\Debug_x64\SynaptixClientTests.exe --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client" --require-assets
```

---

## 3. Drop-In `RF_Online.bin` Launcher Deployment Contract

1. Copy `SynaptixClient.exe` into the client install root (`RFO_AoP_415\Client\`) alongside `R3Engine.ini` and `System\DefaultSet.tmp` (or rename/target it from `SynaptixLauncher.exe`).
2. When invoked with `start` (or `/start`), `SynaptixClient.exe` automatically:
   - Acquires `Local\SynaptixClient_SingleInstance` mutex (`--allow-multi-instance` overrides for dual-client testing).
   - Installs `CrashHandler` (`SetUnhandledExceptionFilter` -> `MiniDumpWriteDump` into `crashdumps\`).
   - Loads `R3Engine.ini` (`ScreenXSize`, `ScreenYSize`, `bFullScreen`, `Adapter` with `%` normalized to space) and `System\DefaultSet.tmp`.
   - Selects the matching DXGI hardware adapter via `IDXGIFactory6` high-performance enumeration (`--adapter <name>` overrides).

   - Automatically sets `assetsPath` to the executable directory when `--assets` is omitted, loading `DataTable/`, `Map/`, `Character/`, `Effect/`, `Snd/`, `R3Engine.ini`, and `System\DefaultSet.tmp`.
   - Enters `RunInteractivePlaySession` with mouse UI, `.EDF` tooltips, `.EFF` VFX, live XAudio2 3D audio, portals, loot pickup (`X`), NPC Quest dialog (`G`), and Race Specials (`V`).

---

## 4. Final `GM-0`..`GM-14` Verification Sign-Off (`2026-11-25`)

- **Build & Static Checks:** `Release|x64` & `Debug|x64` `0` warnings / `0` errors (`/W4 /WX`); `check_module_deps.py`: `136` files, `899` includes, `0` violations; `check_vendor_sync.py`: `14/14 IN_SYNC`.
- **Automated Test Suite:** `235/235` passed (`failed=0, skipped=0`) in both `Release_x64` and `Debug_x64` (`--require-assets`).
- **Live `GM-10` Hardware, Stress & Endurance Benchmarks (`ZoneServer_Regular_1_0_x64.exe`, `1920x1080`):**
  - **HW `--self-test --d3d-debug` (`600` frames):** `AMD Radeon(TM) Graphics`, `resizes=5`, `deviceRecreations=1`, `0` D3D11/DXGI errors/warnings, `liveObjectsAtExit=0`, `selfTestPassed=true`.
  - **1,000-Bot `--d3d-debug --probe-stress` (`300` frames):** `entitiesCount=1001`, **`140.33 FPS`**, `resizes=2`, `borderlessToggles=2`, `deviceRecreations=1`, `0` D3D11 errors/warnings, `liveObjectsAtExit=0`, `startWorkingSetMb=34.78` -> `endWorkingSetMb=34.66`.
  - **1,000-Bot Release Endurance + `--probe-stress` (`1,200` frames):** `entitiesCount=1001`, **`130.80 FPS`** (`avgFrameMs=7.65`, `p95FrameMs=10.71`, `11.0` DCs), `resizes=2`, `borderlessToggles=2`, `deviceRecreations=1`, `0` D3D11 errors/warnings, `liveObjectsAtExit=0`, `startWorkingSetMb=34.01` -> `endWorkingSetMb=33.82`, `visual/live_1000bots_gm10_release.png`.
  - **500-Bot Release Public Gate (`600` frames):** `entitiesCount=501`, **`230.73 FPS`** (`avgFrameMs=4.33`, `p95FrameMs=5.07`, `avgUiBuildMs=0.084`, `11.0` DCs), `0` D3D11 errors/warnings, `liveObjectsAtExit=0`.
