---
owner: synaptix-master
status: verified
last_verified_commit: 2c6690e
last_verified_date: 2026-12-26
source_paths:
  - SynaptixZoneServer/bins/synaptix-zoned/src/export_data.rs
  - SynaptixZoneServer/crates/zs-data/src/lib.rs
  - SynaptixStudio/crates/synaptix-parser/src/doc.rs
  - SynaptixLauncher/crates/synaptix-core/src/patcher/sync.rs
  - SynaptixClient/.gitignore
  - SynaptixClient/godot/project.godot
---

# ADR-0001: Canonical Data and Asset Formats

- **Date:** `2026-12-26` | **Status:** `ACCEPTED (Data/Studio scope)` — #3–#6 deferred until public/mobile launch
- **Owner:** Synaptix Master | **Tracks:** `2` (Auth & Launcher), `3` (Website), `4` (Studio), `7` (Godot Client), `8` (ZoneServer)
- **Not affected:** Track 1 legacy staging and `RFO_AoP_415/` (`SynaptixGuard/deploy.bat` remains the only door into legacy 4.15)

## Context (Measured on Real Corpus)

- Legacy `.edf`/`.dat`/`.spr` mix client & server data and use row position as identity (`record_id` equals row index in all 37 item tables); `code` repeats in 46 rows.
- All `19,275` standalone client textures import with `compress/mode=0` and `mipmaps/generate=false` (uncompressed GPU memory). `SynaptixClient/.gitignore` ignores `*.import`, `export_presets.cfg`, and `assets/generated/`.
- `--export-client-data` (`export_data.rs`) emits item IDs/codes only and leaks `server_rates`, `exp_reward`, `att_fc_std`, `view_ext`, and `att_ext`; its unit test (`export_data.rs:495`) checks wrong path `Server/RF_Bin` and skips silently.
- Launcher verifies Ed25519 manifests but downloads whole files with no removal list.
- `SynaptixClient/` and some `SynaptixZoneServer/` files (`export_data.rs`, `bins/zs-bot/`, `bins/zs-seed/`) are untracked in Git.

## Decision

### 1. DataTables (Replacing `.edf` / `.dat`)

- **Source of truth:** `JSONL` in `SynaptixData/tables/` (monorepo), one row per line, sorted by `id`, defaults omitted, LF endings (`*.jsonl text eol=lf` in `.gitattributes`). Numbered columns (`Material#2`) become arrays; split files `< 10 MB` (flat `CombineTable` is `158 MB`).
- **Schema:** one shared Rust crate defines all types and generates JSON Schema for Studio and TypeScript.
- **Runtime:** `MessagePack + zstd`, one file per table, built separately per target (`client`, `server`, `web`).
- **Runner-up:** `FlatBuffers` *only* if PoC exceeds `150 ms` cold load or `40 MB` table RAM on minimum phone.
- **Identity:** permanent `id` + frozen `legacy_index` (4.15 wire); deleted IDs go to a tombstone file and are never reused.

### 2. Textures & Sprites (Replacing `.spr` / `.dds` / `.tga`)

| Target | Format / Policy |
|---|---|
| Masters | PNG lossless; EXR for HDR (Git LFS under `SynaptixData/masters/**`) |
| Godot 3D (desktop) | Importer `compress/mode=2`, `high_quality=true` → **BC7** (`false` → BC1/BC3 for map tiles where clean) |
| Godot 3D (mobile) | **ASTC 4×4 / 6×6** (`high_quality_mode=1` / `2`); ETC2 for map tiles; enable `etc2_astc` at mobile phase |
| Godot UI & icons | **Hold lossless** (`compress/mode=0`, mipmaps off); BC7 icon pages only after blind visual check |
| Website icons | **Lossless WebP** (`<img>` cannot read `.ktx2`; lossy WebP/AVIF scored ~28.6 dB on icons) |
| Website 3D / Launcher | WebP (`.ktx2` only for heavy Three.js scenes) / WebP or PNG for Launcher |

- **No raw `.ktx2` in Godot** (bypasses importer → plain `ImageTexture`). **Keep `textures/streaming/enabled=false`** (experimental; lacks 2D & `Texture2DArray`, which Crag Mine kit uses).
- **Tracked import policy script** (because `*.import` is gitignored): set `detect_3d/compress_to=0` on compressed rows and `mipmaps/preserve_alpha_test_coverage=true` on cutouts. Protect `custom_4k/**`, `atmosphere/**`, `ui_fx/**`, `ui_kit/**`, `resources.{glb,*.json}`, `maps/resources_*`, and all `*.glb*`. Split `19` lightmaps `> 4,096 px` before mobile.

### 3. Security, Visibility & Delivery

- **Per-field visibility (default `server`):** `client`, `web`, `server`, `staff`, `embargo`. Compiler emits separate target types + CI canary marker test. Drop rates, RNG, rates, AI ranges, formulas, anti-cheat bounds, and GM tables never leave the server.
- **Trust & patching:** Content-addressed SHA-256 objects, Ed25519-signed manifest (separate **offline** content-signing key), atomic version pointer switch, `~256 KB` chunks on large packs only (whole packs for fresh installs to cap R2 reads). Rollback republishes old content under a **higher** revision.

### 4. Boundaries & Rejected Options

- `SynaptixData/` never writes to `SynaptixGuard/{content,prebuilt,release}/` or `RFO_AoP_415/`; legacy importer is read-only (no `.edf`/`.dat` writer). CI rejects cross-references.
- **Rejected:** pure `.ktx2` everywhere; lossy WebP/AVIF on icons; `bincode` (`RUSTSEC-2025-0141`); `rkyv` canonical; Godot `.tres` shared data; encrypted client tables; Godot delta-encoded patch PCKs.

## Migration Order & PoC Reuse

| Phase | Action | Exit Gate |
|---|---|---|
| **0. Safety** | Commit `SynaptixClient` + untracked `SynaptixZoneServer` (`export_data.rs`, `zs-bot`, `zs-seed`); fix `export_data.rs:495`; mark export dev-only | Clean clone builds; test runs |
| **1. Import** | **VERIFIED (`2026-12-26`, uncommitted):** `SynaptixData/` (`403` split tables, `13` schemas, `gaps_report.json`), `synaptix-data-{schema,tool}` (`SYXD` v1 `rmp-serde+zstd`, `.gitattributes` `*.jsonl text eol=lf`, `.gitignore` `SynaptixData/dist/`), 3-mode `SynaptixStudio`. Reuse `synaptix_parser`/`synaptix_sprite` read-only only | 100% field-level round trip |
| **2. Dual run** | **Studio Phase 2 + 2.5 VERIFIED (`2026-12-26`, uncommitted):** `tables/<domain>/` holds **`202`** unified canonical tables (`53` C+S pairs, `377,972` rows); `strings/en-ph/` holds **`56`** `RecordId`-keyed files (`145,832` entries); `14` schemas; `validate` `0/0`; `audit-visibility` `6,266` fields (`client 3,113`, `server 3,153`, **`suspicious_exposures: 0`**); `masters/sprites/` (`ui/{combat_skills,hud,inventory_items,world_social}`, `maps/{dungeons,fields,hq}`, `npc/{acc,bel,cor}`, flat `items/` `40` native-named sheets, `0` loose root); `dist/` `11.39 MB` (`manifest.json` `09523B3E...130A`). Consumer contract: **`SynaptixData/CONSUME_GUIDE.md`** (`23B` `SYXD` v1 header). Runtime dual-run pending server parity gate | Zero diffs for 2 weeks |
| **3. Cutover** | Studio edits JSONL; Launcher adds chunked atomic patches; legacy read-only archive | `<= 200 KB` 1-item/1-icon patch |

- **PoC gate before `ACCEPTED`:** deterministic double-build hashes, `1M` fuzzed inputs zero panics, cold load `<= 50 ms` desktop / `<= 150 ms` min phone, `<= 40 MB` table RAM, blind icon parity at 100%, `>= 60%` Crag Mine VRAM drop. Resolve `NDItem.edf` (12 name cells), `Map.edf` (`CTR-013`), `MobMessage_str.dat`, `SkillForce.edf` (261 unnamed cols), and `MountItem.dat` schema.

## Owner Decisions (`2026-12-26`)

| # | Decision | Resolution | Status |
|---:|---|---|---|
| 1 | Canonical data home | New `SynaptixData/` in this monorepo; `SynaptixStudio` adds **3 modes:** `RF 4.15` (legacy), `RF 4.55` (legacy), **`Reforged Faith Online`** (`SynaptixData/`) | `ACCEPTED` |
| 2 | Public stats | Item stats public; drop rates, RNG, rates & AI ranges hidden (`server` default) | `ACCEPTED` |
| 3 | Content signing key | Separate offline Ed25519 key (revisit before public patcher launch) | `DEFERRED` |
| 4 | Minimum phone | `4 GB` RAM with ASTC (revisit at mobile phase) | `DEFERRED` |
| 5 | Large masters storage | Git LFS (revisit when `masters/` grows; JSONL text stays in normal Git) | `DEFERRED` |
| 6 | Converted 4.15 IP rights | Legal review required before public/mobile launch | `DEFERRED` |
