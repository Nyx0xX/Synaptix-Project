# SynaptixAuthServer — Production Linux Deployment & CI Blueprint

Target environment: **Ubuntu 26.04.1 LTS** (GCP Jakarta `asia-southeast2`, `e2-medium`), PostgreSQL 17.12, Caddy 2.11.9, Node.js 22.24.0.

## 1. Public Route Audit vs. Caddy Allowlist (`https://api.reforgedfaith.id`)

Caddy publicly forwards **only** four prefixes to `127.0.0.1:28080`: `/healthz`, `/api/v1/client/*`, `/launcher/*`, and `/patches/*`. Every other route returns `404` publicly and stays loopback-only.

Verified against `SynaptixAuthServer/crates/auth-api/src/lib.rs:141-244`:

| Exposure | Route(s) | Caddy Rule |
|---|---|---|
| **Public** | `GET /healthz` | `/healthz` ✅ |
| **Public** | `GET /patches/*path` | `/patches/*` ✅ |
| **Public** | `GET /launcher/race-online.json`, `/launcher/remote.json`, `/launcher/remote.json.sig` | `/launcher/*` ✅ |
| **Public** | `POST /api/v1/client/{login,register,change-password,reset-pin,forgot-password,reset-password,select-world,logout}` | `/api/v1/client/*` ✅ |
| **Public** | `POST /api/v1/client/email/{send-verify,verify,change-request,change-confirm}` | `/api/v1/client/*` ✅ |
| **Public** | `POST /api/v1/client/2fa/{setup,confirm,disable}` | `/api/v1/client/*` ✅ |
| **Public** | `POST /api/v1/client/profile/birthday`, `GET /api/v1/client/profile`, `GET /api/v1/client/worlds` | `/api/v1/client/*` ✅ |
| **Loopback-only** | `GET /ws/v1/live` (Bearer or single-use `?ticket=`) | Blocked (`404`) ✅ |
| **Loopback-only** | `GET /metrics` (`metrics_bearer_token`) | Blocked (`404`) ✅ |
| **Loopback-only** | All 40 admin/overview/billing/worlds/sessions/accounts/bans/firewall/launcher-hub/logs/ws-ticket routes | Blocked (`404`) ✅ |

Public TCP ports (unproxied / DNS-only):
- `play.reforgedfaith.id:10001` — Public Login TCP
- `play.reforgedfaith.id:27780` — Public Zone Gate TCP (`RF NOVUS`)

## 2. Clean Linux Build & Update Steps (`x86_64-unknown-linux-gnu`)

> **TLS Note:** `synaptix-license-core` now uses pure-Rust `rustls` via `ureq` (zero `libssl-dev` / `pkg-config` / OpenSSL dependency). The default `rustls` crypto provider (`aws-lc-rs` / `aws-lc-sys`) requires `cmake` and a C compiler at build time only.

### Build Prerequisites (off-VM build host or CI runner)
```bash
sudo apt-get update && sudo apt-get install -y build-essential cmake pkg-config git
rustup target add x86_64-unknown-linux-gnu
```

### Build Release Binary
```bash
cargo build --manifest-path SynaptixAuthServer/Cargo.toml \
  --release --locked -p synaptix-authd --target x86_64-unknown-linux-gnu
```
Output binary: `SynaptixAuthServer/target/x86_64-unknown-linux-gnu/release/synaptix-authd`.

### Atomic Update on the `e2-medium` VM (Zero Compilation on VM)
1. Upload the new binary to a staging path (e.g., `/opt/synaptix/bin/synaptix-authd.new`) alongside its `.sha256` checksum.
2. Verify checksum and executable bit:
   ```bash
   sha256sum -c synaptix-authd.sha256
   chmod 0755 /opt/synaptix/bin/synaptix-authd.new
   ```
3. Swap atomically (never overwrite a running ELF in place):
   ```bash
   cp -p /opt/synaptix/bin/synaptix-authd /opt/synaptix/bin/synaptix-authd.prev
   mv -f /opt/synaptix/bin/synaptix-authd.new /opt/synaptix/bin/synaptix-authd
   sudo systemctl restart synaptix-authd
   ```
4. Smoke check:
   ```bash
   curl -fsS http://127.0.0.1:28080/healthz
   curl -fsS https://api.reforgedfaith.id/healthz
   journalctl -u synaptix-authd -n 40 --no-pager
   ```
5. Rollback (if needed):
   ```bash
   mv -f /opt/synaptix/bin/synaptix-authd.prev /opt/synaptix/bin/synaptix-authd
   sudo systemctl restart synaptix-authd
   ```

## 3. GitHub Actions Release Workflow Plan

Building on GitHub-hosted `ubuntu-24.04` runners keeps the `e2-medium` VM completely free of Rust/LTO CPU & RAM spikes.

Recommended path (once approved by owner): `.github/workflows/authserver-linux-release.yml`

```yaml
name: AuthServer Linux Release

on:
  workflow_dispatch:
  push:
    tags:
      - "authd-v*"

permissions:
  contents: write

jobs:
  build-linux:
    runs-on: ubuntu-24.04
    timeout-minutes: 30
    steps:
      - uses: actions/checkout@v4

      - name: Install build tools (cmake for aws-lc-sys)
        run: sudo apt-get update && sudo apt-get install -y build-essential cmake

      - name: Install Rust toolchain
        uses: dtolnay/rust-toolchain@stable
        with:
          targets: x86_64-unknown-linux-gnu

      - name: Cache Cargo registry and target
        uses: Swatinem/rust-cache@v2
        with:
          workspaces: "SynaptixAuthServer -> target"

      - name: Run AuthServer workspace tests
        run: cargo test --manifest-path SynaptixAuthServer/Cargo.toml --workspace --locked

      - name: Build release binary
        run: |
          cargo build --manifest-path SynaptixAuthServer/Cargo.toml \
            --release --locked -p synaptix-authd --target x86_64-unknown-linux-gnu

      - name: Package binary + SHA-256 checksum
        run: |
          mkdir -p dist
          cp SynaptixAuthServer/target/x86_64-unknown-linux-gnu/release/synaptix-authd dist/
          (cd dist && sha256sum synaptix-authd > synaptix-authd.sha256)

      - name: Upload workflow artifact
        uses: actions/upload-artifact@v4
        with:
          name: synaptix-authd-linux-x86_64
          path: dist/*
          retention-days: 30

      - name: Attach to GitHub Release (on tag push)
        if: startsWith(github.ref, 'refs/tags/authd-v')
        uses: softprops/action-gh-release@v2
        with:
          files: dist/*
```

### Operational Guardrails
- **Behind Cloudflare (mandatory trusted proxy config):** When `api.reforgedfaith.id` is proxied through Cloudflare, **both** layers must trust Cloudflare's IPv4 + IPv6 CIDRs (in addition to `127.0.0.1/32`) so `rfo-authd` extracts the real player/dev IP from `X-Forwarded-For` instead of a Cloudflare edge IP (which breaks Dev-IP Guard, rate limits, and temp-bans). Already applied & E2E verified on live VM `reforged-faith-id-01`:
  - **Caddy (`/etc/caddy/Caddyfile` global options):**
    ```caddyfile
    {
        servers {
            trusted_proxies static <cloudflare_ipv4_and_ipv6_cidrs>
        }
    }
    ```
  - **AuthServer (`authserver.toml` under `[security]`):**
    ```toml
    trusted_proxy_cidrs = ["127.0.0.1/32", "<cloudflare_ipv4_and_ipv6_cidrs>"]
    ```
- **Hosted Web Panel (`https://panel.reforgedfaith.id`):** Ensure `"https://panel.reforgedfaith.id"` is included in `[security].cors_allowed_origins` (now present in `authserver.sample.toml` and `SecuritySection::default()`) so browser WebSocket upgrades to `wss://panel.reforgedfaith.id/ws/v1/live` pass the origin check.
- **Cloudflare Cache Bypass for Launcher Updates & Manifests:** Always append `?v=<version>` to `launcher_update.url` inside `remote.json` (e.g., `https://api.reforgedfaith.id/patches/SynaptixLauncher.exe?v=0.5.4`) so Cloudflare edge never serves a stale binary after a release swap. `rfo-authd` also sends `Cache-Control: no-store` on `/launcher/remote.json`, `/launcher/remote.json.sig`, `manifest.json`, `manifest.json.sig`, and unversioned `SynaptixLauncher.exe`. Optionally add a Cloudflare Cache Rule to **Bypass Cache** for URI Path starting with `/patches/`.
- **Never** commit `authserver.toml`, bearer tokens, DB passwords, webhook URLs, `discord*_bot.env`, or `*.key` files into the repository or workflow secrets unnecessarily.
- The VM's `/etc/machine-id` HWID is already bound to license `reforged-faith-online` (`valid_online`); swapping the `synaptix-authd` binary does not alter the machine ID or invalidate the license cache.
- Keep `authserver.toml` on the VM with `0600` permissions owned by the dedicated non-root `synaptix` service user.
