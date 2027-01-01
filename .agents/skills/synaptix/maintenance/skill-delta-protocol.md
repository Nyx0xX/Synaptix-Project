---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths: []
---

# Mandatory `SKILL DELTA` Protocol

Every task brief dispatched by Synaptix Master to a dev chat **must** append this exact 3-line footer:

```text
## Mandatory Footer — SKILL DELTA
End your completion report with a `SKILL DELTA` section listing any changed contract, path,
command, invariant, pitfall, or resolved `[TBD]` (with `file:line`, symbol, or command evidence), or `NONE`.
```

## Valid `SKILL DELTA` Entries

- `NONE` — no behavior, path, command, contract, or invariant documented in `.agents/skills/synaptix/` changed.
- `UPDATE <leaf-path>` — (code-changing tasks) old claim, new verified claim, and `file:line` / symbol / command evidence.
- `ADD <proposed-leaf-path>` — (code-changing tasks) new subsystem, contract, or NO-GO discovered during work.
- `REMOVE <leaf-path>` — (code-changing tasks) retired feature, file, or workaround.
- `SKILL DRIFT <leaf-path>` — (read-only audits or pre-existing mismatch) existing leaf contradicted live code prior to this task.
- `CORRECTION <target-leaf>` — (owner correction or failed live test) report **what happened**, **which rule was missing or wrong**, and **the new rule in one sentence**. Single-case rules carry `[1-case]` until a second independent case confirms them.
- **Evidence hygiene:** Never include secrets, license tokens, plaintext unlock strings, or machine HWIDs in `SKILL DELTA` evidence.

## Boundary With Repo-Local Docs

- Skill leaves store **compact routing, invariants, build commands, NO-GOs, and cross-team contracts** (`<= 150` lines).
- Deep product manuals (e.g. `SynaptixWebsite/.../documentation/*.md`, `SynaptixGuard/docs/*`, `SynaptixAuthServer/docs/*`) remain in their product repo; skill leaves **link** to them instead of duplicating them. If a task updates a repo-local doc and changes an invariant/contract, emit a `SKILL DELTA` so both stay aligned.

## What Does NOT Belong in a `SKILL DELTA`

- Internal refactors leaving paths, commands, contracts, and invariants unchanged.
- Volatile per-run numbers better placed in `state/current-snapshot.md` or read via `probe_workspace_state.py`.
