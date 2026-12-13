# ADR 0001: Monorepo Physical Layout and Separation

## Context
Previously, SynaptixGuard mixed source code, prebuilt vendor DLLs, intermediate compiler files, game binaries, and release distributions across various directories (`Synaptix_Client/`, `Synaptix_Core/`, `Synaptix_Release/`, `Vendor/`). This caused accidental pollution of source trees, unpredictable include paths, and difficult deployment workflows.

## Decision
We adopted an international standard monorepo structure with strict physical separation:
- `src/`: Compile-time code only (`client`, `server`, `boot`, `launcher`, `shared`).
- `build/`: Transient intermediate (`obj/`) and final (`bin/`) outputs managed by `Directory.Build.props`.
- `content/`: Non-compiled game content (Lua scripts, fonts, sprites, UI layouts).
- `prebuilt/`: Fixed external dependencies and host executables (`RF_Online.bin`, `ZoneServer...`).
- `release/`: Assembled client and server packages accompanied by a verified `manifest.json`.

## Consequences
- **Positive:** Clean git checkouts, zero binary bloat in source directories, reproducible automated packaging, and deterministic build artifacts.
- **Negative:** Existing relative paths in external scripts had to be remapped (documented in `docs/rename-map.csv`).
