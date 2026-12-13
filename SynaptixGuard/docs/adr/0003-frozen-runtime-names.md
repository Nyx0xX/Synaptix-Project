# ADR 0003: Frozen Runtime Names and Binary Contracts

## Context
Refactoring project names and file structures carries the risk of breaking runtime interoperability with the host game client (`RF_Online.bin`), the zone server executable (`ZoneServer_Regular_1_0_x64.exe`), and injection harnesses.

## Decision
We declared a strict set of **Frozen Runtime Names** that must remain invariant regardless of repository file and project structure:
- DLL Target Names: `Synaptix.dll`, `SynaptixBoot.dll`, `Synaptix-core.dll`
- Launcher Name: `SynaptixLauncher.exe`
- Exported Symbol Signatures: `SynAPI_*`, `Synaptix_Wakeup`
- Lua Loader Path Hierarchy: `Synaptix/Config/`, `Synaptix/Mods/`, `Synaptix/System/`
- TCP Port: `10005`, Protocol Magic: `0x5359`

MSBuild properties (`TargetName`, `AssemblyName`) and linker exports (`Exports.def`) are pinned to these frozen values.

## Consequences
- **Positive:** Zero risk of breaking host injection, loader chains, or cross-process IPC.
- **Negative:** Internal project names (`Synaptix.Client`, `Synaptix.Server`) differ from binary target filenames, requiring explicit MSBuild property definitions.
