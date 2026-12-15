---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/nativefix/WarRenderOptimizer.h
  - SynaptixGuard/src/client/nativefix/WarRenderOptimizer.cpp
---

# 500-Bot 60 FPS Optimization Track

Active high-priority performance push for 500-bot Chip War on `RF_Online.bin` + `Synaptix.dll` (handled exclusively by the Track 1 dev chat).

## Verified Stage Progression (`Synaptix_WarProfile.log`, Snapshot `2026-12-16`)

| Stage | Commit | Frame Time | FPS | Key Counters |
|---|---|---|---|---|
| Baseline | — | `65.22 ms` | `15.3` | — |
| Stage F Rev3 | `6531616` | `26.46 ms` | `37.8` | `rendered=189.8`, `presentMs=0.24 ms` |
| Stage G Rev1–3 | `8f7dad9`..`8087fe0` | `30.47` / `33.15 ms` | — | intermediate DeepestLayer passes |
| Stage G Rev4 | `032aa5b` | `38.98 ms` | `25.7` | `rendered=189.8`, `rfFrameTotal=26.84 ms`, `presentMs=11.37 ms` spike, `boneKB=737` (`-24.8%`), `sbApply=1`, `instDraws=368/3779`, `glowQ=0.62 ms` (`push=0.51`, `clr=0.10`) |

## Benchmark Repro & Stage H Focus

- **Repro:** Spawn via GM `%bot spawn <0|1|2|all> <1..2532> [class]` (`System_Mod_WarSimulationBots.lua`, `WarSimulationBots.cpp`); run with `EngineReference.d3d11` + `war_multicore.cfg=1` (`1366x768`, `VSync=0`); press **F9** to append a 60-frame avg to `RFO_AoP_415/Client/Synaptix_WarProfile.log`. Synthetic bench lives in `D3D9BridgeTests.cpp`.
- **Stage H (pending):** Investigate the `presentMs` spike (`0.24 ms` → `11.37 ms`) in Stage G Rev4 and drive `rfFrameTotal` toward `< 16.67 ms`.
- Live deployed `Synaptix.dll` hash: [../../../../state/current-snapshot.md](../../../../state/current-snapshot.md).
