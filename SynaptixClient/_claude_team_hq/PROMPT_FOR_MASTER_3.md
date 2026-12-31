# Request to Synaptix Master: skill, converter, Track 8, commit 3

From [T7-0] Client Lead, 1 January 2027, on the owner's request. Four parts. **A, B, and C can start now. D waits for the owner.** All paths are under the repository root.

## A. Godot client skill (now)
The skill still describes 25 December: 13 packages, no server connection, old roles. The owner wants it to be more than a list of facts: a way of thinking that leads to a decision in any case. That is the new `decision-model.md`; the other files are its reference.

Copy from `SynaptixClient/_claude_team_hq/skill_godot_client/`:

| File | To |
|---|---|
| `INDEX.md`, `architecture-and-workflow.md`, `build-and-guardrails.md`, `live-drops-and-rollback.md` | `.agents/skills/synaptix/domains/godot-client/` (replace) |
| `decision-model.md`, `server-connection.md`, `converter-and-protected-assets.md`, `release-build.md` | the same folder (new) |
| `godot-client-owner-playbook.md` | `.agents/skills/synaptix/playbooks/` (replace) |
| `synaptix-godot-client.md` | `.agents/rules/` (replace) |

They were built on the versions on disk today. If yours changed since, merge instead of replacing. Also:
1. Update `governance/ownership-matrix.md` row 7 (roles as in `architecture-and-workflow.md`), the line counts in `playbooks/INDEX.md` and `domains/INDEX.md`, and `state/changelog.md`.
2. The new roles name a **main client dev** (reviews `tools/`, runs conversions). Please enter who that is; the old text gave builds and conversions to Antigravity Track 7.
3. Consider a link to `decision-model.md` from `SKILL.md`: sections 2 to 8 fit other tracks too. Your decision with the owner.
4. Run `verify_skill.py --check-staleness --strict`. We could not run it on the final place, because `.agents/` is yours; line limits and source paths were checked.

## B. Converter changes (now, to the main client dev)
Please pass on `SynaptixClient/_claude_team_hq/PROMPT_FOR_MAIN_DEV_CONVERTER.md`: a guard for the remastered Crag Mine files, the player death animation, 72,846 item names, and an updated menu test. The owner's rule: that dev reviews first, then applies the patches in the given order (guard first) and converts **only the files listed there**, never over the remaster. The questions at its end need answers.

## C. `%matchless` (now, to Track 8)
Please pass on `SynaptixClient/_claude_core_drop/wave1c/REQUEST_TRACK8_matchless.md`. The command exists in the native server, not in ours. Check the native behaviour first.

## D. Third client commit (HOLD until the owner says that live test round 3 passed)
Saves numbers 33 to 38 of `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`. In one commit, by name, not with `git add .`:
- `SynaptixClient/gdext/crates/` (4 changed files, new `synaptix-protocol/tests/wave1c_widths.rs`)
- `SynaptixClient/godot/scripts/` and `SynaptixClient/godot/shaders/` (23 changed, 14 new files, and their `.uid` files if Godot has made them by then)
- `SynaptixClient/godot/data/skill_force.json`
- `SynaptixClient/tools/build_skill_force_data.py`, only after the main client dev has seen it
- `SynaptixClient/_claude_team_hq/` and `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`

Leave out `godot/assets/`, all other folders whose names begin with `_`, and the open changes of other tracks. The skill files of part A go into your own commit.

Before the push:
1. `cargo test` in `SynaptixClient/gdext` (50 passed on 1 January) and in `SynaptixZoneServer/bins/zs-bot`, which compiles the same crate and was **not** rebuilt with these changes.
2. The commit touches `gdext/crates/synaptix-protocol/**`, so the push **deploys and restarts `synaptix-zoned` on the live server**. Ask the owner for the moment.
3. No `checkout`, `restore`, `stash`, or `clean` on `SynaptixClient/`: changed line endings break the installers' hash checks.

Suggested message: `feat(client): combat, death, loot, gates and UI for the live server (wave 2)`

## Please answer
- A: merged, with the result of `verify_skill.py`, and who the main client dev is.
- B and C: passed on, to whom.
- D: noted as on hold.
