---
trigger: glob
description: "SynaptixClient (Track 7) Godot 4.8 + Rust gdext client: team roles, converter path, build and deploy rules."
globs: "SynaptixClient/**"
---

# Track 7 — Synaptix Godot Client (`ReforgedFaithOnline.exe`) Rules

- **Decide first:** Read `.agents/skills/synaptix/governance/decision-model.md` (and client specifics in `domains/godot-client/decision-model.md`) before any task in this folder.
- **Skill (load only needed leaves):** `.agents/skills/synaptix/domains/godot-client/INDEX.md` and `.agents/skills/synaptix/contracts/guard-launcher/launch-and-injection.md`.
- **Legacy 4.15 reference (read-only):** Use `.agents/skills/synaptix-client-rebuild/` only as a read-only lookup for RF 4.15 binary asset formats (`.bsp/.r3m/.msh/.bn/.ani/.spr/.eff`, `.edf`), wire opcodes, and `RF_Online_415.bin.c` IDA references; never edit it without owner approval.
- **UI/UX tasks:** Read `.agents/skills/synaptix/governance/ui-craft/INDEX.md` (`core-craft-and-anti-slop.md`, `brand-emblems.md`, `themes/v1-ether-of-heaven.md`, and `themes/v2-cauldron-of-ash.md`).
- **Roles:** Claude sessions [T7-0]..[T7-5] author client code in `_claude_*_drop/` packages; the main client dev (`Antigravity Track 7`) reviews and applies changes to `tools/` and runs conversions; only Synaptix Master commits, pushes, and edits `.agents/`.
- **Protected assets:** Never overwrite `godot/assets/generated/maps/resources.glb`, `resources_environment.json`, or a file listed in `_claude_release_drop/converter_handover/protected_generated.json`. Read `converter-and-protected-assets.md` before any conversion.
- **Live server:** A push that touches `gdext/crates/synaptix-protocol/**` deploys and restarts `synaptix-zoned`. Ask the owner for the moment.
- **Single-Door Deploy & Git hygiene:** Never write directly into `RFO_AoP_415/Client/` (stage into `SynaptixGuard/{content,prebuilt,release}/` and deploy exclusively via `SynaptixGuard/deploy.bat`). Never commit `.godot/`, `target/`, `converted_assets/`, `*.pck`, or `*.exe`.
- **Cache hygiene:** After verified builds/milestones, proactively clean unused Rust `gdext/target/`, `__pycache__/`, and stale temp files inside `SynaptixClient/`; **never** delete `godot/assets/`, `_backups*`, `_claude_*_drop/`, or files listed in `protected_generated.json`.
