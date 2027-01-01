---
owner: synaptix-master
status: verified
last_verified_commit: e195070
last_verified_date: 2027-01-01
source_paths: []
---

# Decision Authority Matrix (Who Decides What)

Use with [./decision-model.md](./decision-model.md), [./ownership-matrix.md](./ownership-matrix.md) (folder boundaries), and [./release-and-deploy-guardrails.md](./release-and-deploy-guardrails.md) (deploy gates). Always search [../state/decisions.md](../state/decisions.md) before asking the owner.

| Decision | Decides alone | Needs other track | Needs owner | Nobody (forbidden) |
|---|---|---|---|---|
| **Code in own folder** | Owning track (reversible, within contracts & style) | If touching a shared helper/header | If changing player-visible behavior, look, or risk | Editing another track's folder |
| **Wire or contract change** | Never alone | Owning track + all consuming tracks + Master (single format only) | If breaking live clients or compatibility | Running two incompatible formats for one handoff |
| **Converter (`tools/`) change** | Antigravity Track 7 (review & apply) | `[T7-0]..[T7-5]` propose patches; never apply directly | If altering protected/remastered output | Hand-patching generated output instead of fixing converter |
| **Remastered / protected asset** | Never alone | Track 7 reviews converter guard first | Explicit owner yes before touching any remaster | Overwriting `protected_generated.json` or `resources.glb` silently |
| **Install / apply on owner's PC** | Never alone | Prepared package + hash/backup check (`_backups/`) | Explicit fresh yes per package/build | Auto-installing on a prior "yes" from another task |
| **Git commit & push** | Local commit only when delegated to owning track (`SynaptixClient/` = Master only) | Coordinate if push affects another track's build | Explicit owner yes before `git push` (especially if CI deploys/restarts live server) | Committing secrets, `target/`, `.godot/`, or unrequested tracks' dirty files |
| **Server deploy / start / stop / restart** | Never alone | Owning track confirms green tests & migration | Explicit owner yes + chosen maintenance moment | Unapproved live restart or direct write to `RFO_AoP_415/` |
| **Database schema / live DB change** | Local dev/test DB schema verification | Master + owning track verify PG migration & rollback | Explicit owner yes + pre-deploy live PG backup | Dropping/mutating live prod tables without backup & owner yes |
| **New dependency (crate / npm / tool)** | Minor dev/test-only dep if license/target safe | Check cross-target rules (`i686`, Linux, no Win32/OpenSSL/ODBC) | If adding runtime binary, cost, external service, or bundle bloat | Adding unaudited crypto or forbidden native deps |
| **Looks, UI & controls** | Bugfixes matching approved spec/theme | Check `governance/ui-craft/` | Any visual, layout, keybind, or quality-tier change (`ULTRA`/`EXTREME` sacred) | Degrading `ULTRA`/`EXTREME` for weak test hardware |
| **Player rights, economy & prices** | Never alone | Track 2/3/8 align server-authoritative checks | Explicit owner yes for every rate, price, permission, or restriction | Client-side trust of HP, items, prices, or GM privileges |
| **Deleting files / cleaning caches** | Regenerable build/tool caches in own folder (`target/`, `.vite/`, `__pycache__/`, `*.tmp`) | — | Any non-cache deletion | Deleting `_backups*`, `godot/assets/`, `SynaptixStudio/dist/`, `RFO_AoP_415/`, `.aether/`, SQLite DBs, `.rev`, `.prev`, secrets |
| **Message to players** | Never alone | Track 2/3 align Launcher/Website copy (OpSec clean) | Explicit owner yes on wording & publish timing | Exposing internal engine names (Godot), DB tables, or internal services |
