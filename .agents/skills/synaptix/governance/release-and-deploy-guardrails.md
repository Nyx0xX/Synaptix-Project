---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-18
source_paths:
  - SynaptixGuard/deploy.bat
  - SynaptixGuard/Tools/Deploy-Release.ps1
  - SynaptixGuard/Tools/New-ReleasePackage.ps1
---

# Release and Deploy Guardrails

## Single-Door Staging & Deploy Law (Mandatory for ALL Dev Roles)

- **Zero direct writes to `RFO_AoP_415/`:** No dev track (Tracks 1–6 or `.Aether` specialists) may write, copy, or patch files directly into `RFO_AoP_415/Client/` or `RFO_AoP_415/Server/`.
- **Canonical staging roots under `SynaptixGuard/`:**
  - `SynaptixGuard/content/` (`client/`, `server/`, `launcher/`) — master source for all edited game files (`.edf`, `ND*.edf`, `.dat`, Lua, maps, `.msh`/`.bn`/`.ani`/`.dds`/`.spr`/`.eff`, configs).
  - `SynaptixGuard/prebuilt/` — prebuilt/vendor runtime binaries.
  - `SynaptixGuard/release/` — assembled release package built from `content/` + `prebuilt/` + compiled binaries via `SynaptixGuard/Tools/New-ReleasePackage.ps1` (do not hand-edit `release/` as sole source; `New-ReleasePackage.ps1` rebuilds it).
- **Exclusive deployment gate:** Files may enter `RFO_AoP_415/Client/` and `RFO_AoP_415/Server/` **ONLY** via **`SynaptixGuard/deploy.bat`** (`deploy.bat` for dry-run preview; `deploy.bat -Apply` for live deploy after owner approval).

## Hard Approval Gates (Owner Sign-Off Required)

1. **Never overwrite `RFO_AoP_415/Client/DataTable/*`** (active 4.55 test mode) without explicit owner approval.
2. **Never start, stop, or restart live game servers** (`ZoneServer_Regular_1_0_x64.exe`, `synaptix-authd`, PostgreSQL, Discord bot) or initiate live client logins without explicit owner approval.
3. **Never run `SynaptixGuard/deploy.bat -Apply`** without first running a dry-run (`deploy.bat` / option `[1]`) and getting owner approval.
4. **Never commit, push, or alter `.gitignore`** without owner confirmation (especially before tracking `.agents/` or releasing cross-team changes).

## Process-Lock & Script Safety

- `SynaptixGuard/Tools/Deploy-Release.ps1 -Apply` refuses to run while `ZoneServer_Regular_1_0_x64.exe` or `RF_Online.bin` is running or locked (does **not** check `SynaptixLauncher.exe` yet — close Launcher manually before `-Apply`). Targets `RFO_AoP_415\Client` and `RFO_AoP_415\Server\Zoneserver\RF_Bin` by default.
- **`DataTable\*` hazard:** `Deploy-Release.ps1` has **no `DataTable\*` auto-skip**, while `SynaptixGuard/content/client/DataTable/` contains 15 `.edf` files — never run `-Apply` blindly while 4.55 test mode is active.
- **Backup-wipe hazard:** Even a dry-run of `Deploy-Release.ps1` invokes `New-ReleasePackage.ps1 -SkipBuild`, which runs `Remove-Item release\ -Recurse -Force` and wipes prior `release\backup\<ts>\` snapshots. Copy critical backups outside `release\` and record SHA-256 via `probe_workspace_state.py` before deploying.

## Environment Rules

- PowerShell 5.1 only: never chain with `&&` or `||`; use `;` and verify `$LASTEXITCODE` / `$?`.
- `*.bin` is not in `PATHEXT`; launch `RF_Online.bin` via `SynaptixLauncher.exe` or `Start-Process -FilePath`.
- Run `python -B` everywhere so `__pycache__` is not created.
