---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/Tools/New-ReleasePackage.ps1
  - SynaptixGuard/Tools/Deploy-Release.ps1
---

# SynaptixGuard Packaging and Deployment

```powershell
# Assemble release/{client,server} (builds Rust + 3 DLLs + calls ..\SynaptixLauncher\Tools\New-LauncherPackage.ps1 unless -SkipBuild)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\New-ReleasePackage.ps1" -Configuration Release

# Deploy DRY RUN (default — preview only; CAUTION: still invokes New-ReleasePackage.ps1 -SkipBuild!)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Deploy-Release.ps1"

# Deploy LIVE (requires explicit owner approval; stops if ZoneServer or RF_Online.bin is running/locked)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Deploy-Release.ps1" -Apply
```

## Critical Deploy Hazards (Verify Before `-Apply`)

- **No `DataTable\*` auto-skip:** `Deploy-Release.ps1` skips only `.pdb` and hash-equal files, while `content/client/DataTable/` contains **15 `.edf` files** — running `-Apply` can overwrite active 4.55 test `RFO_AoP_415/Client/DataTable/*`! Always check [../../../governance/release-and-deploy-guardrails.md](../../../governance/release-and-deploy-guardrails.md).
- **Backup-wipe trap:** `Deploy-Release.ps1 -Apply` stores backups at `SynaptixGuard\release\backup\<yyyyMMdd_HHmmss>\`, **but** running `Deploy-Release.ps1` (even dry-run!) invokes `New-ReleasePackage.ps1 -SkipBuild`, which runs `Remove-Item $releaseDir -Recurse -Force` and **wipes prior backups**!
- **Missing launcher lock check:** `Deploy-Release.ps1` checks `ZoneServer_Regular_1_0_x64` and `RF_Online.bin`, not `SynaptixLauncher.exe`.
- After deploying, record updated hashes with `python -B .agents/skills/synaptix/scripts/probe_workspace_state.py`.
