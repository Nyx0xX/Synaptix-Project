---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/shared/renderer
  - SynaptixGuard/src/shared/protocol
  - Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/vendor/SynaptixGuard/SYNC.md
  - Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/tools/check_vendor_sync.py
---

# Guard ↔ Client Rebuild Vendor Sync

## Contract (Verified Across Tracks 1 & 5)

- **Upstream owner:** `SynaptixGuard/src/shared/{renderer,protocol}/` (**22 files**: `8` `protocol/`, `14` `renderer/`).
- **Downstream mirror:** `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/vendor/SynaptixGuard/shared/{renderer,protocol}/` (manifest at `03. Rebuild/vendor/SynaptixGuard/SYNC.md`).
- **Exact-byte rule:** Vendored copies are **unmodified byte-exact copies** (never edit downstream directly). Both trees carry `-text` in root `.gitattributes` to preserve raw SHA-256 hashes on Windows.
- **Tracked scope (14 files):** `7` `renderer/*` (`D3D11Types.h`, `D3D11Formats.{h,cpp}`, `D3D11Resources.{h,cpp}`, `D3D11StateCache.{h,cpp}`) + `7` `protocol/*` (`ItemLockProtocol.h`, `ModNames.h`, `MountSystemProtocol.h`, `Opcodes.h`, `Protocol.h`, `StatUncapProtocol.h`, `UIConfigProtocol.h`).

## Permanently Excluded Upstream Files (8 Files — Do NOT Mirror)

- **7 Guard D3D9-emulation files (`renderer/`):** `D3D11CommandRing.h`, `D3D11Core.{h,cpp}`, `D3D11FixedFunction.{h,cpp}`, `D3D11Renderer.{h,cpp}` — **CRITICAL WILD-CARD HAZARD:** `SynaptixClientLib.vcxproj:51` globs `vendor\SynaptixGuard\shared\renderer\*.cpp` under `/WX`; dropping these files there breaks Track 5 compilation.
- **`protocol/MountItem455.h`:** 4.55→4.15 EDF record converter (not a wire header; 0 references in `03. Rebuild`, which parses EDFs natively in `src/data/`).

## Verification & Sync Policy

```powershell
Set-Location "Synaptix_Client_Server_Rebuild_AoP_4.15\Client\03. Rebuild"; python -B tools\check_vendor_sync.py
```

- Live drift tracked via `probe_workspace_state.py` and [../../state/open-contracts.md](../../state/open-contracts.md) (`CTR-001`; all 5 currently `OUT_OF_SYNC` `renderer/*` files are source-compatible with Track 5, re-sync deferred to Track 5 after Stage G/H stabilizes).
- Whenever Track 1 edits any file under `SynaptixGuard/src/shared/`, list the modified files in its `SKILL DELTA`.
