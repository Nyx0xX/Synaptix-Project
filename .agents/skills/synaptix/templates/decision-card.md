---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths: []
---

# Decision Card Template (Hard Cases Only)

> **When to use:** Fill this card **only** when a decision **reaches another track**, **cannot be undone**, or **fits no rule**. Do **not** use a form for small, reversible work inside your own folder.

```text
Problem:        <what the player or owner sees or loses, in one sentence>
Known:          <facts, each tagged: claim / confirmed / tested / live>
Options:        <2 or 3 options, always including "do nothing">
Choice and why: <1 or 2 sentences naming the exact rule/priority used>
If wrong:       <what is lost, and the exact rollback/undo path>
Proof:          <the test or visual/live check that would prove this wrong>
Yes from:       <nobody / <track name> / owner>
```

## Quick Rules

- Search [../state/decisions.md](../state/decisions.md) before filling `Yes from: owner`.
- If `If wrong` hits an **Irreversible** boundary (backups, remasters, live DB, secrets), stop and escalate to the owner.
- Use certainty words honestly per [../governance/decision-model.md](../governance/decision-model.md) (§6); always name what was **not** tested.
