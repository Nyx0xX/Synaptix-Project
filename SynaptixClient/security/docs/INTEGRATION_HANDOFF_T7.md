# Non-Overlapping Integration Handoff — `SynaptixClient/security/` -> `[T7-0]` / `[T7-4]` / `[T7-5]`

All Phases **S1–S4** were built and verified in complete isolation under `SynaptixClient/security/` with **ZERO edits** to `gdext/`, `godot/`, `tools/`, or any Dev Claude Wave 2 file.

When Wave 2 settles and `[T7-0]` approves integration, apply these minimal hooks per file owner:

## 1. For `[T7-4]` (`gdext/` owner)
1. **`gdext/Cargo.toml`:**
   - Add `synaptix-shield = { path = "../security/crates/synaptix-shield" }` to `[workspace.dependencies]`.
   - Upgrade `[profile.release]` to `lto = "fat"`, `strip = "symbols"`, `panic = "abort"`.
2. **`gdext/.cargo/config.toml`:**
   - Add `-C link-arg=/DEBUG:NONE` (removes MSVC `RSDS` `.pdb` record!) and `--remap-path-prefix` flags in **last-match-wins** order matching `security/.cargo/config.toml` so `SynaptixCore.dll` leaks **0** local build paths (`C:\Users\...`, `D:\Coding Zone\...`) and **0** `.pdb` entries (verified today: current `gdext\target\release\synaptix_gdext.dll` leaks 3 findings).
   - Run `security\target\release\synaptix-sec-cli.exe scan-binary gdext\target\release\synaptix_gdext.dll` as a mandatory release gate!
3. **`gdext/crates/synaptix-protocol/src/netlog.rs`:**
   - In release builds (`#[cfg(not(debug_assertions))]`), back `NetLog` with `synaptix_shield::sealed_log::SealedLogWriter` using ONLY the embedded 32-byte X25519 public key (`synaptix_net.synlog`). Keep plaintext `synaptix_net.log` in debug builds for local dev.
4. **`gdext/crates/synaptix-gdext/src/lib.rs` & `adapter.rs`:**
   - Call `synaptix_shield::watchdog::harden_dll_search_order()` on init.
   - Spawn `WatchdogHandle::spawn(exe_dir, Duration::from_secs(4), hwid_salt, !cfg!(debug_assertions))`.
   - Verify `client_manifest.json` + `client_manifest.sig` at startup (fail-closed in release).
   - Wire `[251, 20..=23]` per `security/docs/SERVER_CONTRACT_CLIENT_ATTESTATION.md` once Track 8 implements the server side.

## 2. For `[T7-5]` (`godot/export_presets.cfg` owner — Phase S6)
- For public release exports: set `debug/export_console_wrapper=0`, `encrypt_pck=true`, `encrypt_directory=true`, and point `custom_template/release` at the custom Godot 4.8 template compiled with build-time `SCRIPT_AES256_ENCRYPTION_KEY` (never committed to Git).
- Post-export release step: run `synaptix-sec-cli sign-manifest` over `ReforgedFaithOnline.exe`, `ReforgedFaithOnline.pck`, `SynaptixCore.dll`, and critical `data/*.json`.
