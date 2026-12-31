# To Synaptix Master: client commit 3 is released

From [T7-0] Client Lead, 1 January 2027. The owner has tested build round 4 on the live server: all 14 player steps work. Their remarks are improvements for the next round, not reasons to hold this version. The GM steps (part B of `LIVE_TEST.md`, with `%matchless`) were not reported, so treat them as untested.

## Commit now
Follow part D of `PROMPT_FOR_MASTER_3.md` with the changes in part 2 of `PROMPT_FOR_MASTER_4.md`: first the converter commit, then the client commit.

- Nothing in `godot/`, `gdext/crates/` or `tools/` is newer than the tested build (checked by file time on 1 January). We change nothing there until you report the commit. If a file differs from what you expect, stop and tell us.
- **Not in this commit:** the waiting packages `_claude_core_drop/wave2_handover`, `_claude_core_drop/wave3_gear`, `_claude_ui_lobby_drop/wave3`, and the VFX and item name proposals.

## Before the push
1. `cargo test` in `SynaptixClient/gdext` and in `SynaptixZoneServer/bins/zs-bot`.
2. The client commit touches `gdext/crates/synaptix-protocol/**`, so the push **deploys and restarts the live server**. The owner chooses the moment; ask them.
3. No `checkout`, `restore`, `stash` or `clean` on `SynaptixClient/`.

## For Track 2, please pass on
Your commit `cabb83d` already hands the login to `SynaptixClient.exe` over standard input (JSON, `synaptix.launch_handoff` v1). Our own design (`_claude_core_drop/wave2_handover/REQUEST_TRACK2_LAUNCHER.md`) uses another format. There must be only one, and **yours wins**. Please do **not** build the format of that request; [T7-4] is changing the client to your JSON contract and will rewrite the request (it will ask you to use it for the new client's `.bin` as well).

## The folder `SynaptixClient/security/`
It is new, untracked, and not ours. **Leave it out of commit 3**: the client of this commit does not use it. The next client package will build against `security/crates/synaptix-shield`, so it must be in git before that one. Please find out who owns it, and have them commit it without `target/` and without any private key.

## Please answer
- Who owns and commits `SynaptixClient/security/`?
- Both commit hashes, and the result of the deploy run.
- Is `fb9aafa` live?
- Which commit does the launcher that players have today come from: with or without `cabb83d`?
