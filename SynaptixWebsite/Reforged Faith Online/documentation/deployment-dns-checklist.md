# Production Deployment & DNS Checklist — `reforgedfaith.id`

Official production domain layout and reverse-proxy configuration for **Reforged Faith Online**.

## 1. Domain Map & Cloudflare DNS Records

| Hostname | Purpose | Record Type | Cloudflare Proxy | Notes |
| :--- | :--- | :---: | :---: | :--- |
| `reforgedfaith.id` | Primary Website (`applications/web-platform/dist`) + same-origin `/api/v1` proxy | `A` / `AAAA` | **Proxied (Orange)** | Canonical apex origin (`https://reforgedfaith.id`) |
| `www.reforgedfaith.id` | Redirect to apex | `CNAME` -> `reforgedfaith.id` | **Proxied (Orange)** | 301 Permanent Redirect to `https://reforgedfaith.id$request_uri` |
| `api.reforgedfaith.id` | Optional dedicated API origin (not required if using same-origin `/api/v1`) | `A` / `AAAA` | **Proxied (Orange)** | Same-origin `/api/v1` avoids cross-origin cookie/CORS complexity |
| `patch.reforgedfaith.id` | Future Patch / Launcher CDN | `A` / `CNAME` | **Proxied (Orange)** | Static immutable patch files with SHA-256 verification |
| `play.reforgedfaith.id` | Raw Game TCP traffic (login / zone) | `A` | **DNS Only (Grey)** | **NEVER proxy raw game TCP through Cloudflare orange cloud** |

## 2. TLS / HTTPS & Redirects

- **Cloudflare SSL/TLS Mode:** `Full (strict)` using a Cloudflare Origin CA certificate or Let's Encrypt certificate on the reverse proxy.
- **Always Use HTTPS:** `ON`
- **Minimum TLS Version:** `TLS 1.2` (prefer `TLS 1.3`)
- **Redirect Rule:** `www.reforgedfaith.id/*` -> `301` -> `https://reforgedfaith.id/$1` (preserve path and query string).
- **HSTS:** Enable only after apex HTTPS + `www` redirect are verified end-to-end.

## 3. Production API Environment (`services/platform-api/.env`)

```dotenv
NODE_ENV=production
HOST=127.0.0.1
PORT=4150
CORS_ORIGIN=https://reforgedfaith.id
# Use COOKIE_NAME=rfo_session; in NODE_ENV=production it auto-upgrades to __Host-rfo_session
COOKIE_NAME=rfo_session
# 1 = single Nginx/Caddy reverse proxy directly facing the internet
# 2 = Cloudflare (proxied) -> Nginx/Caddy -> platform-api
# Or specify exact trusted proxy IP/CIDR list (NEVER use TRUST_PROXY=true in production)
TRUST_PROXY=2
JWT_SECRET=<64-char-csprng-secret>
SYNAPTIX_CUSTOMER_ID=<customer-id>
RF_GAME_DRIVER=synaptix
RF_ALLOW_LIVE_WRITES=true
SEED_DEV_DATA=false
```

### Cookie & CSRF Notes
- With same-origin `/api/v1` behind the reverse proxy on `https://reforgedfaith.id`, the API automatically sets `__Host-rfo_session` (`HttpOnly; Secure; SameSite=Lax; Path=/`, no `Domain` attribute).
- All state-changing requests (`POST`, `PUT`, `PATCH`, `DELETE`) enforce `Origin`/`Referer` matching `CORS_ORIGIN` plus session-bound HMAC `X-CSRF-Token`.
- Keep `HOST=127.0.0.1` so port `4150` is reachable **only** from the local reverse proxy, never directly from the public internet.

## 4. Reverse Proxy Requirements (Nginx / Caddy)

- Serve `applications/web-platform/dist/` as SPA fallback (`try_files $uri $uri/ /index.html`).
- Proxy `/api/v1/` -> `http://127.0.0.1:4150` with:
  - `Host`, `X-Real-IP`, `X-Forwarded-For`, `X-Forwarded-Proto https`
  - For SSE (`/api/v1/public/stream`): disable proxy buffering (`proxy_buffering off;`, `proxy_read_timeout 3600s;`) — API already sends `X-Accel-Buffering: no`.
- Return immutable cache headers for hashed `/assets/*`, `/fonts/*`, `/models/*?v=*`, and short/no-cache for `index.html`, `robots.txt`, and `sitemap.xml`.
- Block public access to `/api/v1/openapi.json` (already gated to authenticated staff in `NODE_ENV=production`).

## 5. Pre-Launch Verification Checklist

- [ ] `https://www.reforgedfaith.id/` returns `301` -> `https://reforgedfaith.id/`
- [ ] `https://reforgedfaith.id/robots.txt` & `https://reforgedfaith.id/sitemap.xml` return `200`
- [ ] `https://reforgedfaith.id/api/v1/health` returns `{"success":true,"data":{"status":"ok"},...}` (redacted diagnostics)
- [ ] Browser DevTools confirms `__Host-rfo_session` cookie has `HttpOnly`, `Secure`, `SameSite=Lax`
- [ ] `play.reforgedfaith.id` resolves directly to game server IP (Cloudflare DNS-only / grey cloud)
- [ ] Zero internal product/DB names exposed in public UI or API responses
