# How the Godot client talks to `synaptix-zoned`

Written on 2026-12-27, updated on 2026-12-29 after stage 7 of the native parity audit, for the people who build
`SynaptixClient` (Godot 4.8 with the Rust bridge `gdext`). It says what the connection looks like, what the
client must send and in which order, and what has to change in the bridge.

| Need | File |
|---|---|
| **What to send, what comes back, what each code means, what to show, per feature** | `FLOWS.md` |
| Byte layout of any packet, for people | `PACKETS.md` |
| The same for programs (a code generator can read it) | `native_packets.json` |
| Conventions, main messages, test bytes | `protocol.json`, `PROTOCOL.md` |
| Functions and events of the bridge | `bridge.md` |
| Why a packet looks like this (native source lines) | `../audit/NATIVE_PARITY_AUDIT.md` |

## 1. One connection, no extra API

The server has one door for clients: **TCP port 27780 with the original 4.15 binary protocol**. There is no
REST, WebSocket or JSON API for the game, and none should be added:

- the original client uses the same door, so there is one set of rules and one set of bugs;
- the server decides everything; the client only asks and shows the answer;
- a second API would need its own login, its own checks against cheating and its own tests.

Godot still gets something that feels like an API. The Rust bridge **is** that API:

```
Godot scene / GDScript
   |  calls a function          ^  gets a JSON event
   v                            |
SynaptixNetworkBridge  (gdext, Rust: builds bytes, encrypts, decodes)
   |  TCP 10001                 |  TCP 27780
   v                            v
SynaptixAuthServer  --29000-->  synaptix-zoned  -->  PostgreSQL
 (login, world list)            (the whole game)
```

GDScript calls `bridge.auction_buy(...)` and later gets an event from `poll_events_json`. GDScript never
builds bytes. A new feature is always the same three steps: a function in `packets.rs` that builds the
request, a decoder for the answer, an export in `synaptix-gdext`.

Rule for every feature: **do not change the state on the screen when the request is sent.** Change it when
the answer comes. A request that the server refuses is answered with a code; some that the original drops
without a word are dropped here too, so do not lock the window for ever.

## 2. Frame and encryption

- Login server (10001): `u16` total length, `u8` major, `u8` minor, payload. Not encrypted.
- Zone server (27780): the same frame, encrypted with AES-192-CBC and a fixed key. The bridge does this
  already (`vc_aes.rs`). The encrypted block starts with its own `u16` length.
- Little-endian, no gaps between fields. Text is a fixed field that ends with a zero byte.
- `[4, 1]`, `[4, 2]` and `[4, 19]` are scrambled once more with the two keys from the login, and `dwSerial`
  in them must go up with every packet. A packet with an old number is ignored.

## 3. From login to walking

| Step | Client sends | Server answers |
|---|---|---|
| 1 | Login on 10001: `[21, 12]`, `[21, 3]`, `[21, 5]`, `[21, 7]` | Account serial, four master keys, address of the zone server |
| 2 | Connect to 27780, `[1, 1]` (58 B) **as the first packet**. Anything else first closes the connection | `[1, 2]` (3 B) |
| 3 | `[1, 8]` | `[1, 9]` character list |
| 4 | `[1, 10]` make, `[1, 12]` delete, `[1, 14]` choose | `[1, 11]`, `[1, 13]`, `[1, 15]` |
| 5 | `[3, 1]` with `0`, then the list requests `[3, 3]`, `[3, 5]`, `[3, 7]`, `[3, 9]`, `[3, 11]`, `[3, 13]`, `[3, 46]`, `[3, 49]`, `[3, 54]` | `[3, 4]`, `[3, 6]`, `[3, 8]`, `[3, 10]`, `[3, 12]` and `[3, 57]`, `[3, 14]`, `[3, 47]`, `[3, 50]`, `[3, 55]` |
| 6 | Load the map, then `[3, 1]` with `1` | The spawn packets below, then `[3, 2]` |
| 7 | Move, fight, talk | |

Spawn packets that the client must accept (order may differ): `[14, 68]`, `[14, 69]`, `[13, 124]`,
`[13, 101]`, `[3, 60]` potion delays, `[3, 56]`, `[11, 5]` when a class can be chosen, `[11, 20]`, `[30, 25]`, `[30, 26]`,
`[30, 39]`, `[12, 14]`, `[12, 15]`, `[4, 25]`. `[3, 47]` can also come later. New since stage 7: `[13, 123]` record of the
race leaders, `[2, 11]` greetings (none, one or more), `[13, 143]` play time, `[33, 1]` ship, `[11, 37]` action points,
`[57, 7]` sales, `[59, 17]`, `[8, 6]` region. Do not count the packets: the spawn is complete at `[3, 2]`.

After a map change the server sends `[8, 2]`; load the map, then send `[3, 1]` with `1` again
(`portal_sequence.md`).

Our own extension: send `[251, 10]` once after the spawn to get time, weather, chip war state and
`[251, 11]` with the server settings (wire mode, party size). The original client never gets major 251.

## 4. Two packets that keep the connection open

| Packet | Rule |
|---|---|
| Keepalive | After 2.5 s without sending, send `[101, 1]` with one byte. The server does the same; answer its `[101, 1]` with `[101, 2]`, one byte. The bridge sends an empty `[101, 0]` today: the server ignores it, but the original protocol does not know it |
| Speed check | The server sends `[102, 2]` with four numbers. Answer with `[102, 3]` **after 5.0 s, not earlier** (the bridge waits 5.05 s, which is right). A new `[102, 2]` follows every answer, for the whole session. Under 4.5 s or with a wrong key: disconnected. More than five answers under 5.0 s: disconnected. No answer for 180 s: asked once more, then disconnected |

A clock that runs too fast on the player's computer has the same effect as a cheat. Use a monotonic clock.

## 5. Wire mode

`[wire] mode` in `zoneserver.toml` is `vanilla415` in the sample file; the live server was set to `stat_uncap32` for
`Synaptix.dll`. A message is wide in `stat_uncap32` only when the DLL patches the client's reader of it
(`SynaptixGuard/src/client/mods/StatUncap.cpp`):

| 32 bit in `stat_uncap32` | What |
|---|---|
| `[5, 7]`, `[5, 8]`, `[5, 9]`, `[5, 25]` | damage and active damage of every target (14 byte entry), also for monster and animus attacks |
| `[11, 2]`, `[11, 3]` | HP, FP, SP, DP and their maxima |
| `[11, 12]`, `[11, 14]`, `[11, 133]` | SP, HP, max DP |
| `[17, 13]`, `[17, 14]` | HP and SP set by an effect or a revival |

`PACKETS.md` shows the 16 bit form, which every other message keeps in both modes. Among them are
`[5, 10]`, `[5, 15]`, `[5, 122]`, `[5, 151]`, `[5, 152]`, `[17, 12]`, `[17, 21]`, `[17, 22]` and the animus
messages (`[22, 2]`, `[22, 9]`, `[22, 10]`). The gauge of `[5, 23]` is 32 bit in both modes.
Read the mode from `[251, 11]`; never guess it from the length.

## 6. Bridge functions that send the wrong bytes today

Found by comparing `gdext/crates/synaptix-protocol/src/packets.rs` with the native layouts. **Do these first:**
they are why a window seems dead.

| Packet | Bridge today | Must be |
|---|---|---|
| `[7, 28]` combine | count, items | `u16` recipe index, `u16` serial of the stack (`0xFFFF` none), `u8` count, items (4 B each) |
| `[11, 6]` choose class | 2 B | 3 B: `u16` class, `u8` reward item |
| `[11, 24]` reset class | 0 B | 1 B type |
| `[13, 22]` gesture | 2 B | 1 B |
| `[18, 13]` trade add | 5 B | 7 B: `u8` storage, `u32` serial, `u8` place, `u8` amount |
| `[18, 22]` trade OK | first key only | four `u32`, calculated from the key in `[18, 6]` |
| `[24, 3]` choose a waiting quest | 5 B | 1 B: the number in the list |
| `[26, 1]`, `[13, 115]` race vote, punishment | text up to 255 / 127 | text up to 1279 |
| `[27, 5]` guild data, `[27, 16]` leave | 0 B | 1 B, any value |
| `[27, 13]` accept applicant | serial, yes/no | `u8` yes/no, then `u32` serial |
| `[27, 56]` join the guild battle | 5 B | 0 B. A battle is proposed by the guild master with `[27, 123]` type 0 (`FLOWS.md` section 31). `[27, 19]` (83 B) only starts the vote for a new master |
| `[27, 73]` guild battle goal | 6 B position | 4 B `i32` portal index |
| `[30, 11]` take back an offer | 4 B | 7 B: `u8` store, `u16` item serial, `u32` offer |
| `[30, 30]` buy | 8 B | 93 B: division, class, subclass, `u32` version, store, count, 10 x (`u32` offer, `u32` price), `i32` flag |
| `[30, 32]` search | table code in the class field | division, class, subclass, sort, `u32` version from the last `[30, 33]`, page |
| `[58, 1]` send mail | 250 B with Dalant | 247 B, gold only |
| `[1, 6]` back to the lobby | 0 B | 1 B (0). The server accepts 0 B |
| `[1, 22]` | not sent | 23 B |

`[17, 34]` (answer to a recall): the byte is **0 for yes, 1 for no**. The bridge sends 1 for yes.

`[5, 3]` and `[17, 1]`: `wForceSerial` is the **item serial of the force** from the list `[3, 10]`, not the row number of
`Force.dat`. An older version of the contract said the opposite.

Missing request functions that players need: item
make `[7, 15]`, accept the Hero NPC result `[7, 32]`, detector and NPC call items, group map mark, siege with a
kit serial, council `[56, 1..16]`, bomb `[60, 1]` and `[60, 2]`, quest list `[24, 11]` and `[24, 14]`,
return gate `[8, 9]` with the gate index, cash shop `[57, 1]` and `[57, 3]`, rename `[7, 66]`, guild mining machine
`[14, 15..41]`, personal mining machine `[14, 42..67]`, ship ticket `[33, 5]`, marks `[13, 107]`, greetings `[2, 17..19]`,
soccer ball `[7, 46]`, PC room gifts `[11, 33]`, `[13, 145]`. Requests are the rows with `C→S` in `PACKETS.md`.

## 7. Answers that changed: what the client must do, by system

The whole flow of each system, with all codes, is in `FLOWS.md`. This table only lists what is new for the bridge.

The layouts are in `PACKETS.md`. "Decode" means that there is no decoder today or that it reads the old layout.

| System | Change in the client |
|---|---|
| Login and lists | `[3, 4]` is now filled everywhere: EXP bar, class history, PvP values and byte 264 (this account has a bank). `[3, 12]` and `[3, 57]` carry quests. `[2, 12]` says that chat is locked |
| Actor states | `wStateInfo` of monsters has the original bits; the state of players is a `u64` |
| Movement | `[4, 3]` refuses with 1 map loading, 2 held, 3 may not run, 7 trading, 8 dead, 10 sitting, 12 siege, 13 stone: **stop the figure and use the position in the packet**. `[4, 30]`: another player stops. `[4, 29]` sets a place, type 4 after a jump that was too far. `[4, 27]` is 8 B |
| Attack | `[5, 6]` after a refused attack also stops the own figure: send a new `[4, 1]` to go on. `[5, 11]` counter attack. `[5, 23]`, `[5, 24]`, `[17, 16]`, `[17, 17]`, `[17, 24]`, `[17, 31]`, `[17, 114]` are new |
| Effect bullets | `[17, 99]` and `[17, 102]` ask, `[17, 100]`/`[17, 103]` answer, `[17, 101]`/`[17, 104]` for others |
| Vitals, level | EXP bar is `[11, 4]` (`u32`). `[11, 13]` is the speed of the equipment (`f32`), **not** EXP. `[11, 12]` SP while running. `[11, 5]` a class can be chosen. `[11, 10]` is `f64`. `[11, 20]`, `[11, 35]` equipment limits |
| Target | `[13, 26]` selects, `[13, 27]` answers with a code. Then `[13, 29]` (HP), `[13, 100]` and `[13, 112]` (effects) keep coming while something is selected. Stones, keeper and traps can be selected |
| Items | `[7, 1]` a loot box is free for all. `[7, 46]` set effect. `[7, 52]` new layout. Potions `[7, 8]` have codes, 25 means the gauge is full |
| Making | `[7, 29]` 22 B, `[7, 31]`, `[7, 32]` 37 B, `[7, 33]` 308 B, `[7, 35]` 30 B, `[7, 58]`, `[7, 61]`, `[7, 62]`. A Hero NPC result must be accepted by the player |
| Mining | Dig time comes from the server, `[14, 6]` ends the dig, `[14, 14]` closes the ore window |
| Auction | All of `[30, x]`. The item stays in the bag, **locked**, until it is sold or taken back |
| Guild, room, battle | All of `[27, x]`. A new guild has no master until the vote |
| Quests | `[24, 2]`, `[24, 4]`, `[24, 7]`, `[24, 8]`, `[24, 19]`, `[24, 111]` |
| Animus, MAU, tower, trap | `[22, 12]`, `[22, 14]`, `[23, 18]` (code 32), `[23, 21]`, `[23, 27]` thrown out of the unit (5 B), `[17, 30]` tower is back after login |
| Siege | `[28, 3]` 9 B and `[28, 6]` 6 B: another player opens or closes the siege kit |
| PvP and ranking | `[11, 11]`, `[11, 15]`, `[13, 18]` asks, `[13, 19]` and `[13, 20]` answer, `[13, 124]`, `[13, 125]`, `[13, 126]`, `[59, 5]`, `[12, 20]`, `[12, 22]` |
| Chip war | `[25, 1..29]`, `[25, 44]`, `[25, 45]`, `[13, 33]`, `[13, 34]`, `[17, 25]`, `[17, 36]`, `[17, 37]`. Stone HP is a rate x 10000. `[25, 25]` success is 50 |
| Council, vote, bomb | `[13, 101]` 222 B, `[13, 116]`, `[13, 117]`, `[13, 119]`, `[13, 121]`, `[13, 122]`, `[56, 1..17]`, `[56, 255]`, `[26, 2..7]`, `[26, 33]`, `[60, 0]`, `[60, 3..10]` |
| Recall, gate | `[7, 63]` uses the item (was `[3, 62]`), `[17, 33]` 19 B asks the player, who answers with `[17, 34]`; the caster gets `[17, 32]` 18 B, and `[17, 35]` only on an error; `[8, 7]`, `[8, 8]`, `[4, 170]` gate, `[8, 10]` |
| Portals | `[8, 2]` has the full list of refusals. The player must stand in the portal |
| Dungeon | `[35, 101..104]` hole (was `[3, 202]`, `[3, 203]`), `[35, 1..13]`, `[35, 16..19]` mission window, `[35, 202]`, `[35, 204]`, `[35, 206]`, `[35, 208]`, `[35, 211]`, `[35, 212]` |
| Cash shop | `[57, 0]` refused, `[57, 2]` real balance. The price comes from the server's table, never from the client |
| Social | `[2, 11]` announcements, `[31, 4]` buddy rows, `[16, 20..26]` party values, `[16, 30]` party loot, `[13, 27]`, `[13, 29]`, `[13, 103..105]`, `[13, 113]`, `[13, 114]` map mark |
| Ship | `[33, 1]` at login and on every change, `[33, x]`; portals answer 9, 11, 12, 14, 20, 21. The ship leaves every 30 minutes |
| Mining machines | Guild `[14, 16..41]`, personal `[14, 42..67]`. A personal machine is object kind 11, can be selected and attacked |
| Play time | `[13, 143]` at login, `[13, 144]` new fatigue, `[13, 146..149]` penalties |
| Events and points | `[11, 36]`, `[11, 37]` action points and golden box; `[57, 7..10]` sales of the cash shop |
| Items with an end | `[7, 71]` an item ended. `[7, 67]` answers a rename, codes 1, 2, 5, 7 to 10, 26, 48 |
| Extended bank | Storage 7, `[34, 26]`, slots 100 to 139 |
| Marks | `[13, 109]`, `[13, 110]` every 10 seconds, `[13, 111]` for party, guild and race |
| Place and look | `[8, 6]` region (`0xFF` none), `[4, 41]` shine, `[3, 39]` left the map; `[3, 31]` is always 68 B and `[3, 32]` 42 B |
| End of the connection | `[1, 16]` says why, just before the server closes: 0 staff, 1 account server, 2 world exit, 8 lock |
| Character list | `[1, 23]` is 74 B and always a refusal (50 or 57) |
| Staff | State bit 9: an observing game master. Only staff get packets about it |
| Fight | `[5, 24]` code 1: the shield was ignored. State bits 29 to 31, 41, 43 |
| Others | `[13, 123]` record of the race leaders, `[59, 1..4]`, `[59, 15]`, `[59, 17]`, `[7, 47]`, `[7, 48]` soccer ball, `[11, 30]` party EXP, `[11, 32]`, `[11, 34]` PC room, `[56, 13]`, `[56, 14]` |

All unknown packets must be **skipped with a log line**, never treated as an error: the length is in the head.
The bridge does that already (`ProtocolWarning`).

## 8. Kinds and serial numbers

| Kind | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 11 | 12 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Characters | Player | Monster | NPC | Animus | Tower | Holy stone | Holy keeper | Trap | Bomb | Automine | Bomb effect |

| Kind | 0 | 1 | 2 | 4 |
|---|---|---|---|---|
| Things on the ground | Item box | Dark hole | Parked MAU | Gravity stone |

The older contract had other numbers for 5 to 9. A target needs kind, index and serial; the index alone is
used again for the next object.

## 9. Data that the client needs

The server now reads the original tables, and the client must show the same numbers. `SynaptixData` should export:
`Quest.dat` and its nine event tables, the recipes (`ItemMakeData`, `ItemCombine`, `CombineTable`, box tables), `OreCutting.dat`,
the potion table with delays, the auction classes (division, class, subclass), set items with their level, dungeon tables, tower, trap
and siege kit tables, `exp.dat`.

## 10. Suggested order of work

1. Section 6 (wrong bytes), then keepalive.
2. Section 7: movement refusals, attack, vitals, items. These are seen in the first minute of play.
3. Quests, making, mining, auction, guild.
4. Animus, MAU, towers, dungeon, chip war, council.

Ask a test account to do each step on a server with the log on `debug`: a refused request writes one line with its code.

**Not tested:** nothing of stages 3 to 7 was played with a real client yet. The layouts come from the native source;
653 sizes were checked against the original, and the packets of 386 opcodes that the server really built in its tests have
the right size.
