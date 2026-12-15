---
owner: synaptix-master
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths: []
---

# Playbook: Incident and Rollback

1. **Freeze further deploys:** Do not push or `-Apply` additional builds while triaging.
2. **Capture evidence first (read-only):**
   - Run `python -B .agents\skills\synaptix\scripts\probe_workspace_state.py` to snapshot current `HEAD` and deployed SHA-256 hashes.
   - Note relevant logs (e.g. `RFO_AoP_415/Client/Synaptix_WarProfile.log`, `error_message.txt`, `crashdumps/`, `SynaptixAuthServer/logs/`).
3. **Request owner approval before touching live runtime:** Get explicit go-ahead before stopping `ZoneServer_Regular_1_0_x64.exe` / `RF_Online.bin` or restoring backup binaries.
4. **Restore last-known-good artifact:** Dispatch rollback instructions to the owning dev (never overwrite `DataTable/*` blindly; restore only the offending binary/config from its timestamped backup and confirm SHA-256).
5. **Post-mortem & NO-GO capture:** Once stable, dispatch root-cause investigation and record the failure mode as a permanent NO-GO leaf via `SKILL DELTA`.
