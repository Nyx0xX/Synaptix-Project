---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Audit and Patch Cycle

1. **Scope & archive:** Store read-only audit reports under `Docs/Audit_YYYY-MM-DD/` (gitignored). Do not copy plaintext secrets into audit docs or skills.
2. **Triage by severity & owner:** Group findings as `CRITICAL → HIGH → MEDIUM → LOW`, mapped to the 5 tracks plus cross-stack contracts.
3. **Dispatch cleanly:** Send one focused brief per track referencing exact audit finding IDs, files, and required regression tests.
4. **Verify resolution:** Accept `RESOLVED` only when the dev provides post-edit command/test output and commit SHA (or exact diff summary if uncommitted). Mark `PARTIAL` or `DEFERRED` with explicit remaining risk and action owner.
5. **Propagate knowledge:** Merge any resulting invariant or contract updates into `.agents/skills/synaptix/` via the single-writer merge loop, and update [../governance/audit-and-drift-workflow.md](../governance/audit-and-drift-workflow.md).
