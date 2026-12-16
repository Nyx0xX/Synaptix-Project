# AuthServer & Launcher Domain Index

> Track 2 (`SynaptixAuthServer/` + `SynaptixLauncher/`, single owning dev).

| Path | Open when... | Approx. |
|---|---|---|
| [auth-server/INDEX.md](./auth-server/INDEX.md) | Working on `synaptix-authd` Rust crates, PostgreSQL migrations, Tauri panel, or Discord bot | ~6 lines |
| [launcher/INDEX.md](./launcher/INDEX.md) | Working on `SynaptixLauncher` Rust/Tauri/Svelte code, themes, or 32-bit `i686` builds | ~6 lines |
| [build-deploy/commands-and-ops.md](./build-deploy/commands-and-ops.md) | Running build, test, panel build, VPS readiness audit, or packaging scripts | ~38 lines |
| [invariants/authserver-security.md](./invariants/authserver-security.md) | Checking AuthServer caps, XFF/IPv6, bearer scopes, TOTP/wire NO-GOs, or VPS/PG rules | ~32 lines |
| [invariants/launcher-security.md](./invariants/launcher-security.md) | Checking Launcher `safe_fs`, `SynaptixLicense v1` gate, HTTPS/loopback, `endpoints.json`, WebView2, or manifest NO-GOs | ~24 lines |
