---
owner: auth-launcher
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/Cargo.toml
  - SynaptixAuthServer/authserver.sample.toml
  - SynaptixAuthServer/crates/auth-core/src/license.rs
  - SynaptixAuthServer/crates/auth-db/src/pg_repo.rs
  - SynaptixAuthServer/crates/auth-core/src/zone_listener.rs
  - SynaptixAuthServer/crates/auth-api/src/lib.rs
---

# AuthServer Crates and Storage

Unified Rust replacement (`v0.1.0`, edition `2021`) for retired `LoginServerSD` + `AccountServerSD`.

## Workspace Members (`SynaptixAuthServer/Cargo.toml`)

- Workspace dependency `synaptix-license-core` (`path = "../SynaptixLicense/crates/synaptix-license-core"`, `features = ["hwid", "fetch"]` at `Cargo.toml:54`).
- `crates/auth-crypto` — `CryptKey`, `CalcCodeKey` (`0x12AB34CC`), `AccountSystem.bin` AES-128-CBC + SHA-256, `ECIES<secp256k1>`, Ed25519 signing, RFC 6238 TOTP + OTP + backup codes.
- `crates/auth-proto` — binary codecs for Login (`10001`, `[21, x]`) and ZoneServer (`29000`, `[1, x]`, `[20, 1]`, `[50, x]`).
- `crates/auth-config` — `authserver.toml` loader (incl. `[license]` block in `authserver.sample.toml:108-119`, `lib.rs:286-349`), legacy `.ini` auto-importer (`import_from_dir_with_max_users`), persistent firewall rules, `SignedLauncherHub`. (`nation_code` defaults to `"RU"` and is unused at runtime.)
- `crates/auth-db` — `sqlx` PostgreSQL 17 async repo, Argon2id hashing, `InMemoryAuthRepository` (`--mock-db`). **6 embedded migrations (`0001`–`0006` in `pg_repo.rs`)**: `0006_security_hardening_v2.sql` persists `totp_last_step`, widens `totp_secret`/`totp_pending_secret` to `TEXT` (AES-256-GCM), and adds partial unique index `uq_account_tokens_active`.
- `crates/auth-core` — unified session/world state machine, `license.rs` (`SynaptixLicense v1` startup + 6h refresher + `max_users` clamping), `TrafficGuard`, Dev-Account (`!`) IP whitelist, `lettre` SMTP + local outbox (redacts OTPs/bodies whenever `smtp.enabled = true`, even on `SMTP_FAILED`), Discord webhooks.
- `crates/auth-api` — `axum` REST + WS (`/api/v1/*`, admin-only `GET /api/v1/license/status` at `lib.rs:528-530`, `/ws/v1/live`), public `GET /healthz`, Launcher Hub (`/launcher/*`, `/patches/*`), `/metrics`, `/api/v1/client/*`.
- `bins/synaptix-authd` — headless daemon (`main.rs:233-286` verifies license before binding listeners; `panel/src-tauri` is a standalone workspace, excluded here).

## Database Boundary & `[cash_db_info]`

- PostgreSQL 17 (`synaptix_auth`, port `5432`) serves AuthServer only. MS SQL Server (`RF_World`) is used by `ZoneServer` (and Website), not `auth-db`.
- `[cash_db_info]` IS actively sent to `ZoneServer` via `[1, 31]` → `[1, 32]` (`zone_listener.rs`, all 6 fields).
