---
owner: auth-launcher
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLauncher/Cargo.toml
  - SynaptixLauncher/package.json
  - SynaptixLauncher/crates/synaptix-core/src/license/mod.rs
  - SynaptixLauncher/src-tauri/src/commands/mod.rs
  - SynaptixLauncher/src-tauri/src/commands/license_cmd.rs
  - SynaptixLauncher/src-tauri/src/settings_source.rs
  - SynaptixLauncher/src-tauri/src/webview2.rs
  - SynaptixLauncher/src/core/stores/license.svelte.ts
---

# Launcher Workspace and Themes

- Version `0.5.2`; Rust workspace members: `crates/synaptix-core` (unit + integration tests incl. `license_gate*.rs`), `crates/inject-probe`, `src-tauri`.
- Frontend: Tauri v2 (`^2.12.4`) + Svelte 5 (`^5.57.3`) + Vite 8 (`^8.3.7`), dev server `127.0.0.1:5174`.
- `crates/synaptix-core/src/`: `auth/`, `config/` (incl. `endpoints.rs` with `license_customer_id` + compile-time `SYNAPTIX_LICENSE_CUSTOMER_ID`, `renderer_settings.rs` DPAPI `SRC2`), `license/` (`mod.rs`, `cache_dir.rs` — `SynaptixLicense v1` customer gate), `network/`, `patcher/`, `process/` (incl. `default_set.rs`, `laa_patch.rs`, `safe_fs.rs`), `theme/`, `doctor.rs`, `error.rs`, `self_update.rs`, `update.rs` (plus `examples/remote_sign.rs`).
- `src-tauri/src/`: Tauri commands in `commands/*_cmd.rs` (`account`, `auth`, `doctor`, `launch`, `license` [`check_license`, `enforce_launch_gate`], `mods`, `patch`, `remote`, `security`, `settings`, `status`, `system`, `theme`, `world`), `launch/{handle,inject,mod,probe_test,spawn}.rs`, plus `app_state.rs`, `game_proc.rs`, `logging.rs`, `net_session.rs`, `remote.rs`, `self_update.rs`, `settings_source.rs`, `single_instance.rs`, `theme_protocol.rs`, `tray.rs`, `webview2.rs`.
- `src/`: Svelte stores (`core/stores/*.svelte.ts`, incl. `license.svelte.ts`), `shells/ether-classic/`, `fx/`, `ui/primitives/`, `ui/widgets/` (`StartButton.svelte` enforces `license.allowed` and displays `products.launcher.message`).
- **Display sync (`settings_source.rs`, `renderer_settings.rs`):** Syncs DPAPI `Synaptix/Config/Renderer.dat` (`SRC2`) → `R3Engine.ini` + `SynaptixGraphics.ini` for 4K/borderless (`SynaptixGraphics.ini` is currently unread by Guard — `CTR-008`).
- **`crates/inject-probe`:** Unshipped test-only `cdylib` writing `"loaded"` to `SYNAPTIX_PROBE_MARKER` for ignored 32-bit `launch/probe_test.rs`.
- **WebView2 (`webview2.rs`):** Bundles no bootstrapper; checks Evergreen GUID `{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}` (`pv` non-empty & `!= "0.0.0.0"`) across HKLM WOW6432Node/HKLM/HKCU and shows a `MessageBoxW` download prompt if missing.
- **Production endpoints (`src-tauri/endpoints.prod.json`, `2026-12-26`):** Targets `https://api.reforgedfaith.id` and `play.reforgedfaith.id:10001`. **IPv4-only constraint:** `launcher_ini.rs:150-151`, `status_cmd.rs:30`, and `launch_cmd.rs:43` currently parse raw IPv4 literals only (`Ipv4Addr`) — resolve DNS hostnames before passing into those helpers.
- **Themes (`themes/`):** `ether-of-heaven/` (shipped, bilingual `copy.json` + `copy.id.json`), `dummy-ember/` & `_template/` (excluded from release package).
