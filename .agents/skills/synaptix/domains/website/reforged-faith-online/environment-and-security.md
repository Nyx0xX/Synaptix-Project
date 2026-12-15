---
owner: website
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/configuration/environment.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts
---

# Website Environment Keys and Security Guards

> Variable **names** only — never write secret values into skills or repo docs.

## Required & Mode-Specific `.env` Keys (`environment.ts`)

- **Core / Production:** `NODE_ENV`, `PORT` (`4150`), `CORS_ORIGIN`, `JWT_SECRET`, `JWT_EXPIRES_IN`, `COOKIE_NAME`.
- **Sandbox (`RF_GAME_DRIVER=sandbox`):** Runs with defaults; with `SEED_DEV_DATA=true` (non-prod) requires `SEED_DEV_STAFF_PASSWORD` + `SEED_DEV_PLAYER_PASSWORD` (`>= 8` chars). Optional frontend: `VITE_DEV_STAFF_PASSWORD`, `VITE_DEV_PLAYER_PASSWORD`.
- **Live MSSQL (`RF_GAME_DRIVER=mssql`):** `RF_MSSQL_HOST`, `RF_MSSQL_PORT`, `RF_MSSQL_USER`, `RF_MSSQL_PASSWORD` (empty → `sqlcmd -E`), `RF_MSSQL_ENCRYPT`, `RF_MSSQL_TRUST_SERVER_CERTIFICATE`, `RF_DB_USER`, `RF_DB_WORLD`, `RF_DB_BILLING`, `RF_ALLOW_LIVE_WRITES`, optional `SERVER_DISPLAY_INI_PATH` (default `''`).
- **Live Synaptix (`RF_GAME_DRIVER=synaptix`):** Adds `SYNAPTIX_AUTH_API_URL`, `SYNAPTIX_AUTH_API_TOKEN`, `STAFF_SSO_DEFAULT_ROLE`, `STAFF_BOOTSTRAP_ADMIN_USERNAMES`.
- **Optional:** `DISCORD_BRIDGE_URL`, `DISCORD_BRIDGE_TOKEN` (no fallback to Auth API token), `NEWS_IMAGE_ALLOWED_HOSTS`, `RATE_LIMIT_{AUTH,COMMERCE,ADMIN,PUBLIC,ARMORY,TICKET}_MAX`, `TICKET_MAX_OPEN_PER_ACCOUNT`, `SSE_MAX_CONCURRENT_PER_IP`, `POPULATION_DISPLAY_ENABLED`, `POPULATION_DUMMY_BASE`, `POPULATION_LIVE_MULTIPLIER`.

## Security & Startup NO-GOs

- **Fail-fast `JWT_SECRET`:** Startup refuses default or `< 32`-char `JWT_SECRET` when `NODE_ENV=production` **or** `RF_ALLOW_LIVE_WRITES=true`.
- **Empty numeric var trap:** Leave optional `RATE_LIMIT_*_MAX` keys **unset**, never `KEY=` — `z.coerce.number().int().positive().optional()` coerces `""` to `0` and aborts startup.
- **`TRUST_PROXY` spoofing hazard:** Leave `''` unless behind a trusted reverse proxy (typically `1`), or clients can spoof `X-Forwarded-For` to bypass IP rate/SSE limits.
- **Cookies & CSRF:** Cookie `Secure` activates only when `NODE_ENV=production`. Cookie mutations require `Origin` in `CORS_ORIGIN` + `X-RFO-Request: 1` (exempt: `/api/v1/internal/*`).
- **News cover images:** External `https://` URLs require allowlisting in `NEWS_IMAGE_ALLOWED_HOSTS`.
