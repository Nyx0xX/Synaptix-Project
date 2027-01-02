---
owner: studio
status: verified
last_verified_commit: d0d5f53
last_verified_date: 2027-01-02
source_paths:
  - SynaptixStudio/backup.bat
  - SynaptixStudio/crates/synaptix-core/src/license.rs
  - SynaptixStudio/crates/synaptix-core/src/security.rs
  - SynaptixStudio/crates/synaptix-parser/src/doc.rs
---

# Synaptix Studio Invariants and NO-GOs

- **Keep embedded assets tracked:** `crates/synaptix-parser/schemas/links/aop.json` (`build.rs`) and `docs/{CASHSHOP_REFERENCE.md,POTION_EFFECTS_REFERENCE.md}` (`docs_view.rs`) are compile-time `include_str!` dependencies.
- **Never delete `SynaptixStudio/dist/`:** holds ~5 GB portable 4.15/4.55 datasets and `item_sheets` consumed by `SynaptixWebsite`. `ensure_directories()` does **NOT** touch `dist/Synaptix Studio/{4.15,4.55}/` when in `RfoModern` mode (`SynaptixData/`).
- **ADR-0001 crate safety (`synaptix-data-schema`, `synaptix-data-tool`, `modern_view.rs`):** enforce `#![forbid(unsafe_code)]`, zero `.unwrap()`/`.expect()`, no `bincode`/`rkyv`, deny-by-default `Visibility::Server`, and strictly read-only legacy ingestion. All 6 workspace crates pass `cargo clippy --workspace --all-targets -- -D warnings` with **`0` warnings**.
- **Atomic saves:** Parser saves (`doc.rs`) write `<path>.synaptix-tmp`, back up into `<parent>/.synaptix-backup/<name>.<unix_secs>.bak`, and rename atomically. Sprite saves (`format.rs`) now use atomic `write_atomic_bytes` (`.synaptix-tmp.<pid>` + rename) across `dds`, `bmp`, `png`, and `spr`. `localize.rs` enforces `guard_protected_datatable_write()` on all write APIs. Never run save tests directly against `RFO_AoP_415/Client/DataTable/*`.
- **NO-GO on 11 `examples/*.rs`:** One-off utilities under `crates/{synaptix-parser,synaptix-studio}/examples/` hardcode mutating `RFO_AoP_415`, `TW 455`, `_synaptix_backup_455`, stale spaced `Synaptix Studio\`, retired `Synaptix SpriteStudio\`, and personal paths — never run blindly against live data.
- **Licensing & release security hygiene:**
  - `license.rs` (`SynaptixLicense v1`, zero `nyx-dev.my.id` refs) has zero `.unwrap()`/`.expect()` (`panic = "abort"` safe); `delete_local_key()` removes only `license.dat` and MUST preserve the monotonic `.rev` floor in `%APPDATA%\SynaptixStudio\license\`. Never commit or log real machine HWIDs or secrets.
  - `security.rs` anti-debugger loop runs only in release builds (`#[cfg(not(debug_assertions))]`).
- **`backup.bat` side effect:** writes `Synaptix_Studio_Backup.zip` to monorepo root (gitignored) and includes `'docs'` (`backup.bat:14`).
- **Single-door deploy law (`SynaptixGuard/{content,prebuilt,release}/` -> `deploy.bat` -> `RFO_AoP_415/`):** `SynaptixGuard/Tools/New-ReleasePackage.ps1` wipes and rebuilds `SynaptixGuard/release/` from `SynaptixGuard/content/` + `prebuilt/`, and `SynaptixGuard/deploy.bat -Apply` (`Deploy-Release.ps1 -Apply`) mirrors `release/{client,server}` into `RFO_AoP_415/{Client,Server}` by SHA-256 diff. Never write directly into `RFO_AoP_415/{Client,Server}` — stage all Studio DataTable (`.edf`, `ND*.edf`, server `.dat`) and asset (`Chef/`, `item/`, `Character/`, `SpriteImage/`) edits into `SynaptixGuard/content/`, package via `New-ReleasePackage.ps1 -SkipBuild`, and deploy exclusively through **`SynaptixGuard/deploy.bat`**.
