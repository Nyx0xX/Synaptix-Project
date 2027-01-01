---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths: []
---

# Single-Writer Merge Loop

## Ownership Rule

- **Synaptix Master** is the sole writer of `.agents/skills/synaptix/`.
- Dev chats **propose** deltas in their completion reports. A dev edits `.agents/skills/synaptix/` directly **only** if Master explicitly delegates an isolated leaf.
- Never edit `.agents/skills/synaptix-client-rebuild/` from Master without explicit owner approval; send a `SKILL DELTA` brief to Track 5 instead.

## Merge & Promotion Sequence

1. Collect the dev's `SKILL DELTA` (or `SKILL DRIFT`) from the handoff report.
2. Spot-check cited `source_paths` or command outputs for any cross-team contract change.
3. Apply minimal edits to the target leaf(s). Split if approaching 120 lines; update `INDEX.md` (including `Approx.` line counts) if adding, removing, or resizing files.
4. **Status promotion rule:**
   - Single-track leaf: promote `draft-needs-dev-review` → `verified` once the owning dev confirms all facts and `0` `[TBD]` remain.
   - Cross-team contract leaf: promote to `verified` only after **every** participating track has confirmed its side (otherwise keep `draft-needs-dev-review` while updating verified sections).
   - Always bump `last_verified_commit` (current `HEAD`), `last_verified_date`, and `source_paths`.
5. Update [../state/pending-skill-deltas.md](../state/pending-skill-deltas.md), [../state/open-contracts.md](../state/open-contracts.md), and append one concise entry to [../state/changelog.md](../state/changelog.md).
6. **Brain learning rule (corrections & live failures):** Merge `CORRECTION` deltas into [../governance/decision-model.md](../governance/decision-model.md), [../governance/decision-authority.md](../governance/decision-authority.md), or [../state/decisions.md](../state/decisions.md) — **never** only into `state/changelog.md`. First sharpen an existing rule; add a new rule only with a real case behind it (mark `[1-case]` until a second case confirms it); remove any rule that no longer changes decisions.
7. Run `python -B .agents\skills\synaptix\scripts\verify_skill.py --check-staleness --strict` (and re-run [./decision-cases.md](./decision-cases.md) after large governance changes).
