---
owner: auth-launcher
status: verified
last_verified_commit: cabb83d
last_verified_date: 2027-01-01
source_paths:
  - SynaptixLauncher/crates/synaptix-core/Cargo.toml
  - SynaptixLauncher/crates/synaptix-core/src/license/mod.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/safe_fs.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/nextgen_handoff.rs
  - SynaptixLauncher/crates/synaptix-core/src/process/client_manifest.rs
  - SynaptixLauncher/crates/synaptix-core/src/self_update.rs
  - SynaptixLauncher/src-tauri/endpoints.json
  - SynaptixLauncher/src-tauri/client_manifest_pubkey.hex
  - SynaptixLauncher/src-tauri/src/commands/launch_cmd.rs
  - SynaptixLauncher/Tools/New-PatchManifest.ps1
---

# Launcher Security Invariants and NO-GOs

- **Release `endpoints.json` blocker (`CTR-010`):** `src-tauri/endpoints.json` currently ships dev loopback `127.0.0.1` / `http://` and `"license_customer_id": ""` — MUST swap to production IP + `https://` AND configure `license_customer_id` (or compile-time `SYNAPTIX_LICENSE_CUSTOMER_ID`) before any public release (release builds fail closed with `outcome: "unconfigured"` when empty).
- **SynaptixLicense v1 customer gate:** `synaptix-license-core` is linked in `crates/synaptix-core/Cargo.toml:18` with `default-features = false, features = ["fetch"]` ONLY (zero `hwid` feature, always `server_hwid = None`). Verifies `res.is_allowed() && products.launcher.enabled` with 24h signed cache under `%LOCALAPPDATA%\SynaptixLauncher\license` (fallback `<exe_dir>\Synaptix\Launcher\license`, guarded by `safe_fs` reparse checks). Bypass-proof `enforce_launch_gate` runs at `launch_cmd.rs:27` alongside `StartButton.svelte`.
- **Transport policy:** HTTPS is mandatory for all non-loopback hosts (`127.0.0.1` / `localhost` / `[::1]` exempt) with `max_redirects(0)` (`auth_mode.rs`, `remote_fetch.rs`, `synaptix_account.rs`).
- **Filesystem, handoff & self-update hardening:** `safe_fs.rs` + `acl.rs` reject reparse points and verify open-handle final paths; self-update stages in admin-only `%ProgramData%\SynaptixLauncher\staging` with pre/post SHA-256 re-hash (`self_update.rs`); legacy 32-bit `DefaultSet.tmp` uses protected DACL (`SYSTEM`/`Admins`/`Owner`); `NextGenX64` (`cabb83d`) uses zero-disk `--stdin-handoff start` (`<= 4096B` JSON, `ttl_sec: 45`, `BCryptGenRandom` 16B nonce) and Ed25519 `client_manifest.json` + `.sig` preflight whose key file `src-tauri/client_manifest_pubkey.hex` MUST stay strictly separate from `remote_pubkey.hex` and `SYNAPTIX_LICENSE_PUBKEY_HEX`.
- **Runtime UX & paths:** WebView2 sets `--autoplay-policy=no-user-gesture-required --disable-features=msWebOOUI,msPdfOOUI`; window stays hidden until theme `WindowSpec`; single-instance mutex `Local\Synaptix.Launcher.Main` with `--updated` 5s retry; `LocalAppData` path split (`SynaptixLauncher\auth_mode.json` vs `Synaptix\Launcher\remote.{json,sig,rev}`).
- **Protocol & code gates:** Preserve `World.code` (never array index); never re-introduce legacy `2.2.3.2` framing; zero legacy secret strings (`R-S1`); `<= 200` lines (`R-Q1`).
- **`New-PatchManifest.ps1` caveats (`CTR-010`):** Requires `-FixLaa` on `RF_Online.bin`; currently omits `revision`/`expires_at` (conflicts with Panel `revision >= 1`) and `$Exclude` misses `SynaptixGraphics.ini`, `Synaptix/Config/Renderer.dat`, `RF_Online.bin.bak`, `Synaptix/Launcher/manifest.rev`.
