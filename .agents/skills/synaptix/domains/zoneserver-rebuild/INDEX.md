# Synaptix ZoneServer Rebuild Domain Index

> Track 8 (`SynaptixZoneServer/`, binary `synaptix-zoned`). Cross-platform Linux + Windows Rust clean-room rebuild of AoP 4.15 ZoneServer. Primary authoring by **Gemini Web App (`Gemini Neon`)** via read-only `ZoneServer_RE_MCP` (`:13338`); **Antigravity Track 8** owns sync, build, test, and QA verification.

| File | Open when... | Approx. |
|---|---|---|
| [architecture-and-workflow.md](./architecture-and-workflow.md) | Checking `SynaptixZoneServer/` stack (10-crate Rust `tokio` + PG 17 `sqlx`, **M0–M10 COMPLETE**), as-is PDB naming law, or split workflow | ~42 lines |
| [build-and-guardrails.md](./build-and-guardrails.md) | Running gates (**`6d30417` `270` PASS**, native parity audit **6/6 complete**, PG `17.5` verified, contract `2.0.0`), NO-GOs | ~123 lines |
