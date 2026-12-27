# Synaptix ZoneServer Rebuild Domain Index

> Track 8 (`SynaptixZoneServer/`, binary `synaptix-zoned`). Cross-platform Linux + Windows Rust clean-room rebuild of AoP 4.15 ZoneServer. Primary authoring by **Gemini Web App (`Gemini Neon`)** via read-only `ZoneServer_RE_MCP` (`:13338`); **Antigravity Track 8** owns sync, build, test, and QA verification.

| File | Open when... | Approx. |
|---|---|---|
| [architecture-and-workflow.md](./architecture-and-workflow.md) | Checking `SynaptixZoneServer/` stack (10-crate Rust `tokio` + PG 17 `sqlx`, **M0–M10 COMPLETE**), as-is PDB naming law, or split workflow | ~42 lines |
| [build-and-guardrails.md](./build-and-guardrails.md) | Running gates (**`a80026e` `165` PASS**, Stage 1/6 native audit: loot, combat, fly/set, `[12, 15]` `10%` tax), NO-GOs | ~108 lines |
