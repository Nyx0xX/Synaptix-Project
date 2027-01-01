---
name: synaptix
description: >-
  Master architecture, governance, cross-team contracts, and progressive-disclosure
  domain router for the Synaptix Project (RF Online AoP 4.15 ecosystem: SynaptixGuard,
  SynaptixAuthServer, SynaptixLauncher, SynaptixWebsite, SynaptixStudio,
  SynaptixLicense, SynaptixClient (Godot 4.8), SynaptixZoneServer (Rust), and the frozen Client Rebuild bridge). Use for cross-team coordination,
  contract checks, workspace policies, dev task briefs, or locating any subsystem's
  rules and build commands. Don't use for deep C++20/D3D11 Client Rebuild
  implementation or visual parity (use synaptix-client-rebuild instead).
---

# Synaptix Project — Master Skill Router

> **LOAD ONLY RULE:** Read **only** the exact `INDEX.md` path and atomic leaf file(s)
> required for the current task. Never bulk-read sibling domains, contracts, or playbooks.

## Core Invariants (Always Hold)

- **Workspace root:** `D:\Coding Zone\Synaptix_Project` (private Git repo `main`).
- **Source of truth:** Live code, scripts, shipped assets (`RFO_AoP_415/Client`), and IDA decompiles override all docs.
- **Project brain (all tracks):** Read [governance/decision-model.md](./governance/decision-model.md) (source order, risk classes, certainty, unknown cases), [governance/decision-authority.md](./governance/decision-authority.md) (who decides what), and search [state/decisions.md](./state/decisions.md) before asking the owner.
- **Language:** Reply to the owner (Nyx) in Bahasa Indonesia (English identifiers). Write all skills, docs, code, comments, commits, and dev briefs in International Game-Development English.
- **Shell & Python:** Windows PowerShell 5.1 (no `&&` or `||`; use `;` and check `$LASTEXITCODE`). Invoke Python as `python -B`.
- **Protected boundaries:** Never overwrite `RFO_AoP_415/Client/DataTable/*`, never edit `.agents/skills/synaptix-client-rebuild/` without explicit owner approval, never start/stop live game servers without approval, and never expose or commit secrets.
- **Git identity:** Sole author/committer `Nyx0xX <nyx0xx.ops@gmail.com>`. Never add co-author trailers.
- **Skill deltas:** Every dispatched dev task must end with a `SKILL DELTA` section (`NONE` if unchanged). Only Synaptix Master merges updates into this skill unless explicitly delegated.
- **Client Rebuild:** Canonical skill lives at [synaptix-client-rebuild](../synaptix-client-rebuild/SKILL.md). Link it; never duplicate it here.

## Top-Level Route Table

| Path | Open when you need... | Approx. |
|---|---|---|
| [governance/INDEX.md](./governance/INDEX.md) | Language, Git identity, ownership, `.gitignore`/secrets, source-of-truth, deploy guardrails, Drive links, audit workflow, or UI craft/brand themes | ~15 lines |
| [maintenance/INDEX.md](./maintenance/INDEX.md) | Leaf metadata schema, line budgets, `SKILL DELTA` rules, staleness detection, or Master merge loop | ~12 lines |
| [contracts/INDEX.md](./contracts/INDEX.md) | Cross-team interfaces: Licensing v1, Guard/Rebuild, Guard/Launcher, Auth/Launcher, Auth/Website, Studio EDF, ports, icons | ~14 lines |
| [domains/INDEX.md](./domains/INDEX.md) | Subsystem maps, build/test commands, invariants, and NO-GOs for one of the 8 dev tracks (+ 4 Aether chats) | ~15 lines |
| [playbooks/INDEX.md](./playbooks/INDEX.md) | Step-by-step Master procedures: dispatching tasks, milestones, audits, rollback, or fresh Master handover | ~12 lines |
| [templates/INDEX.md](./templates/INDEX.md) | Copy-paste templates for dev briefs, completion handoffs, skill reviews, or ADRs | ~11 lines |
| [state/INDEX.md](./state/INDEX.md) | Volatile live snapshot, open cross-team contract issues, pending skill deltas, and changelog | ~11 lines |

## Utility Scripts (Read-Only, Run with `python -B`, `--help` Supported)

| Script | Purpose |
|---|---|
| [scripts/verify_skill.py](./scripts/verify_skill.py) | Validate frontmatter, line budgets, links, `INDEX.md` coverage, orphans, headings, scripts, and optional `--check-staleness` |
| [scripts/probe_workspace_state.py](./scripts/probe_workspace_state.py) | Print live `git HEAD`, dirty count, submodules, deployed `RFO_AoP_415` hashes, and optional vendor-sync / rebuild-probe status |

```powershell
python -B .agents\skills\synaptix\scripts\verify_skill.py --check-staleness
python -B .agents\skills\synaptix\scripts\probe_workspace_state.py
```
