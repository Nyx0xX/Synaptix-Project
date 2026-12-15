---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/backup.bat
  - SynaptixStudio/crates/synaptix-core/src/license.rs
  - SynaptixStudio/crates/synaptix-core/src/security.rs
  - SynaptixStudio/crates/synaptix-parser/src/doc.rs
---

# Synaptix Studio Invariants and NO-GOs

- **Keep embedded assets tracked:** `crates/synaptix-parser/schemas/links/aop.json` (`build.rs`) and `docs/{CASHSHOP_REFERENCE.md,POTION_EFFECTS_REFERENCE.md}` (`docs_view.rs`) are compile-time `include_str!` dependencies.
- **Never delete `SynaptixStudio/dist/`:** holds ~5 GB portable 4.15/4.55 datasets and `item_sheets` consumed by `SynaptixWebsite`.
- **Save asymmetry:** Parser saves (`doc.rs`) write `<path>.synaptix-tmp`, back up into `<parent>/.synaptix-backup/<name>.<unix_secs>.bak`, and rename atomically. Sprite saves (`format.rs`) overwrite directly via `fs::write` with **no backup**. Never run save tests directly against `RFO_AoP_415/Client/DataTable/*`.
- **NO-GO on 11 `examples/*.rs`:** One-off utilities under `crates/{synaptix-parser,synaptix-studio}/examples/` hardcode mutating `RFO_AoP_415`, `TW 455`, `_synaptix_backup_455`, stale spaced `Synaptix Studio\`, retired `Synaptix SpriteStudio\`, and personal paths — never run blindly against live data.
- **Secret & debug/release hygiene:**
  - `crates/synaptix-core/tests/core_tests.rs:11-13` still contains plaintext dev unlock literals (checked against debug-only `verify_dev_code` in `license.rs`) — never quote those literals or machine HWIDs in docs/skills/deltas.
  - `security.rs` anti-debugger loop runs only in release builds (`#[cfg(not(debug_assertions))]`).
- **`backup.bat` side effect:** writes `Synaptix_Studio_Backup.zip` to monorepo root (gitignored) and currently omits `docs/`.
