# SynaptixLicense (Track 6)

Zero-backend, GitHub Pages-hosted Ed25519 licensing ecosystem for the Synaptix Project (`schema: 1`).

## Workspace Layout

- `crates/synaptix-license-core` — Shared pure-Rust SDK (`edition = "2021"`). Provides Ed25519 verification, salted SHA-256 hashing (`SYNAPTIX-LIC-V1|<salt>|<normalized>`), v1 Studio and Customer JSON schemas, anti-rollback revision floor, offline grace cache, HTTPS-only fetching (`fetch` feature: `native-tls` on Windows for zero-NASM `x86_64`/`i686`, `rustls` + `WebPki` on Linux for zero-OpenSSL `AuthServer`/`ZoneServer`), and cross-platform HWID retrieval (`hwid` feature: Windows WMI/Registry + Linux `/etc/machine-id` → `/var/lib/dbus/machine-id`). Compiles cleanly for `x86_64-pc-windows-msvc` (Studio, Guard, Client `default-features = false`), `i686-pc-windows-msvc` (32-bit Launcher), and `x86_64-unknown-linux-gnu` (AuthServer, ZoneServer) with zero runtime panics.
- `crates/synaptix-license-cli` — Headless owner CLI (`synaptix-license-cli`) for key generation, detached signing, signature and schema verification, salted hashing, repository initialization, and pre-push repository auditing.
- `apps/license-manager` — Local-only **Tauri v2 + Svelte 5** desktop control panel for managing Studio licenses, Customer deployments, local encrypted/plaintext operator vault notes, dry-run verification, and 1-click signing/publishing to a local checkout of `Nyx0xX/synaptix-licenses`.
- `templates/github-pages-repo/` — Starter layout (`.gitattributes`, `v1/studio/licenses.json`, `v1/customers/.gitkeep`, `README.md`) for bootstrapping the public GitHub Pages license repository.

## Build, Test & Verification (Windows PowerShell 5.1)

Run from the repository root (`Synaptix_Project`):

```powershell
# Run all workspace unit and integration tests (core SDK + CLI)
cargo test --manifest-path "SynaptixLicense\Cargo.toml" --workspace

# Verify 32-bit Launcher target compatibility (default features and no-default-features)
cargo check --manifest-path "SynaptixLicense\crates\synaptix-license-core\Cargo.toml" --target i686-pc-windows-msvc
cargo check --manifest-path "SynaptixLicense\crates\synaptix-license-core\Cargo.toml" --no-default-features --target i686-pc-windows-msvc
```

### Desktop Manager UI (`apps/license-manager`)

```powershell
Push-Location "SynaptixLicense\apps\license-manager"
npm install
npm run check
npm run build
# Development server (Tauri + Vite)
npm run tauri dev
# Production bundle
npm run tauri build
Pop-Location
```

## CLI Usage (`synaptix-license-cli`)

```powershell
# 1. Generate offline Ed25519 master signing key (refuses to overwrite existing file)
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- keygen "$env:USERPROFILE\.synaptix-keys\license-master.key"

# 2. Bootstrap a local checkout of the GitHub Pages license repository
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- init-repo "D:\path\to\synaptix-licenses"

# 3. Compute a salted SHA-256 hash (SYNAPTIX-LIC-V1|<salt>|<UPPER_TRIMMED>)
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- hash "<16+hex-salt>" "<value>"

# 4. Sign a LF-only JSON manifest (writes <json-file>.sig)
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- sign "$env:USERPROFILE\.synaptix-keys\license-master.key" "D:\path\to\synaptix-licenses\v1\studio\licenses.json"

# 5. Verify a detached signature and schema: 1 JSON payload
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- verify "<64-hex-pubkey>" "D:\path\to\synaptix-licenses\v1\studio\licenses.json"

# 6. Audit an entire license repository before pushing (checks .gitattributes, signatures, schemas, LF endings, and secret leaks)
cargo run --manifest-path "SynaptixLicense\Cargo.toml" -p synaptix-license-cli -- check-repo "D:\path\to\synaptix-licenses" "<64-hex-pubkey>"
```

Pass `--normalize-lf` to `sign` if you need to normalize CRLF line endings to LF before writing and signing a JSON file.

## First-Time GitHub Pages Setup

1. **Generate the Offline Master Keypair:**
   Run `synaptix-license-cli keygen "$env:USERPROFILE\.synaptix-keys\license-master.key"`.
   - Store the private seed strictly offline at `%USERPROFILE%\.synaptix-keys\license-master.key` (separate from per-VPS `launcher_ed25519.key`).
   - Record the printed 64-hex public key and embed only the public key (`license_pubkey.hex`) in product binaries.
2. **Initialize the Public License Repository:**
   Create `https://github.com/Nyx0xX/synaptix-licenses` (public), clone it locally, and run `synaptix-license-cli init-repo <local-clone>` (or copy `templates/github-pages-repo/`).
3. **Sign the Initial Manifest & Push:**
   Sign `v1/studio/licenses.json`, run `synaptix-license-cli check-repo <local-clone> <pubkey-hex>`, and push to `main`.
4. **Enable GitHub Pages:**
   In GitHub **Settings -> Pages**, deploy from branch `main` / `/ (root)`. Consumers will fetch manifests from:
   `https://nyx0xx.github.io/synaptix-licenses/v1/...`
5. **Configure the Local Manager UI:**
   Launch `apps/license-manager` and point it to `%USERPROFILE%\.synaptix-keys\license-master.key` and your local `synaptix-licenses` checkout. Plaintext operator notes, customer labels, and issued keys remain strictly local in `%APPDATA%\SynaptixLicenseManager\vault.json`.

## Security Invariants

- **Offline private key only:** `%USERPROFILE%\.synaptix-keys\license-master.key` must never enter `Synaptix_Project` or `synaptix-licenses`.
- **Zero embedded GitHub PATs:** All runtime consumers fetch unauthenticated HTTPS from GitHub Pages with `max_redirects(0)`.
- **Zero raw keys or HWIDs on GitHub:** Only salted SHA-256 hashes are written to published manifests.
- **Exact-byte signing:** `.gitattributes` enforces `*.json -text` and `*.sig -text` so Git never mutates line endings of signed payloads.

## Release Binaries, Public Key & Rollout Quickstart

### Production Public Key (`license_pubkey.hex`)

- **File:** `SynaptixLicense/license_pubkey.hex` (64 lowercase hex characters + LF)
- **Ed25519 Verifying Key:** `fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501`
- **SHA-256 Fingerprint (raw 32 bytes):** `58aa000a9e0e64b168a6c9fc58f0a0cd9f861a33cb702ac2acfbf491e9eb34eb`
- **Offline Master Seed:** Stored strictly outside Git at `%USERPROFILE%\.synaptix-keys\license-master.key`.

### Release Binaries

- **Headless CLI:** `SynaptixLicense/target/release/synaptix-license-cli.exe`
- **Desktop Manager UI (Tauri v2 + Svelte 5):** `SynaptixLicense/apps/license-manager/src-tauri/target/release/SynaptixLicenseManager.exe`

### Integration Kit & Rollout Quickstart

- **Copy-Paste Product Dev Briefs (Tracks 1–4):** `SynaptixLicense/docs/integration-briefs.md`
  - Phase 1: `SynaptixStudio` (72h grace, HWID + key) & `SynaptixLauncher` `i686` (24h grace, customer gate only)
  - Phase 2: `SynaptixAuthServer` (72h grace, 6h refresh, `max_users <= 2532`), `SynaptixGuard` (`rust/synaptix_engine` + `ZoneEngineABI.h` + `ModSyncServer`), and optional `SynaptixWebsite` (`platform-api`)
- **Zero-Dependency Node.js v22+ Reference Verifier:** `SynaptixLicense/examples/node-verify-v1.mjs`

```powershell
# Run the Node.js Ed25519 + grace-cache self-test suite
node SynaptixLicense\examples\node-verify-v1.mjs --self-test

# Cross-verify any manifest signed by synaptix-license-cli.exe using Node node:crypto
$pubkey = (Get-Content "SynaptixLicense\license_pubkey.hex" -Raw).Trim()
node SynaptixLicense\examples\node-verify-v1.mjs --verify $pubkey "D:\path\to\synaptix-licenses\v1\studio\licenses.json"
```
