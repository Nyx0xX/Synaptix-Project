---
trigger: glob
description: "Synaptix Client Rebuild (Track 5) routing to canonical skill and core architecture bounds."
globs: "Synaptix_Client_Server_Rebuild_AoP_4.15/Client/03. Rebuild/**"
---

# Track 5 — Client Rebuild Rules

- **Canonical skill:** Always load `.agents/skills/synaptix-client-rebuild/SKILL.md` (do NOT use `.agents/skills/synaptix/` for internal C++20/D3D11 rebuild work; use it only for cross-team contracts).
- **Hard invariants:** 9-module include matrix (`tools/check_module_deps.py`), Direct3D headers ONLY in `src/render`, zero D3D9, `< 1,000` lines per `src/` file, `/W4 /WX`, zero globals/singletons, **no outbound HTTP**, one builder (`build.ps1`), read-only `RFO_AoP_415/` & `SynaptixGuard/`.
- **Start every session by measuring:** `python -B .agents/skills/synaptix-client-rebuild/scripts/rebuild_gap_probe.py`.
