# SynaptixZoneServer (`synaptix-zoned`) — Track 8 (Cross-Platform Rust)

Clean-room, **cross-platform (Linux + Windows) Rust rebuild** of the **RF Online Age of Patron 4.15** `ZoneServer_Regular_1_0_x64 (Default).exe`, delivering 1:1 wire protocol, packet framing, game formula, and behavioral parity with:
- Legacy `RF_Online_415.bin` (+ `SynaptixGuard/Synaptix.dll`)
- Next-gen **Track 7 `SynaptixClient` (`ReforgedFaithOnline.exe`, Godot 4.8 + Rust `gdext`)**
- **`SynaptixAuthServer`** (port `29000` zone listener `[1,x]`, `[20,1]`, `[50,x]`)
- **`SynaptixLicense v1`** (`synaptix-license-core`, 72h offline grace, 6h refresh, `max_users` clamping)

## Architecture Highlights

- **Cross-Platform Rust (`x86_64-unknown-linux-gnu` primary VPS + `x86_64-pc-windows-msvc` dev):** Zero Win32 API, zero ODBC, 100% case-safe `RF_Bin/` & `Map/` loaders on Linux.
- **Decoupled Async I/O + Deterministic Tick:** `tokio` TCP gate (`:27780`, `VCAES` 12-round zero-IV + `_MSG_HEADER`) + Auth link (`:29000`) + hardened `ModSyncServer` (`:10005`), decoupled from the fixed-timestep `CMainThread::OnLoop` simulation thread via lock-free channels.
- **Unified PostgreSQL 17 (`sqlx`):** Shared billing ledger with `SynaptixAuthServer` (eliminating MSSQL/PostgreSQL `CashCoin` split-brain), async transactional DB worker pool, optional isolated `zs-mssql-migrate` CLI.
- **Strict As-Is PDB Naming:** Native 4.15 ZoneServer symbols (`CPlayer`, `CMainThread`, `CMapData`, `CPartyPlayer`, `_enter_world_request_zone`, etc.) preserved verbatim via `#[allow(non_snake_case, non_camel_case_types)]`, with every unavoidable deviation logged 1:1 in `docs/SYMBOL_CONCORDANCE.md`.

## Authoring & Build Division of Labor (Owner-Approved)

- **Primary Architect & Author — Gemini Web App (Gemini Carbon):** Researches native ZoneServer 4.15 via read-only `Tools/ZoneServer_RE_MCP/` (`http://127.0.0.1:13338/mcp`, `23,564` funcs, `16,794` types, `35,620` call edges) with unbounded parallel subagents and authors architecture, specs, and Rust crates.
- **Sync, Build, Test & QA Runner — Antigravity Track 8 (`8. [Synaptix] - ZoneServer Rebuild`):** Applies/syncs Gemini's file outputs into `SynaptixZoneServer/`, runs `cargo test --workspace` / `cargo build --release`, verifies PostgreSQL migrations, runs headless bot soak tests, and reports exact logs + `SKILL DELTA`.

## Non-Negotiable Guardrails

- **Do NOT continue legacy C++ `Synaptix-ZoneServer/`:** Fresh clean-room Rust workspace only.
- **Single-Door Deploy Law:** Never write or copy files directly into `RFO_AoP_415/Server/` or `RFO_AoP_415/Client/`. Stage release artifacts into `SynaptixGuard/{content,prebuilt,release}/` and deploy exclusively via `SynaptixGuard/deploy.bat`.
- **Zero Secrets:** Never commit `zoneserver.toml`, `.env`, `*.key`, or database credentials (commit `zoneserver.sample.toml` only).

## Kickoff Prompts

- Gemini Web App (Primary Architect & Author): [docs/PROMPT_GEMINI_ZONESERVER.md](./docs/PROMPT_GEMINI_ZONESERVER.md)
- Antigravity Track 8 (Sync, Build & QA Runner): [docs/PROMPT_ANTIGRAVITY_TRACK8_BUILD.md](./docs/PROMPT_ANTIGRAVITY_TRACK8_BUILD.md)
