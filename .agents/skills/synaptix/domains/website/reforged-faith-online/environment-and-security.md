---
owner: website
status: verified
last_verified_commit: c0f94d2
last_verified_date: 2027-01-02
source_paths:
  - SynaptixWebsite/Reforged Faith Online/.env.example
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/configuration/environment.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/index.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/security/synaptixLicense.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/middlewares/csrfProtection.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/middlewares/ipFirewall.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/database/passwordHashing.ts
---

# Website Environment Keys and Security Guards

> Variable **names** only — never write secret values into skills or repo docs.

## Required & Mode-Specific `.env` Keys (`environment.ts`)

- **Core / Production:** `NODE_ENV`, `HOST` (default `127.0.0.1`), `PORT` (`4150`), `CORS_ORIGIN` (prod: `https://reforgedfaith.id`), `JWT_SECRET`, `JWT_EXPIRES_IN`, `COOKIE_NAME`, `COOKIE_DOMAIN` (optional; empty → `__Host-rfo_session`, set e.g. `.reforgedfaith.id` in prod → `__Secure-rfo_session` with `Domain=<COOKIE_DOMAIN>` per RFC 6265bis via `buildSessionCookieOptions`), `TRUST_PROXY` (dev default `false`; prod behind Cloudflare+Caddy: `2`).
- **SynaptixLicense v1 (`.env.example:22-29`, `environment.ts:47-56`):** `SYNAPTIX_CUSTOMER_ID`, `SYNAPTIX_LICENSE_CACHE_DIR` (defaults to gitignored `services/platform-api/data/storage/license-cache`, blank-safe via `.transform()`), optional `SYNAPTIX_LICENSE_BASE_URL` (HTTPS-only enforced at runtime).
- **Sandbox (`RF_GAME_DRIVER=sandbox`):** Runs with defaults; with `SEED_DEV_DATA=true` (non-prod) requires `SEED_DEV_STAFF_PASSWORD` + `SEED_DEV_PLAYER_PASSWORD` (`>= 8` chars). Optional frontend: `VITE_DEV_STAFF_PASSWORD`, `VITE_DEV_PLAYER_PASSWORD`.
- **Live MSSQL (`RF_GAME_DRIVER=mssql`):** `RF_MSSQL_HOST`, `RF_MSSQL_PORT`, `RF_MSSQL_USER`, `RF_MSSQL_PASSWORD` (empty → `sqlcmd -E`), `RF_MSSQL_ENCRYPT`, `RF_MSSQL_TRUST_SERVER_CERTIFICATE`, `RF_DB_USER`, `RF_DB_WORLD`, `RF_DB_BILLING`, `RF_ALLOW_LIVE_WRITES`, optional `SERVER_DISPLAY_INI_PATH` (default `''`).
- **Live Synaptix (`RF_GAME_DRIVER=synaptix`):** Adds `SYNAPTIX_AUTH_API_URL`, `SYNAPTIX_AUTH_API_TOKEN`, `STAFF_SSO_DEFAULT_ROLE`, `STAFF_BOOTSTRAP_ADMIN_USERNAMES`.
- **Midtrans Snap Top-Up (`.env.example`, `environment.ts`):** `MIDTRANS_IS_PRODUCTION` (default `false`), `MIDTRANS_SERVER_KEY`, `MIDTRANS_SIGNATURE_SECRET_KEY`, `MIDTRANS_CLIENT_KEY` (public; served via `GET /api/v1/payments/midtrans/config`).
- **Optional:** `SYXD_WEB_CATALOG_DIR` (defaults empty; when set, `syxdCatalogLoader.ts` loads `SYXD` v1 `target === 3` `Visibility::Web` bundles via Node v22 `zlib.zstdDecompressSync` with full-file `manifest.json` SHA-256 + `64/256 MiB` bomb caps, keeping `data/catalog/*.json` fallback intact), `DISCORD_BRIDGE_URL`, `DISCORD_BRIDGE_TOKEN` (no fallback to Auth API token), `NEWS_IMAGE_ALLOWED_HOSTS`, `RATE_LIMIT_{AUTH,COMMERCE,ADMIN,PUBLIC,ARMORY,TICKET}_MAX`, `TICKET_MAX_OPEN_PER_ACCOUNT`, `SSE_MAX_CONCURRENT_PER_IP`, `POPULATION_DISPLAY_ENABLED`, `POPULATION_DUMMY_BASE`, `POPULATION_LIVE_MULTIPLIER`.

## Security, Auth Transport & OpSec NO-GOs

- **Fail-fast `SynaptixLicense v1` gate (`index.ts`, `synaptixLicense.ts`):** Zero-dep Node.js v22+ Ed25519 startup gate fails closed whenever `SYNAPTIX_CUSTOMER_ID` is non-empty, `NODE_ENV=production`, or `RF_ALLOW_LIVE_WRITES=true` (requires valid signature or 72h signed offline cache with `products.website.enabled === true`).
- **Cookie-only auth & session-bound HMAC CSRF (`csrfProtection.ts`, `apiClient.ts`):** Raw JWT `token` is removed from `AuthSessionSchema` and all JSON auth responses. Browser sessions use strictly `HttpOnly` cookie (`__Host-rfo_session` auto-enabled in `NODE_ENV=production`) + strict `Origin`/`Referer` allowlist + session-bound HMAC `X-CSRF-Token`. Exact-path CSRF exemption applies to `POST /api/v1/payments/midtrans/webhook` (`app.ts`, `csrfProtection.ts`), verified via constant-time SHA-512 `signature_key`; Helmet CSP (`app.ts`) & Caddy docs (`documentation/deployment-dns-checklist.md`) allowlist Midtrans Snap domains (`app.midtrans.com`, `api.midtrans.com`, plus sandbox in non-prod).
- **Loopback fail-closed & ephemeral dev JWT:** `DEFAULT_DEV_JWT_SECRET` is removed (per-process random secret in dev; fail-closed on prod, live writes, or non-loopback `HOST`). Leave `TRUST_PROXY=false` unless behind a trusted reverse proxy.
- **Async bounded KDF & live recovery (`passwordHashing.ts`, `authRoutes.ts`):** Uses async `crypto.pbkdf2` (`210,000` iterations, 128B UTF-8 cap, 3-slot semaphore; never `pbkdf2Sync`). Live AuthServer upserts/resets write `$external$synaptix-auth$v1` sentinel, revoke all active `auth_sessions`, and enforce per-account recovery cooldowns.
- **HTTP/SSE IP Firewall & prod redaction (`ipFirewall.ts`, `app.ts`, `healthRoutes.ts`):** `node:net` `BlockList` enforces `firewall_ip_blocks` across HTTP and live SSE stream eviction. Production `/api/v1/health` returns `{ status: 'ok' }` only, `/api/v1/openapi.json` requires authenticated staff, and loopback `connectSrc` is stripped from Helmet CSP.
- **UI/API OpSec Copy Invariant:** Never expose internal subsystem/product/DB names (`SynaptixGuard`, `SynaptixAuthServer`, `Synaptix-AuthServer`, `SynaptixLauncher.exe`, `synaptix_auth.ip_blocklist`, `RF_WORLD`, `Character.edf`, `tbl_ItemCharge`, `ServerDisplay.ini`, `platform-api`) in public, player, or staff UI copy or API messages (`UI_LEAK_HITS=0` in `9f348a8` across `HomePage`, `ServicesTab`, `WebStorePage`, `ServerStatusPage`, `WorldAtlasPage`, `StaffDistributionSection`) — use generic labels or at most `"Protected by Synaptix"`.
- **Production Caddy Reference (`documentation/deployment-dns-checklist.md`):** Scopes HSTS, Midtrans-aware CSP, `X-Frame-Options: DENY`, and `Permissions-Policy` to static HTML only (avoiding duplicate `/api/*` headers) and returns real `404` for missing `/assets/*`, `/fonts/*`, `/models/*`, `/textures/*`.
- **Empty numeric var trap & news covers:** Leave optional `RATE_LIMIT_*_MAX` unset (never `KEY=`). External `https://` news cover URLs require allowlisting in `NEWS_IMAGE_ALLOWED_HOSTS`.
