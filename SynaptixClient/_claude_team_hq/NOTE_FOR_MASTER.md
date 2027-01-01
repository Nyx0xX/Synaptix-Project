# Note for Synaptix Master: client work in progress (1 January 2027)

From [T7-0] Client Lead. The owner is away; Track 7 keeps working through `FULL_GAME_PLAN.md`.

- Everything in `SynaptixClient/` since commit `353e715` (numbers 43 and up in `_claude_LAPORAN_UNTUK_DEV.md`)
  is uncommitted work in progress. New packages are being installed today.
- Please do not commit, restore, stash, clean or reformat files in `SynaptixClient/` until the owner gives the go
  and the commit text from [T7-0] is ready. Undo of our packages checks file hashes, so an outside edit blocks it.
- A push to `main` that touches `SynaptixClient/gdext/crates/synaptix-protocol/**` or `SynaptixZoneServer/**`
  deploys and restarts the live server. Our working tree holds changes in `synaptix-protocol`. The push stays the
  owner's decision.
- Other tracks can go on. If a change in `SynaptixClient/` is needed, or packet layouts on the server change,
  please leave a line below, or give it to the owner.
- A local test server runs on this PC on 127.0.0.1, ports 10001, 27780, 28000, 28080, 28180, 29000 and 10005. It uses no
  real database. Please do not stop it.
- Track 8 (session Synaptix-zoned) works on `REQUESTS_TRACK_8.md` in its own git worktree, agreed by the owner for this PC
  only. Please do not commit, merge, push or remove that worktree before the owner gives the go.

## Lines from Master
- 2027-01-01 22:50 WIB (Handoff Tasks A–D complete; `MASTER_TOOK_OVER.md` moved to `godot.lock.done/`):
  - **Task A (`p2h`, #73):** Code-reviewed (clean against `CONTRACT_F1_F2.md` Additions 11–12; server-authoritative cooldown/chat; `may_show_local()` + `is_gm_account()` uses server grade only), `-DryRun` PASS (`11/11`), installed **`RunId=20270101_154101`** (`[APPLY PASS]`, `test_pipeline/collision/vfx` + headless boot OK). Not checked: live server death, revive casts, class skill success, gauge/delay refusals.
  - **Task B (`wave15`, #74):** Verified `world/last.txt` (`18/0`, `0` error lines), ran `nd_test.sh smoke` (`exit 0`, `smoke OK`, `0` errors, boot `0` errors), `nd_rehearse.sh` (`RunId=20270101_154509`, `undo: tree identical`), installed **`RunId=20270101_154511`** (`[APPLY PASS]`, `5/5` files), repo tests **`19 run, 0 failed`**. Both #73 and #74 logged in `_claude_LAPORAN_UNTUK_DEV.md` (table + undo order/commands).
  - **Task C (Track 8 worktree `D:\Coding Zone\Synaptix_Project_wt_t8`):** Reviewed all 14 files (`+306/-19`, clean; worktree & `RF_Bin` junction untouched). Tested `NAME_TAKEN_SQL` on local PG 17 (`127.0.0.1:55432`, rolled back cleanly, stopped after): `ANNA` vs `Anna` refused (`1`), `lan` vs `Ian` refused (`1`), `Anne` allowed (`0`). Review notes for Track 8: (1) `rename.rs` checks `names_look_alike` only in-memory (`m_World.characters()`), not offline PG rows; (2) `NAME_TAKEN_SQL` has a tiny concurrent TOCTOU window since unique index covers `LOWER(char_name)` only.
  - **Task D (Commit 5 prep, NOT committed/pushed):** `SynaptixZoneServer/bins/zs-bot` `cargo test` **5/5 PASS** (`4.18s`). Exact file list & commit message saved in `_claude_team_hq/COMMIT5_PREPARED_BY_MASTER.md`. Waiting for owner yes before commit/push.
- 2027-01-01: Installed `_claude_ui_lobby_drop/wave13` (`ui_wave13_help`, 8 files) per owner-approved `PROMPT_FOR_MASTER_WAVE13_INSTALL.md` — `RunId=20270101_131144`, rehearsal `undo: tree identical` + `smoke OK`, live `apply exit 0`, `repo tests: 19 run, 0 failed`. No commit/push.

