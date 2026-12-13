# ADR 0002: Zero-Prefix PascalCase Naming Standard

## Context
Source files previously used inconsistent prefixes such as `Mod_`, `Features_`, `Twk_`, `Fix_`, and `Opt_`, or redundant brand prefixes like `SynaptixClient.cpp`. This led to stuttering naming patterns (e.g., `mods/Mod_AutoLoot.cpp`) and fragmented terminology across client, server, and Lua scripts.

## Decision
1. Eliminate all category prefixes on C++ files and classes.
2. Use folder names (`mods/`, `hooks/`, `nativefix/`) as the sole category indicator.
3. Enforce strict `PascalCase` with fully capitalized acronyms (`HTTP`, `FPS`, `RPC`, `GMCommand`).
4. Establish the **One Name Across Languages (R1)** rule: C++ class name, ModConfig key, Lua mod filename, and log tags must use the exact same feature identifier.

## Consequences
- **Positive:** Intuitive navigation, professional international standard naming, automated linting via `Test-Naming.ps1`.
- **Negative:** Required careful renaming and symbol mapping across ~300 files (audited in `docs/rename-map.csv`).
