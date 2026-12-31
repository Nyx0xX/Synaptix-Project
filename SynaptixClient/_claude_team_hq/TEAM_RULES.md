# Team rules, Track 7

Written by [T7-0] Client Lead, 2026-12-31. The owner (Nyx, they/them) approved D1 to D6 of `END_TO_END_PLAN.md` with the words "Ya, semua". File ownership: section 3 of that plan.

## Writing
1. Write only in your own drop folder, `SynaptixClient/_claude_<area>_drop/`. Your live files are "yours" only in the sense that nobody else may prepare changes to them.
2. **No live install without the owner's yes for that install.** Finish, test, report to [T7-0]. The lead checks it and asks the owner.
3. Each package has: the changed files, the SHA-256 of the live files it was built on, an installer with backup and rollback, and a short README. The installer stops if a live hash differs.
4. Need a change in somebody else's file? Write the exact request in your report. Do not make it yourself.
5. Never write to `RFO_AoP_415/`, `.agents/`, `SynaptixZoneServer/`, `SynaptixGuard/`, live databases or a backup folder. Never run `git commit`, `push`, `checkout`, `restore`, `stash` or `clean`.

## This laptop
6. **One Godot at a time.** Before starting Godot, run `mkdir "SynaptixClient/_claude_team_hq/godot.lock"` and write your session name and the time into `owner.txt` inside it. If the folder exists, somebody else is using Godot: do other work first. Remove the folder when you are done. Also check `tasklist` for a Godot that the owner opened, and never close one that you did not start.
7. No `--import` or `--editor` in the live project or in a copy that is linked to it. Never delete through a junction.
8. **Disk D: fills up fast (34 GB free on 31 December, 8 GB earlier that day).** Check with `df -h /d` before anything over 500 MB. Below 8 GB: stop and report. Delete only temporary files that you made yourself.
9. PowerShell 5.1 syntax for scripts. Python as `python -B`. Strict typing in GDScript, no `:=`.

## Look and content
10. No second copy of the screen texture per HUD panel, and keep the single-anti-aliasing rule of `graphics_settings.gd`.
11. The names are Reforged Faith Online and Synaptix. No old publisher names.
12. Clamp varyings in shaders before `pow()`, `sqrt()`, `log()` or a division.

## Passwords and servers
13. Only the owner types passwords. Never print or store one. Never connect a test to the live server without the owner's yes.

## Talking
14. To the owner: simple Indonesian, short, yes/no. Files and messages between sessions: English.
15. End each task with: what is done, what was tested and how, what was not tested, and which live files the package changes.
