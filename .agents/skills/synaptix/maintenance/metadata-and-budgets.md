---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - .agents/skills/synaptix/scripts/verify_skill.py
---

# Metadata Schema and Token Budgets

## Leaf Frontmatter (Required on Every Non-Index, Non-Root `.md`)

```yaml
---
owner: synaptix-guard            # synaptix-master | synaptix-guard | auth-launcher | website | studio | client-rebuild | licensing | godot-client | zoneserver-rebuild
status: draft-needs-dev-review   # verified | draft-needs-dev-review | stale
last_verified_commit: 032aa5b    # short or full git SHA at verification time
last_verified_date: 2026-12-16   # YYYY-MM-DD
source_paths:                    # exact repo-relative paths summarized ([] for pure process docs)
  - SynaptixGuard/ARCHITECTURE.md
---
```

- A leaf containing `[TBD` **must not** be marked `status: verified` (enforced by `verify_skill.py`).
- Append `<!-- absent-ok -->` only on a `source_paths` line that intentionally names an absent file.

## Line-Count Budgets (Enforced by `verify_skill.py`)

| File Class | Hard Cap | Target |
|---|---|---|
| `SKILL.md` | `<= 120` lines | `60–90` lines |
| `INDEX.md` | `<= 80` lines | `15–50` lines |
| Leaf `.md` | `<= 150` lines | `25–75` lines |

## Nesting & Router Rules

- Split a leaf into a subdirectory + `INDEX.md` as soon as it mixes two independent topics or nears 120 lines.
- Any folder with `>= 2` direct leaf files or `>= 1` child markdown folder must contain an `INDEX.md`.
- Single-leaf folders are linked directly by their parent `INDEX.md` to avoid wasted 1-row router hops.
- Keep `SKILL.md` frontmatter limited to `name` and `description` for Antigravity catalog compactness.
