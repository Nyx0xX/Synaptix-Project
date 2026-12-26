---
owner: studio
status: verified
last_verified_commit: a7ee9fa
last_verified_date: 2026-12-17
source_paths:
  - SynaptixStudio/Cargo.toml
  - SynaptixStudio/crates/synaptix-core/Cargo.toml
  - SynaptixStudio/crates/synaptix-core/src/license.rs
  - SynaptixStudio/crates/synaptix-studio/Cargo.toml
  - SynaptixStudio/crates/synaptix-studio/src/emblems.rs
  - SynaptixStudio/crates/synaptix-studio/src/stage_3d.rs
  - SynaptixStudio/crates/synaptix-parser/src/ffi.rs
---

# Synaptix Studio Workspace Crates

Replaces retired legacy `Synaptix Parser` and `Synaptix SpriteStudio`. Rust workspace (`edition = "2021"`, `resolver = "2"`, `v3.0.0`), release profile `opt-level = 3`, `lto = "thin"`, `codegen-units = 1`, `strip = true`, `panic = "abort"`.

| Crate | Role |
|---|---|
| `crates/synaptix-core` | Config, `license.rs` (`SynaptixLicense v1` via `synaptix-license-core`, `features = ["hwid", "fetch"]`, official Ed25519 pubkey, 72h signed cache under `%APPDATA%\SynaptixStudio\license`; legacy `nyx-dev.my.id`, `ureq`, `wmi`, `Win32_System_Registry` removed), `paths.rs`, `security.rs` (release-only anti-debugger), `settings.rs` |
| `crates/synaptix-parser` | EDF/DAT binary codec, schema engine, workbook/XLSX (`zip = "=2.4.2"`), formulas, joins, links, query, localization, `item_version.rs` (4.15 ↔ 4.55), `item_importer.rs`, `extended_importer.rs`, `ffi.rs` |
| `crates/synaptix-sprite` | `.spr`/DDS autodetect, codec, format, `item_atlas.rs`, sprite ops |
| `crates/synaptix-data-schema` | Shared ADR-0001 schema crate (`#![forbid(unsafe_code)]`, zero `.unwrap()`/`.expect()`): deny-by-default `Visibility`, `SYXD` v1 `rmp-serde + zstd` bounded codec, `schemars` JSON Schema generator (13 schemas in `SynaptixData/schema/`), reversible array collapse |
| `crates/synaptix-data-tool` | Read-only legacy importer (`4.15`/`4.55` → `SynaptixData/`), deterministic `BTreeMap` compiler + canary isolation, lossless `PNG`/`JSON`/lossless-`WebP` sprite exporter, `synaptix-data` CLI |
| `crates/synaptix-studio` | Desktop binary (`eframe` `0.37.0` `glow`, `multisampling: 4`, `image` incl. `webp`, `serde_json`, `rayon`, `rfd`, `arboard`, `winresource`, deps `synaptix-data-schema` + `synaptix-data-tool`); views/modules: `parser_view/`, `sprite_view.rs`, `modern_view.rs` (3-mode `RfoModern` UI), `stage_3d.rs`, `emblems.rs`, `docs_view.rs`, `theme.rs`, `widgets.rs` |

- **Embedded docs:** `docs_view.rs` embeds `SynaptixStudio/docs/{CASHSHOP_REFERENCE.md,POTION_EFFECTS_REFERENCE.md}` via `include_str!`.
- **Legacy `ffi.rs`:** Exports 44 `sp_*` C-ABI functions (`C ABI for the WPF shell`) with **0 external and 0 internal callers** repo-wide (only internal unit tests) and no `cdylib` crate-type in `synaptix-parser/Cargo.toml`.
