# Synaptix Codebase Conventions

This document defines the architectural conventions, naming rules, exception register, and ban list enforced across SynaptixGuard.

---

## 1. Golden Rules

### R1 — One Name Across Languages
Every mod or feature must share the exact same identifier across all representations:
- C++ Class & Source: `AutoLoot` (`src/client/mods/AutoLoot.cpp`)
- ModConfig Key: `AutoLoot` (`content/server/Synaptix/Config/ModConfig.lua`)
- Protocol Constant: `Protocol::ModNames::AutoLoot` (`src/shared/protocol/ModNames.h`)
- Lua Script: `Mod_AutoLoot.lua`
- Console / Log Tag: `[AutoLoot]`

### R2 — Category by Folder, Not Prefix
Folder hierarchy denotes category. File and class names must never carry redundant prefixes:
- `hooks/`: Detours of game binary subsystems (`D3D.cpp`, `Winsock.cpp`).
- `nativefix/`: Always-on engine corrections without toggles (`HTTP.cpp`, `DQSPerformance.cpp`).
- `mods/`: Switchable features governed by ModConfig (`AutoLoot.cpp`, `Ping.cpp`).
- `addresses/`: Symbol and offset tables (`Offsets.h`).
- `net/`: Network transport and packet handling (`ControlPlane.cpp`).
- `app/`: Process initialization and exports (`DllMain.cpp`, `Exports.def`).

### R3 — Single Shared Protocol Contract
Protocol headers live exclusively under `src/shared/protocol/`.
- `Protocol.h`: Wire packet layout (`SynPacketHeader`, magic `0x5359`, static assertion to 8 bytes).
- `Opcodes.h`: Strongly typed opcode definitions (`enum class Opcode : uint16_t`).
- `ModNames.h`: Compile-time ModConfig key constants.
- No cross-project relative includes (`../`) are permitted.

### R4 — Strict Physical Isolation
- `src/`: Only compilation sources.
- `build/`: Transient build outputs (`bin/`, `obj/`).
- `content/`: Shippable static game data (Lua scripts, fonts, configs, sprites).
- `prebuilt/`: Fixed external runtime executables and libraries (`RF_Online.bin`, `ZoneServer...`).
- `release/`: Packaged payload ready for client/server distribution.

---

## 2. Frozen Runtime Names

The following identifiers form binary and runtime contracts with the host game client, zone server, and launcher. **They must not be modified:**

| Frozen Item | Role & Reason |
|---|---|
| `Synaptix.dll` | Win32 client module injected into `RF_Online.bin` |
| `SynaptixBoot.dll` | x64 bootstrap module injected into ZoneServer |
| `Synaptix-core.dll` | x64 core server module loaded by ZoneServer |
| `SynaptixLauncher.exe` | Client launcher and authentication executable |
| `SynAPI_*` & `Synaptix_Wakeup` | Exported C function symbols used by injectors |
| ModConfig Keys | Protocol keys exchanged between server and client |
| Lua Runtime Directory Structure | Loader expects `Synaptix/{Config,Mods,System}/...` |
| Magic `0x5359` & Port `10005` | Control plane TCP wire protocol |

---

## 3. Exception Register

The only recognized exceptions to the zero-prefix and one-name conventions:

| ID | Exception | Justification |
|---|---|---|
| **X1** | `mods/MoneyLimit` serves `PlayerMoneyLimit` and `BankMoneyLimit` | Single unified logic handler managing two distinct ModConfig keys. |
| **X2** | Server namespace `Synaptix::` retained | Preserved for compatibility with existing server core modules. |
| **X3** | Legacy Hungarian identifiers (`m_p…`, `g_…`) | Untouched during migration; renamed on touch only. |
| **X4** | Frozen names (§2) | Runtime compatibility guarantees. |
| **X5** | Lua `Mod_` and `System_Mod_` file prefixes | Required by `Init.lua` script loader; Lua lacks native namespaces. |

---

## 4. Name Ban List

The following naming patterns are prohibited in new C++ and project files:

- **Redundant category prefixes:** `Mod_`, `Features_`, `Twk_`, `Fix_`, `Opt_`.
- **Status/Version suffixes:** `_new`, `_old`, `_v2`, `_backup`, `_final`, `_copy`.
- **Vague nouns:** `Helper`, `Common`, `Misc`, `Util`, `Manager` (for new classes).
- **Marketing buzzwords:** `Ultra`, `Super`, `Smart`, `Enhanced`, `Advanced`.
- **Redundant brand prefixes inside source:** `Synaptix*` prefix on files inside `src/`.
- **Relative parent paths in includes:** `#include "../..."`.
