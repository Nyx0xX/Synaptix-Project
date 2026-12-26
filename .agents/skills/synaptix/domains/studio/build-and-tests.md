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

- **3-mode workspace (`StudioVersion` in `crates/synaptix-core/src/paths.rs`):** `ALL = [Aop415, Rf455, RfoModern]` (`[ AoP 4.15 | RF 4.55 | RFO Modern ]` navbar). `AppSettings` (`settings.rs`) adds `last_modern_data_dir` and `last_modern_sprite_dir`. `ensure_directories()` never touches `dist/Synaptix Studio/{4.15,4.55}/` when in `RfoModern`.
- **ADR-0001 Phase 1 verified (`2026-12-26`, uncommitted):**
  - `cargo test`: **`34/34` PASS** (`synaptix-core 13/13`, `synaptix-data-schema 4/4` incl. 10,500-buffer fuzz, `synaptix-data-tool 5/5` incl. canary/46-dup/tombstone/determinism, `synaptix-sprite 8+4`).
  - `cargo clippy --no-deps --all-targets -- -D warnings`: **`0` warnings** on `synaptix-core`, `synaptix-sprite`, `synaptix-data-schema`, `synaptix-data-tool`, `modern_view.rs`, and `main.rs` (pre-existing Rust `1.96` lints live only in legacy `synaptix-studio` files).
  - Release `Synaptix Studio.exe`: SHA-256 `DF0CD5CAE3FF060D5BE0665B883590CE3EB997F8913796151909B4B4625B7790`.
  - Corpus `SynaptixData/`: **`403` tables** (`Client\DataTable`: `258` tables / `395,774` rows / `8,170 ms` + `Server\Script`), `validate` `0` errors, `dist/{client,server,web}` `403` files each (`11.65 MB` total), double-build `manifest.json` SHA-256 `5B5413080D6A634B2AE69ECBD0044E33DAA8D3E642284810A043AE0233F5F3A2`.
- **`synaptix-data` CLI & headless UI QA:** supports `import` (`O(1)` `IdAllocator`, stderr progress / `--quiet`; run real `4.15` corpus in **`--release`**), `validate`, `compile`, `export-sprites`, and `gen-schemas`. UI autotest supports `SYNAPTIX_AUTOTEST_VERSION=modern|4.15|4.55` and `SYNAPTIX_AUTOTEST_MODERN_TAB=tables|validation|compile|import|atlas`.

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
