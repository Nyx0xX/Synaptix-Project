# Platform API v1 Reference

Base URL: `/api/v1` (proxied from Vite `:5173` to `http://127.0.0.1:4150` in development).

All responses use the standard `ApiResponse<T>` envelope (unhandled errors return `INTERNAL_ERROR` / `Internal server error.` with no internal detail; `requestId` echoes a client `x-request-id` only if it matches `^[A-Za-z0-9._-]{1,64}$`):
```json
{
  "success": true,
  "data": {},
  "error": null,
  "timestamp": "2026-11-30T00:00:00.000Z",
  "requestId": "req_..."
}
```

## Health & Discovery
- `GET /api/v1/health`: Service status, active `RF_GAME_DRIVER`, and catalog readiness.
- `GET /api/v1/openapi.json`: OpenAPI specification JSON.

## Public Endpoints (`/api/v1/public`)
- `GET /api/v1/public/server-status`: Live realm telemetry (`PublicServerStatus`), race distribution, and `ServerDisplay.ini` map status.
- `GET /api/v1/public/stream`: Server-Sent Events (SSE) live telemetry stream (the web client falls back to REST polling and reconnects with backoff if it drops).
- `GET /api/v1/public/population-history?limit=`: Recent online population snapshots.
- `GET /api/v1/public/armory/:name`: Public-safe character armory (`PublicArmoryProfile`, stripping private wealth, inventory, trunk, and account serial).
- `GET /api/v1/public/world-atlas`: Novus zone atlas metadata (`7` core regions).
- `GET /api/v1/public/news?category=&search=&featured=&sort=&page=&limit=`: Paginated published news dispatches.
- `GET /api/v1/public/news/:slug`: Single news dispatch by slug (with view counter and `relatedArticles`).
- `GET /api/v1/public/leaderboards/:category`: Rankings (`level`, `pvp`, `cpt`, `guild`, `patriarch`).
- `GET /api/v1/public/store/catalog?kind=`: Active Web Store products (`productKind`: `ITEM`, `PREMIUM`, `CASH_PACK`). Cash Coin packs are listed but cannot be purchased yet.

Rate limits (per minute, per IP unless noted): public 180 (armory lookups additionally 30), auth 25, commerce 30, admin 120, tickets 10 per account (production defaults; development defaults are higher; override with `RATE_LIMIT_*_MAX`). Excess requests return `429 RATE_LIMITED`.

## Authentication (`/api/v1/auth`)
- `POST /api/v1/auth/register`: Create platform + game/sandbox account (`{ username, email, password }`).
- `POST /api/v1/auth/login`: Authenticate via username/email + password; sets HttpOnly cookie and returns `AuthSession`.
- `POST /api/v1/auth/refresh`: Rotate/refresh active session token.
- `GET /api/v1/auth/me`: Return active `AuthSession` (Bearer token or cookie).
- `POST /api/v1/auth/logout`: Revoke current session.
- `GET /api/v1/auth/session`: Current session (or `null`) without failing when signed out.
- `POST /api/v1/auth/password-recovery/request` (`{ email }`) & `POST /api/v1/auth/password-recovery/confirm` (`{ token, newPassword }`): Recovery tokens are generated and stored hashed, but no mail delivery is implemented yet, so password recovery is not functional in production until a mailer is added. The response never contains the token.
- Failed logins are rate limited per username and client IP (`429 ACCOUNT_COOLDOWN`).

## Game Control Panel (`/api/v1/account`, requires `requireAuth`)
- `GET /api/v1/account/overview`: `AccountOverview` (Cash/Vote points, Premium expiry, status, character count, Cash ledger).
- `GET /api/v1/account/cash-transactions`: Cash Coin ledger.
- `POST /api/v1/account/password` (`{ currentPassword, newPassword }`): Requires the current password (`401 INVALID_PASSWORD`; in live mode verified against Synaptix AuthServer, so the player must be logged out of the game: `409 ACCOUNT_ONLINE`). Revokes all other web sessions and returns `{ updated, revokedSessions }`.
- `POST /api/v1/account/reset-pin` (`{ password }`): Reset in-game Fireguard PIN (`ResetGamePinResult`).
- `GET /api/v1/account/sessions`, `DELETE /api/v1/account/sessions/:sessionId` & `POST /api/v1/account/sessions/revoke-others`: List and revoke active web sessions.
- `GET /api/v1/account/characters`: `CharacterSummary[]` across all owned characters.
- `GET /api/v1/account/characters/:serial`: `CharacterFullDetails` (**16-slot Paperdoll**: `0..7` Base Equipment, `8..13` Rings/Amulets/Ammo 1-2, `14` Ammo 3, `15` live `MountSystem`; plus 100-slot 5-bag Inventory, 100-slot Account Trunk, PvP/CPT, and item grades).
- `POST /api/v1/account/characters/:serial/unstuck`: Emergency HQ Unstuck for offline characters (with 30-minute cooldown).
- `GET /api/v1/account/store/orders`: `StoreOrder[]` for the authenticated account.
- `POST /api/v1/account/store/orders` (`Idempotency-Key` required): Purchase Premium plans or items. The Cash Point debit is atomic (`400 INSUFFICIENT_CASH_POINTS`), `CASH_PACK` products return `501 PAYMENT_GATEWAY_REQUIRED`, race-restricted items return `400 RACE_RESTRICTED`. Order lifecycle: `PENDING` -> `DELIVERED` | `FAILED` (delivery failed, refunded; `502 ORDER_DELIVERY_FAILED`) | `REFUND_FAILED` (refund needs manual reconciliation).
- `POST /api/v1/account/coupons/redeem` (`Idempotency-Key` required; `{ code, characterSerial }`): `409 COUPON_ALREADY_REDEEMED` / `COUPON_EXHAUSTED`; if reward delivery fails the coupon is released (`502 COUPON_REWARD_FAILED`) unless an irreversible reward was already granted (`502 COUPON_REWARD_PARTIAL`).
- `GET /api/v1/account/tickets` & `POST /api/v1/account/tickets`: List and submit support tickets (auto-creates a linked Discord support channel via Discord Ticket Bridge; mentions are neutralised before relay; max `TICKET_MAX_OPEN_PER_ACCOUNT` open tickets, `429 TICKET_LIMIT_REACHED`).
- `GET /api/v1/account/tickets/:id` & `POST /api/v1/account/tickets/:id/messages`: Sync live Discord messages into the thread and relay player replies to Discord.
- `POST /api/v1/account/tickets/:id/close`: Close support ticket on Web and Discord.
- `GET /api/v1/account/notifications` & `PATCH /api/v1/account/notifications/:id/read`: Account notifications.

## Idempotency
Routes marked `Idempotency-Key` require the header (max 200 characters): store orders, coupon redemption, coupon creation, currency adjustment, account moderation and item distribution. The key is reserved before execution (`409 IDEMPOTENCY_IN_PROGRESS` with `Retry-After` for a concurrent duplicate, `409 IDEMPOTENCY_CONFLICT` if the payload differs). Only `2xx` responses are stored and replayed (`X-Idempotent-Replay: true`); any other response releases the key. Keys are pruned after 7 days.

## Staff Administration (`/api/v1/administration`, requires `requireAuth` + RBAC `Permission`)
- `GET /api/v1/administration/overview` (`server:status:read`)
- `GET /api/v1/administration/accounts?search=` (`accounts:read`)
- `POST /api/v1/administration/accounts/currency` (`accounts:currency:adjust`, `Idempotency-Key`, `confirmationPhrase: "CONFIRM_CURRENCY_ADJUST"`)
- `POST /api/v1/administration/accounts/moderate` (`accounts:moderate`, `Idempotency-Key`, `confirmationPhrase: "CONFIRM_ACCOUNT_MODERATION"`; cannot target yourself or a staff member of equal or higher rank; MUTE/UNMUTE are refused on banned or suspended accounts)
- `POST /api/v1/administration/characters/items` (`characters:items:distribute`, `Idempotency-Key`, `confirmationPhrase: "CONFIRM_ITEM_DISTRIBUTE"`)
- `GET /api/v1/administration/catalog/items?q=&limit=` (`server:status:read`, limit clamped to 1-50)
- `GET /api/v1/administration/sessions` (`server:status:read`; player IPs are shown as `hidden` without `accounts:moderate`)
- `GET /api/v1/administration/coupons`, `POST /api/v1/administration/coupons` (`Idempotency-Key`, `confirmationPhrase: "CONFIRM_COUPON_CREATE"`) & `PATCH /api/v1/administration/coupons/:id/toggle` (`store:coupons:manage`)
- `GET /api/v1/administration/tickets`, `GET /api/v1/administration/tickets/:id` (`tickets:read`), `POST /api/v1/administration/tickets/:id/reply`, `PATCH /api/v1/administration/tickets/:id/status` (`tickets:respond`, synced with Discord Bridge)
- `GET /api/v1/administration/news`, `POST /api/v1/administration/news`, `PATCH /api/v1/administration/news/:id`, `DELETE /api/v1/administration/news/:id` (`news:publish`)
- `GET /api/v1/administration/store/products` & `POST /api/v1/administration/store/products` (`store:catalog:manage`)
- `GET /api/v1/administration/settings/population-display` (`server:status:read`) & `PUT /api/v1/administration/settings/population-display` (`server:maintenance:manage`)
- `POST /api/v1/administration/worlds/:code/announce` (`server:maintenance:manage`)
- `GET /api/v1/administration/firewall/blocks`, `POST /api/v1/administration/firewall/blocks`, `DELETE /api/v1/administration/firewall/blocks` (`ipCidr` in body or query) (`server:maintenance:manage`; CIDR blocks broader than /8 and loopback/`0.x` ranges are rejected)
- `GET /api/v1/administration/audit-logs` & `GET /api/v1/administration/audit-logs/verify` (`audit:read`)
- `GET /api/v1/administration/staff` & `PATCH /api/v1/administration/staff/:accountId/role` (`staff:roles:manage`; no self changes, no changes to equal or higher rank, no grants above your own rank, the last administrator is protected)
