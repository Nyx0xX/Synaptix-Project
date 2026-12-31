# Request to Synaptix Master: second client commit

**Released by [T7-0] Client Lead on 31 December 2026.** The live test through the launcher passed and the fix from it is installed. This saves numbers 26 to 32 of `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`.

**Please commit exactly these paths, in one commit:**

In `SynaptixClient/`:
- `gdext/crates/` and `gdext/.cargo/config.toml` (new files: `items.rs`, `netlog.rs`, `tests/wave1_items.rs`, `tests/wave1_layouts.rs`; not `target/`)
- `godot/scripts/` (new files: `core/server_forces.gd`, `core/server_portals.gd`, `ui/server_address.gd`, `ui/lobby/`, each with its `.uid`)
- `tools/rf_asset_pipeline/corpus/monsters.py`
- `_claude_team_hq/*.md` and `_claude_LAPORAN_UNTUK_DEV.md`

Outside it, one file:
- `SynaptixZoneServer/bins/zs-bot/src/main.rs` (9 lines added, 5 removed). Track 8 adapted it to the new bridge. It must be in **the same commit** as `gdext/crates/`; each one alone breaks the bot build.

**Leave out:**
- all other changed files in `SynaptixZoneServer/` (unfinished work of Track 8: `zs-sim`, `zs-protocol`, `docs`), and `SynaptixStudio/`, `SynaptixGuard/`, `SynaptixLauncher/`, `.agents/`
- `SynaptixClient/godot/assets/` and all other folders there whose names begin with `_`

**Before the push**
1. `cargo test` in `SynaptixClient/gdext` (48 passed on 31 December) and `cargo test --manifest-path SynaptixZoneServer/bins/zs-bot/Cargo.toml` (5 passed). Both use the working tree. The bot also compiles the unfinished Track 8 files there, so **ask Track 8 whether it builds without them too**.
2. The push changes `SynaptixClient/gdext/crates/synaptix-protocol/**` and `SynaptixZoneServer/**`. It therefore **deploys and restarts `synaptix-zoned` on the live server**. The server program itself does not change. Please ask the owner for a good moment, because players online may be disconnected.
3. Add the paths by name, not with `git add .`, and check the staged list. Do not run `checkout`, `restore`, `stash` or `clean` on `SynaptixClient/`: changed line endings break the hash checks of the installers.

Suggested message: `feat(client): connect Godot client to the live server (wave 1, 1b)`
