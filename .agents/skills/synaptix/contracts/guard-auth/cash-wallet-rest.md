---
owner: synaptix-guard
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - SynaptixGuard/src/server/mods/AuctionHouse.h
  - SynaptixGuard/src/server/mods/AuctionHouse.cpp
  - SynaptixGuard/content/server/Synaptix/Mods/Mod_AuctionHouse.lua
---

# Guard Server ↔ AuthServer Cash Wallet REST Contract

`SynaptixGuard` server-side `AuctionHouse` defaults to `Currency = "cash"` with `CashBackend = "auth_api"`, consuming `SynaptixAuthServer`'s PostgreSQL billing ledger via `winhttp.lib` (`WINHTTP.dll`) inside `Synaptix-core.dll` (resolving the legacy MSSQL `RF_BILLING` vs PostgreSQL `account_billing.cash_balance` split-brain).

## Load-Bearing `SynaptixAuthServer` Endpoints (`http://127.0.0.1:28080`)

Authenticated via `Authorization: Bearer <api_bearer_token>`:

- **`GET /api/v1/overview`** — startup readiness & auth probe; fail-closed on non-200; 10s auto-recovery + GM `%ah probe`.
- **`GET /api/v1/billing/:account_serial`** — reads player Cash Coin balance; expects JSON integer field `"cash_balance"`.
- **`POST /api/v1/billing/:account_serial/wallet`** — atomic PostgreSQL debit/credit with `tx_type` in `AH_BUY | AH_SELL | AH_REFUND | AH_FEE`, `delta`, `reference_id`, `world_name`; expects HTTP `200` + `"cash_balance"`, or HTTP `400` on insufficient funds.

## Token Resolution & Client Isolation Invariants

- **Bearer token resolution order:** Lua `AuthApiToken` → env `SYNAPTIX_AUTH_API_TOKEN` → Lua `AuthServerConfigPath` → auto-discovered sibling `SynaptixAuthServer/authserver.toml` (never committed in Lua/Git, never logged).
- **Zero Client Outbound HTTP:** `Synaptix.dll` MUST remain strictly `CLIENT_HTTP_IMPORTS=NONE` (`dumpbin /imports`). All Cash Coin calls run server-side in `Synaptix-core.dll` and sync to client via `[85, 19] S2C_ConfigAndBalance`.
- **Cross-team freeze for Track 2 (`SynaptixAuthServer`):** Do not rename or break `/api/v1/overview`, `/api/v1/billing/:serial`, `/api/v1/billing/:serial/wallet`, or the `"cash_balance"` field without coordinating with Track 1.
