---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .agents/skills/synaptix/scripts/verify_skill.py
---

# Drift and Staleness Detection

## Live-Code Precedence Rule

If a dev discovers that any skill leaf contradicts live code or shipped assets:

1. **Follow live code** as ground truth (never break code to match stale prose).
2. **Do not silently ignore the mismatch.** Record a `SKILL DRIFT` item with exact file/symbol evidence in the task report.
3. Synaptix Master updates the leaf (or flags it `status: stale`) during the merge loop.

## Automated Staleness Check

```powershell
python -B .agents\skills\synaptix\scripts\verify_skill.py --check-staleness
```

How it works:

- Reads `last_verified_commit` and `source_paths` from every leaf's frontmatter.
- Runs `git diff --name-only <last_verified_commit>..HEAD -- <source_paths>` and checks uncommitted changes via `git status --porcelain`.
- Flags any leaf whose tracked backing files changed since its last verification.
- Note: `source_paths` inside gitignored trees (e.g. `Synaptix_Client_Server_Rebuild_AoP_4.15/`) are checked for existence only; staleness there is tracked manually via Client Rebuild `SKILL DELTA` reports.
