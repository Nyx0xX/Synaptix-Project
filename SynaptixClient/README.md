# SynaptixClient (`ReforgedFaithOnline.exe`) — Track 7 (Godot 4.8)

Clean-room next-generation **RF Online Age of Patron 4.15** game client built on **Godot 4.8 Stable (MIT)** + **Rust `gdext` (`GDExtension`)**, targeting 4K PBR visuals, native multi-threaded performance (`120+ FPS` baseline / `>= 60 FPS` in 300–500 player Chip Wars), and dual-theme UI (`v1 Ether of Heaven` & `v2 Cauldron of Ash`).

## Strategic Path (Path C — Phased Hybrid)

1. **Client-First Wire Compatibility:** Connect cleanly to the existing live **`SynaptixAuthServer`** + **`ZoneServer 4.15`** + MSSQL stack behind a clean protocol adapter interface (`RF_Online_415.bin` wire parity: `DefaultSet.tmp`, TCP/XOR framing, `DataTable` `.edf` IDs).
2. **Future Modular Server Swap:** Swap the adapter cleanly once the clean-room Rust `ZoneServer` is ready — zero client rewrite.
3. **Track 5 (`03. Rebuild` C++20/D3D11) Relationship:** Frozen as a **read-only reference** for AoP 4.15 wire framing, AES-192-CBC / `DefaultSet.tmp` bootstrap, file formats, and the 126-window catalog.

## Authoring & Build Division of Labor (Owner-Approved)

- **Primary Author & RE Architect — Gemini Desktop App:** Designs and authors Godot 4.8 scenes, GDScript/shaders, Rust `gdext` modules, batch asset conversion tooling, and UI views directly inside `SynaptixClient/`, backed by both live read-only 0-RAM IDA MCP servers:
  - `Tools/Client_RE_MCP/` (`http://127.0.0.1:13339/mcp` — `RF_Online_415.bin` + all 4 static-complete Aether HolyBooks)
  - `Tools/ZoneServer_RE_MCP/` (`http://127.0.0.1:13338/mcp` — `ZoneServer_Regular_1_0_x64`)
- **Build, Compile, Asset Execution & QA Runner — Antigravity Track 7 (`7. [Synaptix] - Godot Client`):** Runs `cargo build`/`test`, `godot --headless` checks/exports, asset pipeline batches, and integration verification; fixes compile/CI blockers or runs `/swarm` only when requested by the owner.

## Planned Layout

```text
SynaptixClient/
├── docs/                  # Architecture ADRs, protocol notes, kickoff prompts
├── gdext/                 # Rust GDExtension workspace (net/crypto/edf/licensing)
├── godot/                 # Godot 4.8 project (project.godot, scenes, scripts, shaders, ui)
├── tools/                 # Offline batch converters (.bsp/.msh/.ani/.dds/.spr -> .glb/WebP)
└── converted_assets/      # Gitignored locally converted RF 4.15 assets
```

## Non-Negotiable Guardrails

- **Single-Door Deploy Law:** Never write or copy files directly into `RFO_AoP_415/Client/` or `RFO_AoP_415/Server/`. Stage shipped client artifacts into `SynaptixGuard/{content,prebuilt,release}/` and deploy exclusively via `SynaptixGuard/deploy.bat`.
- **Zero Secrets:** Never commit `.env`, `*.key`, credentials, or private signing keys.
- **Read-Only Upstream Sources:** Treat `RFO_AoP_415/`, `Materials/`, `.aether/Specs/`, and `Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/` as strictly read-only.

## Kickoff Prompts

- Gemini Desktop App (Primary Author): [docs/PROMPT_GEMINI_GODOT_CLIENT.md](./docs/PROMPT_GEMINI_GODOT_CLIENT.md)
- Antigravity Track 7 (Build & QA Runner): [docs/PROMPT_ANTIGRAVITY_TRACK7_BUILD.md](./docs/PROMPT_ANTIGRAVITY_TRACK7_BUILD.md)
