---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/core/SafeRead.h
  - SynaptixGuard/src/client/core/ThreadOptimizer.h
  - SynaptixGuard/src/client/nativefix/SynaptixThreadPool.h
  - SynaptixGuard/src/client/nativefix/RfsAsyncCache.h
---

# Threading, `SafeRead`, and Async Cache

## `SafeRead.h` (Guarded Native Memory Reads)

- `SafeRead::AdvanceFrame()` **MUST** execute unconditionally in `hkPresent` (`hooks/D3D.cpp`).
- Stage G Rev4 uses zero-TLS `.bss` `g_renderCache` (`__readfsdword(0x24)`), a 16 KB 4-way L1 page table, and inline namespace atomics.

## Affinity, Worker Pool & Map Teardown

- `ThreadOptimizer` pins **only** the RF main thread via `SetThreadAffinityMask` — **never** call `SetProcessAffinityMask`.
- `SynaptixThreadPool` (owned by `WarRenderOptimizer`) pins workers to `~mainCoreMask` and **MUST call `DrainBarrier()`** on map teardown (`sub_8CFC40`).
- `RfsAsyncCache.h` and `WarFrameGovernor.h` are helper modules owned by `WarRenderOptimizer`.
