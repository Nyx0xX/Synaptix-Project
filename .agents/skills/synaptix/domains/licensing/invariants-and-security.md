---
owner: licensing
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Track 6 — Licensing Security Invariants and NO-GOs

- **Offline private key ONLY:** `%USERPROFILE%\.synaptix-keys\license-master.key` MUST never enter `Synaptix_Project` or `synaptix-licenses`. Refuse to overwrite an existing key file on `keygen`.
- **Zero embedded GitHub PATs:** All runtime consumers fetch unauthenticated HTTPS from GitHub Pages (`https://nyx0xx.github.io/synaptix-licenses/v1/...`) with `max_redirects(0)`.
- **Zero raw keys or HWIDs on GitHub:** Only salted SHA-256 hashes (`SYNAPTIX-LIC-V1|<salt>|<normalized>`) are written to published JSON. Plaintext operator notes/keys live strictly locally in `%APPDATA%\SynaptixLicenseManager\vault.json`.
- **Exact-byte signing:** Sign raw UTF-8 LF bytes; enforce `*.json -text` and `*.sig -text` in the license repo `.gitattributes`.
- **Cross-target safety (`synaptix-license-core`):** Feature-gate optional deps (`hwid`, `fetch`) so `i686` Launcher, `x64` Studio/AuthServer, and `x64` `synaptix_engine` (`panic = "abort"`) compile with zero panics and minimal binary overhead.
- **Git identity:** Sole author/committer `Nyx0xX <nyx0xx.ops@gmail.com>` (no co-author trailers); never touch `.gitignore` or other tracks' folders.
