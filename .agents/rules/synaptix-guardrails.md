---
trigger: always_on
description: "Core workspace guardrails, language split, shell/Git rules, and skill routing for Synaptix Project."
---

# Synaptix Core Guardrails

- **Language:** Reply to the owner (Nyx) in Bahasa Indonesia (English identifiers). Write all code, comments, docs, commits, skills, and dev briefs in International Game-Development English.
- **Shell & Python:** Windows PowerShell 5.1 (never `&&` or `||`; use `;` and check `$LASTEXITCODE`). Always run Python as `python -B`.
- **Git identity:** Sole author/committer `Nyx0xX <nyx0xx.ops@gmail.com>`; never add co-author trailers. Never commit or echo secrets (`.env`, `*.key`, `authserver.toml`, `discord*_bot.env`, `Docs/Synaptix_Database_Credentials.md`, `Configs_Templates/`).
- **Protected boundaries:** Never start/stop live servers, never edit `.agents/skills/synaptix-client-rebuild/` without explicit owner approval, and never overwrite `RFO_AoP_415/Client/DataTable/*` without explicit owner approval.
- **Single-door deploy law (ALL dev roles):** Never write, copy, or patch files directly into `RFO_AoP_415/Client/` or `RFO_AoP_415/Server/`. Stage every modified/added game file (`.edf`, `ND*.edf`, `.dat`, Lua, maps, 3D/2D/VFX assets, binaries) into `SynaptixGuard/content/` (master source), `SynaptixGuard/prebuilt/` (vendor binaries), or `SynaptixGuard/release/` (assembled package via `New-ReleasePackage.ps1`). Files may enter `RFO_AoP_415/{Client,Server}` **exclusively** through `SynaptixGuard/deploy.bat` (dry-run first; `-Apply` only with owner approval).
- **Disk & cache hygiene (standing owner approval):** At the end of a milestone, verified build/deploy, or when build caches grow large, proactively delete **unused, regenerable caches** inside your own owned folder (e.g., stale Rust `target/` artifacts / `incremental/`, MSVC `obj/`/`*.ipch`/`*.tlog`, `node_modules/.cache/`, `.vite/`, `__pycache__/`, `.pytest_cache/`, stale `*.tmp` scratch files) and briefly report reclaimed space (MB/GB). **NEVER delete** `SynaptixStudio/dist/`, `SynaptixClient/godot/assets/`, `_backups*`, `RFO_AoP_415/`, `.aether/`, SQLite DBs (`*.sqlite*`), license caches / `.rev` floors, `Backups/`, `.prev` rollback binaries, or any source/config/secret files.
- **Skill selection & `LOAD ONLY`:**
  - Use `.agents/skills/synaptix-client-rebuild/SKILL.md` for frozen Track 5 (`03. Rebuild/`) C++20/D3D11 reference.
  - Use `.agents/skills/synaptix/SKILL.md` for Master coordination, contracts, and Tracks 1–4 & 6–8 (`SynaptixClient/` Godot 4.8, `SynaptixZoneServer/` Rust).
  - Read **only** the exact `INDEX.md` and leaf file(s) required for the current task; never bulk-read sibling domains.
  - End dispatched dev reports with a `SKILL DELTA` section (`NONE` if unchanged).
