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
| `crates/synaptix-studio` | Desktop binary (`eframe` `0.37.0` `glow`, `multisampling: 4`, `image`, `rayon`, `rfd`, `arboard`, `winresource`); views/modules: `parser_view/`, `sprite_view.rs`, `stage_3d.rs` (interactive `egui_glow` 3D Lit Preview Stage + software mesh fallback), `emblems.rs` (HiDPI hairlines, gradients, canonical Hex Seal & spinning Ether Crest), `docs_view.rs`, `theme.rs`, `widgets.rs` |

- **Embedded docs:** `docs_view.rs` embeds `SynaptixStudio/docs/{CASHSHOP_REFERENCE.md,POTION_EFFECTS_REFERENCE.md}` via `include_str!`.
- **Legacy `ffi.rs`:** Exports 44 `sp_*` C-ABI functions (`C ABI for the WPF shell`) with **0 external and 0 internal callers** repo-wide (only internal unit tests) and no `cdylib` crate-type in `synaptix-parser/Cargo.toml`.
