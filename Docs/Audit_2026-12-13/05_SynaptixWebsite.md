# Audit Keamanan & Arsitektur: `SynaptixWebsite` (`Reforged Faith Online`)

**Tanggal Audit:** 2026-12-13  
**Cakupan:** Express/TypeScript `services/platform-api/`, `packages/shared-contracts/`, dan React frontend `applications/web-platform/` (Auth, Store/Coupon, Armory, Staff RBAC, MSSQL Driver, Discord Ticket Bridge).  
**Ringkasan Temuan:** **0 CRITICAL · 4 HIGH · 4 MEDIUM · 4 LOW** *(plus temuan paritas 2FA login/PIN, webhook Discord 404, dan SQLite scalability di `00_Executive_Summary_CrossStack_Infra.md`)*

## HIGH

### `[HIGH][SynaptixWebsite]` Coupon Redemption TOCTOU & Incomplete Rollback (Double-Spend / Redeem Berulang)

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/account/accountRoutes.ts:946-1023` (`POST /coupons/redeem`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Pada kupon multi-reward (Cash Points \+ item), `cash_points` di SQLite dan wallet eksternal dikreditkan sebelum `distributeItem` selesai. Request paralel ke `POST /store/orders` dapat langsung membelanjakan poin tersebut. Jika `distributeItem` gagal (atau reversal wallet gagal di baris 991–1004), `irreversibleGranted` tetap `false`, rollback lokal hanya meng-clamp `MAX(cash_points - ?, 0)`, lalu baris `coupon_redemptions` dihapus dan `redemption_count` dikurangi — memungkinkan redeem berulang.  
- **Rekomendasi Fix Konkret:** Set `irreversibleGranted = true` jika reversal wallet gagal agar baris redeem tidak dihapus; jalankan pengiriman item lebih dulu sebelum mengkreditkan saldo yang bisa dibelanjakan, atau catat status `PENDING`/`PARTIAL_FAILED` pada ledger rekonsiliasi alih-alih menghapus `coupon_redemptions`.
- **Status:** `RESOLVED` — Reordered coupon redemption in `accountRoutes.ts` to execute irreversible rewards (`distributeItem`, `grantPremiumDays`) before crediting spendable `cash_points` and set `irreversibleGranted = true` when wallet reversal fails so `coupon_redemptions` is preserved; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[HIGH][SynaptixWebsite]` Live-Mode Store Balance Cache Race & Inflasi Saldo

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/account/accountRoutes.ts:146-163,675-763` (`GET /account/overview`, `POST /store/orders`), `src/modules/auth/authRoutes.ts:637-654` (`GET /auth/me`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `POST /store/orders` memotong cache SQLite `platform_users.cash_points` sebelum `await gameGateway.adjustCashPoints`. Secara paralel, `GET /auth/me` dan `GET /account/overview` membaca saldo dari AuthServer dan langsung menimpa `platform_users.cash_points`. Pembacaan pra-debit mengembalikan nilai cache selama order pertama berjalan — meloloskan order paralel kedua atau menggembungkan cache SQLite sebesar `+totalCost` bila order pertama gagal dan mengeksekusi refund lokal.  
- **Rekomendasi Fix Konkret:** Di live mode, jadikan AuthServer satu-satunya sumber kebenaran debit saldo (debit AuthServer dulu lalu sinkronkan cache dari respons resmi) dan jangan timpa `cash_points` dari endpoint baca saat masih ada order `PENDING`.
- **Status:** `RESOLVED` — Updated live-mode `POST /store/orders` in `accountRoutes.ts` to insert `PENDING` order and debit AuthServer first, syncing SQLite from authoritative live/refund balance, and guarded `GET /account/overview` & `GET /auth/me` against overwriting `cash_points` while `PENDING` orders exist; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[HIGH][SynaptixWebsite]` Akun `SUSPENDED` Tetap Punya Akses Penuh & Moderasi Tidak Mencabut Sesi Aktif

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/middlewares/authentication.ts:104-106` (`resolveAuth`), `src/modules/auth/authRoutes.ts:317,514`, `src/modules/administration/administrationRoutes.ts:521-569`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `resolveAuth` dan jalur login hanya memblokir `account_status === 'BANNED'` dan mengabaikan `'SUSPENDED'`. Selain itu, `POST /administration/accounts/moderate` tidak mencabut sesi aktif di `auth_sessions`, sehingga akun/staf yang di-suspend tetap bisa mengakses seluruh API.  
- **Rekomendasi Fix Konkret:** Tolak seluruh status selain `'ACTIVE'` di `resolveAuth` dan semua jalur login, serta cabut semua sesi aktif (`UPDATE auth_sessions SET revoked_at = ? WHERE account_id = ? AND revoked_at IS NULL`) saat aksi `BAN` atau `SUSPEND`.
- **Status:** `RESOLVED` — Rejected all `account_status !== 'ACTIVE'` in `authentication.ts` (`resolveAuth`) and `authRoutes.ts` login paths, and revoked all active `auth_sessions` on `BAN`/`SUSPEND` in `administrationRoutes.ts`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[HIGH][SynaptixWebsite]` Bug Kritis T-SQL Tidak Valid di `MssqlAoP415GameDriver.distributeItem` (`sqlcmd` Path)

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/game-integration/mssqlGameDriver.ts:899-902` (`MssqlAoP415GameDriver.distributeItem`)  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Query memakai `INSERT INTO ... OUTPUT INSERTED.[nSerial] VALUES ... FOR JSON PATH`. SQL Server tidak mengizinkan `FOR JSON PATH` langsung pada statement `INSERT`. Pada deployment Windows Integrated Auth (`RF_MSSQL_PASSWORD` kosong), seluruh pembelian item toko, kupon item, dan distribusi item staf gagal dengan syntax error T-SQL.  
- **Rekomendasi Fix Konkret:** Tampung output ke table variable: `SET NOCOUNT ON; DECLARE @out TABLE (nSerial INT); INSERT INTO ... OUTPUT INSERTED.[nSerial] INTO @out VALUES ...; SELECT nSerial FROM @out FOR JSON PATH;`.
- **Status:** `RESOLVED` — Exported `buildSqlcmdItemChargeInsertSql` in `mssqlGameDriver.ts` using `DECLARE @out TABLE (nSerial INT); INSERT ... OUTPUT INSERTED.[nSerial] INTO @out VALUES ...; SELECT nSerial FROM @out FOR JSON PATH;` and wired it into `distributeItem`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

## MEDIUM

### `[MEDIUM][SynaptixWebsite]` Unbounded Leaderboard Cache DoS & HTTP 500 pada Float `limit`

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/public/publicRoutes.ts:128,723-734`, `src/game-integration/mssqlGameDriver.ts:236-240,768`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** `limit` dipakai langsung pada `cacheKey` tanpa trunc/clamp dan `leaderboardCache` tanpa batas kapasitas/eviction. Nilai float (mis. `10.5`) lolos clamp dan melempar unhandled error `Number.isInteger(val)` (HTTP 500).  
- **Rekomendasi Fix Konkret:** Terapkan `Math.max(1, Math.min(100, Math.trunc(...)))` sebelum membentuk `cacheKey` maupun di `getLeaderboards`, serta batasi ukuran cache.
- **Status:** `RESOLVED` — Clamped and truncated `limit` (`1..100`) before `cacheKey` in `publicRoutes.ts` and in `mssqlGameDriver.ts` (`getLeaderboards`), and bounded `leaderboardCache` to 64 entries with expired-first/FIFO eviction; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[MEDIUM][SynaptixWebsite]` Ketiadaan Rate Limiting & Lockout pada `POST /api/v1/account/reset-pin`

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/account/accountRoutes.ts:306-376`, `src/app.ts:209-222`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Endpoint memverifikasi password tanpa `authRateLimiter` maupun `loginFailureTracker`, membuka brute-force password dengan sesi curian dan CPU DoS lewat PBKDF2 sinkron di mode non-live.  
- **Rekomendasi Fix Konkret:** Pasang `authRateLimiter` pada `/api/v1/account/reset-pin` & `/api/v1/account/password`, dan terapkan `loginFailureTracker` di handler `reset-pin`.
- **Status:** `RESOLVED` — Mounted `authRateLimiter` on `/api/v1/account/reset-pin` and `/api/v1/account/password` in `app.ts` and applied `loginFailureTracker` in `accountRoutes.ts` `/reset-pin`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[MEDIUM][SynaptixWebsite]` Silent No-Op & Audit Log Palsu pada `MUTE`/`UNMUTE` Saat `RF_ALLOW_LIVE_WRITES=false`

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/modules/administration/administrationRoutes.ts:529-588`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Kedua cabang eksekusi terlewati namun audit log `ACCOUNT_MUTE`/`ACCOUNT_UNMUTE` tetap ditulis dan mengembalikan `200 OK`.  
- **Rekomendasi Fix Konkret:** Kembalikan `403 LIVE_WRITES_DISABLED` secara eksplisit saat `isLiveMode && !deps.env.RF_ALLOW_LIVE_WRITES`.
- **Status:** `RESOLVED` — Returned `403 LIVE_WRITES_DISABLED` without writing fake audit logs when `isLiveMode && !deps.env.RF_ALLOW_LIVE_WRITES` in `administrationRoutes.ts`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

### `[MEDIUM][SynaptixWebsite]` Unhandled `decodeURIComponent` `URIError` (HTTP 500\) di Cookie Parser & Armory Route

- **Lokasi:** `SynaptixWebsite/Reforged Faith Online/services/platform-api/src/middlewares/authentication.ts:41`, `src/modules/public/publicRoutes.ts:378`  
- **Root Cause & Skenario Eksploitasi / Kegagalan:** Percent-encoding cacat pada `Cookie` atau double-decoding pada `req.params['name']` melempar `URIError` (HTTP 500).  
- **Rekomendasi Fix Konkret:** Bungkus `decodeURIComponent` di `parseCookies` dengan `try/catch` dan hapus `decodeURIComponent` ganda pada `req.params['name']`.
- **Status:** `RESOLVED` — Wrapped `decodeURIComponent` in `authentication.ts` (`parseCookies`) with `try/catch` and removed redundant `decodeURIComponent` on `req.params['name']` in `publicRoutes.ts`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

## LOW

- **`[LOW][SynaptixWebsite]` Penyesuaian Currency Admin Non-Atomik & `delta` Tanpa Batas** (`administrationRoutes.ts:397-414`, `contracts.ts:332-339`): Gunakan update relatif atomik dalam transaksi dan tambahkan `.min()`/`.max()` pada `delta`.  
  - **Status:** `RESOLVED` — Bounded `AdminCurrencyAdjustRequestSchema.delta` to `[-10_000_000, 10_000_000]` in `contracts.ts` and made SQLite currency adjustments atomic inside `runImmediateTransaction` in `administrationRoutes.ts`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.
- **`[LOW][SynaptixWebsite]` Fallback Bearer Token Antar-Layanan di Discord Ticket Bridge** (`discordTicketBridgeClient.ts:109`): Hapus fallback ke `SYNAPTIX_AUTH_API_TOKEN`; wajibkan `DISCORD_BRIDGE_TOKEN`.  
  - **Status:** `RESOLVED` — Removed `SYNAPTIX_AUTH_API_TOKEN` fallback in `discordTicketBridgeClient.ts`, requiring `env.DISCORD_BRIDGE_TOKEN` strictly; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.
- **`[LOW][SynaptixWebsite]` `coverImageUrl` Tanpa Validasi Skema/Host & Ketiadaan CSP News Reader** (`administrationRoutes.ts:67,86`, `NewsArticlePage.tsx:269`): Batasi ke `/assets/...` atau host `https://` allowlist dan tambahkan CSP ketat.  
  - **Status:** `RESOLVED` — Added strict `coverImageUrl` validation (`/assets/...` or `https://` in `NEWS_IMAGE_ALLOWED_HOSTS`) in `administrationRoutes.ts` + `environment.ts`, and sanitized `coverImageUrl` with `referrerPolicy="no-referrer"` in `NewsArticlePage.tsx`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.
- **`[LOW][SynaptixWebsite]` Hardcoded 7-Day Session Expiry & Default Local Path** (`authRoutes.ts:100,743-778`, `environment.ts:71-73`): Turunkan expiry dari `JWT_EXPIRES_IN`, klaim token recovery secara atomik sebelum reset password, dan kosongkan default path `D:\Coding Zone\...`.  
  - **Status:** `RESOLVED` — Derived session/cookie TTL from `env.JWT_EXPIRES_IN` and atomically claimed recovery tokens in `authRoutes.ts`, and set `SERVER_DISPLAY_INI_PATH` default to `''` in `environment.ts`; verified via `npm run typecheck && npm run build && npm test` (63/63 passed), commit `4f31c03`.

## Area Terverifikasi Bersih

- **SQL Injection:** Seluruh query SQLite/MSSQL terparameterisasi (`worldDb` tervalidasi regex, `ORDER BY` via `switch` allowlist, pencarian Armory hex-encoded).  
- **XSS, CSRF & RBAC:** Tidak ada sink `dangerouslySetInnerHTML`/`innerHTML`/`eval`; proteksi CSRF (`Origin` \+ `X-RFO-Request: 1`) dan hirarki RBAC staf aktif di seluruh rute `/administration`.