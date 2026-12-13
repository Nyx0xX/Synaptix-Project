# Character Skinning, Instancing & LOD Benchmark Report (`GM-4`)

> **Date:** 2026-11-22 (Track 02)
> **Target Hardware:** AMD Radeon(TM) Graphics (integrated GPU), `1920x1080`
> **Live Server:** `Synaptix-LoginServerSD` (`127.0.0.1:10001`) + `ZoneServer_Regular_1_0_x64.exe` (`127.0.0.1:27780`)
> **Evidence:** `05. Dev_Tracks/02. Antigravity_2026-11-22/evidence/GM-4/{bench_500bots_release.json, bench_500bots_d3ddebug.json, visual/live_500bots_war.png}`

---

## 1. Architecture Summary

1. **Network & SoA World Integration (`[3,30] -> [3,31]/[3,32]` + `EntityStore`):**
   - `ZoneSession::MaybeAutoRequestShape` rate-limits `[3,30]` `_other_shape_request_clzo` dispatches (`<= 8` per `20 ms`) so 500-bot mass spawns sync all 500 `[3,31]` `_other_shape_all_zocl` equipment profiles with **0 disconnects**.
   - `EntityStore` adds SoA columns `raceCode`, `animState`, `upgradeLevel`, `animTime`, and `equipParts[8]`, updated live by `NetWorldSync::StepSimulation`.
2. **Parallel Skeletal Pose Evaluation (`src/assets/SkeletalPose.{h,cpp}`):**
   - Pre-binds `.bn` skeletons (`BuildBoundSkeleton`), `.ani` tracks (`BindAnimationToSkeleton`), and `.msh` bone palettes (`BindMeshToSkeleton`) once at load time.
   - Evaluates local/world bone matrices + `invBindWorld * currentWorld` in parallel via `core::JobSystem::ParallelFor`.
3. **Hardware-Instanced Modular Renderer & Distance LOD (`src/render/ModularCharacterRenderer.{h,cpp}`):**
   - Uploads a single per-frame `StructuredBuffer<BoneMat>` (`t1`) containing:
     - `240` shared quantized LOD-1/2 pose buckets (`5` races × `3` anim states × `16` phase buckets)
     - Up to `48` individual 60 Hz LOD-0 poses for actors within `180` units of the camera.
   - Sorts visible modular armor/weapon parts by `(race, meshBatch, texture)` and draws via **`DrawIndexedInstanced`**, collapsing **501 live characters** into **`9.0` draw calls/frame**.
   - Pixel shader applies distance-aware pulsing `+1..+7` upgrade grade glow (`lv / 11.0 * max(0.2, |sin(phase)|)`).

---

## 2. Measured Live 500-Bot 60 FPS Gate (`1920x1080`, `NeutralBS1` Solus + 500 `WarSimulationBots`)

| Run Mode | Visible Entities | Frames | Avg FPS | Avg Frame (ms) | P95 Frame (ms) | Anim (ms) | Vis Cull (ms) | Submit (ms) | GPU (ms) | Draw Calls | Shape Replies | D3D Debug Errors/Warns |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: |
| **Release (`x64`)** | `501.0` | `300` | **`77.91`** | **`12.84`** | `15.14` | `0.46` | `0.03` | `0.41` | `11.65` | `9.0` | `500 / 500` | `0 / 0` |
| **`--d3d-debug`** | `501.0` | `120` | **`75.16`** | `13.31` | `16.09` | `0.43` | `0.03` | `2.20` | `11.77` | `9.0` | `508` | **`0 / 0`** |

- **Gate Requirement:** Sustained `>= 60 FPS` (`<= 16.67 ms`) with `%bot spawn all 500` + `%bot visibility all` + `%bot action start` — **PASSED (`77.91 FPS` / `12.84 ms` at native 1080p)**.
