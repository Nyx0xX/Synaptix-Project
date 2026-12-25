---
owner: client-rebuild
status: verified
last_verified_commit: e41730b
last_verified_date: 2026-12-19
source_paths:
  - .agents/skills/synaptix-client-rebuild/SKILL.md
---

# Client Rebuild — Bridge to Canonical Skill (`FROZEN / READ-ONLY REFERENCE`)

> **Status (`2026-12-19`, Owner Decision):** Active next-gen client rebuild moved to **Track 7 — Godot 4.8 Client (`SynaptixClient/` / `ReforgedFaithOnline.exe`)** — see [../godot-client/INDEX.md](../godot-client/INDEX.md). Track 5 (`03. Rebuild/`) is **FROZEN as a read-only reference** for AoP 4.15 wire framing, `DefaultSet.tmp`, file formats, and the 126-window catalog.

Track 5 owns the clean-room 64-bit C++20 Direct3D 11 rebuild of `RF_Online_415.bin` (`SynaptixClient.exe` / drop-in target `RFO_AoP_415/Client/Reforged Faith Online.bin`).

## Canonical Skill (Authoritative — Read This Instead)

- **[.agents/skills/synaptix-client-rebuild/SKILL.md](../../../synaptix-client-rebuild/SKILL.md)**
- **Cross-team interfaces (read here when touching Tracks 1–4):** [./cross-team-interfaces.md](./cross-team-interfaces.md)
- **Governance rule:** Synaptix Master **must not** edit `.agents/skills/synaptix-client-rebuild/` without explicit owner approval, and this bridge intentionally stores **zero** duplicated rules, module matrices, IDA citations, or area references.

## First-Minute Live Probes (Owned by Track 5)

```powershell
Set-Location ".agents\skills\synaptix-client-rebuild"
python -B scripts\rebuild_gap_probe.py
python -B scripts\verify_skill_refs.py --quiet
```

## Pointer-Only Drift Flagged for Track 5 (Cleanup Later)

- `.agents/skills/synaptix-client-rebuild/references/00-architecture-and-governance.md:150` still states the workspace root is not a Git repo (`.git` is active, though `/Synaptix_Client_Server_Rebuild_AoP_4.15/` is gitignored), and `:28` still lists retired `Server/Synaptix-AccountServerSD/src` & `Server/Synaptix-LoginServerSD/src`.
- `.agents/skills/synaptix-client-rebuild/scripts/__pycache__/synaptix_paths.cpython-312.pyc` exists on disk (left untouched by Master).
