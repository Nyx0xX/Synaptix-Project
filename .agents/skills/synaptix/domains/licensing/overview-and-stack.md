---
owner: licensing
status: verified
last_verified_commit: d51411f
last_verified_date: 2027-01-02
source_paths:
  - SynaptixLicense/Cargo.toml
  - SynaptixLicense/license_pubkey.hex
  - SynaptixLicense/crates/synaptix-license-core/Cargo.toml
  - SynaptixLicense/crates/synaptix-license-core/src/lib.rs
  - SynaptixLicense/crates/synaptix-license-cli/src/main.rs
  - SynaptixLicense/apps/license-manager/src-tauri/tauri.conf.json
  - SynaptixLicense/apps/license-manager/src-tauri/app.manifest
  - SynaptixLicense/apps/license-manager/src-tauri/src/commands.rs
  - SynaptixLicense/apps/license-manager/src/components/BrandEmblem.svelte
  - SynaptixLicense/examples/node-verify-v1.mjs
  - SynaptixLicense/docs/integration-briefs.md
  - SynaptixLicense/templates/github-pages-repo/.gitattributes
---

# Track 6 — `SynaptixLicense/` Workspace & Stack

Phase 1 Full-Ready Release & Obsidian-Gold Desktop UI verified (`2026-12-17`):

## Workspace Layout (`SynaptixLicense/`)

- `crates/synaptix-license-core` — Shared pure-Rust SDK (`edition = "2021"`, `default = ["hwid", "fetch"]`, `ed25519-dalek`, `sha2`, `serde`, `serde_json`). Split TLS target contract (`Cargo.toml:23-32`, `src/fetch.rs:81-88`): `cfg(windows)` uses `ureq` v3 `native-tls` + `RootCerts::WebPki` (Windows SChannel, zero NASM on `x86_64` & `i686`); `cfg(not(windows))` uses `ureq` v3 `rustls` + `RootCerts::WebPki` (zero OpenSSL dev headers for Linux `AuthServer`/`ZoneServer`). Zero-panic library (`PANIC_HITS = 0`).
- `crates/synaptix-license-cli` — Headless owner CLI (`keygen`, `sign [--normalize-lf]`, `verify`, `hash`, `init-repo`, `check-repo`); release binary: `target/release/synaptix-license-cli.exe`.
- `apps/license-manager` — Local-only **Tauri v2 + Svelte 5** Desktop Manager (`SynaptixLicenseManager`, identifier `online.synaptix.licensemanager`, Vite dev server `http://127.0.0.1:5176`, **13 IPC commands** incl. `setup_git_repository`, `PerMonitorV2` HiDPI + `requireAdministrator` manifest in `src-tauri/app.manifest`, canonical `BrandEmblem.svelte`, `toast.svelte.ts`); standalone release binary built with `--features custom-protocol` at `apps/license-manager/src-tauri/target/release/SynaptixLicenseManager.exe`.
- `license_pubkey.hex` — Official LF-only 64-hex Ed25519 verifying key (`fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`, SHA-256 fingerprint `58aa000a9e0e64b1`).
- `examples/node-verify-v1.mjs` — Zero-dependency Node.js v22+ ESM Ed25519 reference verifier cross-tested against `synaptix-license-cli.exe` (`--self-test` / `--verify`).
- `docs/integration-briefs.md` — Copy-paste Dev Briefs with embedded official public key for Tracks 1–4.
- `templates/github-pages-repo/` — LF-exact starter layout (`.gitattributes`, `v1/studio/licenses.json`, `v1/customers/.gitkeep`, `README.md`) for `Nyx0xX/synaptix-licenses`.

## Build & Test Commands (PowerShell 5.1)

```powershell
cargo test --manifest-path "SynaptixLicense\Cargo.toml" --workspace
cargo check --manifest-path "SynaptixLicense\crates\synaptix-license-core\Cargo.toml" --target i686-pc-windows-msvc
cargo check --manifest-path "SynaptixLicense\crates\synaptix-license-core\Cargo.toml" --no-default-features --target i686-pc-windows-msvc
cargo test --manifest-path "SynaptixLicense\apps\license-manager\src-tauri\Cargo.toml"
node SynaptixLicense\examples\node-verify-v1.mjs --self-test
Set-Location "SynaptixLicense\apps\license-manager"; npm run check; npm run build
```
