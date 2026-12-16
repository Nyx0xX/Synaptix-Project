---
owner: licensing
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLicense/crates/synaptix-license-core/src/lib.rs
  - SynaptixLicense/crates/synaptix-license-cli/src/audit.rs
  - SynaptixLicense/apps/license-manager/src-tauri/src/vault.rs
  - SynaptixLicense/apps/license-manager/src-tauri/src/repo.rs
  - SynaptixLicense/apps/license-manager/src/lib/api.ts
---

# Track 6 — Licensing Security Invariants and NO-GOs

- **Offline private key ONLY:** `%USERPROFILE%\.synaptix-keys\license-master.key` and `%APPDATA%\SynaptixLicenseManager\vault.json` are enforced outside any Git repo (`ensure_path_outside_git_repo`). `keygen` refuses to overwrite existing keys (`create_new`).
- **Zero embedded GitHub PATs:** All runtime consumers fetch unauthenticated HTTPS from GitHub Pages (`https://nyx0xx.github.io/synaptix-licenses/v1/...`) with `max_redirects(0)`.
- **Zero raw keys or HWIDs on GitHub:** Only salted SHA-256 hashes (`SYNAPTIX-LIC-V1|<salt>|<UPPER>`) are published; `check-repo` scans for plaintext key/PAT/raw-HWID leaks, CRLF, orphan `.sig`, and `auth_server.max_users > 2532`.
- **Exact-byte signing:** Sign raw UTF-8 LF bytes; enforce `*.json -text` and `*.sig -text` in the license repo `.gitattributes`.
- **Cross-target zero-panic safety (`synaptix-license-core`):** Feature-gated `hwid` & `fetch`, `ureq` v3 `native-tls` (Windows SChannel — no NASM on `i686`), zero panics in non-test code (`panic = "abort"` safe for Launcher, Studio, and Guard `synaptix_engine`).
- **Svelte 5 `$state` proxy pitfall:** Never call `structuredClone` directly on Svelte 5 `$state` reactive proxies (`DataCloneError` in `apps/license-manager/src/lib/api.ts`); use plain JSON cloning (`cloneState` via `JSON.parse(JSON.stringify(...))`) and defensive array copies instead.
- **Git identity:** Sole author/committer `Nyx0xX <nyx0xx.ops@gmail.com>` (no co-author trailers); never push unless operator explicitly triggers Push.
