---
owner: auth-launcher
status: verified
last_verified_commit: baa35e1
last_verified_date: 2026-12-16
source_paths:
  - SynaptixAuthServer/panel/package.json
  - SynaptixAuthServer/panel/src-tauri/Cargo.toml
  - SynaptixAuthServer/panel/src-tauri/src/supervisor.rs
  - SynaptixAuthServer/panel/src/App.svelte
  - SynaptixAuthServer/discord-bot/bot.mjs
---

# AuthServer Control Panel and Discord Bot

## Control Panel (`SynaptixAuthServer/panel/`)

- Stack: Tauri v2 (`^2.12.4`) + Svelte 5 (`^5.57.3`) + Vite 8 (`^8.3.7`), dev server `127.0.0.1:5175`.
- **Standalone Cargo workspace** (`panel/src-tauri/Cargo.toml`, `bundle.active = false`): raw `cargo build --release` requires `--features custom-protocol` after `npm run build`, embeds `requireAdministrator` (`build.rs`), validates `virtual:panel-themes` at build time.
- **Licensing UI (`App.svelte:448-478`, `OverviewTab.svelte:353-398`):** Polls `GET /api/v1/license/status` to display the 14-day expiry warning banner (`role="status"`), revoked/blocked alert (`role="alert"`), 72h offline grace badge, and `masked_hwid` card (`Copy Masked HWID`).
- **Supervisor quirk (`supervisor.rs`):** `pg_ctl start` MUST use `CREATE_NO_WINDOW` only (no `DETACHED_PROCESS` → `0xC000013A`; never `Command::output()`).
- Currently has 0 automated tests (`Audit_2026-12-13`). Note: `panel/src/lib/api.ts` still has a stale `?token=` WS reference (server requires `Authorization: Bearer` or 30s `?ticket=`).

## Discord Bot (`SynaptixAuthServer/discord-bot/`)

- Runtime: Node `>= 22`, zero npm deps; entrypoint `bot.mjs` (plus `apply_branding.mjs`, `setup_guild.mjs`, `setup_v2_assets.mjs`).
- Features: 18+ T&C, Chip War auto-announcements, `/status`, `/chipwar`, `/link`, `/unlink`, `/race`, private support tickets, localhost HTTP Ticket Bridge (`127.0.0.1:28085`).
- State: auto-migrates legacy `../logs/` to `discord-bot/data/` (gitignored). `writeJson` uses an atomic temp-rename queue, though most callers omit `await` while `readJson` reads synchronously from disk.
- Cross-team webhook: [../../../contracts/auth-website/discord-ticket-bridge.md](../../../contracts/auth-website/discord-ticket-bridge.md).
- Leftover sibling `Synaptix_Client_Server_Rebuild_AoP_4.15/Server/Synaptix-AuthServer/discord-bot/` contains only 1 unused state file (`125 B`) — safe to archive/remove after owner approval.
