# Synaptix Architecture

## 1. Overview & Monorepo Layout

SynaptixGuard is an enterprise-grade extension and security layer for RF Online 4.15 (Aether). The repository is organized as a clean monorepo with complete physical separation between source, build outputs, static content, prebuilt dependencies, and distributable releases.

```
SynaptixGuard/
├── .clang-format              # Formatting rules (Allman style, C++17)
├── .editorconfig              # Editor indentation and encoding configuration
├── Directory.Build.props      # Centralized MSBuild configuration
├── Synaptix.sln               # Unified Visual Studio Solution
├── build.bat                  # One-click build entrypoint
├── deploy.bat                 # Safe dry-run and live deployment entrypoint
├── backup.bat                 # Standalone timestamped backup creator
│
├── build/                     # Transient build artifacts (ignored by VCS)
│   ├── bin/                   # Output binaries grouped by project & configuration
│   └── obj/                   # Intermediate compilation objects preserving relative dirs
│
├── src/                       # All compile-time source code
│   ├── shared/                # Shared header-only contracts
│   │   └── protocol/          # Wire protocol headers (Protocol.h, Opcodes.h, ModNames.h)
│   ├── client/                # RF Online 32-bit Client module (Synaptix.dll)
│   │   ├── app/               # Entrypoint (DllMain), exports, and initialization
│   │   ├── core/              # Memory manipulation, logging, config adapters
│   │   ├── net/               # Control plane client & packet handling
│   │   ├── hooks/             # Engine detours (D3D, Winsock, Input, UI, Grade)
│   │   ├── nativefix/         # Always-on fixes (HTTP crash bypass, high-precision timer)
│   │   ├── mods/              # Switchable feature modules (AutoLoot, Ping, CooldownTimer, etc.)
│   │   ├── addresses/         # Client binary memory offset maps
│   │   └── ui/                # ImGui rendering and overlay UI
│   ├── server/                # RF Online 64-bit ZoneServer module (Synaptix-core.dll)
│   │   ├── app/               # Entrypoint (DllMain), exports, initialization
│   │   ├── core/              # Core logging, configuration, memory helpers
│   │   ├── net/               # Control plane TCP server, session manager
│   │   ├── hooks/             # Server engine detours and dispatchers
│   │   ├── nativefix/         # Core server fixes (DQS performance, log bypass)
│   │   ├── mods/              # Server gameplay mods (AnimusRank, BankMoneyLimit, etc.)
│   │   ├── lua/               # LuaJIT runtime integration, FFI bridge, loader
│   │   └── addresses/         # ZoneServer memory symbol maps
│   └── boot/                  # ZoneServer bootstrap injector (SynaptixBoot.dll). The legacy WinForms launcher was removed on 2026-11-14 (zip: ..\backup\Launcher); its replacement is ..\Synaptix Launcher (Tauri/Rust)
│
├── third_party/               # External vendor libraries (headers & static libs)
│   ├── argon2/                # Password hashing
│   ├── asio/                  # Header-only networking
│   ├── imgui/                 # Immediate mode graphical user interface
│   ├── luajit/                # LuaJIT headers and import libraries
│   ├── lua-modules/           # LuaSocket, LuaSQL-ODBC, Mime headers
│   ├── mimalloc/              # High performance memory allocator
│   ├── minhook/               # x86/x64 API detour library
│   └── nanodbc/               # Modern C++ ODBC wrapper
│
├── content/                   # Static runtime game content shipped with Synaptix
│   ├── client/                # Fonts, sprites, launcher EDF/INI/banners
│   └── server/                # Lua system scripts, mod scripts, SQL migrations
│
├── prebuilt/                  # Unmodified third-party & host executables
│   ├── client/                # RF_Online.bin
│   └── server/                # ZoneServer_Regular_1_0_x64.exe, AntiCpXSvr.dll, Lua DLLs
│
├── release/                   # Assembled distribution payload
│   ├── client/                # Ready-to-copy client game directory contents
│   ├── server/                # Ready-to-copy server zone bin directory contents
│   └── manifest.json          # Cryptographic manifest (SHA-256 and byte sizes)
│
├── Tools/                     # Automation scripts and utilities
│   ├── Build-Solution.ps1     # Dynamic MSBuild runner
│   ├── Deploy-Release.ps1     # Safe dry-run and atomic file deployer
│   ├── New-ReleasePackage.ps1 # Release packager assembling build + content + prebuilt
│   ├── Test-Naming.ps1        # Linting tool for naming standards & ModConfig parity
│   ├── Test-Repository.ps1    # Monorepo CI verification harness (5 test suites)
│   └── create_backup.ps1      # Backup generator with timestamping & SHA-256 hash
│
└── docs/                      # Architectural documentation and specifications
    ├── baseline.md            # Checksum and structure baseline audit
    ├── conventions.md         # Naming, categorization, and coding rules
    ├── protocol.md            # Client-server wire protocol specification
    ├── rename-map.csv         # Complete audit trail of all refactored files
    └── adr/                   # Architecture Decision Records
```

---

## 2. Component Architecture & Targets

| Project | Target Binary | Architecture | Output Location | Role |
|---|---|---|---|---|
| **Synaptix.Client** | `Synaptix.dll` | Win32 (x86) | `build/bin/Synaptix.Client/` | Injected into `RF_Online.bin`. Manages UI overlays, client fixes, networking, and player-side mods. |
| **Synaptix.Boot** | `SynaptixBoot.dll` | x64 | `build/bin/Synaptix.Boot/` | Early-stage bootstrapper loaded by ZoneServer to initialize runtime hooks and patch protection. |
| **Synaptix.Server** | `Synaptix-core.dll` | x64 | `build/bin/Synaptix.Server/` | Core server engine extension loaded into `ZoneServer_Regular_1_0_x64.exe`. Manages Lua scripting, server hooks, and packet logic. |
| **Synaptix Launcher** (sibling project `..\Synaptix Launcher`) | `SynaptixLauncher.exe` | x86 (Tauri v2 + Rust, WebView2) | `..\Synaptix Launcher\release\SynaptixLauncher\` | Replaces the retired WinForms launcher. Not part of `Synaptix.sln`; `Tools\New-ReleasePackage.ps1` runs its `Tools\New-LauncherPackage.ps1` and copies the package into `release\client`. Authenticates, optionally patches, writes `DefaultSet.tmp`, starts `RF_Online.bin` elevated with `Synaptix.dll` injected. |

---

## 3. Directory & Responsibility Principles

1. **Category by Directory, Never by Prefix:**
   - No category prefixes (`Mod_`, `Features_`, `Twk_`, `Fix_`, `Opt_`).
   - Every file name is standard `PascalCase` reflecting its specific domain (e.g., `AutoLoot.cpp`, `Ping.cpp`, `HTTP.cpp`).
   - Location dictates responsibility:
     - `hooks/`: Detours interception layer hooking into game binary functions.
     - `nativefix/`: Always-on engine bug corrections or crash bypasses with no toggle.
     - `mods/`: Switchable features governed by `ModConfig` keys.
     - `addresses/`: Memory offsets and symbol maps.
     - `net/`: Control plane networking and protocol framing.
     - `lua/`: Lua script environment and C++ to Lua interop.

2. **Strict Physical Isolation:**
   - Source code (`src/`) never contains static game content, prebuilt third-party DLLs, or compiled outputs.
   - Intermediate and target outputs are directed to `build/obj/` and `build/bin/` via `Directory.Build.props`.
   - Object files are scoped via `$(IntDir)%(RelativeDir)` to prevent object collision between similarly named translation units.

3. **Single Contract Header for Protocol:**
   - Both client and server consume wire protocol structures exclusively from `src/shared/protocol/`.
   - `Protocol.h` defines `SynPacketHeader` with static assertion guarantee of 8 bytes.
   - `Opcodes.h` defines strongly typed `enum class Opcode : uint16_t`.
   - `ModNames.h` defines string constants for ModConfig keys, ensuring compile-time parity between C++ and Lua.
