---
trigger: glob
description: "SynaptixAuthServer & SynaptixLauncher (Track 2) security, 200-LOC cap, and protocol guardrails."
globs: "SynaptixAuthServer/**, SynaptixLauncher/**"
---

# Track 2 — AuthServer & Launcher Rules

- **Skill router (load only needed leaves):** `.agents/skills/synaptix/domains/auth-launcher/INDEX.md`
- **UI/UX tasks (Launcher / Panel):** Read `.agents/skills/synaptix/governance/ui-craft/INDEX.md` (`core-craft-and-anti-slop.md`, `desktop-and-tool-ergonomics.md`, and active theme leaf only).
- **Launcher hard caps:** Target `i686-pc-windows-msvc` (32-bit for `RF_Online.bin` injection; x64 `SynaptixClient.exe` spawns directly); keep source files `<= 200` lines (`Tools/Test-FileSize.ps1`); zero legacy secret strings (`R-S1`); preserve real `World.code` (never array index); swap dev loopback `src-tauri/endpoints.json` before prod release.
- **AuthServer NO-GOs:** Clamp `max_users` to `2532` (`0x9E4`), never emit `login_ret = 6` on `[21, 4]` errors, never run VPS tasks as `SYSTEM`, `/ws/v1/live` uses Bearer or 30s `?ticket=` (never `?token=`), `pg_ctl start` uses `CREATE_NO_WINDOW` only, never use `--mock-db` in prod.
- **Cross-team:** Report any API, wire, `remote.json`, `manifest.json`, or `Renderer.dat`/flag change in `SKILL DELTA`.
- **Cache hygiene:** After verified builds/releases, proactively clean unused Rust `target/` (`SynaptixAuthServer/target/`, `SynaptixLauncher/src-tauri/target/`) and frontend caches (`node_modules/.cache/`, `.vite/`) to save disk space; keep `release/SynaptixLauncher/`, `panel/dist/`, `Initialize/`, `.prev`, and license caches.
