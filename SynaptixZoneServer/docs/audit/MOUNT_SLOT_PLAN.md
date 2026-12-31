# Mount slot plan (2027-01-01)

Status: **built and tested on this machine, not committed, not deployed**. No live database touched.
The table below was approved by the owner. The sections "Our server today" and "Database" describe the state
before the build.
Packet layouts: [`../contract/MOUNT_PACKETS.md`](../contract/MOUNT_PACKETS.md).

## How SynaptixGuard does it

- Storage: MSSQL table `tbl_Synaptix_DB_ModMountSystem`, one row per character, saved in the same
  transaction as the inventory (`content/server/Synaptix/Database/Synaptix_DB_ModMountSystem.sql`,
  `src/server/mods/MountSystem.cpp`).
- What counts as a mount (`IsServerMountItem`, `Hooks.cpp`): table 7 and `m_nFixPart == 200`, or item index
  2040..2069, or code starting `ikev` / `iv`.
- Worn only: no stats, no speed. Riding (`AF1F2`): the mount's equip effects plus its booster speed. No flight.
  Ends through `BreakCloakBooster`, on buff cancel, unequip, timer end and logout. Never restored at login.
  The native server calls `BreakCloakBooster` from `SetDamage` (`.c:58076`), `TakeGravityStone` (`.c:82766`),
  `pc_MoveModeChangeRequest` (`.c:96778`) and `pc_UnitTakeRequest` (`.c:121058`). The player's **own attack is
  not among them**, although a Guard comment says it is.
- Other players: no appearance packet for the mount slot.

## Our server today

- No mount slot. A mount item is table 7, so `[7, 9]` puts it in the **cloak slot** and the cloak goes to the bag.
- `AF1F2` asks for a cloak and does nothing else.

## Database (approved and built)

New table, created by the schema bootstrap at server start:

```sql
CREATE TABLE IF NOT EXISTS world_character_mounts (
    char_serial BIGINT PRIMARY KEY REFERENCES world_characters(serial) ON DELETE CASCADE,
    table_code  SMALLINT NOT NULL CHECK (table_code = 7),
    item_index  INTEGER  NOT NULL,
    dur_point   BIGINT   NOT NULL,
    upt_info    BIGINT   NOT NULL,
    cs_method   SMALLINT NOT NULL DEFAULT 0,
    expire_t    BIGINT   NOT NULL DEFAULT 0,
    is_locked   BOOLEAN  NOT NULL DEFAULT FALSE
);
```

Written in the same transaction as the items.

Why not a ninth equip slot in `world_character_items` (no schema change): the server saves by deleting all
item rows of a character and writing them again. An older server does not load slot 8, so after a way back
the mount would be **deleted** at the next save. A separate table is left alone by the older server.

Way back: run the older server. Mounts stay in the table, hidden, and return with the new server. To remove the
table for good, move its rows into bags first, then drop it.

## Mounts already in a cloak slot

Possible today on the Rust server. How many exist on live is **unknown** (not looked). Read-only count:

```sql
SELECT char_serial, item_index FROM world_character_items
WHERE storage_code = 1 AND slot_index = 7
  AND (item_index BETWEEN 2509 AND 2615 OR item_index BETWEEN 2040 AND 2070);
```

Repair at login, no data script: a mount found in the cloak slot moves to the empty mount slot and is saved
there. Nothing is deleted. The old cloak is already in the bag.

## Behaviour to build

| Event | Mount |
|---|---|
| Login | loaded, serial assigned after all native storages, `[250, 16]` after the base download |
| Map change, death | stays worn; death damage ends riding |
| Trade, drop, bank, auction | not reachable: they only see the bag |
| Equip, swap, unequip | `[7, 9]` / `[7, 13]`; unequip with a full bag answers `5`; swap works with a full bag |
| Timer end | removed, quick slot links cleared, `[250, 16]` empty |
| Quick slot link | storage 1, slot 15 (Guard link key `0x410F`) |
| Character delete | removed with the character |

## Clients

- Guard client: same packets as today.
- Godot client: shows a protocol warning for `[250, 16]` until it reads it; it does not disconnect.
- Plain 4.15 client: counts types above 100 (except 101, 102) as odd messages; whether it then disconnects
  was **not traced**. So `[250, 16]` is sent only to a character that has, or just lost, a mount.

## Tests

Equip, unequip, swap, full bag, relogin, cloak stays, mount in the cloak slot repaired, ride and dismount,
timer end, no `[250, 16]` for a character without a mount.

## Open points

- 31 cloaks `ikev*` (index 2040..2070, `CloakItem.dat`) count as mounts for the Guard. The plan follows the
  Guard, so they move to the mount slot too.
- `MountItem.dat` is loaded if present. Whether the live server's data folder has it was not checked.
- Dismount by right click on the buff depends on the buff cancel, still open.
- Mounts saved by the old MSSQL server are not imported by this plan.

## Built

- Code: `zs-sim/src/mount.rs` (slot, packets, ride), `zs-protocol/src/mount_wire.rs`, the table and its load and
  save in `zs-db`, mount detection in `zs-data`.
- A failed read of the mount table fails the character load, so a later save cannot delete the mount.
- If both the cloak slot and the mount slot hold a mount and the bag is full, the one in the cloak slot stays.
- Tests: 9 in `mount.rs`, 1 for the `[250, 16]` bytes, 1 schema assert; bot checklist step "Mount slot" in
  section 4.

## Not tested

- The SQL on a real PostgreSQL (`zs-bot checklist --section 4 --postgres` runs it with a relog).
- Any real client, Guard or Godot: the slot, the ride animation and the speed seen by other players.

