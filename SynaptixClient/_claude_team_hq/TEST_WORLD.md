# Local test world on this PC: plan only, nothing was started

[T7-4], 1 January 2027. Needs the owner's yes to section 3 (B) of `FULL_GAME_PLAN.md`.

## What exists

| Part | State |
|---|---|
| Login service `SynaptixAuthServer` (`synaptix-authd`) | source present, **no built program**; has `--mock-db` with built-in test accounts (names in its README) |
| Game server `synaptix-zoned` | source present, **no built program** on this PC |
| `zoneserver.dev.toml` | binds 127.0.0.1 only (27780, 29000, 10005, 28180), tables from `RFO_AoP_415/.../RF_Bin` (read), `dev_mock_bypass`, may fall back to memory if the database is off; wire mode `vanilla415` |
| PostgreSQL 17 | installed in `D:\Apps\PostgreSQL\17`, not running |
| `zs-seed` | resets and seeds `dev_*` accounts: three races, a Bellato party pair, a guild, filled bags; password given at run time |
| `zs-bot` | headless client on our own `synaptix-protocol`; logs in and spawns. `zs-bot checklist` plays three accounts against the server code **without a server or network** |
| `scripts/dev-start.ps1` | starts login and zone server |
| Disk | 38 GB free on D: (a release build of both servers takes several GB) |

## Steps

1. Copy `SynaptixZoneServer/` and `SynaptixAuthServer/` (without `target`) to a test folder outside the repo, so
   nothing is written into Track 8's folders. Build with one job.
2. Own config there: wire mode `stat_uncap32` like live, loopback only, fresh log folder. `synaptix-zoned` runs with
   `--dev-mock-license` (approved per test only: ask).
3. **Phase A, no database:** `synaptix-authd --mock-db` and the in-memory store. Enough for login, movement, combat,
   party, chat, trade. Characters are lost at each stop.
4. **Phase B, database:** own PostgreSQL cluster on another port (for example 5433), database `synaptix_test`, made by
   `initdb` in the test folder; never the existing data folder. Password generated per run, kept only in the
   environment of that run. Then `zs-seed` for the three accounts, and the same accounts on the login service.
5. Client under test: a copy of the client that points at 127.0.0.1:10001 and logs in with a test account (the
   login screen takes the generated password by script, never written to a file).
6. Second and third player: **missing.** `zs-bot` cannot invite, answer, trade or chat on command. Needed: a small
   program in our own folder on `synaptix-protocol` that logs in and takes commands from a script (invite, accept,
   leave, loot rule, walk, attack, pick up, trade, chat) and writes every received packet to a log.
7. Stop both servers and the database after each test; delete the test database folder when done.

## First run, to prove the world

Login → character list → enter → walk → kill → pick up; then two bots: invite → accept → kill → loot → EXP shares →
leave → logout while leader. Compare with `matrix/party.md`.

## Missing or open

* Whether the dev login service and the zone server accept each other with sample settings (world registration, keys):
  **not tried**. Configuration files with secrets were not read or printed.
* Whether `--mock-db` accounts can have GM rights and prepared characters: not checked.
* Data: with the in-memory store the seeded bags do not exist; items must come from GM commands.
