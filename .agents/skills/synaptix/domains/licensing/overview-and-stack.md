---
owner: licensing
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Track 6 — `SynaptixLicense/` Workspace & Stack

Approved architecture (`2026-12-16`, Phase 1 foundation):

## Planned Workspace Layout (`SynaptixLicense/`)

- `crates/synaptix-license-core` — Shared pure-Rust library (`edition = "2021"`, `ed25519-dalek`, `sha2`, `serde`, `serde_json`, `ureq`, `wmi`/`windows-sys` optional feature `hwid`). Must compile cleanly on **both `x86_64-pc-windows-msvc` (Studio, AuthServer, Guard `synaptix_engine`) and `i686-pc-windows-msvc` (32-bit Launcher)**.
- `crates/synaptix-license-cli` — Headless owner CLI (`keygen`, `sign`, `verify`, `hash`, `init-repo`, `check-repo`) for scripting and CI tests.
- `apps/license-manager` — Local-only **Tauri v2 + Svelte 5** Desktop UI for the owner:
  - **Studio Licenses tab:** Searchable table, add/extend/revoke, auto-generate formatted keys (`SYN-XXXX-XXXX-XXXX-XXXX`), auto-salt + SHA-256 hash.
  - **Customer Deployments tab:** Manage `v1/customers/<slug>.json` (product switches, `max_users`, `allowed_mods`, server HWID hashes, kill-switch notice, expiry).
  - **Publish & Keys tab:** Public key fingerprint, staged JSON diff preview, dry-run verify, **1-Click Sign & `git push`** to local checkout of `Nyx0xX/synaptix-licenses`.
- `templates/github-pages-repo/` — Starter layout (`.gitattributes`, `v1/studio/licenses.json`, `v1/customers/`, `README.md`) for bootstrapping `Nyx0xX/synaptix-licenses`.

## Build & Test Gate (Once Scaffolded)

```powershell
cargo test --manifest-path "SynaptixLicense\Cargo.toml" --workspace
cargo check --manifest-path "SynaptixLicense\crates\synaptix-license-core\Cargo.toml" --target i686-pc-windows-msvc
```
