# Handoff to Synaptix Master: client work (Track 7), 1 January 2027, 22:30

From [T7-0] Client Lead (Claude). The owner asked for this handoff because the Claude plan is almost used up: 97 % of
the weekly limit, which resets on 5 January 2027 at about 01:00 (WIB). All Claude sessions share it, so any of them can
stop in the middle of a step. The owner is away from the PC and passes this text to you.

**The owner's goal:** the game playable end to end like the original, with our own look. They test when everything is
ready, so please do not ask them to test single parts.

Paths below start at `D:\Coding Zone\Synaptix_Project\SynaptixClient` unless a full path is given.

## 1. Where it stands

- Installed in the client: change numbers 1 to 72. All are in `_claude_LAPORAN_UNTUK_DEV.md` with RunId and undo command.
- **Numbers 43 to 72 are not committed.** The last commit is `353e715`. They exist only in this working tree and in the
  package folders.
- 55 of 298 player actions are proven: 18 on the live server, 37 on the local test server. Two more come with p2h (A).
- Newest install: number 72, p2g (trade data, real money from the server), RunId `20270101_145109`. All 13 file hashes
  are confirmed, and the trade run on the live files passed 63 of 63.

## 2. Before you touch anything

1. Look for running work: `_claude_team_hq\godot.lock\owner.txt`, running Godot, `synaptix-zoned`, `synaptix-authd`.
   Wait until they are finished. Never close them and never remove another session's lock. At 22:25 [T7-5] held the
   lock for a test in a scratch copy.
2. If a lock is clearly left over (no Godot, no test server, owner time more than an hour old), tell the owner and ask.
3. Create `_claude_team_hq\MASTER_TOOK_OVER.md` with date, time and the task letter below. I have asked [T7-3] and
   [T7-4] to install nothing while it exists. Move it to `_claude_team_hq\godot.lock.done\` when you are finished.
4. Check in the report and in the package's `_backups` folder that the package was not installed in the meantime.

## 3. What you can take over, in this order

### A. Package p2h: real skills, forces and buffs (built by [T7-4])

`_claude_core_drop/wave6/p2h/package/`, 11 files with both DLLs, built on p2g. At 22:25 all live files matched its
baseline and all package files matched its manifest. Local server run 17 of 17, reported by [T7-4].

Still open:
- The undo rehearsal is clean, reported by [T7-4]: 11 files, rehearsal RunId `20270101_152905` (a copy, not a live
  install). See `_claude_core_drop/wave6/p2h/STATE.md`.
- I have not reviewed the code. Please do. Main rule: nothing shows a success before the server answers.
  Contract: `CONTRACT_F1_F2.md`, Additions 11 and 12. Report: last section of `_claude_core_drop/wave6/REPORT.md`.

Install only after your review. If you change a file, rehearse again on a copy (`-RepoRoot <copy>`: apply, rollback, all
files identical). Close nothing; Windows locks the DLL while Godot runs, so wait until it is free.

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2h\package\VERIFY_AND_APPLY.ps1 -DryRun
```

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2h\package\VERIFY_AND_APPLY.ps1 -Apply
```

Not covered by its tests: death on the live server, revive casts, a successful class skill, refusals for gauge and delay.

### B. Package wave15: trade window (built by [T7-3])

`_claude_ui_lobby_drop/wave15/`, 5 files, independent of p2h. [T7-3] was still working on it at 22:25, so look first.

Read `wave15/STATE.md` if it is there; [T7-3] was asked to write the newest state into it.

**Do not install it yet.** The only two-player run I found (`world/out_20270101_220654/drive.out`) has 2 failures of 18:
"bags and money on both sides", and the same after both left and came back. Nothing was lost in that run: together both
players have 1500 Dalant and 70 of the stacked item before and after. [T7-3] reported the cause at about 22:30: the test
set the item count and accepted in the same frame, so the fault is in the test, not in the window. The test is changed,
but the rerun was still waiting for Godot. Needed before the install: one run with 0 failures and 0 error lines:

```powershell
& "D:\Apps\Git\usr\bin\bash.exe" -l "D:/Coding Zone/Synaptix_Project/SynaptixClient/_claude_ui_lobby_drop/wave15/world/run.sh"
```

Then `nd_rehearse.sh`, and after a clean rehearsal `nd_install.sh` in the same folder. If you change a package file, run
`make_manifest.py` first. Read the scripts before you run them. They take and release the Godot lock themselves.

### C. Review of the server work (Track 8)

Worktree `D:\Coding Zone\Synaptix_Project_wt_t8`, detached at `353e715`, 14 changed files below `SynaptixZoneServer/`,
not committed. Reported by the session Synaptix-zoned: party loot modes, party size setting 8 to 12, names that look
alike, `%lv` sends the new maximum values. Workspace tests 348 of 348, checklist 104 pass, 0 fail, 9 skip.

- Please review the diff.
- Open: the check for look-alike names never ran on PostgreSQL. Test it only with the local database
  (`_claude_core_drop/testworld/NOTES.md`): create "Anna" then "ANNA", and "Ian" then "lan". The second must be refused.
- Not done yet: points 7, 8 and 9 and the two observations at the end of `REQUESTS_TRACK_8.md`.
- **Danger:** `RFO_AoP_415\Server\Zoneserver\RF_Bin` inside this worktree is a junction to the real game data. Never
  delete the worktree with it in place; a recursive delete can reach the original files. Leave the worktree as it is.

### D. Prepare the commit, but do not make it

Prepare the file list and the commit text for numbers 43 and up, then ask the owner for a clear yes.

- Commit only client code and team documents. The tree also holds changes in `SynaptixGuard/`, `SynaptixStudio/`,
  `SynaptixLauncher/`, `.gitignore` and `.gitattributes`; I do not know their state, so keep them apart.
- New untracked code that belongs to it: `gdext/crates/synaptix-gdext/src/party.rs`; in
  `gdext/crates/synaptix-protocol/src/` the files `character.rs`, `party.rs`, `players.rs` and the folder `systems/`;
  in `godot/scripts/` the folders `core/layers/` and `core/stores/` and more files. Take the full list from `git status`.
- Keep out: `godot/assets/`, `_backups`, logs, test output, `zoneserver.test.toml`, and `ab2.sh` (origin unknown to me).
- Check first that `zs-bot` still compiles; it uses `synaptix-protocol`.
- **A push to `main` with these files deploys and restarts the live server.** The push needs its own yes from the owner.

## 4. Work that stays with the Claude sessions

Please leave these folders alone; the work continues after the reset.

| Session | Work | State |
|---|---|---|
| [T7-3] | wave16: fake local actions off for players | tests 12 of 12 in the copy, being packaged; not reviewed, do not install |
| [T7-5] | `_claude_release_drop/arrival_fix`: stutter when many players arrive | **On hold, do not install.** Middle frame about three times shorter, but the nearest 10 players appear later (20 players: 2.6-2.9 → 6.2-7.2 s) and long frames up to 2.5 s remain with 60 players, cause unknown. Numbers and next steps are in its `README.md` |
| [T7-2] | `_claude_vfx_convert_drop/weapon_fx_w2`: weapon glow by upgrade level | test copy only, full build running (29 %). Waits for Astra's review |

All Claude sessions have stopped (1 January, late evening) and continue after the reset, when the owner writes "lanjut" to
[T7-0]. [T7-0] then reads your lines in `NOTE_FOR_MASTER.md` first.

After that, in this order: mail and guild; shop, exchange, bank and auction; quests and crafting; mining, animus, MAU,
siege and towers; PvP, council, Chip War, dungeons and events. Details: `FULL_GAME_PLAN.md`, `SYSTEM_MATRIX.md`.
If you have time left after A to D, a written contract for shop, exchange, bank and auction helps most (no code yet).

## 5. Rules that stay

**Only with the owner's clear yes:** commit, push, anything that restarts the live server, live databases, and installing
VFX round 4 or the weapon effects before Astra's review.

- Never touch `RFO_AoP_415/`, any `_backups/` folder, or remastered files (`resources.glb`,
  `resources_environment.json`). Converter changes go through the main client dev, never over the remaster.
- No `git checkout`, `restore`, `stash` or `clean` on `SynaptixClient/`: it would destroy numbers 43 to 72.
- Tests only on 127.0.0.1 with the test database. No live server, no launcher. Never open, print or copy
  `System\DefaultSet.tmp`, and never print passwords.
- One Godot at a time, through the team lock. Stop only what you started.
- One install at a time: matching hashes, backup, rehearsed undo, start without error lines.
- Nothing may show a success the server did not give. Sample data is for GM and offline only.
- Do not lower the quality of ULTRA or EXTREME. Only the names Reforged Faith Online and Synaptix.
- The owner said "not yet" to deleting the Remaster 4K test files on C:. Do not delete them.

## 6. Undo

Newest first. Number 72 is the newest now; if p2h or wave15 went in later, undo those first. All older commands are in
`_claude_LAPORAN_UNTUK_DEV.md`, from the line "Nomor 72 sampai 33".

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_core_drop\wave6\p2g\package\VERIFY_AND_APPLY.ps1 -Rollback -RunId 20270101_145109
```

## 7. What we need back from you

- After each install: a new number in `_claude_LAPORAN_UNTUK_DEV.md` (table row, undo order, undo command).
- Below `## Lines from Master` in `NOTE_FOR_MASTER.md`: task letter, RunId, test results, files you changed, what failed
  and what you did not check. The Claude sessions read that first when they return.
- To the owner: a short summary in simple Indonesian.

`NOTE_FOR_MASTER.md` asks you not to edit `SynaptixClient/`. Tasks A and B are the exception. The rest of it still holds.
