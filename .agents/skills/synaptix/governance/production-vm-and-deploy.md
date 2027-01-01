---
owner: synaptix-master
status: verified
last_verified_commit: a41428b
last_verified_date: 2026-12-26
source_paths: []
---

# Production VM & Deployment Workflow (`reforgedfaith.id`)

Canonical reference for the live production VM serving **Reforged Faith Online** (`2026-12-26`). **Never commit or echo** raw server IPs, raw HWIDs, SSH keys, DB passwords, bearer tokens, `.env`, `authserver.toml`, or `zoneserver.toml`.

## Host, Stack & Public Endpoints

- **GCP Project / VM:** `reforged-faith-online` / **`reforged-faith-id-01`** (`asia-southeast2` Jakarta, `e2-medium` 2 shared vCPU / 4 GB RAM + 4 GB swap, 40 GB Balanced PD, Network Tier `Standard` 200 GB/mo free egress).
- **OS & Runtime:** Ubuntu **`26.04.1 LTS`** (`x86_64`), PostgreSQL **`17.12`** (`127.0.0.1:5432`, DB `synaptix_auth`), Caddy **`v2.11.9`** (ACME `http-01`), Node **`v22.24.0`**.
- **License Binding:** Customer slug `reforged-faith-online` (`outcome=valid_online`). Linux HWID reads `/etc/machine-id` (fallback `/var/lib/dbus/machine-id`) via `SynaptixLicense/crates/synaptix-license-core/src/hwid.rs`; raw HWID stays in local `SynaptixLicenseManager` vault only (`masked_hwid=************806565`).
- **DNS (Cloudflare `Full (strict)`):**
  - `reforgedfaith.id`, `www.reforgedfaith.id` (301 → apex) — **Proxied** (`/*` static `/opt/reforged-faith/web/public`, `/api/*` → `127.0.0.1:4150`).
  - `api.reforgedfaith.id` — **Proxied** — **strict allowlist ONLY:** `/healthz`, `/api/v1/client/*`, `/launcher/*`, `/patches/*` → `127.0.0.1:28080`; all admin/billing/overview paths return **`404`**.
  - `play.reforgedfaith.id` — **DNS only (unproxied)** for raw game TCP.

## Firewall, Layout & `systemd` Services

- **GCP Public TCP Ports (`rfo-game-node`):** `80`, `443` (Caddy), `10001` (Login), `27780` (Zone Gate), `10005` (ModSync). **Keep closed:** `5432`, `29000`, `28080`, `28180`, `4150`.
- **Server Layout (`/opt/reforged-faith/`, owner non-root `synaptix`):** `auth/` (`synaptix-authd`, `authserver.toml`), `zone/` (`synaptix-zoned`, `zoneserver.toml`), `web/` (`public/`, `.env`), `data/RF_Bin/` (`1.9 GB`, `8,292` files), `logs/`, `.secrets/` (`chmod 600`), `src/`.
- **Services:** `rfo-web` (`127.0.0.1:4150`, currently `RF_GAME_DRIVER=sandbox`, `RF_ALLOW_LIVE_WRITES=false`), `rfo-authd` (`:10001`, `127.0.0.1:29000`, `127.0.0.1:28080`), `rfo-zoned` (`:27780`, `:10005`, `127.0.0.1:28180/healthz`, **LIVE `a41428b` / `v0.1.0-s6rc`** via GitHub Actions `#2`).

## Safe Self-Service Update Law (Per-Track Ownership)

- **Recommended target (CI/CD):** `.github/workflows/deploy-production.yml` (Ubuntu `24.04` runner → forward-compatible with `26.04` VM) path-filters `web`/`authd`/`zoned` (note: changes under `SynaptixClient/gdext/crates/synaptix-protocol/**` also trigger the `zoned` build/deploy and **restart live `rfo-zoned`**), builds `x86_64-unknown-linux-gnu` release binaries & `web/dist` off-VM, atomically swaps binaries (keeping `.prev` rollback copy), restarts **only** the changed `systemd` service, and checks `/healthz` (gracefully skips SSH deploy until GitHub secrets `DEPLOY_{HOST,USER,SSH_KEY,KNOWN_HOSTS}` are set).
- **Interim rule:** Never give individual dev chats unrestricted root SSH keys. Tracks prepare clean commits (with explicit owner approval to push) + Linux-clean builds; owner or CI deploys per service.
- **Per-service ownership:** Track 2 → `rfo-authd`; Track 3 → `rfo-web` + `web/public/`; Track 8 → `rfo-zoned` (keep `CaseSafeFs` + Linux builds green; `RF_Bin` updates stay out of Git via `rsync`/R2); Track 6 → `synaptix-license-core` Linux+Windows parity.
- **Never auto-restart live game servers** without owner approval or an explicit maintenance window.

## Quick Health Checks (Read-Only on VM)

```bash
sudo systemctl status rfo-web rfo-authd rfo-zoned caddy postgresql --no-pager
curl -sS http://127.0.0.1:28180/healthz
curl -sS http://127.0.0.1:4150/api/v1/health
```
