---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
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

- `NDMap` cap `MAX_NDMAP_ENTRIES = 65_536` (`nested.rs`); `Map.edf` parent tables (`Map`, `Minimap`, `Detail`) and `NDMap` `Map` are `nested::fixed` (insert/delete blocked in `doc.rs`); `write_minimap` normalizes `row[17]` (`PointCountByte`) to `u8::MAX` and clamps `blob16` to `u16::MAX`.
- `formula::Parser` depth cap `MAX_FORMULA_DEPTH = 64` (`formula.rs`); derived-rule chain recursion capped at `6` (`links.rs`); `ffi.rs` enforces null-pointer + `offs_cap`/`dirty_cap` checked arithmetic.
- `item_importer.rs` has **0** hardcoded absolute paths; remaining `.is_dir()`-guarded paths live in `localize.rs` (`TW 455` + `RFO_AoP_415/Client/DataTable`), `importer_ui.rs`, and `parser_view/mod.rs` (`TW 455`).
- 4.15 ↔ 4.55 format parity: see [../../contracts/studio-datatables/edf-415-455-parity.md](../../contracts/studio-datatables/edf-415-455-parity.md).
