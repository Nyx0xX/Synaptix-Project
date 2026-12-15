---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# SynaptixLicense v1 — Product Integration & Rollout Matrix

## Enforcement Rules by Product

| Phase | Product (Track) | License Model | Endpoint / Source | Grace Cache | Enforcement |
|---|---|---|---|---|---|
| **1** | `SynaptixLicense` (Track 6) | SDK + CLI + Manager UI | Owner PC → GitHub Pages | — | Produces `synaptix-license-core`, CLI, and Tauri v2 + Svelte 5 Manager UI |
| **1** | `SynaptixStudio` (Track 4) | Per-machine HWID + Key | `v1/studio/licenses.json` | `72h` | Replaces `nyx-dev.my.id`; buyer sends HWID → Nyx signs & pushes → Studio verifies |
| **1** | `SynaptixLauncher` (Track 2) | Per-customer (`customer_id`) | `v1/customers/<id>.json` | `24h` | Never gates individual players; blocks Start + displays `products.launcher.message` if inactive/expired (`<= 200` LOC module, `i686` target) |
| **2** | `SynaptixAuthServer` (Track 2) | Per-customer + Server HWID | `v1/customers/<id>.json` | `72h` | Startup + 6h refresh; clamps `max_users <= min(2532, license.max_users)`; Panel shows 14-day expiry banner |
| **2** | `SynaptixGuard` Server (Track 1) | Per-customer + Server HWID | Via `rust/synaptix_engine` | `72h` | Exported via `ZoneEngineABI.h` (outside `DllMain` loader lock); propagates status via `ModSyncServer` (client `Synaptix.dll` makes no GitHub HTTP call) |
| **2** | `SynaptixWebsite` (Track 3, opt.) | Per-customer (`customer_id`) | Node `crypto.verify` Ed25519 | `72h` | Optional `platform-api` startup check (zero new npm deps) |
| **2** | `Client Rebuild` (Track 5, opt.) | Offline / Server-pushed only | **NO outbound HTTP** | — | Preserves Track 5's no-outbound-HTTP hard invariant |

## Legacy Retirement

- `SynaptixGuard/Tools/License/{Configs_Templates,Release_Config}/*.dat` (static XOR `SynaptixMaster.dat`) is deprecated and retired once Phase 2 Guard integration completes.
