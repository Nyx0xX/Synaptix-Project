# Security, RBAC & Operations Guide

## Production Safety Guardrails

1. **`RF_GAME_DRIVER` & `RF_ALLOW_LIVE_WRITES`**:
   - Default configuration in `.env.example` sets `RF_GAME_DRIVER=sandbox` and `RF_ALLOW_LIVE_WRITES=false`.
   - Even when `RF_GAME_DRIVER=mssql` or `synaptix` is enabled to read live `RF_User` / `RF_WORLD` / `BILLING` data, all live write operations (`tbl_ItemCharge`, Cash Coin adjustments, bans/mutes) remain **blocked** unless `RF_ALLOW_LIVE_WRITES=true` is explicitly configured.
2. **External Service Bridges (`.env` Runtime Secrets)**:
   - `SYNAPTIX_AUTH_API_URL` (default `http://127.0.0.1:28080`) & `SYNAPTIX_AUTH_API_TOKEN`.
   - `DISCORD_BRIDGE_URL` (default `http://127.0.0.1:28085`) & `DISCORD_BRIDGE_TOKEN` (falls back to `SYNAPTIX_AUTH_API_TOKEN` when empty).
   - `NODE_ENV=production` refuses startup if `JWT_SECRET` uses the development default or is shorter than 32 characters.
   - In any `NODE_ENV`, `RF_ALLOW_LIVE_WRITES=true` refuses startup if `JWT_SECRET` uses the development default or is shorter than 32 characters.
3. **CSRF, Security Headers & Rate Limiting**:
   - Strict CORS origin allowlist (`CORS_ORIGIN`, e.g. `https://reforgedfaith.id` in production) plus Origin/Referer check and session-bound HMAC `X-CSRF-Token` validation on cookie-authenticated mutations.
   - Production cookies (`NODE_ENV=production` with default `COOKIE_NAME=rfo_session`) auto-upgrade to `__Host-rfo_session` (`HttpOnly; Secure; SameSite=Lax; Path=/`).
   - Helmet security headers (`X-Frame-Options: DENY`, `X-Content-Type-Options: nosniff`, `Referrer-Policy`, Content Security Policy with loopback `connectSrc` stripped in production) plus HTTP/SSE IP firewall (`firewall_ip_blocks`).
   - Rate limiting tiers: auth, commerce, admin, public, armory, tickets (per account) and SSE concurrency, plus login/password-verification cooldowns keyed on username and client IP. Passwords are hashed with async bounded `PBKDF2-HMAC-SHA512` (210,000 iterations).
   - See [deployment-dns-checklist.md](./deployment-dns-checklist.md) for `reforgedfaith.id` Cloudflare DNS, TLS Full (Strict), `www` -> apex redirect, and reverse-proxy configuration.
4. **Idempotency Keys (`Idempotency-Key`) & Typed Confirmation**:
   - Store purchase, coupon redemption, coupon creation, currency adjustment, account moderation and item distribution require `Idempotency-Key`. The key is reserved before execution (`409 IDEMPOTENCY_IN_PROGRESS` for a concurrent duplicate); only `2xx` responses are stored and replayed, anything else releases the key; keys are pruned after 7 days.
   - Store orders: Cash Point debit is atomic; lifecycle `PENDING` -> `DELIVERED` | `FAILED` | `REFUND_FAILED`; `CASH_PACK` products return `501 PAYMENT_GATEWAY_REQUIRED` until a verified payment gateway exists.
   - Coupons: creation requires `store:coupons:manage` and `CONFIRM_COUPON_CREATE`; limits are 100,000 Cash Points, 365 Premium days and 100,000 redemptions; reward item codes must exist in the catalog.
   - High-risk Staff Portal actions require a typed confirmation phrase and mandatory reason string, recorded in a SHA-256 hash-chained `audit_logs` table (verifiable via `GET /api/v1/administration/audit-logs/verify`).

## Granular RBAC Matrix (`ROLE_PERMISSIONS`)

| Permission | `administrator` | `developer` | `game_master` | `customer_support` | `content_manager` |
| :--- | :---: | :---: | :---: | :---: | :---: |
| `server:status:read` | Yes | Yes | Yes | Yes | Yes |
| `server:maintenance:manage` (GM notice broadcast, IP firewall, population display) | Yes | Yes | - | - | - |
| `accounts:read` | Yes | Yes | Yes | Yes | - |
| `accounts:moderate` | Yes | - | Yes | - | - |
| `accounts:currency:adjust` | Yes | - | - | - | - |
| `characters:read` | Yes | Yes | Yes | Yes | - |
| `characters:items:distribute` | Yes | Yes | Yes | - | - |
| `store:catalog:manage` | Yes | Yes | - | - | Yes |
| `store:orders:read` | Yes | - | - | Yes | - |
| `store:coupons:manage` | Yes | - | - | - | - |
| `tickets:read` / `respond` | Yes | - | Yes | Yes | - |
| `news:publish` | Yes | - | - | - | Yes |
| `audit:read` | Yes | Yes | Yes | - | - |
| `staff:roles:manage` | Yes | - | - | - | - |

## Sandbox Test Credentials

In `sandbox` mode (and local `localhost` / `127.0.0.1` development), the following demo accounts are seeded and listed in `DEV_SANDBOX_ACCOUNTS` for quick login:

| Username | Role | Scope |
| :--- | :--- | :--- |
| `vanguard01` | Player | 5 character archetypes (`BELMALE`, `BELFEMALE`, `CORMALE`, `CORFEMALE`, `ACCRETIA`) |
| `admin_synaptix` | `administrator` | Full platform, currency, item, moderation, coupon, and role control |
| `dev_synaptix` | `developer` | Server maintenance, catalog, item distribution, audit logs |
| `gm_novus` | `game_master` | Account moderation, character inspection, item distribution, tickets |
| `support_desk` | `customer_support` | Account/character read, store orders, support ticket desk |
| `editor_ether` | `content_manager` | News publishing and Web Store catalog management |

Passwords are never committed. They are supplied locally through `SEED_DEV_STAFF_PASSWORD` and `SEED_DEV_PLAYER_PASSWORD` (API) and, optionally, `VITE_DEV_STAFF_PASSWORD` and `VITE_DEV_PLAYER_PASSWORD` (web quick-login prefill). Accounts are seeded only when `NODE_ENV !== 'production'` and `SEED_DEV_DATA=true`; both seed passwords must be at least 8 characters.

## Account, Session & Staff Hardening

- Changing the account password requires the current password (verified against Synaptix AuthServer in live mode) and revokes all other sessions. Failed attempts share the login cooldown, keyed on username and client IP.
- Staff roles from Synaptix SSO: only accounts flagged `is_staff` receive a role, `STAFF_SSO_DEFAULT_ROLE` (default `customer_support`), or `administrator` if listed in `STAFF_BOOTSTRAP_ADMIN_USERNAMES`. SSO-assigned roles are removed when the flag is cleared; roles assigned by an administrator are kept.
- Role changes and moderation are rank-checked (administrator > developer > game_master > customer_support = content_manager): no self changes, nothing against equal or higher rank.
- Unhandled errors return `INTERNAL_ERROR` / `Internal server error.`; details are logged server-side with the request id. Keep `TRUST_PROXY=false` in local loopback dev; behind a reverse proxy set an explicit hop count (`1` for Nginx/Caddy, `2` for Cloudflare -> Nginx/Caddy) or trusted proxy CIDR list (`TRUST_PROXY=true` is rejected in production).
- `npm run backup:db --workspace=@reforged-faith/platform-api` writes a `VACUUM INTO` snapshot of the platform database to `../backups`.
- Live password change requires the player to be logged out of the game. Password recovery tokens are generated but no mail delivery is implemented, so recovery is not functional in production until a mailer is added.
- Seeding: demo data is only created when NODE_ENV !== 'production' and SEED_DEV_DATA=true; the local-staff login fallback follows the same rule. Sandbox mode works with an empty database.
- Process: `npm start` runs `dist/index.js` (Node >= 22.5); shutdown on SIGINT/SIGTERM is graceful with a 10 s hard exit. Request timeouts: keep-alive 60 s, headers 65 s, request 120 s.
- Rate limits can be tuned with `RATE_LIMIT_AUTH_MAX`, `RATE_LIMIT_COMMERCE_MAX`, `RATE_LIMIT_ADMIN_MAX`, `RATE_LIMIT_PUBLIC_MAX`, `RATE_LIMIT_ARMORY_MAX` and `RATE_LIMIT_TICKET_MAX`; `TICKET_MAX_OPEN_PER_ACCOUNT` caps open tickets.
