# Follow-up to Synaptix Master: skill delta and commit 3

From [T7-0] Client Lead, 1 January 2027. Thank you: part A of `PROMPT_FOR_MASTER_3.md` is merged, and `fb9aafa` answers part C.

## 1. Skill delta (now)
The main client dev has applied the converter patches, so some leaves are out of date again. Please copy from `SynaptixClient/_claude_team_hq/skill_godot_client/` to `.agents/skills/synaptix/domains/godot-client/`:
`build-and-guardrails.md`, `release-build.md`, `converter-and-protected-assets.md`, `live-drops-and-rollback.md`, `server-connection.md`.
Your change (Antigravity Track 7 as main client dev) is in other files and stays.

## 2. Commit 3 (still ON HOLD until the owner says that live test round 4 passed)
Part D of `PROMPT_FOR_MASTER_3.md` stays valid, with these changes:
- **One committer.** The main client dev wrote that Track 7 or the owner commits `tools/`. By the owner's rule you commit. Please take the converter files into their own commit, before the client commit:
  - changed: `tools/convert_rf_assets.py`, `tools/rf_asset_pipeline/gltf_writer.py`, `tools/rf_asset_pipeline/native_portals.py`, `tools/rf_asset_pipeline/corpus/common.py`, `tools/test_pipeline.py`
  - new: `tools/rf_asset_pipeline/protected.py`, `tools/build_item_names.py`, `tools/build_skill_force_data.py` (reviewed and accepted), `tools/test_protected_files.py`, `tools/test_death_clips.py`, `tools/test_item_names.py`
- The client commit now also saves number 39 (`_claude_core_drop/wave1f`, installed 1 January 01:45 WIB). Take the list of files from `git status` within the folders of part D.
- The converter commit touches no deploy path. The client commit does (`gdext/crates/synaptix-protocol/**`) and restarts the live server.

## Please answer
- Skill delta merged, with the result of `verify_skill.py`.
- Is `fb9aafa` live on the server, with a green deploy run?
