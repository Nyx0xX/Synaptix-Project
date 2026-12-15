---
owner: client-rebuild
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .gitignore
  - Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/vendor/SynaptixGuard/SYNC.md
---

# Client Rebuild — Cross-Team Interfaces

- **Root Git tracking:** `/Synaptix_Client_Server_Rebuild_AoP_4.15/` is **gitignored** from `Nyx0xX/Synaptix-Project.git` (local-only).
- **Track 1 (`SynaptixGuard`) vendor sync:** `03. Rebuild/vendor/SynaptixGuard/shared/{renderer,protocol}/` mirrors 14 files tracked in `03. Rebuild/vendor/SynaptixGuard/SYNC.md`. See [../../contracts/guard-rebuild/vendor-sync.md](../../contracts/guard-rebuild/vendor-sync.md).
- **Track 1 (`SynaptixGuard`) control-plane wire:** `SynPacketHeader` (`0x5359`) & `Opcodes.h` — see [../../contracts/guard-rebuild/control-plane-wire.md](../../contracts/guard-rebuild/control-plane-wire.md) (no live port-`10005` TCP client wired in `03. Rebuild/src/` yet — `CTR-011`).
- **Track 2 (`AuthServer & Launcher`):**
  - `SynaptixLauncher` already spawns PE64 `SynaptixClient.exe` / `Reforged Faith Online.bin` directly (`start`, no DLL injection/LAA) — see [../../contracts/guard-launcher/launch-and-injection.md](../../contracts/guard-launcher/launch-and-injection.md).
  - **Live AuthServer status (`CTR-011`):** Track 5 has **not yet run a live login probe against Rust `SynaptixAuthServer` (`synaptix-authd`)**; all historical `GM-3..GM-26` live probes ran against retired `LoginServerSD`/`AccountServerSD` + native `ZoneServer_Regular_1_0_x64.exe`.
- **`RFO_AoP_415/` & `Server/Synaptix-ZoneServer/` boundaries:**
  - `Server/Synaptix-ZoneServer/` is **strictly read-only** (IDA/reference only; live target is `RFO_AoP_415/Server/Zoneserver/RF_Bin/` + `Synaptix-core.dll`).
  - `RFO_AoP_415/Client/` assets/scripts are read-only, except `RFO_AoP_415/Client/Reforged Faith Online.bin` is Track 5's owner-approved drop-in deploy target (`build.ps1`).
  - **Active 4.55 `DataTable/*` test impact (`CTR-011`):** Current 4.55 `Item.edf` (48 sections, `MountItem` stride 204, Cloak stride 248) & `en-ph/NDItem.edf` cause **14 `--require-assets` EDF/formula/GM-26 tests to hard-fail** and **3 soft-degraded paths** (`PlaySessionWave11.cpp` also probes `en-gb/NDItem.edf`).
