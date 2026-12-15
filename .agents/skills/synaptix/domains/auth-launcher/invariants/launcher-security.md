---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLauncher/crates/synaptix-core/src/process/safe_fs.rs
  - SynaptixLauncher/crates/synaptix-core/src/self_update.rs
  - SynaptixLauncher/src-tauri/endpoints.json
  - SynaptixLauncher/Tools/New-PatchManifest.ps1
---

# Launcher Security Invariants and NO-GOs

- **Release `endpoints.json` blocker (`CTR-010`):** `src-tauri/endpoints.json` currently ships dev loopback `127.0.0.1` / `http://` — MUST swap to production IP + `https://` before any public release.
- **Transport policy:** HTTPS is mandatory for all non-loopback hosts (`127.0.0.1` / `localhost` / `[::1]` exempt) with `max_redirects(0)` (`auth_mode.rs`, `remote_fetch.rs`, `synaptix_account.rs`).
- **Filesystem & self-update hardening:** `safe_fs.rs` + `acl.rs` reject reparse points and verify open-handle final paths; self-update stages in admin-only `%ProgramData%\SynaptixLauncher\staging` with pre/post SHA-256 re-hash (`self_update.rs`); `DefaultSet.tmp` uses protected DACL (`SYSTEM`/`Admins`/`Owner`).
- **Runtime UX & paths:** WebView2 sets `--autoplay-policy=no-user-gesture-required --disable-features=msWebOOUI,msPdfOOUI`; window stays hidden until theme `WindowSpec`; single-instance mutex `Local\Synaptix.Launcher.Main` with `--updated` 5s retry; `LocalAppData` path split (`SynaptixLauncher\auth_mode.json` vs `Synaptix\Launcher\remote.{json,sig,rev}`).
- **Protocol & code gates:** Preserve `World.code` (never array index); never re-introduce legacy `2.2.3.2` framing; zero legacy secret strings (`R-S1`); `<= 200` lines (`R-Q1`).
- **`New-PatchManifest.ps1` caveats (`CTR-010`):** Requires `-FixLaa` on `RF_Online.bin`; currently omits `revision`/`expires_at` (conflicts with Panel `revision >= 1`) and `$Exclude` misses `SynaptixGraphics.ini`, `Synaptix/Config/Renderer.dat`, `RF_Online.bin.bak`, `Synaptix/Launcher/manifest.rev`.
