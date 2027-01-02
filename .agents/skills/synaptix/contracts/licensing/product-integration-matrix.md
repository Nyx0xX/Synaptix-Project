---
owner: synaptix-master
status: verified
last_verified_commit: d51411f
last_verified_date: 2027-01-02
source_paths:
  - SynaptixStudio/crates/synaptix-core/src/license.rs
  - SynaptixLauncher/crates/synaptix-core/src/license/mod.rs
  - SynaptixAuthServer/crates/auth-core/src/license.rs
  - SynaptixGuard/rust/synaptix_engine/src/license.rs
  - SynaptixGuard/Tools/License/DEPRECATED.md
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/security/synaptixLicense.ts
---

# SynaptixLicense v1 — Product Integration & Rollout Matrix

## Enforcement Rules by Product

| Phase | Product (Track) | Status | License Model | Endpoint / Source | Grace Cache | Enforcement |
|---|---|---|---|---|---|---|
| **1** | `SynaptixLicense` (Track 6) | **100% CLOSED** (`d51411f`) | SDK + CLI + Manager UI | Owner PC → GitHub Pages | — | `synaptix-license-core` (`x86_64`+`i686`+Linux `rustls`), CLI, Tauri v2 + Svelte 5 Manager, official pubkey (`58aa000a9e0e64b1`), 0 clippy warnings |
| **1A** | `SynaptixStudio` (Track 4) | **DONE** | Per-machine HWID + Key | `v1/studio/licenses.json` | `72h` | `nyx-dev.my.id` removed; official pubkey embedded (`license.rs:12-13`), 1-click Copy HWID & `ValidCached` UI (`widgets.rs:2419-2478`) |
| **1B** | `SynaptixLauncher` (Track 2) | **DONE** | Per-customer (`customer_id`) | `v1/customers/<id>.json` | `24h` | `fetch`-only (`server_hwid = None`, `i686`), `<= 200` LOC (`Test-FileSize.ps1` OK), bypass-proof `enforce_launch_gate` (`launch_cmd.rs:27`) + `StartButton.svelte` |
| **2A** | `SynaptixAuthServer` (Track 2) | **DONE** | Per-customer + Server HWID | `v1/customers/<id>.json` | `72h` | Startup + 6h refresh (`license.rs`, `main.rs:233-286`); clamps `1..=min(2532, license.max_users)`; `GET /api/v1/license/status` + Panel 14-day expiry banner (`App.svelte:448-478`, `OverviewTab.svelte:353-398`) |
| **2B** | `SynaptixGuard` Server (Track 1) | **DONE** | Per-customer + Server HWID | Via `rust/synaptix_engine` | `72h` | `ZoneEngineABI.h` (`29` symbols, post-`DllMain` in `Core.cpp:589-626`), 6h detached refresh, `ModSyncServer` `701`/`300..1200` gating (0 client HTTP); `SynaptixMaster.dat` retired (`Tools/License/DEPRECATED.md`) |
| **2C** | `SynaptixWebsite` (Track 3) | **DONE** | Per-customer (`customer_id`) | Node `node:crypto` Ed25519 | `72h` | Zero-dep `synaptixLicense.ts` (`58aa000a9e0e64b1`) wired before `app.listen()` (`index.ts:7`); fail-closed on prod / `RF_ALLOW_LIVE_WRITES` / non-empty `SYNAPTIX_CUSTOMER_ID` |
| **2D** | `SynaptixClient` (Track 7, `gdext`) | **READY** | Offline `SignedCache` (`launcher-license`) | **NO outbound HTTP** (`default-features = false`) | `24h` | `license_gate.rs` embeds official pubkey (`58aa000a9e0e64b1`), validates `products.launcher.enabled` (`server_hwid = None`, `SynaptixLicense/docs/integration-briefs.md:384-415`); release builds must set `enforce_strict = true` / `SYNAPTIX_LICENSE_CUSTOMER_ID` |
| **2** | `Client Rebuild` (Track 5, opt.) | Planned | Offline / Server-pushed only | **NO outbound HTTP** | — | Preserves Track 5's no-outbound-HTTP hard invariant |

## Legacy Retirement

- `SynaptixGuard/Tools/License/{Configs_Templates,Release_Config}/*.dat` (static XOR `SynaptixMaster.dat`) is **RETIRED** (zero runtime references in `SynaptixGuard/src/`; marked deprecated in `SynaptixGuard/Tools/License/DEPRECATED.md`).
