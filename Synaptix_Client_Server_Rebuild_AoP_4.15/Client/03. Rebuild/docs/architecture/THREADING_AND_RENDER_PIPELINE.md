# Core Threading & Render Pipeline — Design (`GM-1`)

> State: implemented and measured on 2026-11-22 (Track 01). Evidence:
> `05. Dev_Tracks\01. Devin_2026-11-22\evidence\GM-1\`. Numbers are from the dev machine
> (Ryzen 5 5500U, integrated Radeon, 1920x1080 at 60 Hz) with stand-in boxes, not game content.

## 1. Threads
| Thread | Owns | May touch |
| :--- | :--- | :--- |
| **Main** | window, state machine, `EntityStore` structure (spawn/destroy), `RenderDevice` and every Direct3D call, `Profiler`, `FrameArena` | everything |
| **Workers** (`core::JobSystem`, `hardware_concurrency - 1`) | nothing | entity columns and scratch buffers handed to a job, only between structural changes |
| **Network** (planned, `GM-3`) | socket, crypto, frame reassembly | a queue of decoded messages; never the world store |

Rules: no global or static mutable state; Direct3D immediate context on the main thread only; a job never
spawns or destroys entities; `world` never includes `render` and `render` never includes `world` — the
extraction that connects them lives in `app` (`app\CrowdSim` today).

## 2. Job system (`core/JobSystem`)
- Fixed worker pool fed by one bounded lock-free queue (`core/MpmcQueue`, Vyukov sequence ring, 4,096 cells).
  Each enqueue releases one semaphore permit; idle workers sleep on the semaphore.
- `Schedule(job, group)`; a full queue runs the job inline (never blocks, never drops).
- `ParallelFor(count, grain, body)`: chunks are handed out through one atomic cursor; the caller takes
  chunks too; safe to nest. `body(begin, end, workerIndex)` with `workerIndex < ParticipantCount()`
  (non-worker callers are index 0, so two such callers must not share per-index scratch at the same time).
- `Wait(group)` helps run queued jobs. When nothing is runnable it sleeps on an **event count**
  (`wakeEpoch_` + `sleepers_`, all `seq_cst`): a state change is published first and the sleeper count read
  afterwards; a waiter registers, reads the epoch, re-checks, then waits — one side always sees the other,
  so no wake-up is lost. Timed polling was measured and removed (it cost about 500 us per `ParallelFor`).
- The destructor drains scheduled work, then stops and joins. Scheduling after destruction began is undefined.
- Known cost left in: one `std::function` copy per helper job in `ParallelFor`.
- Verification: 8 stress scenarios (exactly-once over 1,000,003 indices at several grains, nesting, 100,000
  jobs from 4 producers, job trees, queue overflow, 200 create/destroy cycles) under a 30 s watchdog;
  25-run soak in Release and Debug, 0 failures. No ThreadSanitizer exists for MSVC — a rare race cannot be
  excluded by testing alone.

## 3. World store (`world/`)
- `EntityStore`: structure of arrays (`x, y, z, targetX, targetZ, yaw, radius, moveSpeed, flags, netSerial,
  netIndex, kind`), dense by swap-remove, all memory allocated at construction. Stable handle
  `EntityId{slot, generation}`. Lookups: `(kind, netIndex)` through a direct table, `(kind, netSerial)`
  through an open-addressing hash with backward-shift deletion. A spawn with an index or serial that is
  already present replaces the old entity (the server reuses indices).
- `SpatialGrid`: uniform XZ grid rebuilt each frame by counting sort; radius queries.
- `VisibilityCuller`: sphere-versus-frustum plus distance, `ParallelFor` with per-chunk slices merged in
  order — the result is ascending and identical for any worker count.
- Coordinates: Y up, map units as stored in the game files; matrices are row-major with row vectors
  (bit-compatible with `XMFLOAT4X4`); clip space z in [0, 1]. Frustum planes are cross-checked against
  DirectXMath in the tests.

Measured (Release, test suite `WorldBench`):

| Entities | by-serial lookup | by-index lookup | grid rebuild | radius query | cull (all visible) | column update |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 500 | 5.2 ns | 1.9 ns | 10 us | 0.25 us | 10 us | 14 us |
| 1,000 | 4.9 ns | 1.9 ns | 19 us | 0.35 us | 11 us | 21 us |
| 2,500 | 5.0 ns | 1.9 ns | 48 us | 0.63 us | 13 us | 33 us |

## 4. Frame
```text
pump messages -> resize / device recreate if needed
World        ParallelFor over entity columns
Visibility   SpatialGrid::Rebuild, VisibilityCuller::Cull            -> visible dense indices
RenderSubmit instances built in the FrameArena (reset every frame)   -> one instanced draw
             SceneTarget (render scale 0.5-1.0) -> resolve to the back buffer
Present      Present + FrameLimiter, debug messages drained, Profiler::EndFrame
```
Per-frame heap allocation after warm-up: none on this path except the `std::function` objects noted in §2.

## 5. Render device layer (`render/`)
- **Vendored, unmodified** (`vendor\SynaptixGuard\shared\renderer\`, see `SYNC.md`, checked by
  `tools\check_vendor_sync.py`): `D3D11Types.h`, `D3D11Formats`, `D3D11Resources` (`GpuBuffer`, `GpuTexture`,
  `GpuSurface`, shaders, queries), `D3D11StateCache`. Only `src\render` may include `renderer/...`.
- **Ours:** `RenderDevice` (flip-discard swap chain, 2 buffers, tearing flag when supported, no exclusive
  fullscreen, resize, loss detection on `Present`/`ResizeBuffers`, `Recreate()` with `DeviceEpoch`, debug
  message drain from `ID3D11InfoQueue` + `IDXGIInfoQueue`, back-buffer capture), `SceneTarget`,
  `InstancedProxyRenderer` (per-instance input layout, one `DrawIndexedInstanced`), `GpuTimer`
  (timestamp queries, non-blocking), `PngWriter`, `TestScene`.
- **Lifetime:** GPU owners implement `IDeviceResource` and register with the device's shared
  `DeviceResourceRegistry`. On loss or recreate each gets `OnDeviceLost` / `OnDeviceRestored`. A device may be
  destroyed before its resources (tested).
- **Validation:** `SynaptixClient.exe --self-test --d3d-debug` runs a scripted sequence (two resizes,
  borderless on/off, render scale 0.5 / 0.75 / 1.0, simulated device loss and recreate, minimise/restore,
  screenshot) and exits 0 only with 0 corruption / 0 errors / 0 warnings and 0 live objects after teardown.
  Passed on the hardware adapter (Release and Debug), on WARP, and with 2,500 instanced entities.

Client runs with 2,500 stand-in entities (Release, no vsync, no limiter):

| Resolution | Render scale | FPS | Frame ms | World / Visibility / Submit ms | GPU ms |
| :--- | ---: | ---: | ---: | :--- | ---: |
| 1280x720 | 1.0 | 1,178 | 0.85 | 0.055 / 0.120 / 0.037 | 0.32 |
| 1920x1080 borderless | 1.0 | 499 | 2.00 | 0.085 / 0.175 / 0.052 | 0.57 |
| 1920x1080 borderless | 0.75 | 522 | 1.91 | 0.077 / 0.161 / 0.047 | 0.44 |

These numbers say the *plumbing* is cheap. They say nothing yet about skinned characters, map geometry,
effects or UI — that is what the `GM-4` gate measures.

## 6. Known limits (carried forward)
1. **`Present(1)` does not wait for vblank on this machine** (0.2 ms per call while the display vblanks at
   60 Hz; independent of the tearing flag, flip mode, window size). Cause not identified (driver or OS
   level). The app measures this at start-up and, when vsync is requested but not honoured, paces frames
   with `core/FrameLimiter` at the refresh rate. Re-check on other machines.
2. Only **simulated** device loss is exercised. A real `DXGI_ERROR_DEVICE_REMOVED` is a `GM-10` test.
3. Culling was benchmarked with every entity visible; rejection cost is unmeasured.
4. GPU times come from timestamp queries with no independent cross-check (use PresentMon at `GM-4`).
5. `workerIndex` 0 is shared by all non-worker callers.

## 7. Switches for unattended runs
`--frames N`, `--self-test`, `--d3d-debug`, `--warp`, `--width/--height`, `--borderless`, `--render-scale`,
`--vsync 0|1`, `--fps-limit N`, `--proxy-entities N`, `--camera-distance D`, `--hidden`, `--report <json>`,
`--screenshot <png>`, `--log <file>`.
