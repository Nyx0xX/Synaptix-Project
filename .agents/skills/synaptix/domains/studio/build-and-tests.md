---
owner: studio
status: verified
last_verified_commit: d0d5f53
last_verified_date: 2027-01-02
source_paths:
  - SynaptixStudio/build.bat
  - SynaptixStudio/run.bat
  - SynaptixStudio/backup.bat
  - SynaptixStudio/crates/synaptix-core/tests/core_tests.rs
  - README.md
---

# Synaptix Studio Build, Run, and Test Rules

- **3-mode workspace (`StudioVersion` in `crates/synaptix-core/src/paths.rs`):** `ALL = [Aop415, Rf455, RfoModern]` (`[ AoP 4.15 | RF 4.55 | Reforged Faith Online ]` navbar, `146px` pill; `from_setting` keeps `"RFO Modern"` / `"modern"` aliases). Unified left rail maps `Docs` → `DocsStudioView`, `Parser` → `ModernSurface::Tables` (or `ParserStudioView`), `Sprite` → `ModernSurface::Atlas` (or `SpriteStudioView`), and `Build` (`ActiveModule::Pipeline`, `Reforged Faith Online` only → `Validation & Gaps` / `Compile (dist/)` / `Legacy Import`, auto-falling back to `Parser` on legacy modes). `AppSettings` (`settings.rs`) adds `last_modern_data_dir` and `last_modern_sprite_dir`. `ensure_directories()` never touches `dist/Synaptix Studio/{4.15,4.55}/` when in `RfoModern`.
- **ADR-0001 Phase 2 + 2.5 + 2.6 + `CTR-007`/`CTR-013` Closure (`2027-01-02`, 100% Track 4 CLOSED, 43 entries awaiting owner commit):**
  - `cargo test --workspace`: **`96/96` PASS** (`0` failed, `0` ignored); `cargo clippy --workspace --all-targets -- -D warnings`: **`0` errors, `0` warnings**.
  - `SynaptixData/` (`SYXD` v1): **`553/553` artifacts verified** (23-byte `SYXD` v1 header + target `1/2/3` + SHA-256 match): `client: 203` (147 tables + 56 strings), `server: 147`, `web: 203` (`Visibility::Web` `target=3` ready for Track 3 `SYXD_WEB_CATALOG_DIR`); `manifest.json` SHA-256 `7cc94adefca690d05d0ce71b06f3d750f1c39a5affd896bdcbcd206cbf7443be`. `synaptix-data validate`: `147` tables (`351,730` rows) + `56` string files (`145,590` strings), `0` errors / `0` warnings; `audit-visibility`: `4,937` fields, `0` suspicious exposures.
  - `export_item_spr_sheets.rs:10` fixed (`CTR-007`), `backup.bat:14` now includes `'docs'`, and `engine_integration_test.rs:14-28` executes `6/6` live tests passing.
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
- `backup.bat` writes `Synaptix_Studio_Backup.zip` to the **monorepo root** (gitignored) and includes `'docs'` (`backup.bat:14`).

## Portable `dist/` Layout (Gitignored — Never Delete)

`build.bat` copies `target\release\synaptix-studio.exe` to `dist\Synaptix Studio.exe` and scaffolds `dist\Synaptix Studio\{4.15,4.55}\{Parser\{input,output\{Client\DataTable,Server\Script,Server\Map}},Sprite\{input,output}}` (~5 GB working datasets, incl. `item_sheets`). Preferences, user key, and 72h signed offline license cache live in `%APPDATA%\SynaptixStudio\{settings.json,license.dat}` and `%APPDATA%\SynaptixStudio\license\studio-license.*`.

## Test Fixture & Profile Caveats

- `item_importer_test.rs`, `extended_importer_test.rs`, and `client_corpus_test.rs` auto-skip cleanly when local `RFO_AoP_415/_synaptix_backup_455` / `TW 455` / `Client` fixtures are absent.
- **Hard-failing on missing local install:** 5 tests in `localization_and_map_test.rs` (`:153,185,203,337,506`) `.unwrap()` on `RFO_AoP_415\Client\DataTable`.
- **`core_tests.rs` (portable):** Legacy single-host baseboard HWID assertion and plaintext dev unlock tests were removed in Phase 1A (`core_tests.rs:73-333`); both debug and `--release` pass portably across all hosts.
- **`engine_integration_test.rs`:** Repointed to `CARGO_MANIFEST_DIR/../../dist/Synaptix Studio/4.15/Parser/input` (`6/6` tests execute live and pass).
