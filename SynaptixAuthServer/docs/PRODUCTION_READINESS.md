# Synaptix-AuthServer Production Readiness Guide

This guide covers everything required to take **Synaptix-AuthServer** from local development to a hardened Windows VPS production deployment.

---

## 1. SMTP Production Setup

Synaptix-AuthServer uses `[smtp]` in `authserver.toml` for account verification, password reset, and security email delivery. When `enabled = false`, outbound messages are still logged to `outbox_log_path` (`./logs/mail_outbox.jsonl`) for safe local testing.

### 1.1 Exact `[smtp]` TOML Keys

All fields correspond directly to `SmtpSection` in `crates/auth-config/src/lib.rs`:

```toml
[smtp]
enabled = true
host = "smtp.resend.com"
port = 587
username = "resend"
password = "REPLACE_WITH_PROVIDER_API_KEY"
from_email = "noreply@yourdomain.com"
from_name = "Synaptix RF Online"
use_starttls = true
outbox_log_path = "./logs/mail_outbox.jsonl"
```

### 1.2 Supported Provider Settings

| Provider | `host` | `port` | `username` | `password` | `use_starttls` |
| --- | --- | --- | --- | --- | --- |
| **Resend** | `smtp.resend.com` | `587` | `resend` | Resend API key (`re_...`) | `true` |
| **Brevo** | `smtp-relay.brevo.com` | `587` | Your Brevo SMTP login email | Brevo SMTP key | `true` |
| **Mailgun** | `smtp.mailgun.org` | `587` | `postmaster@mg.yourdomain.com` | Mailgun SMTP password | `true` |
| **Gmail (App Password)** | `smtp.gmail.com` | `587` | `youraccount@gmail.com` | 16-char Google App Password | `true` |

> **Note:** Gmail App Passwords require 2-Step Verification on the Google account and are suitable only for low-volume testing or small private launches. Use Resend, Brevo, or Mailgun for production deliverability.

### 1.3 SPF / DKIM / DMARC DNS Checklist

Before enabling live SMTP, configure these DNS records for your sending domain (`yourdomain.com`):

- [ ] **SPF (`TXT` on `@` or sending subdomain):** Authorize your provider (for example, `v=spf1 include:_spf.resend.com ~all` or your provider's exact `include:` directive). Ensure only **one** SPF `TXT` record exists per hostname.
- [ ] **DKIM (`CNAME` or `TXT` on provider selector):** Add all DKIM selector records provided by Resend/Brevo/Mailgun and verify status is **Verified** in the provider dashboard.
- [ ] **DMARC (`TXT` on `_dmarc`):** Start with monitoring/quarantine and tighten once verified:
  ```text
  v=DMARC1; p=quarantine; rua=mailto:dmarc@yourdomain.com; pct=100; adkim=s; aspf=s
  ```
- [ ] **From Address Alignment:** Ensure `from_email` in `[smtp]` uses the exact domain/subdomain verified with your SMTP provider.

### 1.4 Live SMTP Testing

With `synaptix-authd` running on `127.0.0.1:28080`, trigger a verification email and inspect the outbox log endpoint:

```powershell
# 1. Trigger a verification email via the public client endpoint
Invoke-RestMethod -Method Post `
  -Uri "http://127.0.0.1:28080/api/v1/client/email/send-verify" `
  -ContentType "application/json" `
  -Body '{"account_id":"testplayer","password":"<that account''s password>"}'

# 2. Inspect recent outbox entries via the authenticated admin endpoint
$headers = @{ Authorization = "Bearer <YOUR_API_BEARER_TOKEN>" }
Invoke-RestMethod -Method Get `
  -Uri "http://127.0.0.1:28080/api/v1/mail/outbox" `
  -Headers $headers
```

Verify:
1. The outbox entry's `delivered_via` is `SMTP` when the message was sent, `DEV_OUTBOX` when `smtp.enabled = false`, or `DEV_OUTBOX (smtp_err)` when sending failed. Codes and bodies are kept in the outbox only when the message was **not** delivered by SMTP.
2. The email arrives in the recipient inbox (not Spam) and passes SPF/DKIM/DMARC in message headers.

---

## 2. Reverse Proxy HTTPS/TLS Templates

Keep `api_bind = "127.0.0.1:28080"` in `authserver.toml` so the AuthServer HTTP API is **never** directly exposed on `0.0.0.0`. Place Caddy or Nginx in front on port `443` and expose **only** the public Launcher/Client routes:

- `/healthz`
- `/launcher/*`
- `/patches/*`
- `/api/v1/client/*`

Block all `/api/v1/*` admin endpoints and `/metrics` from the public internet. Also keep `trusted_proxy_cidrs = ["127.0.0.1/32"]` in `[security]` so AuthServer trusts `X-Forwarded-For` from the local reverse proxy.

**Client IP rule:** AuthServer takes the right-most `X-Forwarded-For` address that is not a trusted proxy. The proxy must therefore *set* the header to the connecting address (`$remote_addr` in Nginx; Caddy does this by default) rather than pass through whatever the client sent. Rate limits, temp bans and the staff IP whitelist all depend on it.

### 2.1 Caddy (`Caddyfile`)

```caddyfile
auth.yourdomain.com {
    encode gzip zstd

    # Explicitly block internal/admin API routes and Prometheus metrics
    handle /api/v1/client/* {
        reverse_proxy 127.0.0.1:28080 {
            header_up X-Real-IP {remote_host}
        }
    }

    handle /api/v1/* {
        respond "Forbidden" 403
    }

    handle /metrics* {
        respond "Forbidden" 403
    }

    # Public health, launcher manifest, and patch routes
    handle /healthz {
        reverse_proxy 127.0.0.1:28080 {
            header_up X-Real-IP {remote_host}
        }
    }

    handle /launcher/* {
        reverse_proxy 127.0.0.1:28080 {
            header_up X-Real-IP {remote_host}
        }
    }

    handle /patches/* {
        reverse_proxy 127.0.0.1:28080 {
            header_up X-Real-IP {remote_host}
        }
    }

    # Deny everything else by default
    handle {
        respond "Not Found" 404
    }
}
```

### 2.2 Nginx (`nginx.conf`)

```nginx
server {
    listen 443 ssl http2;
    server_name auth.yourdomain.com;

    ssl_certificate     C:/certs/auth.yourdomain.com/fullchain.pem;
    ssl_certificate_key C:/certs/auth.yourdomain.com/privkey.pem;
    ssl_protocols       TLSv1.2 TLSv1.3;
    ssl_prefer_server_ciphers on;

    # Public client API routes (matched before /api/v1/ block)
    location ^~ /api/v1/client/ {
        proxy_pass http://127.0.0.1:28080;
        proxy_http_version 1.1;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_set_header X-Forwarded-Proto $scheme;
    }

    # Block all other /api/v1/* admin routes
    location ^~ /api/v1/ {
        return 403;
    }

    # Block Prometheus metrics externally
    location ^~ /metrics {
        return 403;
    }

    # Public health, launcher, and patch routes
    location = /healthz {
        proxy_pass http://127.0.0.1:28080;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_set_header X-Forwarded-Proto $scheme;
    }

    location ^~ /launcher/ {
        proxy_pass http://127.0.0.1:28080;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_set_header X-Forwarded-Proto $scheme;
    }

    location ^~ /patches/ {
        proxy_pass http://127.0.0.1:28080;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_set_header X-Forwarded-Proto $scheme;
    }

    location / {
        return 404;
    }
}
```

---

## 3. Windows VPS Firewall Rules

Run the following PowerShell commands in an **elevated (Administrator)** shell on the Windows VPS to allow only required game/HTTPS ports and explicitly block internal database and RPC/API ports from external traffic:

```powershell
# --- ALLOW PUBLIC GAME & HTTPS PORTS ---
New-NetFirewallRule -DisplayName "Synaptix-Allow-Login-10001" `
  -Direction Inbound -Protocol TCP -LocalPort 10001 -Action Allow -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Allow-ZoneServer-27780" `
  -Direction Inbound -Protocol TCP -LocalPort 27780 -Action Allow -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Allow-ModSyncServer-10005" `
  -Direction Inbound -Protocol TCP -LocalPort 10005 -Action Allow -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Allow-HTTPS-443" `
  -Direction Inbound -Protocol TCP -LocalPort 443 -Action Allow -Profile Any

# --- BLOCK INTERNAL DB, API & ZONE-RPC PORTS EXTERNALLY ---
New-NetFirewallRule -DisplayName "Synaptix-Block-PostgreSQL-5432" `
  -Direction Inbound -Protocol TCP -LocalPort 5432 -Action Block -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Block-MSSQL-1433" `
  -Direction Inbound -Protocol TCP -LocalPort 1433 -Action Block -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Block-AuthAPI-28080" `
  -Direction Inbound -Protocol TCP -LocalPort 28080 -Action Block -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Block-ZoneRPC-29000" `
  -Direction Inbound -Protocol TCP -LocalPort 29000 -Action Block -Profile Any

New-NetFirewallRule -DisplayName "Synaptix-Block-DiscordBridge-28085" `
  -Direction Inbound -Protocol TCP -LocalPort 28085 -Action Block -Profile Any
```

> **Note:** In Windows Defender Firewall, explicit `Block` rules take precedence over `Allow` rules, and loopback (`127.0.0.1`) communication between local processes does not traverse external network adapters.

---

## 4. Security & Operations Go-Live Checklist

Complete every item below before opening external login traffic:

- [ ] **`api_bearer_token` Hygiene:** Ensure `[security].api_bearer_token` in `authserver.toml` is at least 32 characters (64-char hex auto-generated on first boot if left empty). Never commit `authserver.toml` or real tokens to source control, and rotate immediately if exposed.
- [ ] **`check_db_block_ip` & Dev Whitelist:** Set `check_db_block_ip = true` in `[security]` if enforcing DB-backed IP bans. Keep `require_dev_ip_whitelist = true` and verify `dev_account_allowed_cidrs` only contains trusted staff/loopback CIDRs.
- [ ] **Bind Addresses:** Verify `api_bind = "127.0.0.1:28080"` and `zone_bind = "127.0.0.1:29000"` (or restrict `zone_allowed_cidrs` strictly to your ZoneServer private IP if running multi-host).
- [ ] **PostgreSQL `ssl_mode`:** Set `[database].ssl_mode = "require"` when PostgreSQL is on a separate host or when local TLS is configured (use `"prefer"` only for local loopback with TLS optional). Verify `[database].password` is strong and non-empty.
- [ ] **Ed25519 Key Backup (`Initialize/launcher_ed25519.key`):** Copy `Initialize/launcher_ed25519.key` to encrypted offline storage. Losing this private key breaks launcher manifest signature verification for all deployed clients.
- [ ] **Discord Bot & Ticket Bridge (`discord_rfo_bot.env`, `discord-bot/guild_state.json`):** Back up both files securely (never commit `discord_rfo_bot.env`) and verify the Ticket HTTP Bridge remains bound exclusively to `127.0.0.1:28085`.
- [ ] **Live Operations & E2E Verification (`Synaptix-Manager.bat`, `ops/Test-LiveE2E.ps1`):** Use `Synaptix-Manager.bat` for 1-click live monitoring/control, and run `.\ops\Test-LiveE2E.ps1` (27 live checks) before opening external traffic.
- [ ] **Windows Scheduled Tasks (`ops/Install-VpsTasks.ps1`):** Create a dedicated low-privilege local service account (e.g. `.\synaptix-svc`) with `"Log on as a batch job"` and write access to the AuthServer and PostgreSQL data directories (`SYSTEM` is rejected). Run `.\ops\Install-VpsTasks.ps1 -RunAsUser .\synaptix-svc` as Administrator (or register PostgreSQL as a native service with `pg_ctl register` and pass `-SkipPostgresTask`) to register:
  - `Synaptix-PostgreSQL17` (at startup)
  - `Synaptix-AuthServer` (at startup)
  - `Synaptix-DiscordBot` (at startup)
  - `Synaptix-DailyAuthBackup` (daily 04:00)
  - `Synaptix-World-Backup` (daily 04:15)
- [ ] **Automated Production Audit:** Run `.\ops\Audit-ProductionReadiness.ps1` and resolve every `[FAIL]` (and review all `[WARN]`) items before go-live:
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File .\ops\Audit-ProductionReadiness.ps1
  ```

---

## 5. Secret Rotation Runbook

Rotate a secret whenever it may have been exposed (shared screen, chat, support ticket, AI assistant session, leaked backup).

### 5.1 `api_bearer_token` (AuthServer admin API)

1. Generate a new 64-char hex value: `-join ((1..32) | ForEach-Object { '{0:x2}' -f (Get-Random -Maximum 256) })` (or leave the key empty and start the daemon once; it generates and saves one).
2. Set `[security].api_bearer_token` in `authserver.toml`.
3. Set the same value as `SYNAPTIX_AUTH_API_TOKEN` in `SynaptixWebsite\Reforged Faith Online\services\platform-api\.env`.
4. Restart the stack (`Synaptix-Manager.bat` -> Stop All, then Start All) and the website API. The panel and the Discord bot read the token from `authserver.toml` on start.

### 5.2 `DISCORD_BRIDGE_TOKEN` (Discord Ticket Bridge)

The bridge falls back to the admin token when this is unset, which hands the website full admin power. Use a separate value:

1. Generate a second random value.
2. Add `DISCORD_BRIDGE_TOKEN=<value>` to `discord_rfo_bot.env`.
3. Set the same value as `DISCORD_BRIDGE_TOKEN` in the website `.env`.
4. Restart the Discord bot and the website API. A mismatch shows up as `401` on ticket creation.

### 5.3 PostgreSQL password

1. `ALTER ROLE synaptix WITH PASSWORD '<new>';` (psql as a superuser).
2. Update `[database].password` and `[cash_db_info].password` in `authserver.toml`.
3. Restart `synaptix-authd`.

### 5.4 Discord alert webhook and bot token

- Webhook: delete it in Discord (Channel -> Integrations -> Webhooks), create a new one, put the URL in `[alerts].discord_webhook_url`, restart `synaptix-authd`.
- Bot token: Discord Developer Portal -> Bot -> Reset Token, update `DISCORD_BOT_TOKEN` in `discord_rfo_bot.env`, restart the bot.

### 5.5 Launcher signing key (`Initialize/launcher_ed25519.key`)

Rotating this key invalidates **every installed launcher** until a build with the new public key is distributed. Only rotate if the key file itself leaked. The daemon refuses to start if the key file is present but invalid; restore it from backup rather than deleting it.

---

## 6. Backup and Restore

`ops/Invoke-PgBackup.ps1` and `ops/Invoke-WorldBackup.ps1` write to `backups/` with a `.sha256` file and prune after 14 days. The dumps contain password hashes, 2FA secrets and emails, and they sit on the same disk as the server: pass `-OffHostDir <encrypted-share-or-volume>` to copy backups off the machine onto encrypted storage (BitLocker, age, or AES-256) on a schedule. Pass `-IncludeKeyAndBotData` to `ops/Invoke-PgBackup.ps1` to also archive `Initialize/launcher_ed25519.key` and `discord-bot/data/` (encrypt the resulting `secrets_bundle_*.zip` before storing off-host). `backups/` is git-ignored.

### 6.1 Restore the auth database (PostgreSQL)

```powershell
# 1. Verify the dump
Get-FileHash .\backups\synaptix_auth_<stamp>.dump -Algorithm SHA256   # compare with the .sha256 file

# 2. Stop synaptix-authd (keep PostgreSQL running)
.\ops\Stop-AllServers.ps1 -KeepPostgres

# 3. Restore into a fresh database, then swap
$env:PGPASSWORD = "<db password>"
& "$env:SYNAPTIX_PG_BIN\createdb.exe" -h 127.0.0.1 -U synaptix synaptix_auth_restore
& "$env:SYNAPTIX_PG_BIN\pg_restore.exe" -h 127.0.0.1 -U synaptix -d synaptix_auth_restore --no-owner .\backups\synaptix_auth_<stamp>.dump
# inspect it, then rename: ALTER DATABASE synaptix_auth RENAME TO synaptix_auth_old; ALTER DATABASE synaptix_auth_restore RENAME TO synaptix_auth;

# 4. Start the stack and run the live checks
.\ops\Start-AllServers.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\ops\Test-LiveE2E.ps1
```

### 6.2 Restore `RF_World` (MS SQL Server)

```sql
RESTORE VERIFYONLY FROM DISK = N'<path>\rf_world_<stamp>.bak' WITH CHECKSUM;
-- with ZoneServer stopped:
RESTORE DATABASE [RF_World] FROM DISK = N'<path>\rf_world_<stamp>.bak' WITH REPLACE, CHECKSUM;
```

Practise a restore on a non-production machine before you need one.

---

## 7. Behaviour Notes for Client and Website Developers

- **2FA accounts cannot log in on port 10001.** The in-game login packet has no field for a code, so accounts with 2FA enabled get "Use Launcher (2FA)" and must sign in through the Launcher (HTTPS).
- **`totp_code` on self-service routes.** When 2FA is enabled, `/api/v1/client/change-password`, `/reset-pin`, `/2fa/setup` and `/email/change-request` need `totp_code` (or a backup code). A TOTP code is accepted once; a second use returns `login.2fa_reused`.
- **Uniform credential errors.** Self-service routes answer an unknown account and a wrong password identically (`account.wrong_password`).
- **Passwords** set or changed from now on must be 6-64 characters. Existing shorter passwords keep working.
- **Emailed codes** are invalidated after 5 wrong attempts; request a new one.
- **Emails are unique** per account.
- **Discord `/link`** emails a code to the game account's address; it needs `[smtp]` enabled to reach players.
- **CORS:** browser apps other than the control panel must be listed in `[security].cors_allowed_origins`.
- **Admin token in the URL** (`?token=`) is accepted only for the `/ws/v1/live` WebSocket.
