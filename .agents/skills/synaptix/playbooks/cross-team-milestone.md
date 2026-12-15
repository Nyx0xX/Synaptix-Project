---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Cross-Team Milestone

1. **Freeze the contract first:** Before any parallel implementation, open or draft the contract leaf under `contracts/` (use [../templates/adr-contract-change.md](../templates/adr-contract-change.md) for breaking wire/ABI/disk changes).
2. **Confirm with owner:** Get Nyx's sign-off if the milestone changes wire formats, `.gitignore`, `DataTable/*`, or runtime dependencies.
3. **Sequence by dependency:**
   - Producer track implements contract + tests first (e.g. `SynaptixGuard/src/shared/` or `auth-api`).
   - Record producer's `SKILL DELTA` and commit SHA.
   - Consumer tracks update against the frozen contract (can run in parallel once disjoint).
4. **Integrate in order:** Run each track's build/test gate before packaging (`New-LauncherPackage.ps1` → `New-ReleasePackage.ps1` → `Deploy-Release.ps1` dry-run).
5. **Close the loop:** Record cross-track check results in `state/open-contracts.md`, refresh `state/current-snapshot.md` via `probe_workspace_state.py`, and run `verify_skill.py --check-staleness`.
