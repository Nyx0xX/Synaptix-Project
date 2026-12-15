---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Template: Skill Review Feedback

```markdown
## Skill Review — <Dev Track>
- **Reviewed Commit / Date:** `<sha>` / `YYYY-MM-DD`
- **Leaves Reviewed:** `<list>`

### 1. Factual Accuracy & Drift
- `<leaf-path>` — `<wrong/stale claim>` -> `<verified fact>` (`<file:line or command>`) [or `NONE`]

### 2. Missing Invariants, Gotchas & NO-GOs
- `<rule>` (`<evidence>`) [or `NONE`]

### 3. Cross-Team Contract Gaps
- `<boundary / contract leaf>` — `<gap>` (`<evidence>`) [or `NONE`]

### 4. Granularity & Token Efficiency
- `<leaf-path>` — `SPLIT | TRIM | OK` (`<reason>`)

### 5. Proposed Subfolders, Scripts or Checks
- `<proposal>` [or `NONE`]

### 6. Resolved `[TBD]` Placeholders
- `<leaf-path>` — `<TBD topic>` -> `<verified answer>` (`<file:line or command>`)

### 7. `SKILL DELTA` Workflow Confirmation
- `ACCEPTED | ACCEPTED WITH FRICTION` — `<notes>`
```
