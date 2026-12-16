---
owner: auth-launcher
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/authserver.sample.toml
  - SynaptixAuthServer/ops/Install-VpsTasks.ps1
  - SynaptixAuthServer/crates/auth-core/src/license.rs
  - SynaptixAuthServer/crates/auth-core/src/zone_listener.rs
  - SynaptixAuthServer/crates/auth-api/src/lib.rs
  - SynaptixAuthServer/crates/auth-config/src/stores.rs
---

# AuthServer Security Invariants and NO-GOs

- **SynaptixLicense v1 enforcement (`license.rs`, `main.rs:233-286`):** Blocking startup verification + 6h (`21_600s`, min `60s`) background refresher checking VPS HWID + 72h signed cache (`auth-server-license`) and dual gate `res.is_allowed() && products.auth_server.enabled`. Fail-closed in prod (`--mock-db` bypasses ONLY when `customer_id` is empty); logs/API expose `mask_hwid` only (custom `Debug` redacts raw HWID). When inactive, blocks both TCP `10001` logins (`login_ret = 4`, never `6`) and HTTP `/api/v1/client/login` (`503 license.inactive`).
- **Never run VPS tasks as `SYSTEM`:** `Install-VpsTasks.ps1` rejects blank or `SYSTEM` `-RunAsUser` (PostgreSQL refuses `SYSTEM`); registers 5 `Limited` tasks (`Synaptix-{PostgreSQL17,AuthServer,DiscordBot,DailyAuthBackup,World-Backup}`).
- **Zone caps & timers (`zone_listener.rs`, `engine.rs`):** `clamp_zone_max_users_with_cap` enforces `1..=min(2532, license.products.auth_server.max_users)` across startup, `add_world`, `[1, 1]` `OpenWorld`, API, INI import, and 6h license refresh; `ZONE_HANDSHAKE_TIMEOUT = 15s`, `ZONE_IDLE_TIMEOUT = 120s`, ping jitter warn `> 15s`, `MAX_ZONE_GLOBAL_CONNS = 64`, `MAX_ZONE_PER_IP_CONNS = 16`; pre-`OpenWorld` opcodes other than `Ping`/`OpenWorld` are ignored.
- **Auth & network NO-GOs (`auth-api/src/lib.rs`):**
  - Fail-closed right-to-left `X-Forwarded-For` (`trusted_proxy_cidrs`, `400 account.invalid_forwarded_for`); native IPv6 rejected (`403 account.ipv6_unsupported` / TCP drop).
  - `/ws/v1/live` accepts ONLY `Authorization: Bearer` or single-use 30s `?ticket=` (`POST /api/v1/ws/ticket`) — never `?token=`.
  - Scoped `bot_bearer_token` (5 routes) & `metrics_bearer_token` (`/metrics`); `> 20` 401s/60s → `429`.
  - Empty `zone_allowed_cidrs` refuses all ZoneServers; keep `require_dev_ip_whitelist = true`; never use `--mock-db` in prod.
- **Crypto, TOTP & wire NO-GOs:**
  - `SignedLauncherHub::load_or_init` auto-generates `launcher_ed25519.key` ONLY on `NotFound` and refuses startup on corrupt key; pubkey must match `SynaptixLauncher/src-tauri/remote_pubkey.hex`.
  - TOTP secrets encrypted at rest with AES-256-GCM (`SYNAPTIX_TOTP_KEY` / `[security].totp_encryption_key`) + persistent `totp_last_step` replay guard. TCP `10001` rejects 2FA accounts (`ret_code = 4`); `MAX_TOKEN_ATTEMPTS = 5`; passwords 6..64 printable ASCII.
  - **Wire NO-GO (`login_wire.rs`):** NEVER emit `login_ret = 6` on `[21, 4]` errors — both Launcher and Client Rebuild treat `0 | 6` as SUCCESS.
- **Secret files:** Never commit `authserver.toml`, `discord*_bot.env`, `Initialize/launcher_ed25519.key`, `firewall_rules.json`, `launcher_remote.json{,.sig}`, or `logs/mail_outbox.jsonl` (`crates/auth-api/logs/` is `cargo test` CWD).
