---
owner: auth-launcher
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixLauncher/Tools/Test-FileSize.ps1
  - SynaptixLauncher/Tools/New-LauncherPackage.ps1
  - SynaptixLauncher/Cargo.toml
---

# Launcher 32-Bit `i686` Build and 200-Line Cap

## 200-Line File Cap (`R-Q1` — Blank-Line Caveat)

- `SynaptixLauncher/Tools/Test-FileSize.ps1` checks every `*.rs`, `*.ts`, `*.svelte`, `*.css`, and `*.ps1` under `SynaptixLauncher/` (excluding `node_modules`, `target`, `dist`, `gen`, `.git`) against `<= 200` lines.
- **PowerShell 5.1 caveat:** `Get-Content | Measure-Object -Line` skips blank lines, so 3 live Rust files exceed 200 physical lines while passing the script (`self_update.rs` 213/191, `launcher_ini.rs` 211/190, `r3_settings.rs` 203/183). Keep new/edited files `<= 200` physical lines.

## 32-Bit Target (`i686-pc-windows-msvc`)

- Deployed launcher is **32-bit** so it injects into 32-bit `RF_Online.bin` (it also directly spawns 64-bit `SynaptixClient.exe` without injection).
- Release profile: `opt-level = "s"`, `lto = true`, `codegen-units = 1`, `panic = "abort"`, `strip = true`.
- `New-LauncherPackage.ps1` (supports `-SkipBuild`, `-Zip`) runs:
  1. `npm run build`
  2. Sets `CARGO_ENCODED_RUSTFLAGS` (`0x1f`-separated because the workspace path contains a space) with `--remap-path-prefix` to strip local machine paths from panic strings.
  3. `cargo build --release --target i686-pc-windows-msvc --features custom-protocol`
  4. Copies `SynaptixLauncher.exe` and shippable themes (excluding `_template`, `dummy-ember`; no `Launcher.ini`) to `release/SynaptixLauncher/`.
  5. Verifies PE 32-bit header, admin manifest, absence of legacy forbidden strings (`R-S1`), build-path leak check, and `Test-FileSize.ps1`.
