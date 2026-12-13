# Baseline Audit Record — Phase 0

- **Date:** 2026-10-24
- **Safety Net Archive:** `D:\Coding Zone\Synaptix_Project\backup\01.00\Synaptix_Project (v01.07) - before monorepo.zip`
- **Archive SHA-256:** `92F7C23BD85E231F434DEF2223BB50E82660E6FDAF8A7EBC3D46B47214C2E73F`
- **Archive Size:** 118,321,094 bytes
- **Archive Timestamp:** 2026-10-24 10:46:48 +07:00 (verified: contains `NativeFix/Fix_Http.cpp` from 10:35:36)

---

## 1. Baseline Built Binaries

| Target | Architecture | Path | Size (bytes) | SHA-256 |
|---|---|---|---|---|
| `Synaptix.dll` | x86 (Win32) | `Synaptix_Release\Client\Synaptix\Synaptix.dll` | 478,208 | `A643A05ECCB0BC988E77A3742C7E6C914FAA83491A5A499ADD17FEB73B336B25` |
| `SynaptixBoot.dll` (Server) | x64 | `Synaptix_Release\Server\SynaptixBoot.dll` | 11,776 | `3572E096ED4F4FB6CF20422C7527408B63D6C068D934BF119DFEBE5ED53F2B29` |
| `Synaptix-core.dll` | x64 | `Synaptix_Release\Server\Synaptix\Bin\Synaptix-core.dll` | 267,264 | `493F7A785267290E23C22A4027690DC4E82B911501034952F415517784D21A42` |
| `SynaptixLauncher.exe` | Any CPU (.NET 4.7.2) | `Synaptix_Release\Client\SynaptixLauncher.exe` | 260,608 | `71631E1EF47142F7A8132263320EB59EB4E0418474C6743571C2DC7C8E5EC3C1` |

---

## 2. Export Tables (`dumpbin /exports`)

### `Synaptix.dll` (Win32)
```text
ordinal hint RVA      name
      1    0 000037B0 SynAPI_GetServers = _SynAPI_GetServers
      2    1 00002750 SynAPI_Launch
      3    2 00002750 SynAPI_Login
      4    3 00003780 SynAPI_SetHost = _SynAPI_SetHost
      5    4 000025A0 SynaptixConfig
      6    5 000025A0 SynaptixInit
      7    6 000025A0 SynaptixVersion
```

### `SynaptixBoot.dll` (x64)
```text
ordinal hint RVA      name
      1    0 00001260 Synaptix_Wakeup
```

### `Synaptix-core.dll` (x64)
- 0 exports (injected / loaded as game server extension dll via bootstrapper).

---

## 3. Build Log Summary

All 4 projects built successfully using MSBuild 17.12:
- `Synaptix_Client.vcxproj` (Release|Win32): 0 errors, 0 warnings
- `Synaptix_Core.vcxproj` (Release|x64): 0 errors
- `SynaptixBoot.vcxproj` (Release|x64): 0 errors
- `SynaptixLauncher.csproj` (Release|Any CPU): 0 errors, Obfuscar obfuscation applied cleanly

---

## 4. Directory Audit (E13) Classification

| Directory | Classification | Action |
|---|---|---|
| `Synaptix_Client\HookLibrary` | Dead / Abandoned C# prototype | Delete in Phase 1 hygiene |
| `Synaptix_Client\Debug` | Generated build intermediate | Clean/ignore |
| `Synaptix_Client\Database\Symbols` | Active IDA Symbol Headers | Move to `src/client/addresses/` |
| `Synaptix_Client\Synaptix_Release` | Generated legacy build output | Delete in Phase 1 hygiene |
| `SynaptixBoot\Synaptix.d7661096` | Generated build intermediate | Clean/ignore |
| `SynaptixLauncher\Obfuscated` | Generated build output | Relocate to `build/obj` / `build/bin` |
| `SynaptixLauncher\.vs` | IDE metadata | Clean/ignore |

---

## 5. Provisional (⚠) Names Resolution (R1 / R2 / Taxonomy)

| Original File | Classification | Resolved Target | Rationale |
|---|---|---|---|
| `Synaptix_Client/SynaptixMain.cpp` | Dead stub | Omit / Delete | Stated deprecated inside file |
| `Synaptix_Client/SynaptixUI.{h,cpp}` | UI Overlay | `src/client/ui/Overlay.{h,cpp}` | Clean PascalCase, ns `UI` |
| `Synaptix_Client/Synaptix_FunctionMap.h` | Address map | `src/client/addresses/FunctionMap.h` | IDA RVA constants |
| `Synaptix_Client/Database/Symbols/*.h` | Address symbols | `src/client/addresses/*.h` | Logical symbols for client addresses |
| `Synaptix_Core/SynaptixCore.{h,cpp}` | Server Core | `src/server/core/Core.{h,cpp}` | R2: redundant prefix dropped |
| `Synaptix_Core/SynaptixMemory.{h,cpp}` | Lua memory bind | `src/server/lua/Memory.{h,cpp}` | Lua binding |
| `Synaptix_Core/SynaptixAccount.{h,cpp}` | Core auth logic | `src/server/core/Account.{h,cpp}` | Core login & account verification |
| `Synaptix_Core/SynaptixAnimus.{h,cpp}` | Lua animus bind | `src/server/lua/Animus.{h,cpp}` | Lua binding + detour |
| `Synaptix_Core/SynaptixCommand.h` | Core command queue | `src/server/core/Command.h` | In-game command struct and queue |
| `Synaptix_Core/SynaptixQueue.h` | Net thread queue | `src/server/net/Queue.h` | Thread-safe network queue |
| `Synaptix_Core/SynaptixGameLoop.cpp` | Dead stub | Omit / Delete | Stated deprecated inside file |
| `Synaptix_Core/Extensions/SynaptixExtension.{h,cpp}` | Extension interface | `src/server/core/Extension.{h,cpp}` | Base interface for server modules |
| `Synaptix_Core/Extensions/Tweaks/Twk_Map.{h,cpp}` | Engine collision fix | `src/server/nativefix/MapCollisionLimit.{h,cpp}` | Always-on defect fix (15k -> 30k collision points) |
| `Synaptix_Core/Extensions/Tweaks/Twk_Class.{h,cpp}` | ModConfig `ClassEvolution` | `src/server/mods/ClassEvolution.{h,cpp}` | R1: matches ModConfig key `ClassEvolution` |
