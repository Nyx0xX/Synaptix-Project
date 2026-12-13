# Synaptix-AuthServer

Unified, cross-platform **Rust** replacement for `LoginServerSD` + `AccountServerSD` (RF Online 4.15), paired with a decoupled **Tauri v2 + Svelte 5** Windows VPS Control Panel (`panel/`), a **Discord Bot v2 + Web Ticket Bridge** (`discord-bot/`), and 1-click operational tooling (`Synaptix-Manager.bat`, `ops/`).

## Workspace Crates & Components

- `crates/auth-crypto`: `CryptKey` field obfuscation, `CalcCodeKey` (`0x12AB34CC`), `AccountSystem.bin` AES-128-CBC + SHA-256 `HASH_VERIFY`, Crypto++ 5.x wire-compatible `ECIES<secp256k1>`, Ed25519 signing for `Synaptix Launcher`, and RFC 6238 TOTP 2FA + 6-digit OTP + one-time backup codes.
- `crates/auth-proto`: 1:1 binary wire codecs for Public Login (`10001`, `[21, x]`) and Private ZoneServer (`29000`, `[1, x]`, `[20, 1]`, `[50, x]`).
- `crates/auth-config`: `authserver.toml` config (`[server]`, `[security]`, `[database]`, `[cash_db_info]`, `[[worlds]]`, `[launcher_hub]`, `[alerts]`, `[smtp]`), legacy C++ `.ini` auto-importer, persistent firewall rules, and Launcher Hub signed remote config store.
- `crates/auth-db`: Pure-Rust **PostgreSQL 17 (`sqlx`)** async repository with embedded versioned migrations (`0001`–`0005`, tracked in `schema_migrations`) and **Argon2id** password hashing, plus `InMemoryAuthRepository` for `--mock-db` testing. *(Note: MS SQL Server is only used by `ZoneServer` for `RF_World`, not `auth-db`.)*
- `crates/auth-core`: Zero-hop unified session/world state machine, `TrafficGuard` rate-limiter/firewall, Dev-Account (`!`) IP Whitelist Guard, Hybrid Mailer (`lettre` SMTP + local Dev Outbox), Discord Webhook alerts, and background reapers.
- `crates/auth-api`: `axum` REST + WebSocket Control API (`/api/v1/*`, `/ws/v1/live`), public Launcher Hub & Static Patch CDN (`/launcher/race-online.json`, `/launcher/remote.json`, `/launcher/remote.json.sig`, `/patches/*`), Prometheus `/metrics`, and self-service client identity/2FA/PIN endpoints (`/api/v1/client/*`).
- `bins/synaptix-authd`: Headless daemon binary.
- `panel/`: Decoupled Tauri v2 + Svelte 5 Control Panel (`SynaptixAuthPanel`) with 1-Click Server Stack supervisor (PostgreSQL 17 + `synaptix-authd` + Discord Bot), Patch/Launcher publisher, and DB backups.
- `discord-bot/`: Reforged Faith Discord Bot v2 (Smart Agreement T&C 18+, Auto-Announce Chip War sessions Morning/Afternoon/Night, `/status`, `/chipwar`, `/link`, `/unlink`, `/race`, private Support Tickets with Claim/Reply/Resolve/Transcript/Close, and localhost HTTP Ticket Bridge at `127.0.0.1:28085`).

## Quick Start & Operations

```powershell
# 1. Interactive 1-Click Live Monitor & Stack Control (PostgreSQL 17 + synaptix-authd + Discord Bot)
.\Synaptix-Manager.bat

# 2. Build & test the Rust workspace
cargo test --workspace
cargo build --release

# 3. Run synaptix-authd directly with PostgreSQL 17
.\target\release\synaptix-authd.exe --config authserver.toml

# 4. Run offline without PostgreSQL - TEST ONLY (seeded accounts: test1/test1, test2/test2, !gm/gmpw)
.\target\release\synaptix-authd.exe --mock-db

# 5. Run Live E2E Verification & Production Readiness Audit
powershell -NoProfile -ExecutionPolicy Bypass -File .\ops\Test-LiveE2E.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\ops\Audit-ProductionReadiness.ps1
```

For Windows VPS deployment (SMTP, Reverse Proxy TLS, Firewall rules, and Scheduled Tasks via `ops/Install-VpsTasks.ps1`), see [docs/PRODUCTION_READINESS.md](docs/PRODUCTION_READINESS.md).
