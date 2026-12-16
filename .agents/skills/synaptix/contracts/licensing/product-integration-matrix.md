---
owner: synaptix-master
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/crates/synaptix-core/src/license.rs
  - SynaptixLauncher/crates/synaptix-core/src/license/mod.rs
---

# SynaptixLicense v1 — Product Integration & Rollout Matrix

## Enforcement Rules by Product

| Phase | Product (Track) | Status | License Model | Endpoint / Source | Grace Cache | Enforcement |
|---|---|---|---|---|---|---|
| **1** | `SynaptixLicense` (Track 6) | **DONE** | SDK + CLI + Manager UI | Owner PC → GitHub Pages | — | `synaptix-license-core` (`x86_64`+`i686`), CLI, Tauri v2 + Svelte 5 Manager, official pubkey (`58aa000a9e0e64b1`) |
| **1A** | `SynaptixStudio` (Track 4) | **DONE** | Per-machine HWID + Key | `v1/studio/licenses.json` | `72h` | `nyx-dev.my.id` removed; official pubkey embedded (`license.rs:12-13`), 1-click Copy HWID & `ValidCached` UI (`widgets.rs:2419-2478`) |
| **1B** | `SynaptixLauncher` (Track 2) | **DONE** | Per-customer (`customer_id`) | `v1/customers/<id>.json` | `24h` | `fetch`-only (`server_hwid = None`, `i686`), `<= 200` LOC (`Test-FileSize.ps1` OK), bypass-proof `enforce_launch_gate` (`launch_cmd.rs:27`) + `StartButton.svelte` |
| **2** | `SynaptixAuthServer` (Track 2) | Planned | Per-customer + Server HWID | `v1/customers/<id>.json` | `72h` | Startup + 6h refresh; clamps `max_users <= min(2532, license.max_users)`; Panel shows 14-day expiry banner |
| **2** | `SynaptixGuard` Server (Track 1) | Planned | Per-customer + Server HWID | Via `rust/synaptix_engine` | `72h` | Exported via `ZoneEngineABI.h` (outside `DllMain` loader lock); propagates status via `ModSyncServer` (client `Synaptix.dll` makes no GitHub HTTP call) |
| **2** | `SynaptixWebsite` (Track 3, opt.) | Planned | Per-customer (`customer_id`) | Node `crypto.verify` Ed25519 | `72h` | Optional `platform-api` startup check via `examples/node-verify-v1.mjs` (zero new npm deps) |
| **2** | `Client Rebuild` (Track 5, opt.) | Planned | Offline / Server-pushed only | **NO outbound HTTP** | — | Preserves Track 5's no-outbound-HTTP hard invariant |

## Legacy Retirement

- `SynaptixGuard/Tools/License/{Configs_Templates,Release_Config}/*.dat` (static XOR `SynaptixMaster.dat`) is deprecated and retired once Phase 2 Guard integration completes.
