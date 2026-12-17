---
trigger: glob
description: "Aether HolyBook research vault (.aether/Specs/) routing, hard-skip list, and handoff guardrails."
globs: ".aether/**"
---

# Aether HolyBook Research Vault Rules

- **Bridge router (load only needed leaves):** `.agents/skills/synaptix/domains/aether-holybook/INDEX.md` (`vault-map.md` + `handoff-and-workflow.md`).
- **Tier 3 boundary:** `.aether/` is local-only (gitignored) R&D & HolyBook storage (`~4.95 GB`). Live code and IDA decompiles (Tier 1) always override HolyBook claims.
- **Write & collision boundary:** Each `.Aether [HolyBook]` chat (`Engine`, `World & Map`, `Assets`, `UI Dev`) owns its `.aether/Specs/<Domain>/` HolyBook **and** executes end-to-end delivery in its specialty (e.g. DX11/4K/120FPS, in-game UI `Recreate*`, new skins/mounts/weapons, new maps). When editing shared code under `SynaptixGuard/`, coordinate via Master so Track 1 is never editing the same files concurrently, follow `SynaptixGuard` build/test rules, and emit a `SKILL DELTA`.
- **Hard skip list:** Never recursively walk `.aether/`, never open binary dumps (`evidence/`, `*.etl`, `*.blend*`, `*.dds`, `*.msh`, `*.bsp`, `*.r3t`, `Visual Reference/`), and never blindly execute scripts under `.aether/Specs/*/tools/`.
