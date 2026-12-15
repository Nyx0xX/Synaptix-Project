---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .gitmodules
  - .gitattributes
  - README.md
---

# Git, Submodules, LFS, and Identity

## Repository & Author Identity

- **Remote `origin`:** `https://github.com/Nyx0xX/Synaptix-Project.git` (private, default branch `main`).
- **Sole author/committer:** `Nyx0xX <nyx0xx.ops@gmail.com>`.
- **No co-author trailers:** Never append `Co-authored-by:` lines to commits.
- **Do not run `git init`:** The monorepo root is already initialized.

## Git Submodules (`.gitmodules`)

| Path | Upstream URL |
|---|---|
| `SynaptixGuard/third_party/argon2` | `https://github.com/P-H-C/phc-winner-argon2.git` |
| `SynaptixGuard/third_party/asio` | `https://github.com/chriskohlhoff/asio.git` |

- `SynaptixGuard/third_party/nanodbc` is vendored directly (not a submodule) to preserve local patches.

## Line Endings & Git LFS (`.gitattributes`)

- `* text=auto`; `*.bat`, `*.cmd`, `*.ps1`, `*.sln`, `*.vcxproj`, `*.vcxproj.filters`, `*.props` forced `eol=crlf`; `*.sh` forced `eol=lf`.
- **Binary-exact (`-text`):** `remote.json`, `*.sig`, `SynaptixGuard/src/shared/**`, and `**/vendor/SynaptixGuard/**` — prevents CRLF conversion from breaking Ed25519 signatures or raw SHA-256 vendor-sync checks.
- **Git LFS:** `*.glb filter=lfs diff=lfs merge=lfs -text`.
