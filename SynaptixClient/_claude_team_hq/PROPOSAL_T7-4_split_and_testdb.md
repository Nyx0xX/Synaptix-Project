# [T7-4] Two proposals for the lead (1 January 2027). Nothing is built or started.

## 1. One file per system (client session and gdext)

Today: `client_session.gd` 1541 lines, `adapter.rs` 3460, gdext `lib.rs` 1855; every system edits all three.

**GDScript.** A chain of session layers, one file per system:
`client_session.gd extends "res://scripts/core/session/friends_layer.gd"`, that extends the next, the last `Node`.
A layer holds its store, its signals and its public methods and overrides `_apply_event(ev) -> bool` (calling
`super` first). Callers see the same `ClientSession.add_friend` and `friends_updated` as in the contract, and
`has_method` / `has_signal` keep working. Registration = the one `extends` line.

**Rust.** `synaptix-protocol/src/systems/<name>.rs` with its own decode and encode. Two shared, generic members,
added once: `NetworkEvent::System {name, data}` and `ClientCommand::System(WireMessage)`; one gdext function
`system_request(system, op, args_json)`. Registration = one line in `systems/mod.rs`. `adapter.rs` calls
`systems::decode` once, before its catch-all.

Existing systems stay where they are (no change in behaviour); they move only when someone changes them anyway.

**Worth it: yes**, built as part of package A (friends first) rather than as a move of old code. Cost: about one
small package. Benefit: a second session can take a whole system and touches one line of mine. Risk: the layers
form one chain, so two systems must not use the same member name (the parser reports it at load).
To check first: nothing else in godot-rust is needed (no secondary `#[godot_api]` blocks).

## 2. A test database that keeps its data

* **Already here, no download:** `D:\Apps\PostgreSQL` holds 17.9 (and 18); the server wants PostgreSQL 17. No
  PostgreSQL service is installed and nothing listens on 5432. A Microsoft SQL Server runs on the PC: not used, not
  touched.
* **Own cluster:** `initdb` into `D:\Apps\SynaptixTestDB\pg17` (outside the repo), port 55432,
  `listen_addresses=127.0.0.1`, database `synaptix_t74_test`, its own user with a random password that is written
  only into `testworld/zoneserver.test.toml` (as the test login token is today). Started and stopped with `pg_ctl`
  as my own process. No installer, no service, no admin rights, nothing read from other databases.
* The zone server creates its tables itself (characters, items, bank, guild, mail, auction). The login server stays
  `--mock-db`; test1, test2 and `!gm` keep their account numbers, so their characters stay. Accounts made by
  `new_account.py` are gone after a restart of the login server.
* Disk: small (an empty cluster is some tens of MB); D: has 30 GB free. Delete the folder when testing ends.
* **Needed:** a yes for starting it (the owner's rule for databases).
