---
owner: synaptix-guard
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/build.bat
  - SynaptixGuard/Tools/Build-Solution.ps1
  - SynaptixGuard/Tools/Test-Repository.ps1
  - SynaptixGuard/Directory.Build.props
---

# SynaptixGuard Build and Test Commands

Run from workspace root using Windows PowerShell 5.1:

```powershell
# Canonical full build: Rust staticlib + all 3 C++ DLLs (Synaptix_Core|x64, SynaptixBoot|x64, Synaptix_Client|Win32)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Build-Solution.ps1" -Configuration Release -Platform x64 -Target Build

# Repository CI harness (naming, relative includes, clean src, builds, exports via vswhere/dumpbin, pre-built C++ tests)
powershell -NoProfile -ExecutionPolicy Bypass -File "SynaptixGuard\Tools\Test-Repository.ps1"
```

## Build Traps & CI Coverage Gaps

- **NEVER pass `-Platform x86` to `Build-Solution.ps1`:** `Synaptix.sln` maps `x64` and `x86` identically (`Core|x64`, `Boot|x64`, `Client|Win32`), while `Build-Solution.ps1` skips Rust on `-Platform x86` — causing a clean-tree link failure. Always use default `-Platform x64` (which `build.bat` and `New-ReleasePackage.ps1` do).
- **Output paths (`Directory.Build.props`):** `SynaptixGuard/build/bin/$(MSBuildProjectName)/$(Configuration)_$(Platform)/` (`Synaptix.Client`, `Synaptix.Server`, `Synaptix.Boot` — not `.sln` display names).
- **`Test-Repository.ps1` gaps:** Skips `ClientTests`/`ServerTests` unless pre-built; never runs `D3D9BridgeTests`, `D3D11PrototypeTests`, `test_radar_landmarks.py`, or Track 5's `check_vendor_sync.py`; loads `lua51.dll` from live `RFO_AoP_415\...` instead of `prebuilt\server\Synaptix\Bin`.
