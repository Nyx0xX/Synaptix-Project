---
owner: synaptix-guard
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixGuard/src/server/lua
  - SynaptixGuard/src/server/net/ModSyncServer.cpp
  - SynaptixGuard/src/server/net/ModSyncServer.h
  - SynaptixGuard/content/server/Synaptix/Config/SynaptixCore.lua
---

# ZoneServer LuaJIT Runtime and `ModSyncServer`

## LuaJIT Bridge (`src/server/lua/`)

- C++ bindings: `LuaManager`, `Account`, `Animus`, `Memory`, `Player`, `UIConfig`.
- Scripts ship from `content/server/Synaptix/`; `SynaptixCore.lua` reads `SYNAPTIX_MSSQL_USER` / `SYNAPTIX_MSSQL_PASS` from env and configures `SynaptixConfig.License` (`CustomerID` / `SYNAPTIX_CUSTOMER_ID`, `CacheDir`, optional `LicenseUrl` at `:26-33`, no secrets/HWIDs).
- `prebuilt/server/` ships `ZoneServer_Regular_1_0_x64.exe`, `AntiCpXSvr.dll`, `aop_zone_extender.dll`, and LuaJIT/LuaSQL DLLs.

## `ModSyncServer` (`src/server/net/`)

- Binds plaintext TCP on `0.0.0.0:10005` (`server/app/DllMain.cpp`, `ModSyncServer.cpp`); `Network.{h,cpp}` + `Queue.h` support packet dispatch.
- **License entitlement propagation (`ModSyncServer.cpp`, `LuaManager.cpp:246-302`):** Keeps `100 -> 101 AuthSuccess`, filters `701 ClientConfigReply` against `products.guard_server.allowed_mods` (disabling unentitled mods & omitting `@UIConfig/1`, incl. empty-cache fallback), and gates opcodes `300`, `400`, `500`, `600`, `800`, `900`, `1000`, `1100`, `1200` to empty (`length=0`) replies when disallowed. Client `Synaptix.dll` makes zero outbound HTTP/GitHub calls.
- **Known security/NAT limits (`CTR-009`):** `m_SessionMap` is still keyed by `remoteIP_` (`std::map<std::string, SessionData>`), guarded only by `UIConfigProtocol::ClearsSession(role_)`; feature opcodes `300..1200` do not enforce session auth; `SessionAuthRequest` (`103`) is an unvalidated stub (`"User_Native"`, `grade=0`, `isValidated=false`).
- `UIConfigRequest` (`1200`) MUST use a dedicated one-shot `SessionRole::UIContent` socket.
- Full wire contract: [../../../../contracts/guard-rebuild/control-plane-wire.md](../../../../contracts/guard-rebuild/control-plane-wire.md).
