---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Template: ADR / Contract Change

```markdown
# ADR-XXXX: <Short Decision Title>

- **Date:** `YYYY-MM-DD`
- **Status:** `PROPOSED | ACCEPTED | SUPERSEDED`
- **Owner:** `<track>`
- **Affected Tracks:** `<list>`
- **Affected Contract Leaf:** `contracts/<path>.md`

## Context
<Concrete problem or breaking-change trigger.>

## Decision
<Exact wire layout, struct size, endpoint, or invariant. Include `static_assert` size or schema if applicable.>

## Consequences & Migration Order
1. Producer update: `<track / files>`
2. Consumer update(s): `<track / files>`
3. Rollback / backward compatibility: `<plan>`
```
