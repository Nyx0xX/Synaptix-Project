---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/client/renderer
  - SynaptixGuard/src/shared/renderer/D3D11FixedFunction.cpp
---

# D3D9-to-D3D11 Bridge and Frontend

## Key Files (`SynaptixGuard/src/client/renderer/`)

- `FrontendDirect3D9.{h,cpp}`, `FrontendDevice9.{h,cpp}`, `FrontendResources9.{h,cpp}` — D3D9 COM frontend intercepting `RF_Online.bin`.
- `D3D9Bridge.h`, `D3D9Mapping.h`, `D3D9StateSnapshot.h`, `D3D9ShaderTranslator.{h,cpp}`, `MantaMaterial.h`.

## Critical Invariants

- **Dirty state tracking (`FrontendDevice9::DirtyStateBits`):** 13 bits `kDirtyRaster..kDirtyFfPsState` (`kDirtyAll = 0x1FFF`) plus `samplerDirtyMask_`, `dirtyTextureMask_`, `dirtyStageMask_`, `dirtyBaseMaskLo_/Hi_`.
- **`ApplyStateBlock` (`2b109f0`):** MUST set `kDirtyLayout` and `cachedLayoutValid_ = false` whenever FVF/VertexDecl updates.
- **Crowd instancing & bone staging:** `CrowdInstBucketHot` has `static_assert(sizeof <= 128u)` on x86 Release (`FrontendDevice9.h`); direct 4×3 bone staging lives in `D3D9Bridge.h`.
- **Shader cache:** `kShaderCacheFormatVersion = 2u` (magic `0x43535853u` `'SXSC'`) lives in `src/shared/renderer/D3D11FixedFunction.cpp` (not `D3D9ShaderTranslator`); disk filename remains `<exe_dir>\Synaptix\Cache\ShaderCache_v1.bin`.
- **CreateDevice NO-GO (`hooks/D3D.cpp`):** Never call `PrewarmBridgeShaders()` or `SetWindowPos()` inside `CreateDevice`.
- **Recent visual fixes:** `a40f8c7` (`BCMipShadowFix`), `f31fa08` (`DepthBiasAndForensic` + F10 logger fields).
