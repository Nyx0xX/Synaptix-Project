---
owner: studio
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/build.bat
  - SynaptixStudio/run.bat
  - SynaptixStudio/backup.bat
  - README.md
---

# Synaptix Studio Build, Run, and Test Rules

```powershell
# Run full workspace tests (debug; see caveats below)
cargo test --manifest-path "SynaptixStudio\Cargo.toml" --workspace

# Build portable release into SynaptixStudio\dist\
cmd /c "SynaptixStudio\build.bat"
```

- `run.bat` invokes `build.bat` if `dist\Synaptix Studio.exe` is missing, then launches it.
- `backup.bat` writes `Synaptix_Studio_Backup.zip` to the **monorepo root** (gitignored); **caveat:** it currently omits `docs/`, so unpacking the zip alone fails to compile (`docs_view.rs` `include_str!`).

## Portable `dist/` Layout (Gitignored — Never Delete)

`build.bat` copies `target\release\synaptix-studio.exe` to `dist\Synaptix Studio.exe` and scaffolds `dist\Synaptix Studio\{4.15,4.55}\{Parser\{input,output\{Client\DataTable,Server\Script,Server\Map}},Sprite\{input,output}}` (~5 GB working datasets, incl. `item_sheets`). Preferences & license live in `%APPDATA%\SynaptixStudio\{settings.json,license.dat}`.

## Test Fixture & Profile Caveats

- `item_importer_test.rs`, `extended_importer_test.rs`, and `client_corpus_test.rs` auto-skip cleanly when local `RFO_AoP_415/_synaptix_backup_455` / `TW 455` / `Client` fixtures are absent.
- **Hard-failing on missing local install:** 5 tests in `localization_and_map_test.rs` (`:153,185,203,337,506`) `.unwrap()` on `RFO_AoP_415\Client\DataTable`.
- **`core_tests.rs` caveats:** `:4-7` asserts a single-host baseboard HWID (fails on other machines); `:10-15` fails under `cargo test --release` because `verify_dev_code` is `#[cfg(debug_assertions)]`-only.
- **`engine_integration_test.rs`:** Still points at retired `Synaptix Parser\` & stale spaced `Synaptix Studio\`, silently skipping 5/6 tests.
