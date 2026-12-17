---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-17
source_paths:
  - SynaptixStudio/crates/synaptix-parser/schemas
  - SynaptixStudio/crates/synaptix-parser/build.rs
  - SynaptixStudio/crates/synaptix-parser/src/nested.rs
  - SynaptixStudio/crates/synaptix-parser/src/formula.rs
---

# Parser Schemas, Embedding, and Safety Caps

## Schema Inventory (154 JSON Files Total)

- Root client schemas (`14`): `character`, `item`, `item.server-text`, `itempremium`, `itemtimer`, `ndcharacter`, `nditem`, `ndquest`, `ndskillforce`, `ndstore`, `playercharacter`, `quest`, `skillforce`, `store`.
- `aop/` (`24` direct) + `aop/server/` (`4`: `_strings.json`, `CashShop.json`, `CheckPotionEffect.json`, `schedule.json`).
- `rf455/` (`4`): `item.json` (48 entries incl. `ExtBlock47`), `itemcombine.json`, `nditem.json`, `skillforce.json`.
- `server/` (`107`): ZoneServer `.dat` script schemas (`*Item`, `*Character`, `Quest*`, `Unit*`, `_map*`, `_strings*`).
- `links/aop.json` (`1`, ~2.47 MiB / `2,592,571` B) — **must stay tracked**.

## Compile-Time Embedding vs. Runtime Override

- `build.rs` embeds all 153 `schemas/**/*.json` (excluding `links/`) into `EMBEDDED_SCHEMAS` and `links/aop.json` into `EMBEDDED_LINKS_AOP` (`$OUT_DIR/embedded_data.rs`).
- At runtime, `Registry::load_default` (`schema.rs`) and `LinkSet::load_default` (`links.rs`) prefer `<exe_dir>/schemas` overrides before falling back to embedded data.

## Parser Safety Invariants & Remaining Donor Paths

- `NDMap` cap `MAX_NDMAP_ENTRIES = 65_536` (`nested.rs`); `Map.edf` parent tables (`Map`, `Minimap`, `Detail`) and `NDMap` `Map` are `nested::fixed` (insert/delete blocked in `doc.rs:462-465`, bypass paths `:125,146,431,488-536`).
- **Active `Map.edf` parser regressions (`CTR-013`):** Consolidation into `SynaptixStudio` lost `blob32` DWORD-RLE & `append_map_bundle`: `nested.rs:271` writes `g.len().min(u8::MAX as usize) as u8` (corrupting live `lab_room`/`terrain_lab` RLE tails on save; `localization_and_map_test.rs:80-93` exempts `Map.edf`), `schemas/aop/map.json:498-585` swaps `Width`/`Height` vs `sub_74A8C0` and mislabels Portal `_44` as `Angle`, and `localize.rs:350-351` has no write-protection guard on `RFO_AoP_415/Client/DataTable`.
- `formula::Parser` depth cap `MAX_FORMULA_DEPTH = 64` (`formula.rs`); derived-rule chain recursion capped at `6` (`links.rs`); `ffi.rs` enforces null-pointer + `offs_cap`/`dirty_cap` checked arithmetic.
- `item_importer.rs` has **0** hardcoded absolute paths; remaining `.is_dir()`-guarded paths live in `localize.rs` (`TW 455` + `RFO_AoP_415/Client/DataTable`), `importer_ui.rs`, and `parser_view/mod.rs` (`TW 455`).
- 4.15 ↔ 4.55 format parity: see [../../contracts/studio-datatables/edf-415-455-parity.md](../../contracts/studio-datatables/edf-415-455-parity.md).
