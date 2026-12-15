---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Template: Dev Task Brief

```markdown
# Task Brief — <Dev Track>: <Short Imperative Title>

## Context & Objective
- <1–3 crisp bullets explaining what to achieve and why.>

## Read First (Load Only)
- `.agents/skills/synaptix/SKILL.md`
- `<exact contract/domain leaf paths>`
- `<exact source files if already known>`

## Ownership & Scope
- **Allowed writes:** `<explicit owned paths>`
- **Forbidden:** Do not edit files outside owned paths, `.agents/skills/synaptix/`, `RFO_AoP_415/Client/DataTable/*`, or other tracks' trees. Do not start/stop live servers without owner approval.

## Acceptance Criteria
1. <Concrete, testable condition.>
2. <Contract alignment / zero regression requirement.>

## Required Verification (PowerShell 5.1, `python -B`)
- `<exact build/test commands>`

## Mandatory Footer — SKILL DELTA
End your completion report with a `SKILL DELTA` section listing any changed contract, path,
command, invariant, pitfall, or resolved `[TBD]` (with file path/symbol evidence), or `NONE`.
```
