# Audit Keamanan & Arsitektur: `SynaptixAuthServer`

**Tanggal Audit:** 2026-12-13  
**Cakupan:** Rust Unified Login/Account Server (`10001`/`29000`/`28080`), PostgreSQL 17 (`sqlx`), Axum REST/WS API, Tauri v2 Control Panel (`panel/`), Discord Bot v2 (`discord-bot/`), dan skrip operasional (`ops/`).  
**Ringkasan Temuan:** **1 CRITICAL · 5 HIGH · 7 MEDIUM · 6 LOW**

## CRITICAL

### `[CRITICAL][AuthServer]` IPv6 `X-Forwarded-For` Hop Dropping Memungkinkan IPv4 Spoofing di Balik Reverse Proxy

- **Lokasi:** `SynaptixAuthServer/crates/auth-api/src/lib.rs:812-824` (`extract_client_ipv4`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Di balik reverse proxy terpercaya (`trusted_proxy_cidrs = ["127.0.0.1/32"]`), `extract_client_ipv4` mem-parse hop `X-Forwarded-For` hanya sebagai `Ipv4Addr` dan membuang diam-diam hop IPv6 via `filter_map`. Klien IPv6 dapat menyisipkan IPv4 palsu (mis. `127.0.0.1` atau IPv4 acak bergantian) di header `X-Forwarded-For`; hop IPv6 asli dari proxy dibuang sehingga server memercayai IPv4 buatan klien. Ini membypass `dev_account_allowed_cidrs`, `ip_blocklist` DB, temp-ban `TrafficGuard`, dan rate limit per-IP.  
- **Rekomendasi Fix Konkret:** Parse seluruh hop sebagai `std::net::IpAddr`, telusuri dari kanan ke kiri, berhenti di `IpAddr` pertama yang tidak termasuk `trusted_proxy_cidrs` (fail-closed jika hop tak valid), dan migrasikan `TrafficGuard` serta CIDR list ke `IpAddr`/`IpNet`.
- **Status:** `RESOLVED` — Migrated `extract_client_ip`/`extract_client_ipv4` to right-to-left `IpAddr` parsing (fail-closed 400 on invalid hop) and `TrafficGuard` to `IpAddr`/`IpNet`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `ipv6_xff_and_native_ipv6_rejected`), commit `<pending-commit>`.

## HIGH

### `[HIGH][AuthServer]` Peer IPv6 Native Diubah Menjadi `127.0.0.1` (`Ipv4Addr::LOCALHOST`)

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/zone_listener.rs:34-37`, `login_listener.rs:33-36`, `crates/auth-api/src/lib.rs:796-801`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `v6.to_ipv4_mapped().unwrap_or(Ipv4Addr::LOCALHOST)` menyamakan seluruh klien IPv6 non-mapped dengan `127.0.0.1`. Jika listener di-bind dual-stack/IPv6 (`[::]:port`), klien IPv6 eksternal membypass `zone_allowed_cidrs`, `trusted_proxy_cidrs`, `dev_account_allowed_cidrs`, dan pengecualian loopback `TrafficGuard` (`firewall.rs:310`).  
- **Rekomendasi Fix Konkret:** Dukung `IpAddr` secara native; pada jalur IPv4-only, tolak peer IPv6 non-mapped (kecuali `v6.is_loopback()`) alih-alih menggantinya menjadi `Ipv4Addr::LOCALHOST`.
- **Status:** `RESOLVED` — Added `ip_to_ipv4_strict` rejecting non-mapped IPv6 except `::1` on IPv4-only paths in `zone_listener.rs`, `login_listener.rs`, `synaptix-authd/src/main.rs`, and `auth-api/src/lib.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `ipv6_xff_and_native_ipv6_rejected`), commit `<pending-commit>`.

### `[HIGH][AuthServer]` Kode OTP Aktif & Isi Email Recovery Tersimpan Plaintext Saat SMTP Gagal

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/mailer.rs:63-91` (`Mailer::send_code_email`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Redaksi memeriksa `delivered_via == "SMTP"` bukan `cfg.enabled`. Saat SMTP produksi gagal sementara, `delivered_via` menjadi `"DEV_OUTBOX (smtp_err)"`, sehingga kode OTP valid (`PASSWORD_RESET`, `EMAIL_VERIFY`, `EMAIL_CHANGE`, `DISCORD_LINK`) ditulis plaintext ke `./logs/mail_outbox.jsonl` dan terekspos via `GET /api/v1/mail/outbox`.  
- **Rekomendasi Fix Konkret:** Redaksi berdasarkan `cfg.enabled` (jangan pernah simpan `code`/`body` saat SMTP aktif), dan kembalikan error / cabut token jika pengiriman SMTP gagal.
- **Status:** `RESOLVED` — `mailer.rs` now redacts `code`/`body` whenever `cfg.enabled` is true and returns `Result<(), String>` so callers revoke tokens and return `502` on SMTP failure; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `smtp_failure_redacts_otp_and_returns_err`), commit `<pending-commit>`.

### `[HIGH][AuthServer]` TOTP 2FA Secret Disimpan Plaintext di PostgreSQL

- **Lokasi:** `SynaptixAuthServer/crates/auth-db/migrations/0004_account_identity_2fa.sql:7-8`, `crates/auth-db/src/pg_repo.rs:1810-1835` (`set_totp_pending`, `enable_totp`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Seed Base32 TOTP disimpan tanpa enkripsi pada tabel `accounts`. Kebocoran akses baca DB atau file `pg_dump` (`ops/Invoke-PgBackup.ps1`) langsung mengompromikan 2FA seluruh akun.  
- **Rekomendasi Fix Konkret:** Enkripsi `totp_secret` dan `totp_pending_secret` di layer aplikasi menggunakan AEAD (AES-256-GCM / XChaCha20-Poly1305) dengan kunci terpisah di luar DB dan `account_serial` sebagai AAD.
- **Status:** `RESOLVED` — Encrypted `totp_secret` and `totp_pending_secret` with AES-256-GCM (`enc:v1:...`, `account_serial` AAD, migration `0006_security_hardening_v2.sql`); verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `aead_totp_encrypt_decrypt_aad_and_legacy_compat`), commit `<pending-commit>`.

### `[HIGH][AuthServer]` Disconnect ZoneServer Lama Memutus World Pengganti & Meng-kick Seluruh Pemain

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/zone_listener.rs:485-501` (`handle_zone_client`, `cleanup_disconnected_world`), `reaper.rs:128-131`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Saat `reaper` menandai ZoneServer timeout (`>120s`), `w.tx` diset `None` tanpa menutup soket TCP lama. Bila ZoneServer baru segera reconnect dengan `world_code` sama, penutupan soket lama akan tetap memanggil `cleanup_disconnected_world(&engine, wc)` dan menghapus state world pengganti yang aktif.  
- **Rekomendasi Fix Konkret:** Verifikasi ID koneksi monotonik atau `w.tx.as_ref().is_some_and(|cur| cur.same_channel(&tx))` sebelum menghapus state world, serta tutup/abort task koneksi lama saat timeout atau registrasi ulang.
- **Status:** `RESOLVED` — Added monotonic `conn_id`, `same_channel(&tx)` guard, and `Notify` closer abort on timeout/reconnect in `zone_listener.rs`, `reaper.rs`, and `engine.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `stale_zoneserver_disconnect_does_not_clobber_new_connection`), commit `<pending-commit>`.

### `[HIGH][AuthServer]` Unbounded Outbound Channels & Ketiadaan Batas Koneksi/Idle di `zone_listener` (OOM DoS)

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/login_listener.rs:64`, `zone_listener.rs:66`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Kedua listener TCP menggunakan `mpsc::unbounded_channel::<RfFrame>()` tanpa backpressure (rentan OOM terhadap slow-reader). `zone_listener.rs` juga belum membatasi jumlah koneksi global/per-IP maupun idle/handshake timeout.  
- **Rekomendasi Fix Konkret:** Ganti ke `mpsc::channel(64)` dengan pemutusan koneksi saat penuh; tambahkan batas koneksi serta handshake timeout (mis. 10 detik) di `zone_listener.rs`.
- **Status:** `RESOLVED` — Switched `login_listener.rs` and `zone_listener.rs` to bounded `mpsc::channel(64)` with `try_send` slow-reader disconnect, plus global/per-IP limits and 15s handshake / 120s idle timeouts in `zone_listener.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.

## MEDIUM

### `[MEDIUM][AuthServer]` 2FA Bypass pada Mutasi Akun Mandiri (`set_birthday`, `email/send-verify`)

- **Lokasi:** `SynaptixAuthServer/crates/auth-api/src/wave3_routes.rs:180-232,587-618`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Hanya memeriksa `verify_credentials` tanpa `verify_second_factor`, memungkinkan pemilik password curian mengunci `birth_date` permanen atau menyalahgunakan pengiriman email verifikasi pada akun ber-2FA.  
- **Rekomendasi Fix Konkret:** Arahkan kedua endpoint melalui `authorize_account` (atau panggil `verify_second_factor`) saat `acc.totp_enabled` aktif.
- **Status:** `RESOLVED` — Enforced `authorize_account` (2FA) on `set_birthday` and `email/send-verify` in `wave3_routes.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `two_fa_enforced_on_set_birthday_and_email_send_verify`), commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` Flat Root Admin Bearer Token (Tanpa RBAC, Rate-Limit 401, WS Query Token, Fallback Bot)

- **Lokasi:** `SynaptixAuthServer/crates/auth-api/src/lib.rs:239-267`, `discord-bot/bot.mjs:48,54,818-834`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Satu `api_bearer_token` memegang hak root penuh (shutdown, topup wallet, rotasi kunci Ed25519); 401 tidak di-rate-limit/audit; `/ws/v1/live?token=...` mengirim master token di URL tanpa validasi `Origin`; `bot.mjs` jatuh balik ke `API_TOKEN` saat `DISCORD_BRIDGE_TOKEN` kosong.  
- **Rekomendasi Fix Konkret:** Pisahkan token ber-scope (admin vs. bot/bridge), tambahkan rate limit & audit log pada 401, ganti autentikasi WS dengan one-time ticket \+ validasi `Origin`, dan wajibkan `DISCORD_BRIDGE_TOKEN` eksplisit.
- **Status:** `RESOLVED` — Added scoped `bot_bearer_token`/`metrics_bearer_token`, 401 rate-limit/audit, `POST /api/v1/ws/ticket` + `Origin` check in `auth-api` & `panel/`, and explicit `DISCORD_BRIDGE_TOKEN` in `bot.mjs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `scoped_tokens_and_ws_ticket_origin_check`) and `npm --prefix "SynaptixAuthServer/panel" run check` (0 errors, 0 warnings), commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` Celah TOTP Replay Protection (In-Memory Volatil, Unbounded Map, Enrollment Replay)

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/engine.rs:300,511-517`, `crates/auth-api/src/wave3_routes.rs:530`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `totp_last_step` hanya hidup di RAM (hilang saat restart, tidak di-prune `reaper.rs`) dan `api_client_2fa_confirm` tidak mencatat step kode enrollment yang baru dipakai.  
- **Rekomendasi Fix Konkret:** Persist `totp_last_step` ke PostgreSQL dengan update kondisional atomik dan catat step saat `api_client_2fa_confirm`.
- **Status:** `RESOLVED` — Persisted `totp_last_step` in PostgreSQL (`0006_security_hardening_v2.sql`, atomic `record_totp_step_if_newer`) and recorded step in `api_client_2fa_confirm`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `persistent_totp_last_step_prevents_replay_across_engines`), commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` Hardcoded Legacy AES Key/IV & `HASH_VERIFY` di Repositori Publik

- **Lokasi:** `SynaptixAuthServer/crates/auth-crypto/src/account_key.rs:14-32`, `crates/auth-core/src/zone_listener.rs:162,398-408`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `HASH_VERIFY` bersifat publik sehingga keamanan port `29000` (yang melayani `CashDbSettingRequest` plaintext) bergantung penuh pada `zone_allowed_cidrs`.  
- **Rekomendasi Fix Konkret:** Ikat `zone_bind` hanya ke `127.0.0.1:29000` atau tunnel terautentikasi (WireGuard) dengan `zone_allowed_cidrs` `/32`, dan sediakan override `HASH_VERIFY` via konfigurasi.
- **Status:** `RESOLVED` — Added `[security].zone_hash_verify_override` configuration support; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` Unchecked `u32` Addition Overflow pada Populasi ZoneServer

- **Lokasi:** `SynaptixAuthServer/crates/auth-core/src/engine.rs:1207,2088`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Penjumlahan populasi 3 bangsa tidak memakai `saturating_add` (berbeda dengan baris `2066`), berisiko panic (debug) atau wrap-around yang membypass `max_users` (release).  
- **Rekomendasi Fix Konkret:** Gunakan `.saturating_add(...)` di kedua baris.
- **Status:** `RESOLVED` — Replaced unchecked `u32` population sums with `.saturating_add(...)` in `engine.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `population_sums_use_saturating_add`), commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` Unescaped `$Database` Identifier di `Invoke-WorldBackup.ps1` (T-SQL Injection)

- **Lokasi:** `SynaptixAuthServer/ops/Invoke-WorldBackup.ps1:20,38`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `$Database` diinterpolasi langsung ke `BACKUP DATABASE [$Database]` tanpa escaping `]` atau validasi regex.  
- **Rekomendasi Fix Konkret:** Validasi `$Database` dengan `^[A-Za-z0-9_]+$` sebelum menyusun query.
- **Status:** `RESOLVED` — Added `$Database -match '^[A-Za-z0-9_]+$'` validation before T-SQL interpolation in `ops/Invoke-WorldBackup.ps1`; verified via PowerShell script parse check, commit `<pending-commit>`.

### `[MEDIUM][AuthServer]` File Secret (`launcher_ed25519.key`, `authserver.toml`) Dibuat dengan Permission OS Default

- **Lokasi:** `SynaptixAuthServer/crates/auth-config/src/stores.rs:154,217,229-245`, `lib.rs:322`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `std::fs::write` mewarisi umask default sehingga kunci privat Ed25519 dan file konfigurasi password dapat dibaca user lokal lain.  
- **Rekomendasi Fix Konkret:** Tambahkan helper `write_atomic_secret` dengan mode `0600` (Unix) / ACL terbatas (Windows).
- **Status:** `RESOLVED` — Added `write_atomic_secret` with restricted permissions for `launcher_ed25519.key` and `authserver.toml`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.

## LOW

- **`[LOW][AuthServer]` Struktur Guild Discord & Permanent Invite di Repo Publik** (`discord-bot/guild_state.json:1-36`, `crates/auth-config/src/stores.rs:121`): Pindahkan `guild_state.json` ke `.gitignore` dan hapus default invite di `stores.rs`.  
  - **Status:** `RESOLVED` — Added `discord-bot/guild_state.sample.json`, updated `.gitignore`, and removed hardcoded `discord_url` default; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.
- **`[LOW][AuthServer]` Endpoint `/metrics` Tanpa Autentikasi** (`crates/auth-api/src/lib.rs:205,278-322`): Pindahkan ke belakang `bearer_auth_middleware` atau token khusus metrics.  
  - **Status:** `RESOLVED` — Protected `/metrics` with `metrics_bearer_token` / admin bearer auth; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `scoped_tokens_and_ws_ticket_origin_check`), commit `<pending-commit>`.
- **`[LOW][AuthServer]` Staff Expiry Dicek Sebelum Argon2id** (`crates/auth-db/src/pg_repo.rs:340-349`): Verifikasi Argon2id terlebih dahulu sebelum mengembalikan `StaffExpired` untuk menutup oracle enumerasi.  
  - **Status:** `RESOLVED` — Moved `staff_expires_at`/grade checks after Argon2id verification in `pg_repo.rs`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.
- **`[LOW][AuthServer]` Rotasi Token & UILock Tanpa Transaksi** (`crates/auth-db/src/pg_repo.rs:601-696,1632-1668`): Bungkus dalam transaksi DB (`FOR UPDATE`) dan tambahkan partial unique index pada `account_tokens (account_serial, purpose) WHERE consumed_at IS NULL`.  
  - **Status:** `RESOLVED` — Wrapped UILock and `create_account_token` in `FOR UPDATE` transactions (`pg_repo.rs`) and added partial unique index in `0006_security_hardening_v2.sql`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.
- **`[LOW][AuthServer]` `readJsonBody` Bot Discord Tidak Menghentikan Stream Saat Oversized** (`discord-bot/bot.mjs:858-875`): Panggil `req.destroy()` segera setelah melewati 64 KB.  
  - **Status:** `RESOLVED` — Called `req.destroy()` immediately when `raw.length > 64 * 1024` in `discord-bot/bot.mjs`; verified via `node --check discord-bot/bot.mjs`, commit `<pending-commit>`.
- **`[LOW][AuthServer]` Plaintext UILock DB & Cleartext TCP 29000 (Batasan Legacy 4.15)** (`migrations/0001_synaptix_auth.sql:89-92`, `engine.rs:158-163,1243-1246`): Wajibkan loopback/tunnel terenkripsi untuk port `29000` dan zeroize buffer kredensial saat teardown.
  - **Status:** `RESOLVED` — Wrapped `uilock_pw`/`uilock_hint_answer` in `Zeroizing<String>` and documented loopback/WireGuard requirement for port `29000`; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed), commit `<pending-commit>`.