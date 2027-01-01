# Prompt for Synaptix Master: install one tested UI package (wave13)

The owner asks you to run one prepared script on this PC. Claude Code refuses it in the UI session because the
script removes two temporary folders and only a person may approve that there. The owner is away from the PC.

This is a one-time exception to your rule not to touch `SynaptixClient/`. Run only this script, change nothing else.
No commit, no push.

Work in `D:\Coding Zone\Synaptix_Project\SynaptixClient`.

1. If `_claude_ui_lobby_drop\wave13\_backups` already holds a folder, the package is installed or was tried by the UI
   session. Stop and report that. Run nothing.
2. Create the file `_claude_ui_lobby_drop\wave13\MASTER_INSTALLS.txt` with the date and time. The UI session looks for
   it and then keeps its hands off.
3. Read these scripts first and judge them yourself:
   `_claude_ui_lobby_drop\wave13\pasang_bantuan.sh`, `wave13\install_when_free.sh`, `wave13\run.sh`,
   `wave13\VERIFY_AND_APPLY.ps1`, `wave6\pack_check_help.sh` (all below `_claude_ui_lobby_drop`).
   They should remove only these things:
   - the rehearsal folder `D:\Apps\ClaudeTemp\claude\s\631850951974\scratchpad\rehearsal\SynaptixClient`
   - the team's Godot lock `_claude_team_hq\godot.lock`, only after the script has taken it itself
   - old test output in `_claude_ui_lobby_drop\wave13\work\out` and two script folders (`scripts\ui\items`,
     `scripts\ui\party`) inside the test copy `_claude_ui_lobby_drop\wave2\work\copy`
   - on an undo, the one new file of the package, `godot\scripts\ui\windows\help_window.gd`
   If you find any other removal, stop and report it.
4. Never close a running Godot or game and never remove a lock of another session. The script waits by itself, for up
   to about 90 minutes.
5. Run:

   ```powershell
   & "D:\Apps\Git\usr\bin\bash.exe" -l "D:/Coding Zone/Synaptix_Project/SynaptixClient/_claude_ui_lobby_drop/wave13/pasang_bantuan.sh"
   ```

6. The script rehearses install and undo first. It installs only when the rehearsal is clean. If it prints
   `REHEARSAL NOT CLEAN`, `FAIL` or `gave up`, change nothing and do not repeat it.
7. Report to the owner: the full output, the RunId (folder name in `wave13\_backups`) and the result of the repo tests.
   Add one line with the RunId below `## Lines from Master` in `_claude_team_hq\NOTE_FOR_MASTER.md`.

Undo, only if the owner asks for it:

```powershell
powershell -ExecutionPolicy Bypass -File .\_claude_ui_lobby_drop\wave13\VERIFY_AND_APPLY.ps1 -Rollback -RunId <RunId>
```
