---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/Tools/New-ReleasePackage.ps1
  - SynaptixGuard/Tools/Publish-LauncherConfig.ps1
  - SynaptixLauncher/Tools/New-LauncherPackage.ps1
---

# Guard ↔ Launcher Packaging Contract

## Release Assembly Flow (Verified Across Tracks 1 & 2)

1. `SynaptixGuard/Tools/New-ReleasePackage.ps1` calls `Build-Solution.ps1 -Configuration $Configuration -Target "Build"` (default `x64` builds Rust + all 3 C++ DLLs) and locates sibling `..\SynaptixLauncher`.
2. Unless `-SkipBuild` is set, it runs `SynaptixLauncher\Tools\New-LauncherPackage.ps1`, emitting `SynaptixLauncher\release\SynaptixLauncher\` (`SynaptixLauncher.exe` 32-bit `i686` + `Synaptix\Launcher\themes\*` excluding `_template` and `dummy-ember`).
3. `New-ReleasePackage.ps1` wipes `release\` (`Remove-Item -Recurse -Force`), assembles `release\client\` (`content\client\*`, `RF_Online.bin`, `Synaptix\Synaptix.dll`, launcher payload) and `release\server\` (`content\server\Synaptix`, `prebuilt\server\*` incl. `AntiCpXSvr.dll`, `aop_zone_extender.dll`, LuaJIT/LuaSQL DLLs, `SynaptixBoot.dll`, `Synaptix-core.dll`), strips `.pdb`s, and writes `release\manifest.json`.
4. **Confirmed dead code (`CTR-004`):** `$keptIni` preservation (`New-ReleasePackage.ps1:66-70`) is safe to remove — `release\` is wiped earlier and release `SynaptixLauncher.exe` ignores `Launcher.ini` (`Tools/Launcher.ini.sample` is debug-only).

## Remote Config Signing Bridge

- `SynaptixGuard/Tools/Publish-LauncherConfig.ps1` (owning `content/launcher/remote.json` and calling `Sign-PatchManifest.ps1`) is **superseded for AuthServer-hosted Hub** (`SignedLauncherHub` + Panel publisher), retained only for legacy static-repo staging via `SynaptixLauncher/Tools/New-LauncherUpdate.ps1`.
