---
owner: website
status: verified
last_verified_commit: c0f94d2
last_verified_date: 2027-01-02
source_paths:
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/package.json
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/app.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/index.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/configuration/environment.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/database/sqliteConnection.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/account/storeSagaReconciler.ts
  - SynaptixWebsite/Reforged Faith Online/services/platform-api/src/security/synaptixLicense.ts
---

# `platform-api` Backend (`@reforged-faith/platform-api`)

- Stack: Express `^4.21.2`, TypeScript `^5.7.2` (ESM), `dotenv`, `helmet`, `cors`, `jsonwebtoken`, `zod`, `mssql`, built-in `node:sqlite` (`DatabaseSync`), `tsx`.
- Default listen: `HOST=127.0.0.1`, `PORT=4150` (`environment.ts`, `index.ts`). No `express.static` — serve `web-platform/dist` behind a reverse proxy forwarding `/api` → `127.0.0.1:4150`.
- Tests: **17** backend test suites (**`116`** tests total, incl. `track3ClosureGaps.test.ts`, `ownerAuthAndLauncherNewsSync.test.ts`, `linuxNoMssqlFallback.test.ts`, `midtransPayments.test.ts`, `synaptixLicense.test.ts`, Phase 1–3 security/perf/EXPLAIN suites, and `itemChargeUpgrade.test.ts`) run directly via `node --import tsx --test "src/tests/*.test.ts"`.

## SQLite Performance, Store Saga & Audit Chain v2

- **SQLite pragmas & covering indexes (`sqliteConnection.ts`, `migrations.ts`):** `WAL`, `foreign_keys=ON`, `busy_timeout=5000`, `synchronous=NORMAL`, `journal_size_limit=1048576`, `cache_size=-32768`, startup `wal_checkpoint(TRUNCATE)`, and 14+ composite covering indexes (14/14 hot queries verified zero full-table `SCAN` and zero `USE TEMP B-TREE`).
- **Store saga & idempotency (`storeSagaReconciler.ts`, `idempotency.ts`):** Per-`accountId` FIFO mutex (`withAccountWalletLock`), explicit saga states, 30s background crash reconciler, `res.on('close')` lock cleanup, and retry key preservation in `WebStorePage.tsx`.
- **Midtrans Snap Top-Up (`modules/payments/midtrans{Packages,Client,Routes}.ts`):** SQLite `payment_orders` + 3 covering indexes (`idx_payment_orders_{user_idempotency,user_created,status_updated}`); mounted at `/api/v1/payments/midtrans/{config,checkout,webhook,orders,orders/:orderId/reconcile,orders/:orderId/expire}` with server-authoritative IDR→Cash Coin catalog (`cc_10k`..`cc_500k`), `SHA-512` + `crypto.timingSafeEqual` webhook verification, `withAccountWalletLock` single-credit idempotency, and `AuditLogInput` (`actorRole: StaffRole | 'player' | 'system'`, `targetType: ... | 'PAYMENT'`).
- **Write batching & Audit Chain v2 (`publicRoutes.ts`, `ticketSyncService.ts`, `auditHelper.ts`):** 15s batched news `view_count` flusher, 20s single-flight Discord ticket sync debounce, canonical JSON `hash_version=2` + `UNIQUE(prev_hash)` + `SAVEPOINT` + keyset `verifyAuditLogChain`.
- **Owner `forward_auth` Gate, Grade-4 SSO Sync & News Auto-Sync (`c0f94d2`):** Loopback-only `GET /api/v1/internal/auth/verify-owner` (`internalOwnerAuthRoutes.ts`) validates session + Owner `grade >= 4` (`200`/`401`/`403` fail-closed) for Caddy `panel.reforgedfaith.id`. Live `synaptix` SSO login (`authRoutes.ts`, `synaptixAuthClient.ts:SynaptixClientLoginResponse.grade`) deterministically maps/upgrades `is_staff && grade >= 4` to `'administrator'` without downgrading existing admins. `RF_ALLOW_LIVE_WRITES=false -> 403 LIVE_WRITES_DISABLED` is enforced uniformly across `/account/password`, `/account/reset-pin`, `/auth/password-recovery/{request,confirm}` (`wave3_routes.rs` parity documented in `SynaptixAuthClient` JSDoc). News CMS mutations (`launcherHubNewsSync.ts`) push the latest 5 published articles via `PATCH /api/v1/launcher-hub/news` (fallback `GET`+`PUT`), non-blocking.

## Catalog, MSSQL & Staff ItemCharge (`+0..+7` Talics)

- **Tracked catalog (4 files, required by runtime & tests):** `data/catalog/{items.json,classes.json,maps.json,sprites.json}` — never gitignore. `itemCodeDecoder.ts` pre-indexes `72,831` items asynchronously into a `Uint32Array` trigram/prefix index (~`0.08 ms`/search).
- **Live MSSQL & Windows `sqlcmd` invariant (`mssqlGameDriver.ts`):** Consolidated `getCharacterDetails` to 1 query with 5s timeout & 6-slot semaphore. When `RF_MSSQL_PASSWORD` is empty (`sqlcmd -E`), **CRITICAL:** pass `-y 0` ONLY (never combine `-h -1` with `-y 0`, which throws `The -h and the -y 0 options are mutually exclusive`). In `RF_GAME_DRIVER=synaptix` on non-Windows hosts with empty `RF_MSSQL_PASSWORD`, `isWorldMssqlUnavailable()` skips `sqlcmd -E` (returning `[]`/`null` for world reads and `503 GAME_DB_UNAVAILABLE` for world writes/`ENOENT`).
- **Staff ItemCharge & Talic Builder (`administrationRoutes.ts`, `accountRoutes.ts`, `TalicUpgradeBuilder.tsx`):** `GET /api/v1/administration/characters/lookup` (`characters:items:distribute`, level cap `99`), `store_products` (`upgrade_slots`, `talics_json`) & `coupons` (`reward_upgrade_slots`, `reward_talics_json`), `talics.length <= upgradeSlots` (`contracts.ts`), and `<TalicUpgradeBuilder />` across Staff Distribution/Store/Coupons supporting all 14 RF AoP 4.15 Talics + live `nItemCode_U` hex preview.

## Runtime Storage & Cross-Team Contracts

- **Gitignored runtime data:** `data/storage/` (`platform.sqlite*`, `license-cache/`) and `data/backups/` (`VACUUM INTO`).
- **Env loading & single-instance RAM state:** Loads `services/platform-api/.env` then site-root `.env` (first-defined wins). In-memory `Map`s for IP rate limiting, `LoginFailureTracker`, `ipFirewall`, and SSE concurrency; horizontal scaling requires PostgreSQL + Redis.
- **Contracts:** [../../../contracts/auth-website/INDEX.md](../../../contracts/auth-website/INDEX.md), [../../../contracts/studio-datatables/edf-415-455-parity.md](../../../contracts/studio-datatables/edf-415-455-parity.md).
