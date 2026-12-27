# Production Deployment, DNS & Cutover Checklist — `reforgedfaith.id`

Official production deployment reference for **Reforged Faith Online** (`https://reforgedfaith.id`).

## 1. Current Live Production State (`reforged-faith-id-01`)

| Item | Value |
| :--- | :--- |
| Host | `reforged-faith-id-01` (Linux) |
| Edge / TLS | Cloudflare `Full (strict)` -> Caddy HTTPS (`www.reforgedfaith.id` -> `301` -> apex) |
| Public URL | `https://reforgedfaith.id` |
| API Proxy | `https://reforgedfaith.id/api/*` -> `http://127.0.0.1:4150` |
| Runtime Env | `NODE_ENV=production`, `HOST=127.0.0.1`, `PORT=4150`, `TRUST_PROXY=1`, `CORS_ORIGIN=https://reforgedfaith.id` |
| Active Game Mode | `RF_GAME_DRIVER=sandbox`, `RF_ALLOW_LIVE_WRITES=false`, `SEED_DEV_DATA=false` |
| Licensing | `SynaptixLicense v1` verified (`valid`, customer=`reforged-faith-online`) |
| Session Cookie | Auto-upgraded to `__Host-rfo_session` (`HttpOnly; Secure; SameSite=Lax; Path=/`) |

> **Note on `TRUST_PROXY`:** Behind Cloudflare -> Caddy on `reforged-faith-id-01`, `TRUST_PROXY=1` trusts Caddy's appended hop (or use `TRUST_PROXY=2` if you want Express to unwrap both Caddy and Cloudflare; **never** set `TRUST_PROXY=true` in production). With Cloudflare, configure Caddy's `trusted_proxies` to Cloudflare IP ranges so `X-Forwarded-For` carries the real client IP.

## 2. Domain Map & Cloudflare DNS Records

| Hostname | Purpose | Record Type | Cloudflare Proxy | Notes |
| :--- | :--- | :---: | :---: | :--- |
| `reforgedfaith.id` | Primary Website (`applications/web-platform/dist`) + same-origin `/api/*` proxy | `A` / `AAAA` | **Proxied (Orange)** | Canonical apex origin (`https://reforgedfaith.id`) |
| `www.reforgedfaith.id` | Redirect to apex | `CNAME` -> `reforgedfaith.id` | **Proxied (Orange)** | `301` Permanent Redirect preserving path/query |
| `api.reforgedfaith.id` | Optional dedicated API origin (not required with same-origin `/api/*`) | `A` / `AAAA` | **Proxied (Orange)** | Same-origin `/api/v1` avoids cross-origin cookie/CORS complexity |
| `patch.reforgedfaith.id` | Future Patch / Launcher CDN | `A` / `CNAME` | **Proxied (Orange)** | Static immutable patch files with SHA-256 verification |
| `play.reforgedfaith.id` | Raw Game TCP traffic (login / zone) | `A` | **DNS Only (Grey)** | **NEVER proxy raw game TCP through Cloudflare orange cloud** |

## 3. Sandbox -> Live Cutover Checklist (`RF_GAME_DRIVER=synaptix`)

Perform cutover in **two safe stages** (read-only first, then writes) only after owner approval.

### Stage A — Pre-Cutover Prerequisites
- [ ] **Back up SQLite:** Run `npm run backup:db --workspace=@reforged-faith/platform-api` on `reforged-faith-id-01` and copy the snapshot off-host.
- [ ] **Least-privilege MSSQL login:** Create a dedicated SQL login (never `sa` — production refuses startup with `RF_MSSQL_USER=sa`).
- [ ] **MSSQL TLS (non-loopback host):** If `RF_MSSQL_HOST` is not loopback, configure a valid TLS certificate and set `RF_MSSQL_ENCRYPT=true` and `RF_MSSQL_TRUST_SERVER_CERTIFICATE=false` (enforced by `environment.ts`).
- [ ] **Private connectivity:** Reach MSSQL (`1433`), Auth API (`28080`), and Discord Bridge (`28085`) over a private network / WireGuard / VPN — never expose them directly to the public internet.
- [ ] **Secrets verified in `/path/to/.env` (never committed):**
  - `JWT_SECRET` (64-char CSPRNG)
  - `SYNAPTIX_CUSTOMER_ID=reforged-faith-online`
  - `SYNAPTIX_AUTH_API_URL` & `SYNAPTIX_AUTH_API_TOKEN`
  - `DISCORD_BRIDGE_URL` & `DISCORD_BRIDGE_TOKEN` (no fallback to Auth API token)
  - `RF_MSSQL_HOST`, `RF_MSSQL_PORT`, `RF_MSSQL_USER`, `RF_MSSQL_PASSWORD`
- [ ] **Keep `SEED_DEV_DATA=false`** and leave `SEED_DEV_STAFF_PASSWORD` / `SEED_DEV_PLAYER_PASSWORD` unset.
- [ ] **Confirm `STAFF_BOOTSTRAP_ADMIN_USERNAMES`** contains only approved owner account IDs.

### Stage B — Read-Only Live Verification
Set in production `.env`:
```dotenv
RF_GAME_DRIVER=synaptix
RF_ALLOW_LIVE_WRITES=false
```
Restart `platform-api`, then verify:
- [ ] Startup log shows `SynaptixLicense verified` and `Listening on http://127.0.0.1:4150 (driver=synaptix, readOnly=true)`.
- [ ] `GET https://reforgedfaith.id/api/v1/health` returns `{"success":true,"data":{"status":"ok"},...}`.
- [ ] Live login, 2FA (if enabled), `/api/v1/public/status`, `/api/v1/public/armory/:name`, and Staff Portal **Character Lookup** return real game data.
- [ ] Any live write attempt (e.g., test ItemCharge) returns `403 LIVE_WRITES_DISABLED`.

### Stage C — Enable Live Writes & Rollback Plan
Only after Stage B passes cleanly:
1. Flip `RF_ALLOW_LIVE_WRITES=true` and restart `platform-api`.
2. Smoke-test one low-risk ItemCharge delivery + confirm row in `tbl_ItemCharge` and entry in `audit_logs` (`/api/v1/administration/audit-logs/verify` passes).
3. Smoke-test one Discord-linked support ticket reply/close.
4. **Instant Rollback:** Set `RF_ALLOW_LIVE_WRITES=false` (or revert `RF_GAME_DRIVER=sandbox`) and restart `platform-api` — no database schema downgrade required.

## 4. Reproducible Linux Release Deploy Note (CI-Built Artifacts)

To avoid heavy Vite/TypeScript/Three.js builds on `reforged-faith-id-01`, build the release bundle in **GitHub Actions** (Node.js `22.x`+) and ship pre-built artifacts.

### Build Steps (CI / Release Machine)
```bash
cd "SynaptixWebsite/Reforged Faith Online"
npm ci
npm run typecheck
npm run build
npm test
```

### Minimal Release Artifact Layout
Package these paths into `rfo-web-release-<sha>.tar.gz` (never include `.env`, `*.sqlite*`, or `license-cache/`):
```text
package.json
package-lock.json
packages/design-system/package.json
packages/design-system/dist/
packages/shared-contracts/package.json
packages/shared-contracts/dist/
services/platform-api/package.json
services/platform-api/dist/
services/platform-api/data/catalog/
applications/web-platform/dist/
```

### Atomic Deploy on `reforged-faith-id-01`
1. Extract tarball into `/opt/rfo-web/releases/<sha>`.
2. Install production-only dependencies (uses Node.js `>= 22.5` built-in `node:sqlite`, zero native compile required):
   ```bash
   cd /opt/rfo-web/releases/<sha>
   npm ci --omit=dev --workspace=@reforged-faith/platform-api --include-workspace-root
   ```
3. Symlink persistent runtime state (kept outside release folders):
   - `.env` -> `/opt/rfo-web/shared/.env`
   - `services/platform-api/data/storage` -> `/opt/rfo-web/shared/storage`
4. Atomically swap current release & restart API:
   ```bash
   ln -sfn /opt/rfo-web/releases/<sha> /opt/rfo-web/current
   sudo systemctl restart rfo-platform-api
   ```
5. Verify `https://reforgedfaith.id/api/v1/health`, `/robots.txt`, `/sitemap.xml`, and homepage asset load.
6. **Rollback:** Point `/opt/rfo-web/current` back to `/opt/rfo-web/releases/<prev-sha>` and run `sudo systemctl restart rfo-platform-api`.

### Reference `Caddyfile` Snippet
```caddyfile
www.reforgedfaith.id {
    redir https://reforgedfaith.id{uri} permanent
}

reforgedfaith.id {
    encode zstd gzip

    handle /api/v1/public/stream* {
        reverse_proxy 127.0.0.1:4150 {
            flush_interval -1
        }
    }

    handle /api/* {
        reverse_proxy 127.0.0.1:4150
    }

    @staticAsset path /assets/* /fonts/* /models/* /textures/*
    handle @staticAsset {
        root * /opt/rfo-web/current/applications/web-platform/dist
        header Cache-Control "public, max-age=31536000, immutable"
        header X-Content-Type-Options "nosniff"
        file_server
    }

    handle {
        header {
            Strict-Transport-Security "max-age=31536000; includeSubDomains"
            X-Frame-Options "DENY"
            X-Content-Type-Options "nosniff"
            Referrer-Policy "strict-origin-when-cross-origin"
            Permissions-Policy "camera=(), microphone=(), geolocation=()"
            Content-Security-Policy "default-src 'self'; base-uri 'self'; object-src 'none'; frame-ancestors 'none'; script-src 'self' https://app.midtrans.com; style-src 'self' 'unsafe-inline'; font-src 'self' data:; img-src 'self' data: blob:; connect-src 'self' https://app.midtrans.com https://api.midtrans.com; frame-src 'self' https://app.midtrans.com; worker-src 'self' blob:; upgrade-insecure-requests"
        }
        root * /opt/rfo-web/current/applications/web-platform/dist
        try_files {path} /index.html
        file_server
    }
}
```

### Midtrans Snap CSP Domains (Caddy / Edge Headers)
If you set a `Content-Security-Policy` header on Caddy or Cloudflare for `applications/web-platform/dist`, allow these Midtrans origins so the Snap payment popup loads cleanly:
- **`script-src`**: `https://app.midtrans.com` (and `https://app.sandbox.midtrans.com` when `MIDTRANS_IS_PRODUCTION=false`)
- **`frame-src`**: `https://app.midtrans.com` (and `https://app.sandbox.midtrans.com` in sandbox)
- **`connect-src`**: `https://app.midtrans.com https://api.midtrans.com` (and `https://app.sandbox.midtrans.com https://api.sandbox.midtrans.com` in sandbox)
- **`platform-api` Helmet CSP** already includes these Midtrans domains automatically while keeping loopback origins stripped in `NODE_ENV=production`.
- **Midtrans Webhook URL (Dashboard -> Settings -> Configuration -> Payment Notification URL):** `https://reforgedfaith.id/api/v1/payments/midtrans/webhook`

## 5. Live SEO & Security Verification Checklist

- [ ] `https://www.reforgedfaith.id/` returns `301` -> `https://reforgedfaith.id/`
- [ ] `https://reforgedfaith.id/robots.txt` & `https://reforgedfaith.id/sitemap.xml` return `200`
- [ ] `https://reforgedfaith.id/api/v1/health` returns `{"success":true,"data":{"status":"ok"},...}` (redacted diagnostics)
- [ ] Unauthenticated `GET https://reforgedfaith.id/api/v1/openapi.json` returns `404`
- [ ] Browser DevTools confirms `__Host-rfo_session` cookie has `HttpOnly`, `Secure`, `SameSite=Lax`
- [ ] `play.reforgedfaith.id` resolves directly to game server IP (Cloudflare DNS-only / grey cloud)
- [ ] Zero internal product/DB names exposed in public UI or API responses
