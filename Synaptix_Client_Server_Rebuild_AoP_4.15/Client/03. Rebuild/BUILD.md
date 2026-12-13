# Synaptix 64-bit Client — Build Guide

> Tree: `Client\03. Rebuild\` (the only buildable source; the legacy tree is archived under
> `Client\99. Legacy_Archive\03. Rebuild_legacy\` and must not be built from).
> Last verified: 2026-11-22, MSVC 14.42.34433 (v143), Windows SDK 10.0.22621.0, MSBuild 17.12.

## Prerequisites
- Visual Studio 2022 with the v143 x64 toolset and a Windows 10/11 SDK.
  MSBuild is not on `PATH`: `D:\Apps\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe`
  (`build.ps1` finds it, or falls back to `vswhere`).
- Python 3 (only for the tools; always run as `python -B`).

## Build, check and test in one step
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".\build.ps1"                      # Release + Debug, checker, tests
powershell -NoProfile -ExecutionPolicy Bypass -File ".\build.ps1" -Configuration Release
powershell -NoProfile -ExecutionPolicy Bypass -File ".\build.ps1" -Clean               # full rebuild
powershell -NoProfile -ExecutionPolicy Bypass -File ".\build.ps1" -NoTests
```
The script works from any current directory, stops at the first failing step, and ends with `BUILD OK` or
`BUILD FAILED: <step>`. It never writes outside this folder and never deploys anything.

Manual equivalent:
```powershell
& '<MSBuild.exe>' '.\Synaptix-Client.sln' /m /t:Build /p:Configuration=Release /p:Platform=x64 /nologo /v:minimal
python -B .\tools\check_module_deps.py
.\build\bin\Release_x64\SynaptixClientTests.exe
```

## What gets built
| Project | Output (`build\bin\<Config>_x64\`) | Contents |
| :--- | :--- | :--- |
| `SynaptixClientLib` | `SynaptixClientLib.lib` | every `src\**\*.cpp` except `src\app\Main.cpp` |
| `SynaptixClient` | `SynaptixClient.exe` | `src\app\Main.cpp` + the library |
| `SynaptixClientTests` | `SynaptixClientTests.exe` | every `tests\**\*.cpp` + the library |

Settings (in `Synaptix.Cpp.props`): x64 only, C++20, `/W4 /WX /permissive- /utf-8 /sdl`, static CRT,
whole-program optimisation in Release. A warning is a build failure. Intermediates: `build\obj\`; logs:
`build\logs\`.

**Adding a file:** drop it into the right `src\<module>\` or `tests\` folder — sources are picked up by
glob; do not add items to the project files.

## Tests
```powershell
.\build\bin\Release_x64\SynaptixClientTests.exe                                   # offline tests
.\build\bin\Release_x64\SynaptixClientTests.exe --list
.\build\bin\Release_x64\SynaptixClientTests.exe --filter BuildInfo
.\build\bin\Release_x64\SynaptixClientTests.exe --assets "D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client" --require-assets
```
- The asset root can also come from the environment variable `SYNAPTIX_ASSET_ROOT`.
- Tests that need real game files are **skipped** without an asset root; with `--require-assets` a missing
  root is a failure.
- Last line: `TESTS run=<n> passed=<n> failed=<n> skipped=<n>`; exit code 0 only when nothing failed.
- Policy (ADR-T01-004): tests assert structural invariants, never a snapshot of the live data.

## Module dependency check
`python -B .\tools\check_module_deps.py` — fails on a forbidden module dependency, a non-root-relative
include, Direct3D headers outside `render`, platform headers outside `app, core, net, render, audio`, and
any Direct3D 9 header. The matrix is at the top of the script and in `docs\architecture\ARCHITECTURE.md`.

## Running the client
`.\build\bin\Release_x64\SynaptixClient.exe --version` prints the build line. At `GM-0` the client does
nothing else.

## Never do
- Never copy a build into `RFO_AoP_415\` or any folder outside `Client\`.
- Never run the archived `build_Client.bat` (it overwrites the live game binary).
- Never start a live server connection without asking the project owner (login tokens are single-use and
  expire in about 120 seconds).
