# AuthPanel theme packs

1. Copy `_template` to `panel/public/themes/next-episode` (or a lowercase kebab-case ID matching `theme.json`).
2. Set episode, version (`1.0` or `1.0.0`), name, description and `colorScheme`. Increment version when shipping a revision of the same ID. Give side-by-side variants distinct IDs.
3. Edit `tokens.css`. Keep the complete token contract: surfaces, rules, text, accents, semantic states, faction colors, typography, geometry and motion. Additional same-folder CSS can be listed after `tokens.css`. Optional hooks are `--plate-edge`, `--atmosphere`, `--orbital-ink` and `--accent-glow`.
4. Optionally add local WOFF2 files, their licenses, and a crest. List each font face and weight range; use its family in the font tokens. `features.shimmer` and `features.subtleGlow` are optional booleans.
5. Restart Vite if it is running, or build the panel. Vite discovers the manifest automatically; no catalog or component edits. Select the pack under Appearance. Changing between bundled packs never needs an app restart.

Paths are relative to the pack and must reference regular local files. Parent traversal, backslashes, absolute URLs, and symlinks in referenced paths are rejected. Packs are reviewed build inputs, not runtime plugins. Use CSS, fonts and images only: no scripts, remote imports, markup injection, or CSS selectors that hide operator controls. The desktop CSP is not relaxed. The `_template` directory itself is not selectable.
