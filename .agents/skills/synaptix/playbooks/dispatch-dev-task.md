---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Dispatching a Dev Task

1. **Identify owner track:** Check [../governance/ownership-matrix.md](../governance/ownership-matrix.md). Never split a single file across two dev chats.
2. **Load minimal context:** Open only the target domain leaf(s) and any touched contract leaf(s) under `contracts/`.
3. **Check open drift/state:** Scan [../state/open-contracts.md](../state/open-contracts.md) and [../state/current-snapshot.md](../state/current-snapshot.md) if relevant.
4. **Draft brief in International Game-Development English** using [../templates/dev-task-brief.md](../templates/dev-task-brief.md):
   - Objective and explicit acceptance criteria.
   - Allowed write paths and forbidden paths (include read-only boundaries).
   - Exact verification commands (PowerShell 5.1, `python -B`).
   - Exact skill leaves the dev should inspect — explicitly name candidate `contracts/*` leaves on dual-root or cross-team tasks so devs check both `domains/` and `contracts/` in their `SKILL DELTA`.
   - Mandatory 3-line `SKILL DELTA` footer from [../maintenance/skill-delta-protocol.md](../maintenance/skill-delta-protocol.md).
5. **Present to owner (in Bahasa Indonesia):** Give a 1–2 sentence rationale plus the self-contained English brief in a single code block for copy-paste.
6. **Upon return:** Review the report, process `SKILL DELTA` via [../maintenance/single-writer-merge-loop.md](../maintenance/single-writer-merge-loop.md), and update `state/` if needed.
