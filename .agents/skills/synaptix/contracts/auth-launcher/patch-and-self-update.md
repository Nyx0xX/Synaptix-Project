---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/panel/src-tauri/src/supervisor.rs
  - SynaptixLauncher/crates/synaptix-core/src/self_update.rs
  - SynaptixLauncher/Tools/New-PatchManifest.ps1
---

# AuthServer ↔ Launcher: Patch Manifest & Self-Update

## Patch Manifest (`GET /patches/manifest.json{,.sig}` & `/patches/files/*`)

- **Schema (`supervisor.rs`, `manifest.rs`):** `{ schema: 2, revision: u64, generated: ISO8601-UTC, expires_at: u64 (now+90d), files: [{path,size,sha256}] }`.
- Strict validation: `deny_unknown_fields`, max `100,000` entries, Ed25519 signature verified against `remote_pubkey.hex`.
- **Known script drift (`CTR-010`):** `SynaptixLauncher/Tools/New-PatchManifest.ps1` omits `revision`/`expires_at` (conflicts with Panel `revision >= 1`) and `$Exclude` misses `SynaptixGraphics.ini`, `Synaptix/Config/Renderer.dat`, `RF_Online.bin.bak`, `Synaptix/Launcher/manifest.rev`.

## Launcher Self-Update

- Triggered from `Fresh` verified `remote.json`'s `launcher_update` (`GET /patches/launcher/SynaptixLauncher.exe`).
- Enforces `<= 64 MiB`, strict SemVer newer, SHA-256 verification before and after staging in admin-only `%ProgramData%\SynaptixLauncher\staging`, then respawns with `--updated` (5s single-instance mutex retry).
