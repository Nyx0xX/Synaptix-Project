---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/ops
  - SynaptixLauncher/Tools
  - README.md
---

# AuthServer & Launcher Build, Test, and Ops Commands

## SynaptixAuthServer

```powershell
cargo test --manifest-path "SynaptixAuthServer\Cargo.toml" --workspace
cargo build --manifest-path "SynaptixAuthServer\Cargo.toml" --release
node --check "SynaptixAuthServer\discord-bot\bot.mjs"
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixAuthServer\ops\Audit-ProductionReadiness.ps1"
```

- **Control Panel (`SynaptixAuthServer\panel`):** `npm run check`, `npm run build`, `npm run tauri -- dev|build`, or raw `npm run build; cargo build --manifest-path "SynaptixAuthServer\panel\src-tauri\Cargo.toml" --release --features custom-protocol`.
- **Ops & stack scripts:** `Synaptix-Manager.bat`, `ops/{_SynaptixPaths,Start-AllServers,Stop-AllServers,Status-AllServers,Synaptix-Manager,Install-VpsTasks,Uninstall-VpsTasks,Invoke-PgBackup,Invoke-WorldBackup,Test-LiveE2E}.ps1`. Offline test ONLY: `synaptix-authd.exe --mock-db`.
- **Production VM (`reforged-faith-id-01`, `2026-12-26`):** `https://api.reforgedfaith.id` (Caddy 4-prefix allowlist: `/healthz`, `/api/v1/client/*`, `/launcher/*`, `/patches/*`; all admin/billing routes return `404`), public TCP `play.reforgedfaith.id:10001` (Login) / `:27780` (Zone Gate); atomic update & CI blueprint in `SynaptixAuthServer/docs/LINUX_DEPLOYMENT.md` (cross-ref [../../../governance/production-vm-and-deploy.md](../../../governance/production-vm-and-deploy.md)).
- **PostgreSQL path (`_SynaptixPaths.ps1`, `supervisor.rs`):** `D:\Apps\PostgreSQL\17\{bin,data}` primary, `C:\Program Files\PostgreSQL\17\{bin,data}` fallback, overridable via `SYNAPTIX_PG_BIN` / `SYNAPTIX_PG_DATA`.

## SynaptixLauncher

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixLauncher\Tools\Test-FileSize.ps1"
Set-Location "SynaptixLauncher"; npm run check; npm run build; Set-Location ".."
cargo test --manifest-path "SynaptixLauncher\Cargo.toml" --workspace
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixLauncher\Tools\New-LauncherPackage.ps1"
```

- **Patch/update tooling:** `Tools/{New-PatchManifest,Sign-PatchManifest,New-LauncherUpdate}.ps1`, `Tools/Launcher.ini.sample` (debug-only). `SynaptixGuard/Tools/Publish-LauncherConfig.ps1` is superseded for AuthServer-hosted Hub (retained only for legacy static-repo staging via `New-LauncherUpdate.ps1`).
