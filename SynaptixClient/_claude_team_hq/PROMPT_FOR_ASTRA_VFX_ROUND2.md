# Second review: effect converter, round two

Your first review (`_astra_vfx_convert_review\REVIEW.md`) gave patch 01 CHANGE and patch 02 CHANGE with a P0.
The revision is ready. Please review it **read-only**; write only in a folder of your own.

**Read first:** `_claude_vfx_convert_drop\round2\REPORT.md` (findings table, results, risks). Then `patches\00`, `01`,
`02`, `src\`, `verify2.py`, `tests_0*.py`, `install.ps1`. Staging: `staging_a\`, `staging_b\` (round one stays in
`..\staging\` for comparison).

**Please try to break these, do not take them from the report:**
1. The material rule against the native source (REPORT §2), including the thunk `sub_8F37E0` → `sub_8F2930`, the
   `.mst` reading, and material numbers. Is anything that changes the picture outside the model identity?
2. "0 wrong slots": `verify2.py` shares the binary readers and the `.EFF`, INI and script parsers. Check what that
   can hide, with your own method on a sample of your choice, and 1562 / 1552.
3. The 34 unresolved items, mainly the `%-%` material names: is there a native path that opens them?
4. Visual check in an isolated project, one Godot session (only if you hold `_claude_team_hq\godot.lock`; say so):
   the new `item_8`, `character_3`, `buster`, `booster` and `elf_knife` models, a sample of the 480 `Chef\` models,
   and material `type 0` drawn as additive (risk 4).
5. Failure paths by running them: cut GLB, deleted GLB, corrupt R3M, a filtered run, a staging path inside the live one.

Give a verdict per patch (ACCEPT, CHANGE, REJECT) with P0/P1 findings and evidence. No live install, no commit.
