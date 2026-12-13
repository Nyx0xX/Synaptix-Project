# Synaptix Project Monorepo

Private monorepo for the Reforged Faith Online (RF Online Age of Patron 4.15) ecosystem.

## Tracked Products

| Product | Path | Stack |
|---|---|---|
| **SynaptixGuard** | `SynaptixGuard/` | C++ / MSBuild / PowerShell |
| **SynaptixLauncher** | `SynaptixLauncher/` | Rust / Tauri |
| **SynaptixStudio** | `SynaptixStudio/` | Rust workspace |
| **SynaptixClientRebuild** | `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/` | C++20 / D3D11 / CMake |
| **SynaptixAuthServer** | `SynaptixAuthServer/` | Rust workspace / Tauri |
| **SynaptixWebsite** | `SynaptixWebsite/` | TypeScript / Node.js |

## Local-Only Runtime

`RFO_AoP_415/` is intentionally excluded via `.gitignore` and remains local-only (client/server game runtime assets and binaries).

## Cloning & Prerequisites

This repository uses **Git Submodules** (`SynaptixGuard/third_party/argon2`, `SynaptixGuard/third_party/asio`) and **Git LFS** (for `*.glb` 3D model assets).

```powershell
git clone --recursive <repo-url>
git lfs install --local
git lfs pull
```

## Build & Test Commands

- **SynaptixGuard**:
  - `powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Test-Repository.ps1"`
  - `powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Deploy-Release.ps1"` (dry run; omit `-Apply`)
- **SynaptixClientRebuild**:
  - `python -B "Synaptix_Client_Server_Rebuild_AoP_4.15\Client\03. Rebuild\tools\check_vendor_sync.py"`
- **SynaptixStudio**:
  - `cargo test --manifest-path "SynaptixStudio\Cargo.toml" --workspace`
- **SynaptixLauncher**:
  - `powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixLauncher\Tools\Test-FileSize.ps1"`
  - `cargo check --manifest-path "SynaptixLauncher\Cargo.toml"`
- **SynaptixAuthServer**:
  - `cargo test --manifest-path "SynaptixAuthServer\Cargo.toml" --workspace`
- **SynaptixWebsite**:
  - `npm test` and `npm run typecheck` inside `SynaptixWebsite/`
