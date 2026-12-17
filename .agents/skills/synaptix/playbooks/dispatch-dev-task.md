---
owner: synaptix-master
status: verified
last_verified_commit: af4ae26
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Dispatching a Dev Task

1. **Identify owner track / specialist:** Check [../governance/ownership-matrix.md](../governance/ownership-matrix.md) (and [../domains/aether-holybook/handoff-and-workflow.md](../domains/aether-holybook/handoff-and-workflow.md) for specialist maps, skins/mounts/weapons, DX11/4K/120FPS engine, or in-game UI tasks). Never split a single file across two active dev chats.
2. **Load minimal context:** Open only the target domain leaf(s) and any touched contract leaf(s) under `contracts/`.
3. **Check open drift/state:** Scan [../state/open-contracts.md](../state/open-contracts.md) and [../state/current-snapshot.md](../state/current-snapshot.md) if relevant.
4. **Draft brief in International Game-Development English** using [../templates/dev-task-brief.md](../templates/dev-task-brief.md):
   - Objective and explicit acceptance criteria.
   - Allowed write paths and forbidden paths (include read-only boundaries).
   - Exact verification commands (PowerShell 5.1, `python -B`).
   - Exact skill leaves the dev should inspect — explicitly name candidate `contracts/*` leaves on dual-root or cross-team tasks so devs check both `domains/` and `contracts/` in their `SKILL DELTA`.
   - Mandatory 3-line `SKILL DELTA` footer from [../maintenance/skill-delta-protocol.md](../maintenance/skill-delta-protocol.md).
   - **Owner `/swarm` model policy:** Unlimited swarm sizing when justified; Coordinator on `gemini-4-neon-xhigh` / `gemini-4-neon-high`; cap subagent workers at `gemini-4-neon-high` for complex tasks only and use `gemini-4-neon-medium` for routine tasks for faster turnaround.
5. **Present to owner (in Bahasa Indonesia):** Give a 1–2 sentence rationale plus the self-contained English brief in a single code block for copy-paste.
6. **Upon return:** Review the report, process `SKILL DELTA` via [../maintenance/single-writer-merge-loop.md](../maintenance/single-writer-merge-loop.md), and update `state/` if needed.
