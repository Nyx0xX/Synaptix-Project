---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/crates/auth-api/src/lib.rs
  - SynaptixAuthServer/crates/auth-api/src/wave3_routes.rs
  - SynaptixAuthServer/crates/auth-core/src/engine.rs
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/game-integration/synaptixAuthClient.ts
---

# AuthServer ↔ Website: Identity, 2FA & Recovery

## Live-Mode Endpoints & Env Vars (Verified Across Tracks 2 & 3)

- Website env vars: `SYNAPTIX_AUTH_API_URL` (default `http://127.0.0.1:28080`), `SYNAPTIX_AUTH_API_TOKEN` (matching AuthServer `api_bind` & `api_bearer_token`); forwards `X-Forwarded-For` from trusted proxy.
- Registration: admin-bearer `POST /api/v1/accounts/player` (`synaptixAuthClient.ts`).
- Login (`clientLogin`): calls `clientLogout` in `finally` to avoid dangling AuthServer HTTP sessions.
- Password recovery: Website `/api/v1/auth/password-recovery/{request,confirm}` proxies live-mode calls to AuthServer `POST /api/v1/client/forgot-password` and `POST /api/v1/client/reset-password` (live `/confirm` requires `accountId`; sandbox uses atomic SQLite tokens).

## 2FA Field & Error-Code Translation

- Website DTOs use camelCase `totpCode` (`ResetGamePinRequestSchema` in `shared-contracts`; `LoginSchema`/`ChangePasswordSchema` route-local), serialized as snake_case `totp_code` in `synaptixAuthClient.ts`.
- AuthServer also requires `totp_code` on `/email/send-verify`, `/email/change-request`, and `/profile/birthday` (`wave3_routes.rs`).

| AuthServer (`auth-core/src/engine.rs`, HTTP 401) | Website `platform-api` (`authRoutes.ts` / `accountRoutes.ts`) |
|---|---|
| `login.2fa_required` | `2FA_REQUIRED` |
| `login.invalid_2fa` | `INVALID_2FA_CODE` |
| `login.2fa_reused` | `REUSED_2FA_CODE` |

## Known Gaps (`CTR-006`)

- `RF_ALLOW_LIVE_WRITES` is enforced on `reset-pin`, not on `/account/password` or `/auth/password-recovery/*`.
- `synaptixAuthClient.ts` does not yet wrap AuthServer's 2FA enrollment (`2fa/{setup,confirm,disable}`) or email-change endpoints.
