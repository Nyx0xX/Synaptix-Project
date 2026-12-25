---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixGuard/src/server/lua
  - SynaptixGuard/src/server/net/ModSyncServer.cpp
  - SynaptixGuard/src/server/net/ModSyncServer.h
  - SynaptixGuard/content/server/Synaptix/Config/SynaptixCore.lua
  - SynaptixGuard/content/server/Synaptix/Mods/Mod_NpcBuffer.lua
  - SynaptixGuard/content/server/Synaptix/Database/Synaptix_DB_ModBuffExtension.sql
  - SynaptixGuard/content/server/Synaptix/Database/Synaptix_DB_ModItemCollection.sql
  - SynaptixGuard/content/server/Synaptix/Database/Synaptix_DB_ModAuctionHouse.sql
---

# ZoneServer LuaJIT Runtime, `ModSyncServer` and DB Migrations

## LuaJIT Bridge (`src/server/lua/`) & Migrations

- C++ bindings: `LuaManager`, `Account`, `Animus`, `Memory`, `Player`, `UIConfig`.
- Scripts ship from `content/server/Synaptix/` (`Mod_ContEffect.lua` / `System_Mod_ContEffect.lua` retired and removed); `SynaptixCore.lua` reads `SYNAPTIX_MSSQL_USER` / `SYNAPTIX_MSSQL_PASS` from env and configures `SynaptixConfig.License` (`CustomerID` / `SYNAPTIX_CUSTOMER_ID`, `CacheDir`, optional `LicenseUrl`, no secrets/HWIDs).
- **`Mod_NpcBuffer.lua` & `NpcBuffer::Detail::BuildDefaultCatalog()`:** Aligned 1:1 to official RF Online 4.55 `specialstore` (8 racial Lv 6 buffs: Bellato 4 Holy Forces `1/17, 1/15, 1/18, 1/19`; Cora 3 Dark Forces `1/0, 1/5, 1/6`; Accretia 1 ClassSkill `2/471`).
- **Idempotent `RF_WORLD` migrations (`content/server/Synaptix/Database/`):** `Synaptix_DB_ModBuffExtension.sql`, `Synaptix_DB_ModItemCollection.sql`, `Synaptix_DB_ModAuctionHouse.sql`.
- `prebuilt/server/` ships `ZoneServer_Regular_1_0_x64.exe`, `AntiCpXSvr.dll`, `aop_zone_extender.dll`, and LuaJIT/LuaSQL DLLs.

## `ModSyncServer` (`src/server/net/`) & Custom Game-Socket Opcodes

- Binds plaintext TCP on `0.0.0.0:10005` (`server/app/DllMain.cpp`, `ModSyncServer.cpp`); `Network.{h,cpp}` + `Queue.h` support packet dispatch.
- **ModSync TCP `10005` feature opcodes:** Legacy `300..1200` + new mod pairs `1300/1301` (`ItemCollection`), `1400/1401` (`NpcBuffer`), `1500/1501` (`AuctionHouse`), `1600/1601` (`PartySizeExpansion`), `1700/1701` (`BuffExtension`), `1800/1801` (`AutoReconnect`).
- **Game-socket custom pairs:** `[85, 19]` (`AuctionHouse`), `[17, 115]`/`[17, 116]` (`NpcBuffer`), `[17, 117..]` (`ItemCollection`/`BuffExtension`/`PartySizeExpansion`).
- **License entitlement propagation (`ModSyncServer.cpp`, `LuaManager.cpp:246-302`):** Keeps `100 -> 101 AuthSuccess`, filters `701 ClientConfigReply` against `products.guard_server.allowed_mods`, and gates feature opcodes to empty replies when disallowed. Client `Synaptix.dll` makes zero outbound HTTP calls.
- **Known security/NAT limits (`CTR-009`):** `m_SessionMap` keyed by `remoteIP_`, guarded only by `UIConfigProtocol::ClearsSession(role_)`; `SessionAuthRequest` (`103`) remains an unvalidated stub. `UIConfigRequest` (`1200`) MUST use a dedicated one-shot `SessionRole::UIContent` socket.
- Wire & Cash Wallet contracts: [../../../../contracts/guard-rebuild/control-plane-wire.md](../../../../contracts/guard-rebuild/control-plane-wire.md), [../../../../contracts/guard-auth/cash-wallet-rest.md](../../../../contracts/guard-auth/cash-wallet-rest.md).
