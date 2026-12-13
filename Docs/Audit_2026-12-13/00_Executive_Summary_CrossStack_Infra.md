# Synaptix / Reforged Faith Online — Executive Audit Summary, Cross-Stack Parity & Infrastructure

**Tanggal Audit:** 2026-12-13  
**Repositori:** `Nyx0xX/Synaptix-Project` (`main`)  
**Metode:** Read-Only Evidence-Based Source Audit (Phase 1 \+ Phase 2\)

## 1\. Ringkasan Temuan Seluruh Ekosistem

| Produk / Area | CRITICAL | HIGH | MEDIUM | LOW | Total | File Detail |
| :---- | :---: | :---: | :---: | :---: | :---: | :---- |
| **SynaptixAuthServer** | 1 | 5 | 7 | 6 | **19** | `01_SynaptixAuthServer.md` |
| **SynaptixGameGuard (`SynaptixGuard`)** | 6 | 9 | 5 | 1 | **21** | `02_SynaptixGameGuard.md` |
| **SynaptixLauncher** | 1 | 2 | 3 | 3 | **9** | `03_SynaptixLauncher.md` |
| **SynaptixStudio** | 1 | 3 | 2 | 1 | **7** | `04_SynaptixStudio.md` |
| **SynaptixWebsite** | 0 | 4 | 4 | 4 | **12** | `05_SynaptixWebsite.md` |
| **Cross-Stack Parity & Infra (Lintas-Produk)** | 2 | 7 | 4 | 2 | **15** | Bagian 2 & 3 di bawah |

*(Catatan: beberapa temuan lintas-stack yang akarnya berada pada satu produk juga dirujuk di laporan produk terkait agar tim masing-masing komponen bisa langsung mengeksekusi perbaikan.)*

## 2\. Cross-Stack Protocol & Binary Parity

### CRITICAL

#### `[CRITICAL][Parity]` `SynaptixGuard` ModSync Auth Bypass, TCP Framing Desync & NAT IP Collision

- **Lokasi:** `SynaptixGuard/src/server/net/ModSyncServer.cpp:144-180,466-485` (`AsyncSession::ProcessPacket`, `GetSessionByIP`), `SynaptixGuard/src/client/net/ModSyncClient.cpp:48-78` (`ModSyncClient::SendCommand`)  
- **Root Cause & Dampak:**  
  1. `C2S_SESSION_AUTH` (opcode `103`) melewati verifikasi token dan memberi `grade = 2` (Admin) \+ `isPremium = true`.  
  2. Server mengirim balasan 44-byte `S2C_SESSION_AUTH_OK` (opcode `104`), sedangkan `ModSyncClient::SendCommand` langsung `return ok` tanpa membaca balasan tersebut. Perintah berikutnya membaca opcode `104` alih-alih `type + 1`, gagal validasi di baris `70`, dan memutus `g_AuthSocket`.  
  3. `m_SessionMap` dikunci hanya berdasarkan `remoteIP_`, sehingga pemain di balik NAT/warnet saling menimpa sesi.  
- **Rekomendasi Fix:** Validasi token sesi terhadap `SynaptixAuthServer`/ZoneServer; baca dan verifikasi `S2C_SESSION_AUTH_OK` di `ModSyncClient::SendCommand`; ubah kunci map sesi menjadi `(accountSerial, connectionId)`.
- **Status:** `RESOLVED` (Auth bypass & TCP framing desync) — Removed `grade = 2`/`isPremium = true` bypass in `ModSyncServer.cpp` and added 44-byte `S2C_SESSION_AUTH_OK` (`104`) read/validation in `ModSyncClient::SendCommand`; verified via `Test-Repository.ps1`.

#### `[CRITICAL][Parity]` `MountItem455` Divergensi Parsing Efek Client vs. ZoneServer

- **Lokasi:** `SynaptixGuard/src/shared/protocol/MountItem455.h:140-153` (`ConvertMount204ToCloak244Proxy`), `241-247` (`BuildServerCloak544FromMount204`)  
- **Root Cause & Dampak:** Pada RF 4.55 `MountItem`, `src[176]` adalah mode flag (`1 = none`, `2 = active`), bukan jumlah efek. Client mengabaikan `src[176]` dan menyalin seluruh slot `Eff1..4` non-nol, sedangkan server masih memakai `min(src[176], 4)` sehingga membuang efek ke-3 dan ke-4 pada mount ber-3/4 efek (tooltip client tidak cocok dengan stat aktual server). Efek ke-5 (`src[181]`/`+200`) juga terpotong karena `CloakItem` 4.15 hanya mendukung 4 slot.  
- **Rekomendasi Fix:** Samakan loop `BuildServerCloak544FromMount204` dengan `ConvertMount204ToCloak244Proxy` (iterasi `e = 0..3` dan kompaktasi seluruh kode `src[177 + e] != 0` ke offset `408..439`), lalu tambahkan unit test regresi di `ServerTests.cpp`.
- **Status:** `RESOLVED` — Updated `BuildServerCloak544FromMount204` (`MountItem455.h`) to iterate `e = 0..3` and compact all non-zero `src[177 + e]` slots into offsets `408..439`, with regression test in `ServerTests.cpp` (`ServerTests.exe`: 5/5 PASS).

### HIGH

#### `[HIGH][Parity]` Akun Ber-2FA Terkunci dari Website Login/PIN Reset & Aksi Akun Launcher

- **Lokasi:** `SynaptixAuthServer/crates/auth-api/src/lib.rs:91-108,990-1017,1041-1067`, `wave3_routes.rs:59-65,482-503`; `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/game-integration/synaptixAuthClient.ts:236-251,272-288`; `SynaptixLauncher/crates/synaptix-core/src/network/synaptix_account.rs:28-38,155-176`, `synaptix_security.rs:48-52,88-91`  
- **Root Cause & Dampak:** `auth-api` mewajibkan `totp_code` pada login, change-password, reset-pin, dan 2FA setup ketika TOTP aktif, tetapi `synaptixAuthClient.ts` (Website) dan `ChangePasswordReq`/`ResetPinReq`/`totp_setup` (Launcher) tidak mengirimkan field `totp_code`. Pemain yang mengaktifkan 2FA tidak dapat login website, reset PIN, atau ganti password lewat launcher.  
- **Rekomendasi Fix:** Tambahkan field opsional `totp_code` di seluruh DTO/endpoint Website & Launcher beserta alur prompt `2FA_REQUIRED` di UI.
- **Status:** `RESOLVED` (AuthServer, Launcher & Website) — Added optional `totp_code` parity across Launcher (`synaptix_account.rs`, `synaptix_security.rs`, `account_cmd.rs`, `security_cmd.rs`, Svelte UI) and Website (`synaptixAuthClient.ts`, `contracts.ts`, `authRoutes.ts`, `accountRoutes.ts`, `AuthContext.tsx`, `AuthModal.tsx`, `AccountOverviewTab.tsx`); Website verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

#### `[HIGH][Parity]` `discord-bot` Mengirim Webhook Ticket ke Route `platform-api` yang Tidak Ada (HTTP 404\)

- **Lokasi:** `SynaptixAuthServer/discord-bot/bot.mjs:55,819,1335` (`WEB_CALLBACK_URL`), `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts:183-239`  
- **Root Cause & Dampak:** `bot.mjs` mengirim POST ke `/api/v1/internal/discord-tickets/events`, tetapi `platform-api` tidak mendaftarkan router `/api/v1/internal/*`. Semua event sinkronisasi real-time gagal `404` dan hanya tersinkron saat user membuka tiket secara manual (lazy polling).  
- **Rekomendasi Fix:** Implementasikan dan daftarkan `POST /api/v1/internal/discord-tickets/events` di `platform-api` dengan autentikasi `DISCORD_BRIDGE_TOKEN`, atau hapus mekanisme push mati jika sengaja polling-only.
- **Status:** `RESOLVED` (`discord-bot` & `platform-api`) — Made `WEB_TICKET_CALLBACK_URL` opt-in in `discord-bot/bot.mjs` and implemented `POST /api/v1/internal/discord-tickets/events` in `platform-api` (`internalDiscordTicketsRoutes.ts`, mounted in `app.ts`) with timing-safe `DISCORD_BRIDGE_TOKEN` auth and idempotent ticket closure/resolution updates; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

#### `[HIGH][Parity]` `SynaptixLauncher` Mengirim Indeks Array Alih-Alih `World.code` & Frame Legacy `2.2.3.2` Tidak Didukung AuthServer

- **Lokasi:** `SynaptixLauncher/crates/synaptix-core/src/network/synaptix_auth.rs:90-109,147-159`, `packets.rs:26-33`; `SynaptixAuthServer/crates/auth-core/src/engine.rs:1158-1175`, `crates/auth-proto/src/login_wire.rs:96-115`  
- **Root Cause & Dampak:** Launcher menimpa `WorldDto.id` dengan indeks vektor (`0..N-1`) setelah sorting, sehingga `select-world` gagal (`ret_code = 29`) jika `world_code` tidak dimulai dari 0 atau tidak berurutan. Selain itu, mode `2.2.3.2` mengirim payload 13-byte yang ditolak `login_wire.rs` (hanya menerima 53B/27B).  
- **Rekomendasi Fix:** Simpan dan kirim `w.code` asli pada `WorldDto.id`; hapus profil `2.2.3.2` atau tambahkan decoder 13-byte di `login_wire.rs`.
- **Status:** `RESOLVED` — Preserved `World.code` in `responses.rs`, `synaptix_auth.rs`, and `world_cmd.rs`, and removed unsupported `2.2.3.2` legacy frame profile in `packets.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

#### `[HIGH][Parity]` `SynaptixStudio` Belum Memiliki Schema & Converter RF 4.55 `ItemCombine.edf`

- **Lokasi:** `SynaptixGuard/src/client/mods/ItemFormat455Codec.cpp:480-517` vs `SynaptixStudio/crates/synaptix-parser/schemas/rf455/` & `src/item_version.rs:44-84`  
- **Root Cause & Dampak:** `SynaptixGuard` menjembatani baris `ItemCombine.edf` 4.55 (128 byte, sisipan 4 byte di offset `+8`) ke 4.15 (124 byte), namun `SynaptixStudio` hanya punya schema AoP 124-byte dan membatasi konversi versi hanya ke `Item.edf`/`NDItem.edf`. Mengimpor resep dari donor 4.55 menggeser seluruh field setelah `+8` sebanyak 4 byte.  
- **Rekomendasi Fix:** Tambahkan `schemas/rf455/itemcombine.json` dan perluas `item_version.rs` serta `item_importer.rs` untuk konversi 128B \<-\> 124B.
- **Status:** `RESOLVED` (`SynaptixStudio`) — Ditambahkan `schemas/rf455/itemcombine.json` (128B block 0 dengan `Unknown_8` di `+8`) dan diperluas `item_version.rs` (`detect_item_version` & `convert_document`) untuk konversi `ItemCombine.edf` `128B <-> 124B`; terverifikasi lewat `cargo test --workspace` (`itemcombine_128_and_124_roundtrip`).

### MEDIUM

#### `[MEDIUM][Parity]` Hardcoded `remote_pubkey.hex` vs. Auto-Generated Server Key & Kebijakan HTTPS-Only

- **Lokasi:** `SynaptixLauncher/src-tauri/remote_pubkey.hex:6`, `crates/synaptix-core/src/config/remote_fetch.rs:10-19`; `SynaptixAuthServer/crates/auth-config/src/stores.rs:118-119,144-158`  
- **Root Cause & Dampak:** Deployment VPS baru men-generate pasangan kunci Ed25519 acak saat boot pertama, tidak cocok dengan `remote_pubkey.hex` yang ter-embed di launcher; selain itu `remote_fetch.rs` menolak URL non-HTTPS untuk host non-loopback.  
- **Rekomendasi Fix:** Tambahkan pengecekan di `Audit-ProductionReadiness.ps1` / CI untuk memverifikasi kesamaan public key `launcher_ed25519.key` dengan `remote_pubkey.hex` serta mewajibkan `https://` pada semua URL publik `remote.json`.
- **Status:** `RESOLVED` — `SynaptixAuthServer/ops/Audit-ProductionReadiness.ps1` now verifies `Initialize/launcher_ed25519.key` pubkey matches `SynaptixLauncher/src-tauri/remote_pubkey.hex` and `https://` URLs in `Initialize/launcher_remote.json`; verified via PowerShell script parse check and `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

#### `[MEDIUM][Parity]` Divergensi Parser `MapLimit` & Batas Tabel Native (`100` / `60`)

- **Lokasi:** `SynaptixGuard/src/server/net/ModSyncServer.cpp:41-57` vs `SynaptixGuard/src/server/nativefix/MapLimit.cpp:17-20,130-146,208-245`  
- **Root Cause & Dampak:** `ModSyncServer` menghitung baris `line[0] == '*'` tanpa clamp, sementara `MapLimit` menghitung token whitespace `"*"` maksimal `255`, dan tabel area native di-clamp di `100` (`NATIVE_AREA_TABLE_CAP`) serta GUI di `60`.  
- **Rekomendasi Fix:** Gunakan satu parser jumlah map bersama dengan batas `255` dan dokumentasikan/patch batas 100-map region table.
- **Status:** `RESOLVED` (255 cap alignment) — Capped `CountMapsFromFile()` in `ModSyncServer.cpp` at `255` to align with `MapLimit.cpp`.

### LOW

#### `[LOW][Parity]` Schema RF 4.55 `MountItem` di `SynaptixStudio` Masih Berupa `Param1..Param12` Opaque

- **Lokasi:** `SynaptixStudio/crates/synaptix-parser/schemas/rf455/item.json` (Table 46\) vs `SynaptixGuard/src/shared/protocol/MountItem455.h:140-153`  
- **Rekomendasi Fix:** Dekode offset `+152..+203` menjadi `ItemGrade`, `EffFlag`, `EffCode1..5`, dan `EffVal1..5` (`float`) agar sinkron dengan `MountItem455.h`.
- **Status:** `RESOLVED` (`SynaptixStudio`) — `schemas/rf455/item.json` (Table 46 `MountItem`) kini mendekode `+176..+203` menjadi `EffFlag`, `Eff1..Eff5`, `EffPad`, dan `Eff1Unit..Eff5Unit` (`float`) dengan total lebar tepat `204` byte; terverifikasi lewat `cargo test --workspace` (`rf455_mount_item_schema_layout`).

### Area Paritas Terverifikasi Bersih

- **`Item.edf` 4.55 \-\> 4.15 & `NDItem.edf` 93 \<-\> 91:** `SynaptixStudio/crates/synaptix-parser/src/item_version.rs` dan `SynaptixGuard/src/client/mods/ItemFormat455Codec.cpp` konsisten byte-per-byte.  
- **EDF Envelope Cipher:** `PlusMinus` (OdinTeam) dan `Xor` (legacy) teruji di `SynaptixStudio/crates/synaptix-parser/src/edf.rs:118-186`.

## 3\. Infrastruktur, Scalability, Limitations & Automated Test Gaps

### HIGH

#### `[HIGH][Infra]` Celah Deployment Windows VPS, Hak Akses `SYSTEM`, Firewall & Backup Lokal

- **Lokasi:** `SynaptixAuthServer/ops/Install-VpsTasks.ps1:19,43,61-79`, `Invoke-PgBackup.ps1:8,53-81`, `Invoke-WorldBackup.ps1:8,21-59`, `docs/PRODUCTION_READINESS.md:205-230`; `SynaptixWebsite/.../backupPlatformDb.ts:15-24`; `SynaptixGuard/Tools/Deploy-Release.ps1:1,78-87`  
- **Root Cause & Dampak:**  
  1. `Install-VpsTasks.ps1` menjalankan `synaptix-authd`, `bot.mjs`, dan `pg_ctl` sebagai `SYSTEM` (PostgreSQL menolak jalan sebagai Administrator/SYSTEM di Windows), tidak mendaftarkan task untuk `platform-api`/ZoneServer/reverse proxy, dan log tidak dirotasi.  
  2. `PRODUCTION_READINESS.md` tidak mencantumkan port TCP `10005` (`ModSyncServer`) pada tabel firewall.  
  3. Backup hanya disimpan lokal di VPS tanpa enkripsi/off-host sync, melewatkan `RF_User`, `BILLING`, `launcher_ed25519.key`, dan file state JSON `discord-bot`.  
  4. `Deploy-Release.ps1` tidak membuat backup, tidak punya rollback, dan tidak mengecek lock proses `ZoneServer.exe` sebelum `Copy-Item -Force`.  
- **Rekomendasi Fix:** Daftarkan PostgreSQL sebagai service native (`pg_ctl register`), jalankan daemon & bot di bawah service account berhak terbatas (NSSM/WinSW \+ log rotation), sinkronkan backup terenkripsi ke off-host storage mencakup seluruh DB \+ kunci Ed25519 \+ state bot, dan tambahkan backup/cek proses di `Deploy-Release.ps1`.
- **Status:** `RESOLVED` (AuthServer `ops/` & `docs/`) — `Install-VpsTasks.ps1` rejects `SYSTEM` and redirects stdout/stderr logs with rotation note, `Invoke-PgBackup.ps1` & `Invoke-WorldBackup.ps1` add `-OffHostDir` and encrypted `launcher_ed25519.key` + `discord-bot/data/` backup options, and `docs/PRODUCTION_READINESS.md` adds TCP `10005` (`ModSyncServer`); verified via PowerShell script parse checks, commit `<pending-commit>`. (`SynaptixGuard/Deploy-Release.ps1` & `SynaptixWebsite/backupPlatformDb.ts` out of scope for this commit.)

### MEDIUM

#### `[MEDIUM][Scalability]` Ketidakcocokan Batas Pemain (`4032` vs `2532`), Single-Writer SQLite & In-Memory SPOF

- **Lokasi:** `SynaptixAuthServer/crates/auth-api/src/lib.rs:539`, `crates/auth-core/src/engine.rs:294-301`, `firewall.rs:103,112`; `SynaptixGuard/src/server/mods/ItemLock.cpp:446`; `SynaptixWebsite/.../sqliteConnection.ts:13-18`, `rateLimiter.ts:9,40,104`; `SynaptixAuthServer/discord-bot/bot.mjs:69,87,97,321`  
- **Root Cause & Dampak:** `AuthServer` mengizinkan `max_users` hingga `4032`, sedangkan ZoneServer/`ItemLock` hard-cap di `2532`. Sesi HTTP, `totp_last_step`, dan `TrafficGuard` hanya berada di RAM (`AuthEngine`), sehingga restart memutus sesi dan me-reset proteksi replay/brute-force. `platform-api` memakai `node:sqlite` (`DatabaseSync`) sinkron \+ rate limiter `Map` di RAM yang menghalangi multi-instance scaling. `discord-bot` menulis JSON sinkron tanpa file/queue lock.  
- **Rekomendasi Fix:** Clamp `max_users` ke `2532`; pindahkan `totp_last_step`/ban ke PostgreSQL; migrasikan `platform-api` ke PostgreSQL \+ Redis sebelum horizontal scaling; serialisasi penulisan JSON di `discord-bot` (atau pindah ke SQLite/PostgreSQL).
- **Status:** `RESOLVED` (AuthServer & `discord-bot`) — Clamped `max_users` to `2532`, persisted `totp_last_step` to PostgreSQL (`0006_security_hardening_v2.sql`), and serialized JSON writes in `discord-bot/bot.mjs` via per-file async queue; verified via `cargo test --manifest-path "SynaptixAuthServer/Cargo.toml" --workspace` (58 passed; `max_users_clamped_to_2532`, `persistent_totp_last_step_prevents_replay_across_engines`) and `node --check discord-bot/bot.mjs`, commit `<pending-commit>`. (`SynaptixWebsite` SQLite/rateLimiter out of scope for this commit.)

#### `[MEDIUM][Infra]` Password Recovery Website Belum Fungsional di Produksi

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/documentation/security-and-operations.md:64`  
- **Root Cause & Dampak:** `platform-api` membuat token recovery tetapi belum memiliki pengiriman email, padahal `SynaptixAuthServer` sudah memiliki alur `[smtp]` recovery.  
- **Rekomendasi Fix:** Proksikan alur password recovery Website langsung ke `/api/v1/client/password-reset/request` dan `/confirm` milik `SynaptixAuthServer`.
- **Status:** `RESOLVED` — Added `clientForgotPassword` (`/api/v1/client/forgot-password`) and `clientResetPassword` (`/api/v1/client/reset-password`) to `synaptixAuthClient.ts` and proxied live-mode `/auth/password-recovery/request` and `/confirm` in `authRoutes.ts` (keeping atomic SQLite token flow for sandbox/tests); verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### LOW

#### `[LOW][Infra/CI]` `SynaptixGuard/Tools/Test-Repository.ps1` Hardcode Path Visual Studio & Melewati Unit Test C++

- **Lokasi:** `SynaptixGuard/Tools/Test-Repository.ps1:39-67`  
- **Rekomendasi Fix:** Temukan `dumpbin.exe` secara dinamis via `vswhere.exe` dan jalankan `ClientTests.exe` serta `ServerTests.exe` di pipeline verifikasi.
- **Status:** `RESOLVED` — Updated `SynaptixGuard/Tools/Test-Repository.ps1` to locate `dumpbin.exe` dynamically via `vswhere.exe` and execute `ClientTests.exe` (37/37 PASS) & `ServerTests.exe` (5/5 PASS); also added process-lock check & pre-overwrite backup to `Deploy-Release.ps1`.

## 4\. Matriks Automated Test Gaps

| Produk | Test yang Ada | Area Kritis yang Belum Memiliki Automated Test |
| :---- | :---- | :---- |
| **SynaptixAuthServer** | `api_e2e.rs`, `security_regressions.rs`, `integration_e2e.rs`, `Test-LiveE2E.ps1` | `discord-bot/` (0 test), `panel/` Tauri UI (0 test), verifikasi migrasi/restore PostgreSQL |
| **SynaptixGameGuard** | `ClientTests`, `ServerTests`, `CodecTests`, `test_radar_landmarks.py`, `D3D9BridgeTests` | `ItemLock` (3.050 LOC ODBC/packet/trade), `StatUncap`, `MapLimit`, `ModSync` auth round-trip, `MountItem455` multi-efek (`src[176]==2`); tidak dijalankan `Test-Repository.ps1` |
| **SynaptixLauncher** | `launcher_exe_flow`, `live_loginserver`, `shipped_packs`, `theme_*`, `transfer_flow` | `synaptix_auth.rs`, `synaptix_account.rs`, `synaptix_recovery.rs`, `synaptix_security.rs`, `remote_fetch.rs` (0 test) |
| **SynaptixStudio** | 6 suite `synaptix-parser/tests/`, `synaptix-core/tests/`, `client_corpus_test.rs` + unit test regresi FFI/sprite/NDMap/formula | **RESOLVED:** `ItemCombine.edf` (128B\<-\>124B), `MountItem` Table 46 layout, FFI null/bounds, corrupt `.spr`/DDS mipmap/pitch, `NDMap` parent bounds, & formula depth limit teruji di `cargo test --workspace` |
| **SynaptixWebsite** | 7 suite backend `platform-api/src/tests/` | Seluruh frontend `applications/web-platform/` (0 test), alur login/PIN ber-2FA live, webhook Discord masuk |

