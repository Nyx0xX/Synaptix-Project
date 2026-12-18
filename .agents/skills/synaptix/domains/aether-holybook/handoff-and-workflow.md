---
owner: synaptix-master
status: verified
last_verified_commit: a7ee9fa
last_verified_date: 2026-12-18
source_paths:
  - .aether/README.md
---

# Aether Specialist Workflow, Task Routing & Collision Rules

## Quick "Who Do I Ask?" Routing

| Owner Goal | Route To |
|---|---|
| **Create a new map** (terrain, BSP, collision, weather, `Etherfall Arena`) | **`.Aether - World And Map dev [HolyBook]`** |
| **Create new skins, mounts, weapons, armor, or VFX** (`Vesper Regalia`, `.MSH`/`.BN`/`.ANI`/`.DDS`/`.EFF`) | **`.Aether - Assets dev [HolyBook]`** |
| **Engine, DirectX 11, 4K, 120 FPS, rendering, profiling, `WarRenderOptimizer`** | **`.Aether - Engine dev [HolyBook]`** |
| **In-game UI recreation / modern UI** (`EtherKit.h`, Lobby/CharSelect/In-Game UI, `NativeFont`, sprites) | **`.Aether - UI Dev dev [HolyBook]`** |
| **Gameplay mods, ZoneServer, Lua, `ModSyncServer`, Grade 11, licensing, packaging** | **Track 1 (`SynaptixGuard`)** |

## Dual Role: Delivery + HolyBook Stewardship

- **Active Delivery:** Aether chats are **not** passive note-takers — they research, sculpt/build, profile, and implement end-to-end in their specialty (including `SynaptixGuard/src/client/{renderer,ui}` or `Recreate*` for Engine/UI, Blender & binary assets for Assets/World & Map).
- **HolyBook (`.aether/Specs/`, Tier 3, local/gitignored):** Deep encyclopedia, binary format specs, evidence dumps, and WIP packs (`~4.95 GB`).
- **Master Skill (`.agents/skills/synaptix/`, Tier 2, Git-tracked):** Compact operational handbook (~30-line leaves). Live code/IDA (Tier 1) always overrides both.

## Authoring, Collision & `SKILL DELTA` Rules

- **No concurrent file collisions & single-door deploy law:** Before dispatching `.Aether - Engine` or `.Aether - UI` to touch `SynaptixGuard/` files, confirm **Track 1 (`SynaptixGuard`)** is not actively editing the same slice. Never write directly into `RFO_AoP_415/{Client,Server}` or start/stop live servers without owner approval — stage all finished game assets, maps, `.edf`/`.dat` tables, and builds into `SynaptixGuard/{content,prebuilt,release}/`, and deploy to `RFO_AoP_415/{Client,Server}` **exclusively** via **`SynaptixGuard/deploy.bat`** (`governance/release-and-deploy-guardrails.md`).
- **Cross-track integration:** When `World & Map` or `Assets` produces a new map/mount/weapon ready for live data tables (`Map.edf`, `Item.edf`, `Resource.edf`), route the final `.edf` / server wiring through **Track 4 (`SynaptixStudio`)** and/or **Track 1 (`SynaptixGuard`)** via Master.
- **Evidence tags & prefixes:** Tag HolyBook claims `[V]`/`[C]` (verified in Tier 1) vs `[U]`/`[N]` (unconfirmed). Prefix `<Domain> Features/` folders with `Planned - `, `Half Implemented - `, or `Done - `.
- **Legacy repo-name translation:** `Synaptix Parser`/`SpriteStudio` → `SynaptixStudio/`; `Synaptix-ZoneServer`/`Synaptix_Client` → `SynaptixGuard/`; `LoginServerSD`/`AccountServerSD` → `SynaptixAuthServer/`; `Website/` → `SynaptixWebsite/Reforged Faith Online/`.
- **Mandatory footer:** Every Aether task that changes code, invariants, paths, or HolyBook milestones MUST emit a `SKILL DELTA` so Master keeps `.agents/skills/synaptix/` aligned.
