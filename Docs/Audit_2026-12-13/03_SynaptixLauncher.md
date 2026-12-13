# Audit Keamanan & Arsitektur: `SynaptixLauncher`

**Tanggal Audit:** 2026-12-13  
**Cakupan:** Rust/Tauri v2 \+ Svelte 5 32-bit Launcher (`src-tauri/`, `crates/synaptix-core/`), Ed25519 signed `remote.json` & `manifest.json`, patcher/downloader, self-updater, process launcher & injector.  
**Ringkasan Temuan:** **1 CRITICAL · 2 HIGH · 3 MEDIUM · 3 LOW** *(plus temuan paritas 2FA & Ed25519 di `00_Executive_Summary_CrossStack_Infra.md`)*

## CRITICAL

### `[CRITICAL][SynaptixLauncher]` Elevated Self-Updater TOCTOU & Local Privilege Escalation di Direktori User-Writable

- **Lokasi:** `SynaptixLauncher/src-tauri/launcher.manifest:8`, `SynaptixLauncher/crates/synaptix-core/src/self_update.rs:50-70` (`download`, `swap`), `SynaptixLauncher/src-tauri/src/self_update.rs:12-36` (`apply_if_offered`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Launcher berjalan dengan `level="requireAdministrator"` di direktori game yang umumnya dapat ditulis oleh user non-admin. `download()` memverifikasi SHA-256 di memori lalu menulis ke `<exe>.new` dengan ACL bawaan folder, menukarnya via `std::fs::rename`, dan langsung mengeksekusi `&exe` sebagai Administrator. Di antara `fs::write` dan `Command::new`, proses non-elevated lokal dapat menukar `<exe>.new`/`<exe>` atau menanam symlink/reparse point sehingga launcher mengeksekusi biner lokal lain dengan hak Administrator.  
- **Rekomendasi Fix Konkret:** Stage file unduhan di direktori khusus admin (mis. subdirektori `%ProgramData%` dengan DACL eksplisit hanya `SYSTEM` & `Administrators`), buka file dengan `FILE_SHARE_READ` \+ `FILE_FLAG_OPEN_REPARSE_POINT`, verifikasi ulang SHA-256 (dan Authenticode) pada handle terbuka sebelum swap, atau pasang launcher di `%ProgramFiles%`.
- **Status:** `RESOLVED` — Staged downloads in `%ProgramData%\SynaptixLauncher\staging` with admin-only DACL (`SYSTEM` + `Administrators`), opened with `FILE_FLAG_OPEN_REPARSE_POINT | FILE_SHARE_READ`, verified `GetFinalPathNameByHandleW` and SHA-256 on open handle before swap/exec (`safe_fs.rs`, `acl.rs`, `self_update.rs`); verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored) and `Test-FileSize.ps1` (190 files <= 200 lines), commit `<pending-commit>`.

## HIGH

### `[HIGH][SynaptixLauncher]` Symlink / NTFS Junction Following oleh Elevated Patcher, Cleaner & LAA Patcher

- **Lokasi:** `SynaptixLauncher/crates/synaptix-core/src/patcher/path_guard.rs:44-49` (`safe_join`), `SynaptixLauncher/crates/synaptix-core/src/process/laa_patch.rs:73-77` (`ensure_laa`), serta pemanggil di `downloader.rs`, `replace.rs`, `files.rs`, dan `doctor.rs`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `safe_join` hanya menormalisasi path secara leksikal tanpa mengecek reparse point NTFS (junction/symlink). Karena launcher berjalan elevated, user non-admin yang dapat menulis di `game_dir` dapat mengganti subdirektori atau target file (`<exe>.bak`, target patch, log di `doctor.rs`) dengan junction ke file sistem, memicu overwrite/korupsi/penghapusan file istimewa sebagai Administrator.  
- **Rekomendasi Fix Konkret:** Telusuri tiap komponen path dari `game_dir` dengan `symlink_metadata()` / `FILE_FLAG_OPEN_REPARSE_POINT` dan tolak `FILE_ATTRIBUTE_REPARSE_POINT`; verifikasi path kanonikal handle terbuka melalui `GetFinalPathNameByHandleW` berada di dalam `game_dir` sebelum operasi tulis/hapus/ACL.
- **Status:** `RESOLVED` — Added NTFS reparse-point/junction & canonical handle guards (`safe_fs.rs`) across `path_guard.rs`, `downloader.rs`, `replace.rs`, `files.rs`, `laa_patch.rs`, and `doctor.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored; `opens_regular_file_and_verifies_handle_under_root`), commit `<pending-commit>`.

### `[HIGH][SynaptixLauncher]` Cleartext `http://` Diizinkan untuk Kredensial, Kode 2FA & Bearer Token

- **Lokasi:** `SynaptixLauncher/crates/synaptix-core/src/config/auth_mode.rs:75-83` (`AuthModeSettings::validate`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Berbeda dengan `remote_fetch::url_allowed`, `AuthModeSettings::validate` menerima sembarang URL `http://` non-loopback. Password, kode TOTP, kode recovery, dan `Authorization: Bearer` dapat dikirim dalam teks terbuka di jaringan tak tepercaya (atau melalui redirect downgrade HTTPS \-\> HTTP).  
- **Rekomendasi Fix Konkret:** Wajibkan `https://` pada `AuthModeSettings::validate` (kecualikan `127.0.0.1`/`localhost` hanya di debug build) dan matikan redirect lintas-skema HTTPS-ke-HTTP pada client `ureq`.
- **Status:** `RESOLVED` — Enforced `https://` in `config/auth_mode.rs` (loopback `http://` only in `cfg!(debug_assertions)`/`cfg!(test)`), re-validated URLs before requests, and set `max_redirects(0)` on `ureq::Agent` HTTP clients; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

## MEDIUM

### `[MEDIUM][SynaptixLauncher]` Replay / Rollback pada Signed `remote.json` dan Patch `manifest.json`

- **Lokasi:** `SynaptixLauncher/crates/synaptix-core/src/config/remote.rs:41-56,66-69`, `SynaptixLauncher/crates/synaptix-core/src/patcher/manifest.rs:35-41`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Verifikasi Ed25519 tidak memeriksa nomor revisi monotonik atau kedaluwarsa (`generated` pada `RawManifest` diabaikan dengan `#[allow(dead_code)]`). Mirror CDN yang dikompromikan atau penyerang jaringan dapat memutar ulang `manifest.json`/`remote.json` lama yang sah untuk men-downgrade `RF_Online.bin`/`Synaptix.dll` ke versi rentan.  
- **Rekomendasi Fix Konkret:** Tambahkan field wajib `revision: u64` dan `expires_at` ke kedua schema bertanda tangan; simpan revisi tertinggi secara lokal dan tolak revisi lebih rendah atau kedaluwarsa.
- **Status:** `RESOLVED` — Added `revision: u64` and `expires_at: u64` anti-rollback enforcement in `config/rollback.rs`, `config/remote.rs`, `patcher/manifest.rs`, and `patcher/sync.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

### `[MEDIUM][SynaptixLauncher]` 32-Bit `usize` Integer Overflow Memicu OOB Slice Panic di PE Parser

- **Lokasi:** `SynaptixLauncher/crates/synaptix-core/src/process/laa_patch.rs:36-41` (`characteristics_offset`), `SynaptixLauncher/crates/synaptix-core/src/doctor.rs:38-41` (`check_pe_laa`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Karena launcher dikompilasi untuk 32-bit Windows (`usize = u32`), `at + 2` di `laa_patch.rs:38` (saat `pe = 0xFFFF_FFE9`) dan `pe + 24` di `doctor.rs:39` (saat `pe >= 0xFFFF_FFE8`) wrap around di release build, melewati pengecekan panjang dan memicu panic pada `&head[pe..pe + 4]` saat membaca file `.bin` rusak.  
- **Rekomendasi Fix Konkret:** Gunakan `checked_add` pada seluruh pengecekan offset atau akses slice melalui `.get(...)`.
- **Status:** `RESOLVED` — Replaced unchecked offset arithmetic with `checked_add` and `.get(...)` in `process/laa_patch.rs` and `doctor.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

### `[MEDIUM][SynaptixLauncher]` Elevated Process Termination Hanya Mencocokkan Basename

- **Lokasi:** `SynaptixLauncher/src-tauri/src/game_proc.rs:33-70` (`running`, `close_all`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `running()` hanya mencocokkan `szExeFile` terhadap daftar nama dan seluruh file `.bin` di `game_dir` tanpa mengecek path absolut proses, lalu `close_all()` memanggil `TerminateProcess` sebagai Administrator. Proses lain yang kebetulan memiliki nama sama dapat ikut dihentikan paksa.  
- **Rekomendasi Fix Konkret:** Ambil path lengkap tiap kandidat PID lewat `QueryFullProcessImageNameW` dan hanya hentikan proses yang berada di dalam `game_dir`.
- **Status:** `RESOLVED` — Verified full process image path via `QueryFullProcessImageNameW` inside `game_dir` before termination in `src-tauri/src/game_proc.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

## LOW

- **`[LOW][SynaptixLauncher]` Remote Buffer UAF Saat Timeout DLL Injection** (`src-tauri/src/launch/inject.rs:24-29,71-73`): Panggil `std::mem::forget(remote)` saat `WaitForSingleObject` timeout agar `VirtualFreeEx` tidak membebaskan buffer yang masih dipakai thread remote.  
  - **Status:** `RESOLVED` — Called `std::mem::forget(remote)` on `WaitForSingleObject` timeout in `src-tauri/src/launch/inject.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.
- **`[LOW][SynaptixLauncher]` SmartScreen Dimatikan di Elevated WebView2** (`src-tauri/tauri.conf.json:27`): Hapus `msSmartScreenProtection` dari `--disable-features`.  
  - **Status:** `RESOLVED` — Removed `msSmartScreenProtection` from `src-tauri/tauri.conf.json`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.
- **`[LOW][SynaptixLauncher]` World Code Non-Kontigu Rusak karena Substitusi Indeks Array** (`crates/synaptix-core/src/network/synaptix_auth.rs:90-109`): Pertahankan `w.code` asli pada struct `World` alih-alih memakai indeks vektor saat memanggil `enter_world`.
  - **Status:** `RESOLVED` — Preserved `World.code` in `responses.rs`, `synaptix_auth.rs`, and `world_cmd.rs`; verified via `cargo test --manifest-path "SynaptixLauncher/Cargo.toml" --workspace` (181 passed, 1 ignored), commit `<pending-commit>`.

*(Lihat juga `00_Executive_Summary_CrossStack_Infra.md` untuk temuan paritas `totp_code` pada `ChangePasswordReq`/`ResetPinReq`/`totp_setup` \[HIGH\] serta `remote_pubkey.hex` \[MEDIUM\].)*