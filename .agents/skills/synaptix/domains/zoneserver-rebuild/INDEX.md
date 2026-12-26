# Synaptix ZoneServer Rebuild Domain Index

> Track 8 (`SynaptixZoneServer/`, binary `synaptix-zoned`). Cross-platform Linux + Windows Rust clean-room rebuild of AoP 4.15 ZoneServer. Primary authoring by **Gemini Web App (`Gemini Neon`)** via read-only `ZoneServer_RE_MCP` (`:13338`); **Antigravity Track 8** owns sync, build, test, and QA verification.

| File | Open when... | Approx. |
|---|---|---|
| [architecture-and-workflow.md](./architecture-and-workflow.md) | Checking `SynaptixZoneServer/` stack (10-crate Rust `tokio` + PG 17 `sqlx`, **M0–M10 COMPLETE**), as-is PDB naming law, or split workflow | ~42 lines |
| [build-and-guardrails.md](./build-and-guardrails.md) | Running gates (`a41428b` live, **`d903b45` 6-bug fix `143/143`**, `stat_uncap32` wire mode, `protocol.json 1.5.0`, `gdext 37/37`), NO-GOs | ~83 lines |
