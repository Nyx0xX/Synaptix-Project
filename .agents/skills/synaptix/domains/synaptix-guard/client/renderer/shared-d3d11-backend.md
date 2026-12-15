---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/shared/renderer
  - SynaptixGuard/src/client/hooks/D3D.cpp
---

# Shared D3D11 Backend and State Cache

## Files (`SynaptixGuard/src/shared/renderer/` — 14 Files)

- Active in `Synaptix.Client.vcxproj`: `D3D11Renderer.{h,cpp}`, `D3D11Resources.{h,cpp}`, `D3D11StateCache.{h,cpp}`, `D3D11Formats.{h,cpp}`, `D3D11FixedFunction.{h,cpp}`, `D3D11Types.h`, `D3D11CommandRing.h`.
- **Test-only:** `D3D11Core.{h,cpp}` is **NOT** in `Synaptix.Client.vcxproj` (built only by `tests/renderer/D3D11PrototypeTests.vcxproj`).
- **Cross-team alert:** Editing `D3D11Types.h`, `D3D11Formats.{h,cpp}`, `D3D11Resources.{h,cpp}`, or `D3D11StateCache.{h,cpp}` drifts Track 5 vendor sync — always report in `SKILL DELTA`. See [../../../../contracts/guard-rebuild/vendor-sync.md](../../../../contracts/guard-rebuild/vendor-sync.md).

## Present Model & State-Cache Invariants

- **Windowed/borderless MPO present (`D3D11Renderer.cpp`):** 3-buffer `FLIP_DISCARD` + `ALLOW_TEARING` (`syncInterval == 0`) + `SetMaximumFrameLatency(3)`; **MUST re-bind `OMSetRenderTargets` post-`Present`**. Exclusive fullscreen retains legacy `DISCARD` (`hooks/D3D.cpp`).
- **`D3D11StateCache` (`D3D11StateCache.h`):** 64-slot flat open-addressed LRU. **MUST call `InvalidateBindings()`** after any raw D3D11 pass (ImGuiFast, post-process).
- **`PostProcess.on`:** Checked via CWD-relative `GetFileAttributesW(L"Synaptix\\PostProcess.on")` (`D3D11Renderer.cpp`).
