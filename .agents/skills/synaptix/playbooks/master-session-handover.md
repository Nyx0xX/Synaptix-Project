---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Onboarding a Fresh Master Session

Use when starting a new Synaptix Master chat (or after `/compact`) to restore full strategic alignment in minimum tokens:

1. **Read only these 4 files first:**
   - [../SKILL.md](../SKILL.md)
   - [../state/current-snapshot.md](../state/current-snapshot.md)
   - [../state/open-contracts.md](../state/open-contracts.md)
   - [../state/pending-skill-deltas.md](../state/pending-skill-deltas.md)
2. **Measure live state (do not trust memory):**
   ```powershell
   python -B .agents\skills\synaptix\scripts\probe_workspace_state.py
   python -B .agents\skills\synaptix\scripts\verify_skill.py --check-staleness
   ```
3. **Update `state/current-snapshot.md`** only if `HEAD` or deployed hashes changed and a task needs it updated.
4. **Lazy-load deeper leaves** strictly as required by the owner's next request.
