---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/authserver.sample.toml
  - SynaptixAuthServer/crates/auth-config/src/stores.rs
  - SynaptixAuthServer/crates/auth-api/src/lib.rs
  - SynaptixAuthServer/ops/Audit-ProductionReadiness.ps1
  - SynaptixLauncher/src-tauri/remote_pubkey.hex
  - SynaptixLauncher/src-tauri/endpoints.json
---

# AuthServer ↔ Launcher: Signed Remote Config

## Public Launcher Hub Endpoints (`crates/auth-api/src/lib.rs`)

- `GET /healthz`, `GET /launcher/race-online.json`, `GET /launcher/remote.json`, `GET /launcher/remote.json.sig`, `GET /patches/*`, plus self-service `/api/v1/client/*`.

## `remote.json` Schema & Ed25519 Pairing

- **Schema (`stores.rs`, `remote.rs`):** `{ theme?, news: [{tag,date,title,body,url}], gates: [{name,ip,port}], login_ip?, login_port?, patch_url?, race_online_url?, website_url?, discord_url?, support_url?, register_url?, forgot_url?, launcher_version?, launcher_update?: {version,url,size,sha256}, revision: u64, expires_at: u64 }`.
- **Fetch limits:** `<= 256 KiB`, `5s` timeout, `0` redirects; non-loopback hosts MUST use `https://`.
- **Key pairing:** Server private key `SynaptixAuthServer/Initialize/launcher_ed25519.key` (auto-generated ONLY on `NotFound`; startup aborts if corrupt) MUST match Launcher's embedded `SynaptixLauncher/src-tauri/remote_pubkey.hex` (verified by `Audit-ProductionReadiness.ps1`).
- **Baked endpoints:** Release Launcher ignores `Launcher.ini` and uses compiled-in `src-tauri/endpoints.json` (currently dev loopback — must swap before prod, `CTR-010`). `.gitattributes -text` for `remote.json`/`*.sig` applies only to legacy static-repo staging (`Publish-LauncherConfig.ps1`).
