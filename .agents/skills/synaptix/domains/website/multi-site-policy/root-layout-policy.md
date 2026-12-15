---
owner: website
status: verified
last_verified_commit: 032aa5b
last_verified_date: 2026-12-16
source_paths:
  - SynaptixWebsite/Reforged Faith Online/package.json
  - SynaptixWebsite/Reforged Faith Online/.gitignore
  - .gitignore
---

# Multi-Site Root Layout Policy

- `SynaptixWebsite/` is a **multi-site container root**, not a single application.
- Each website lives in its own isolated subdirectory with its own `package.json`, `.gitignore`, `.env`, and runtime data:
  - `SynaptixWebsite/Reforged Faith Online/` — active primary site (`reforged-faith-online/`).
  - Future websites live as siblings under `SynaptixWebsite/<SiteName>/` with a matching `domains/website/<site-slug>/` subtree (keep site-specific build/env docs inside `<site-slug>/`, not at `domains/website/`).
- Root `.gitignore` ignores `SynaptixWebsite/*/services/platform-api/data/{backups,storage}/` (only matches sites sharing that backend subpath), alongside global `**/.env`, `**/*.sqlite*`, `**/*.db`, `**/node_modules/`, and `**/dist/`. Each site maintains its own local `.gitignore` for site-specific runtime artifacts.
- Never assume un-scoped paths outside the site's folder unless registered under `contracts/`.
