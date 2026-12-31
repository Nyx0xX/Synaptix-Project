---
trigger: glob
description: "SynaptixZoneServer (Track 8) cross-platform Rust clean-room ZoneServer sync/build/QA runner and as-is PDB naming guardrails."
globs: "SynaptixZoneServer/**"
---

# Track 8 — Synaptix ZoneServer Rebuild (`synaptix-zoned`) Rules

- **Skill (load only needed leaves):** `.agents/skills/synaptix/domains/zoneserver-rebuild/INDEX.md` and `.agents/skills/synaptix/contracts/wire-protocols/ports-and-framing.md`.
- **Gemini-author / Antigravity-sync-build split:** Gemini Web App (Gemini Carbon, via read-only `ZoneServer_RE_MCP` `:13338`) is primary architect and author. Antigravity Track 8 applies/syncs Gemini's file outputs into `SynaptixZoneServer/`, runs `cargo test`/`build --release`/`clippy`, validates PostgreSQL schemas & bot soaks, and applies only minimal surgical compile fixes unless explicitly directed otherwise by the owner.
- **Strict As-Is PDB Naming & Cross-Platform Rust:** Preserve exact native 4.15 ZoneServer PDB symbols (`#[allow(non_snake_case, non_camel_case_types)]`) + VA/RVA doc-comments; log any unavoidable deviation in `SynaptixZoneServer/docs/SYMBOL_CONCORDANCE.md`. Zero Win32 API, zero ODBC, zero AI slop.
- **Single-Door Deploy & Secrets:** Never write directly into `RFO_AoP_415/{Server,Client}/` (stage via `SynaptixGuard/{content,prebuilt,release}/` + `SynaptixGuard/deploy.bat`). Never commit `zoneserver.toml`, `.env`, `*.key`, or `target/`.
- **Cache hygiene:** After verified builds/pushes/milestones, proactively clean unused Rust `SynaptixZoneServer/target/` build caches (e.g. `target/debug`, `incremental/`, or `cargo clean`) and stale temp logs to keep disk usage lean; keep `docs/`, `zoneserver.toml`, and local PG data.
