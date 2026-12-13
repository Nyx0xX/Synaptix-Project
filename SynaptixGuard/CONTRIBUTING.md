# Contributing to Synaptix

This guide outlines standards and workflows for adding features, hooks, fixes, and scripts to the Synaptix codebase.

---

## 1. Naming & Coding Standards

1. **PascalCase Only:** All file names, class names, structs, and enum types must use `PascalCase`.
2. **Zero Prefixes:** Never prefix file names with `Mod_`, `Features_`, `Twk_`, `Fix_`, or `Opt_`. The folder indicates the category.
3. **No Relative Cross-Includes:** Never use `../` to access sibling or external directories. Always use paths relative to configured include roots:
   - Shared headers: `#include "protocol/Protocol.h"`
   - Local modules: `#include "mods/AutoLoot.h"`, `#include "hooks/D3D.h"`
4. **Frozen Runtime Names:** Do not alter DLL target names (`Synaptix.dll`, `SynaptixBoot.dll`, `Synaptix-core.dll`, `SynaptixLauncher.exe`) or exported symbols (`SynAPI_*`, `Synaptix_Wakeup`).

---

## 2. Workflows

### How to Add a New Switchable Mod (C++)

1. **Define the ModConfig Key:**
   - In `src/shared/protocol/ModNames.h`, add the mod key constant:
     ```cpp
     inline constexpr const char* MyNewFeature = "MyNewFeature";
     ```
2. **Implement Client Mod:**
   - Create `src/client/mods/MyNewFeature.h` and `src/client/mods/MyNewFeature.cpp`.
   - Inherit from `IClientMod` and declare `virtual const char* Name() const override { return Protocol::ModNames::MyNewFeature; }`.
   - Register the mod instance in `src/client/core/ModRegistry.cpp`.
3. **Implement Server Mod (if applicable):**
   - Create `src/server/mods/MyNewFeature.h` and `src/server/mods/MyNewFeature.cpp`.
   - Register the mod handler in the server initialization pipeline.
4. **Configure Lua Toggle:**
   - Add the configuration entry to `content/server/Synaptix/Config/ModConfig.lua`:
     ```lua
     MyNewFeature = { mode = "enable", type = 2 },
     ```

---

### How to Add a New Infrastructure Hook

Hooks are reusable detours into game binary subsystems (e.g., rendering, networking, UI dispatch).

1. **Locate or Add Address Offset:**
   - In `src/client/addresses/Offsets.h` (or server equivalent), declare the target function address:
     ```cpp
     constexpr uintptr_t TargetSubroutine = 0x005A1234;
     ```
2. **Implement Hook Class:**
   - Add header and implementation under `src/client/hooks/` (or `src/server/hooks/`), e.g., `src/client/hooks/SubsystemName.h`.
   - Use MinHook (`MH_CreateHook`) to install the detour.
   - Dispatch events to registered listeners rather than embedding feature-specific gameplay logic directly inside the hook handler.

---

### How to Add a NativeFix (Engine Bug Correction)

A `NativeFix` is an always-on correction for an RF Online engine bug, crash, or performance bottleneck. It has no ModConfig toggle and remains active at all times.

1. **Implement Fix:**
   - Place source files under `src/client/nativefix/` or `src/server/nativefix/` (e.g., `src/server/nativefix/DQSPerformance.cpp`).
2. **Apply Patch in NativeFix Loader:**
   - Call your patch during early engine initialization (`NativeFix::Install()` in `src/client/app/DllMain.cpp` or server equivalent).
   - Document the specific disassembly addresses, register states, and bug description in comments.

---

### How to Add a Server Lua Mod

1. **Create Lua Script:**
   - Create `content/server/Synaptix/Mods/Mod_MyNewFeature.lua`.
   - Follow the established Synaptix Lua lifecycle (`OnInit`, `OnLoop`, `OnChat`, `OnPacket`).
2. **Add Entry to ModConfig:**
   - Enable the script in `content/server/Synaptix/Config/ModConfig.lua`.
3. **Package & Deploy:**
   - Run `powershell -File Tools/New-ReleasePackage.ps1` to sync `content/` to `release/`.

---

## 3. Testing & Verification

Before submitting any code changes, execute the monorepo test suite:

```powershell
.\Tools\Test-Repository.ps1
```

All 5 verification gates must pass:
1. Zero `../` relative cross-includes.
2. 100% adherence to PascalCase with zero category prefixes.
3. Clean source directory free of compiled artifacts.
4. Zero-error compilation across all 4 targets in Release configuration.
5. Exact match on binary export symbol tables.
