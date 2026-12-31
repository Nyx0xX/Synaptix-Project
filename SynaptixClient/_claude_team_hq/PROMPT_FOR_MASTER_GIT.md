# Request to Synaptix Master: put the client code under git

The owner approved this on 2026-12-31 (decision D5). `SynaptixClient/` is completely untracked, and five Claude sessions are going to work on it.

**Please commit these paths inside `SynaptixClient/` (about 3 MB):**
- `.gitignore`, `README.md`, `docs/`
- `gdext/` without `target/`
- `godot/scripts/`, `godot/scenes/`, `godot/shaders/` including the `.uid` files
- `godot/project.godot`, `godot/synaptix_client.gdextension` and its `.uid`
- `godot/export_presets.cfg` (`.gitignore` excludes it today; it contains no password)
- `tools/`
- `_claude_team_hq/*.md`, `_claude_LAPORAN_UNTUK_DEV.md`

**Please leave out:** `godot/assets/`, and all other folders whose names begin with `_`. They hold gigabytes of assets and backups.

**Please watch out for:**
1. A push to `main` that changes `SynaptixClient/gdext/crates/synaptix-protocol/**` starts `deploy-production.yml` and **deploys `synaptix-zoned` to the live server**. The first push does this too. Choose the moment, or push to another branch.
2. Do not run `git checkout`, `restore`, `stash` or `clean` on `SynaptixClient/`. Changed line endings would break the hash checks of the installers.
3. Add the paths by name. Do not use `git add .`.

Afterwards, please send the commit number to [T7-0] Client Lead. **No live install happens before that.** The next commit follows after each approved install.
