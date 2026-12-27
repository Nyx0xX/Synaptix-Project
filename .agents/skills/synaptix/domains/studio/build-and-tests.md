---
owner: studio
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths:
  - SynaptixStudio/build.bat
  - SynaptixStudio/run.bat
  - SynaptixStudio/backup.bat
  - SynaptixStudio/crates/synaptix-core/tests/core_tests.rs
  - README.md
---

# Synaptix Studio Build, Run, and Test Rules

- **3-mode workspace (`StudioVersion` in `crates/synaptix-core/src/paths.rs`):** `ALL = [Aop415, Rf455, RfoModern]` (`[ AoP 4.15 | RF 4.55 | Reforged Faith Online ]` navbar, `146px` pill; `from_setting` keeps `"RFO Modern"` / `"modern"` aliases). Unified left rail maps `Docs` → `DocsStudioView`, `Parser` → `ModernSurface::Tables` (or `ParserStudioView`), `Sprite` → `ModernSurface::Atlas` (or `SpriteStudioView`), and `Build` (`ActiveModule::Pipeline`, `Reforged Faith Online` only → `Validation & Gaps` / `Compile (dist/)` / `Legacy Import`, auto-falling back to `Parser` on legacy modes). `AppSettings` (`settings.rs`) adds `last_modern_data_dir` and `last_modern_sprite_dir`. `ensure_directories()` never touches `dist/Synaptix Studio/{4.15,4.55}/` when in `RfoModern`.
- **ADR-0001 Phase 2 + 2.5 + 2.6 verified (`2026-12-26`, uncommitted):**
  - `cargo test --workspace`: **`90/90` PASS** (`0` failed, `0` ignored; incl. `synaptix-core 13/13`, `synaptix-data-schema 7/7`, `synaptix-data-tool 12/12`); `cargo clippy --workspace --all-targets -- -D warnings`: **`0` errors, `0` warnings** across all 6 crates incl. examples/tests (`4.93s`).
  - Release `Synaptix Studio.exe`: SHA-256 `431D0D6D42FC62E322CB008DE340337484F4949B0A3A4A8C7D3B83F839DEC7F1` (includes `resolve_row_name` preferring `strings/en-ph/` over legacy `row.fields["Name"]`).
  - Unified `SynaptixData/`: **`202` tables** (`6,266` fields: `client 3,113`, `server 3,153`, `suspicious_exposures: 0`) across `items/ (23)`, `characters/ (47)`, `combat/ (44)`, `economy/ (21)`, `system/ (19)`, `world/ (48)` (`377,972` rows, `53` C+S pairs merged by `legacy_index`, `220` shards / `288 MB`), `strings/en-ph/` **`56` files** (`145,832` entries), `14` schemas, `validate` `0` errors / `0` warnings; `dist/` `202`×3 + `112` strings (`11.39 MB`), double-build `manifest.json` SHA-256 `09523B3E89C53FA7F16E6424657DF52D25824DFD8CC473C6C63366229B98130A`.
- **`synaptix-data` CLI & headless UI QA:** supports `import`, `unify --source-client <dir> --source-server <dir> --out <SynaptixData> [--version 4.15] [--locale en-ph] [--dry-run] [--quiet]` (real 4.15 server scripts live at `dist\Synaptix Studio\4.15\Parser\input\Server\Script`, not `Server\DataTable`; run real corpus in **`--release`**), `audit-visibility --data <dir>`, `validate`, `compile`, `export-sprites [--webp-lossless] [--dry-run]` (`307` `.spr` / `4,799` sheets in `1,345 ms`, `0` skipped; `masters/sprites/` nested hierarchy: `ui/{combat_skills 10,hud 13,inventory_items 11,world_social 10}`, `maps/{dungeons 36,fields 76,hq 15}`, `npc/{acc 4,bel 4,cor 4}`, flat `items/` `40` sheets via `native_item_sheet_name` `00_WeaponItem..37_BootyItem_Overflow` + `item_s00_i038/i039`, `worldmap/`, `locales/{en-ph,ru-ru}/`, `0` loose root files; `synaptix-data-tool` `13/13` PASS), and `gen-schemas`. UI autotest supports `SYNAPTIX_AUTOTEST_VERSION=modern|4.15|4.55` and `SYNAPTIX_AUTOTEST_MODERN_TAB=tables|validation|compile|import|atlas`.

```powershell
# Run portable core licensing/settings tests (debug & release)
cargo test --manifest-path "SynaptixStudio\Cargo.toml" -p synaptix-core
cargo test --manifest-path "SynaptixStudio\Cargo.toml" -p synaptix-core --release

# Run full workspace tests (see fixture caveats below)
cargo test --manifest-path "SynaptixStudio\Cargo.toml" --workspace

# Build portable release into SynaptixStudio\dist\
cmd /c "SynaptixStudio\build.bat"
```

- `run.bat` invokes `build.bat` if `dist\Synaptix Studio.exe` is missing, then launches it.
- `backup.bat` writes `Synaptix_Studio_Backup.zip` to the **monorepo root** (gitignored); **caveat:** it currently omits `docs/`, so unpacking the zip alone fails to compile (`docs_view.rs` `include_str!`).

## Portable `dist/` Layout (Gitignored — Never Delete)

`build.bat` copies `target\release\synaptix-studio.exe` to `dist\Synaptix Studio.exe` and scaffolds `dist\Synaptix Studio\{4.15,4.55}\{Parser\{input,output\{Client\DataTable,Server\Script,Server\Map}},Sprite\{input,output}}` (~5 GB working datasets, incl. `item_sheets`). Preferences, user key, and 72h signed offline license cache live in `%APPDATA%\SynaptixStudio\{settings.json,license.dat}` and `%APPDATA%\SynaptixStudio\license\studio-license.*`.

## Test Fixture & Profile Caveats

- `item_importer_test.rs`, `extended_importer_test.rs`, and `client_corpus_test.rs` auto-skip cleanly when local `RFO_AoP_415/_synaptix_backup_455` / `TW 455` / `Client` fixtures are absent.
- **Hard-failing on missing local install:** 5 tests in `localization_and_map_test.rs` (`:153,185,203,337,506`) `.unwrap()` on `RFO_AoP_415\Client\DataTable`.
- **`core_tests.rs` (portable):** Legacy single-host baseboard HWID assertion and plaintext dev unlock tests were removed in Phase 1A (`core_tests.rs:73-333`); both debug and `--release` pass portably across all hosts.
- **`engine_integration_test.rs`:** Still points at retired `Synaptix Parser\` & stale spaced `Synaptix Studio\`, silently skipping 5/6 tests.
