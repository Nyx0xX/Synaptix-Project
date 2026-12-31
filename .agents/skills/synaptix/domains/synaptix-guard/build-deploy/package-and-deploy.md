---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-30
source_paths:
  - SynaptixGuard/deploy.bat
  - SynaptixGuard/Tools/New-ReleasePackage.ps1
  - SynaptixGuard/Tools/Deploy-Release.ps1
---

# SynaptixGuard Packaging and Deployment

> **Single-door deploy law (ALL tracks & `.Aether`):** Stage all edited game files into `SynaptixGuard/content/` (source), `SynaptixGuard/prebuilt/` (vendor bins), or `SynaptixGuard/release/` (via `New-ReleasePackage.ps1`). Never copy directly into `RFO_AoP_415/{Client,Server}` — deploy **exclusively** via **`SynaptixGuard\deploy.bat`** (`Deploy-Release.ps1`).

```powershell
# Assemble release/{client,server} (builds Rust + 3 DLLs + calls ..\SynaptixLauncher\Tools\New-LauncherPackage.ps1 unless -SkipBuild)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\New-ReleasePackage.ps1" -Configuration Release

# Canonical deploy entrypoint — DRY RUN (preview only; CAUTION: invokes New-ReleasePackage.ps1 -SkipBuild!)
SynaptixGuard\deploy.bat  # interactive menu: [1] Dry Run, [2] Live Deploy
# (or non-interactive dry-run: powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Deploy-Release.ps1")

# Canonical deploy entrypoint — LIVE (requires explicit owner approval; stops if ZoneServer or RF_Online.bin is running/locked)
SynaptixGuard\deploy.bat -Apply
```

## Live Targets & Critical Deploy Hazards (Verify Before `-Apply`)

- **Canonical live DLL targets (deployed exclusively via `deploy.bat -Apply`):** `RFO_AoP_415/Client/Synaptix/Synaptix.dll`, `RFO_AoP_415/Server/Zoneserver/RF_Bin/Synaptix/Bin/Synaptix-core.dll`, and `RFO_AoP_415/Server/Zoneserver/RF_Bin/SynaptixBoot.dll`.
- **Live `SynaptixCore.lua` preservation:** `Deploy-Release.ps1` now automatically preserves live `server/Synaptix/Config/SynaptixCore.lua` on `-Apply` (preventing customer ID / live server config clobbering).
- **Server script packaging (`2026-12-30`):** `New-ReleasePackage.ps1:78-79` now packages `content/server/script/` → `release/server/script/`. `QuestLvUpEvent.dat` (`SHA-256: 3453F06672622DCBB051BDD86CA9F5A977A05AC08971167907BBCE964FB07304`) deployed via `deploy.bat -Apply` (`0` client, `1` server; backup `Backups/deploy_20261230_225124/server/script/QuestLvUpEvent.dat`).
- **No `DataTable\*` auto-skip:** `Deploy-Release.ps1` skips only `.pdb` and hash-equal files, while `content/client/DataTable/` contains **15 `.edf` files** — running `-Apply` can overwrite active 4.55 test `RFO_AoP_415/Client/DataTable/*`! Always check [../../../governance/release-and-deploy-guardrails.md](../../../governance/release-and-deploy-guardrails.md).
- **Backup-wipe trap:** `Deploy-Release.ps1 -Apply` stores backups at `SynaptixGuard\release\backup\<yyyyMMdd_HHmmss>\`, **but** running `Deploy-Release.ps1` (even dry-run!) invokes `New-ReleasePackage.ps1 -SkipBuild`, which runs `Remove-Item $releaseDir -Recurse -Force` and **wipes prior backups**!
- **Missing launcher lock check:** `Deploy-Release.ps1` checks `ZoneServer_Regular_1_0_x64` and `RF_Online.bin`, not `SynaptixLauncher.exe`.
- After deploying, record updated hashes with `python -B .agents/skills/synaptix/scripts/probe_workspace_state.py`.
