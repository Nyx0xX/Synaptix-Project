# Mount slot packets

Status: **built in the Rust server, not deployed, not tried with a real client**. Layouts come from SynaptixGuard (`src/shared/protocol/MountSystemProtocol.h`,
`src/server/hooks/Hooks.cpp`, `src/client/mods/MountSystem.cpp`), so they do not depend on the storage design.

Every frame is `u16 size` (little endian, header included), `u8 type`, `u8 sub`, payload, inside the usual
encrypted envelope. All numbers are little endian.

## Equip: `[7, 9]` client to server (4 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | storage code, `0` = bag |
| 1 | u16 | item serial |
| 3 | u8 | count, not used here |

Example, mount with serial 5 in the bag: `08 00 07 09 | 00 | 05 00 | 00`

The same request as any equipment. The server sees a mount item and puts it in the mount slot, not the cloak slot.
A mount already worn goes back to the bag place that was just freed.

## Equip result: `[7, 10]` server to client (1 byte)

`05 00 07 0A | 00`

`0` done, `2` failed (level, race, wrong item), `10` item locked by the item lock.
On `0` the client moves the item from the bag to the mount slot itself (and an old mount back to the bag).

## Unequip: `[7, 13]` client to server (4 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | storage code, `1` or `2` |
| 1 | u16 | serial of the worn mount |
| 3 | u8 | not used |

Example, mount serial 42: `08 00 07 0D | 01 | 2A 00 | 00`

## Unequip result: `[7, 14]` server to client (1 byte)

`05 00 07 0E | 00` — `0` done, `5` bag full, `11` item locked by the item lock.

## Mount state: `[250, 16]` server to client (29 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | character serial |
| 4 | u16 | zone index of the player (the `wZoneIndex` of the base download) |
| 6 | u8 | `1` a mount is worn, `0` the slot is empty |
| 7 | u8 | table code, `7` |
| 8 | u16 | item index |
| 10 | u16 | item serial |
| 12 | u64 | durability |
| 20 | u32 | upgrade info |
| 24 | u8 | cash method, `0` no timer |
| 25 | u32 | item time |

Sent after the base download at login, and when a timed mount runs out. Not sent after equip or unequip:
the result packets are enough.

Example, character 1001, mount item 2509 with serial 42:

```
21 00 FA 10 | E9 03 00 00 | 00 00 | 01 | 07 | CD 09 | 2A 00 | 01 00 00 00 00 00 00 00 | FF FF FF 0F | 00 | 00 00 00 00
```

Empty slot (timed mount ran out):

```
21 00 FA 10 | E9 03 00 00 | 00 00 | 00 | 00 | 00 00 | 00 00 | 00 00 00 00 00 00 00 00 | 00 00 00 00 | 00 | 00 00 00 00
```

A client must take the serial from this packet. It is assigned after all native storages, so it does not
change the serial count of the base download.

## Riding

The mount gives nothing while only worn. Riding is the item skill `AF1F2` (`Skill.dat` row 48), requested
like any skill (`[17, 4]`). It has no packet of its own. Result `[17, 5]`: `22` no mount worn, `13` in combat mode,
`9` recast time still running.

While the effect runs the server adds the booster speed of the mount to the move speed. The ride ends on any
hit taken, a walk/run change, entering a unit, taking a gravity stone, death, a change of the cloak, taking the
mount off, its timer, and logout.
