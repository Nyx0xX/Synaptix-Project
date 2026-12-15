---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .gitignore
---

# `.gitignore` and Secret Hygiene

## Permanent Local-Only Trees (Ignored at Root)

Do not assume these paths are backed up on GitHub:

- `/RFO_AoP_415/` — live/test game runtime assets and binaries.
- `/Synaptix_Client_Server_Rebuild_AoP_4.15/` — IDA decompiles, 2.15 engine ref, Client Rebuild, ZoneServer IDA/src.
- `/.agents/skills/synaptix-client-rebuild/` — local-only alongside `/Synaptix_Client_Server_Rebuild_AoP_4.15/`. (`.agents/rules/` and `.agents/skills/synaptix/` are **tracked** in Git.)
- `/.aether/` — legacy specs/research (orientation only).
- `/Materials/`, `/Tools/`, `/backup/`, `/Docs/Audit_*/`, `/GITHUB_MONOREPO_PLAN.md`, `/Synaptix_Studio_Backup.zip`.

## Secret Blocklist (Never Read Into Docs, Never Commit, Never Echo)

- `**/.env`, `**/.env.local`, `**/.env.*.local` (only `!**/.env.example` is tracked).
- `*.key`, `*.pem`, `*.pfx`, `*.p12`.
- `Docs/Synaptix_Database_Credentials.md`.
- `SynaptixGuard/secrets/`, `SynaptixGuard/Tools/License/Configs_Templates/`.
- `SynaptixAuthServer/authserver.toml`, `discord_bot.env`, `discord_rfo_bot.env`.
- `SynaptixAuthServer/Initialize/{launcher_ed25519.key,firewall_rules.json,launcher_remote.json,launcher_remote.json.sig}`.
- Offline licensing secrets (must stay strictly outside all Git repos): `%USERPROFILE%\.synaptix-keys\license-master.key` (Ed25519 private signing key) and `%APPDATA%\SynaptixLicenseManager\vault.json` (operator plaintext notes/keys).

## Key Per-Product Ignored Outputs

- `SynaptixGuard/`: `build/`, `release/`, `scratch/`, `content/client/`, `prebuilt/`.
- `SynaptixLauncher/`: `release/`, `src-tauri/gen/`.
- `SynaptixAuthServer/`: `backups/`, `logs/` (live `logs/mail_outbox.jsonl`), `crates/auth-api/logs/` (`cargo test` CWD), `patches/`, `panel/src-tauri/gen/`, `discord-bot/data/`. Note: `SynaptixAuthServer/discord-bot/guild_state.json` is currently tracked in root Git despite `SynaptixAuthServer/.gitignore` ignoring it.
- `SynaptixWebsite/*/services/platform-api/data/{backups,storage}/`.
- Global patterns: `**/target/`, `**/node_modules/`, `**/dist/`, `**/build/`, `**/__pycache__/`, `**/*.pyc`, `**/.synaptix-backup/`, `**/*.sqlite*`, `**/*.db`, `**/*.dmp`, `**/*.log`, `**/*.pdb`, `**/*.tmp`, `**/*.bak`, `**/*.corrupt`.

## Skill Rule

Never paste plaintext passwords, tokens, dev unlock codes, webhook URLs, or legacy obfuscation strings into any skill file, prompt, or chat reply.
