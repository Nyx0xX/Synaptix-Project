---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/authserver.sample.toml
  - SynaptixAuthServer/docs/PRODUCTION_READINESS.md
  - SynaptixAuthServer/panel/package.json
  - SynaptixLauncher/package.json
  - SynaptixGuard/src/shared/protocol/Protocol.h
  - SynaptixGuard/src/server/net/ModSyncServer.cpp
  - SynaptixGuard/src/server/core/Core.cpp
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/configuration/environment.ts
  - SynaptixWebsite/Reforged Faith Online/applications/web-platform/vite.config.ts
---

# Canonical Ports and Framing Map

## Default Ports (Verified Across Tracks 1, 2 & 3)

| Port | Bind / Firewall Exposure | Service | Protocol |
|---|---|---|---|
| `443` | Public Allow (HTTPS reverse proxy → `127.0.0.1:28080` / web) | Edge TLS proxy | HTTPS / WSS |
| `10001` | `0.0.0.0` (Public Allow) | `synaptix-authd` Login | RF binary (`_MSG_HEADER`, `[21, x]`) |
| `10005` | `0.0.0.0` (Public Allow; plaintext unauth — `CTR-009`) | `SynaptixGuard` `ModSyncServer` | TCP `SynPacketHeader` (`0x5359`) |
| `27780` | `0.0.0.0` (Public Allow) | `ZoneServer` game gate | RF binary (AES/crypt) |
| `28000` | `127.0.0.1` (disabled default, Block externally) | `synaptix-authd` legacy control | Binary (`enable_legacy_control`) |
| `28080` | `127.0.0.1` (proxy behind `443` TLS) | `synaptix-authd` `axum` API/WS | HTTP/JSON + WS + `/metrics` |
| `28085` | `127.0.0.1` (local, `DISCORD_BRIDGE_PORT`) | `discord-bot` Ticket Bridge | HTTP/JSON |
| `29000` | `127.0.0.1` (CIDR-allowlisted, Block externally) | `synaptix-authd` Zone link | RF binary (`[1, x]`, `[20, 1]`, `[50, x]`) |
| `4150` | Wildcard (`PORT`, proxy behind `443` TLS) | `SynaptixWebsite` `platform-api` | HTTP/JSON + SSE |
| `5173` | `host: true` (dev/preview; static `dist/` in prod) | `SynaptixWebsite` `web-platform` | HTTP (proxies `/api` → `127.0.0.1:4150`) |
| `5174` | `127.0.0.1` (dev only) | `SynaptixLauncher` Vite | HTTP |
| `5175` | `127.0.0.1` (dev only) | `SynaptixAuthServer` panel Vite | HTTP |
| `5176` | `127.0.0.1` (dev only) | `SynaptixLicense` Manager Vite | HTTP |
| `5432` | `127.0.0.1` (Block externally) | PostgreSQL 17 (`synaptix_auth`) | PostgreSQL wire |
| `1433` | `127.0.0.1` / `localhost` (Block externally) | MS SQL Server (`RF_WORLD`, `RF_User`, `BILLING`) | TDS |

## Framing & World Capacity

- **RF binary header:** 4-byte `_MSG_HEADER` `[wSize: u16 LE][type0: u8][type1: u8]`. Control-plane header: 8-byte `SynPacketHeader` (`0x5359`).
- **World capacity:** Native `ZoneServer` hard cap is **`2532` (`0x9E4`)** concurrent users; `auth-core` clamps `> 2532 → 2532` and `0 → 1`.
