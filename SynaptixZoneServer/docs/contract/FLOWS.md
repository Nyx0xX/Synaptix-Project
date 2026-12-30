# Message flows: what the client sends, what the server answers

Written on 2026-12-29 from the code of `synaptix-zoned`. For the people who build the Godot client.

| You want to know | File |
|---|---|
| **When** to send a message, what comes back, what a code means, what to show | this file |
| **Which bytes** are in a message | `PACKETS.md`, or `native_packets.json` for programs |
| Connection, encryption, order of work, mistakes in the bridge today | `GODOT_CLIENT_GUIDE.md` |

**Not tested with a real client.** The flows come from the server code, which follows the native 4.15 source.

## Contents

| Section | | Section | | Section | |
|---|---|---|---|---|---|
| 0 | Rules for every message | 12 | Making, upgrading, combining | 24 | Own mining machine |
| 1 | Connection | 13 | Shops | 25 | Quests |
| 2 | Login and character list | 14 | Class and level | 26 | Animus |
| 3 | Entering the world | 15 | Trade | 27 | MAU |
| 4 | Movement | 16 | Party | 28 | Towers, traps, siege kit |
| 5 | Changing the map | 17 | Buddies | 29 | Dungeon |
| 6 | Chat | 18 | Mail | 30 | Guild |
| 7 | Settings | 19 | Bank | 31 | Guild battle |
| 8 | Target and marks | 20 | Auction | 32 | Council, votes, play time |
| 9 | Fighting | 21 | Cash shop | 33 | War for the mine, bomb |
| 10 | Skills, forces, effects | 22 | Mining by hand | 34 | Staff and others |
| 11 | Items | 23 | Mining machine of a guild | 35 | Every message and its section |

## 0. Rules for every message

### How to read the tables

- `[7, 9]` is major 7, minor 9. The client sends the message in the first column. All others come from the server.
- `→` answer to the player who asked. `⇒` goes to the players around, or to the group that is named.
- **0 is success** when a table does not say something else. Only the codes other than 0 are listed.
- Names such as `wItemSerial` are the field names in `PACKETS.md`.
- "Silent" means: no answer at all.

### What the client must always do

1. **Change the screen when the answer comes, not when the request is sent.**
2. **Never lock a window for ever.** A request can be silent. Unlock after 3 seconds (cash shop: 30) and let the player try again.
3. Show unknown codes as "not possible (code n)" and write them to the log. Skip unknown messages.
4. Messages that the server sends by itself can come at any time, also between a request and its answer.
5. The first message must be `[1, 1]`. Anything else before it closes the connection.
6. A message of the wrong length in the lobby, in movement or in the link board closes the connection, after `[1, 16]`. Elsewhere it is dropped without a word.
7. Almost everything is silent before the character is loaded and in the map (`[3, 2]`).

### Requests that are dropped while trading or dead

There is no answer, so the client should not even send them.

| State | Dropped requests |
|---|---|
| Trading **or** dead | `[4, 26]` `[4, 28]` `[4, 31]`; all of major 5; `[7, 2]` `[7, 5]` `[7, 9]` `[7, 11]` `[7, 13]` `[7, 15]` `[7, 17]` `[7, 19]` `[7, 21]` `[7, 28]` `[7, 30]` `[7, 32]` `[7, 35]` `[7, 49]` `[7, 66]` `[7, 75]`; `[8, 1]` `[8, 3]`; `[12, 1]` `[12, 4]` `[12, 10]` `[12, 11]`; `[13, 21]`; `[14, 1]` `[14, 3]` `[14, 9]` `[14, 11]` `[14, 13]`; `[16, 1]` `[16, 3]` `[16, 4]` `[16, 6]` `[16, 9]` `[16, 11]` `[16, 13]` `[16, 15]` `[16, 17]` `[16, 28]` `[16, 31]` `[16, 34]`; `[17, 1]` `[17, 4]` `[17, 7]` `[17, 18]` `[17, 20]` `[17, 27]` `[17, 38]` `[17, 40]` `[17, 41]` `[17, 42]` `[17, 99]` `[17, 102]`; `[18, 1]` `[18, 4]`; `[22, 1]` `[22, 3]`; all of major 23; `[24, 17]` `[24, 20]`; `[28, 1]` `[28, 4]`; `[30, 3]` `[30, 23]` `[30, 30]`; `[34, 1]` `[34, 3]` `[34, 5]` `[34, 7]` `[34, 14]` `[34, 15]` `[34, 16]` |
| Trading | `[7, 7]`; `[13, 2]` `[13, 4]` `[13, 6]` `[13, 8]` `[13, 12]` `[13, 14]`; `[24, 3]` `[24, 9]`; `[27, 1]`; `[30, 9]` `[30, 11]` `[30, 32]` `[30, 34]`; `[34, 10]` `[34, 12]` `[34, 18]` `[34, 20]` `[34, 22]` `[34, 24]` |
| Dead | `[12, 17]` `[12, 19]` `[12, 21]`; `[13, 22]`; `[18, 10]` `[18, 13]` `[18, 16]` `[18, 19]` `[18, 22]`; `[22, 5]` `[22, 7]` |

### Numbers that come back everywhere

| Value | Meaning |
|---|---|
| Storage code | 0 bag, 1 worn equipment, 2 jewels and ammunition, 3 forces, 4 animus, 5 bank, 6 bag of the own mining machine, 7 extended bank |
| Item serial `0xFFFF` | No item |
| Object kind (`byID`) | 0 player, 1 monster, 2 NPC, 3 animus, 4 tower, 5 stone, 6 keeper, 7 trap, 8 bomb, 11 mining machine |
| Race | 0 Bellato, 1 Cora, 2 Accretia |
| Rates (`wHPRate` ...) | 0 to 10000 is 0 to 100 % |
| "locked" | The item is in the auction or in use: not movable, not sellable. Draw it grey |
| "played too long" | The play time limit of the account. See section 32 |

### Messages that keep other windows right

These can follow **any** action. Handle them once, in one place, and every window stays correct.

| Server sends | Meaning | Client does |
|---|---|---|
| `[20, 3]` | New amount of a stack (`dwNewDur`), 0 = gone | Set the amount, remove the item at 0 |
| `[7, 23]` | An item is gone | Remove it |
| `[7, 25]` | Durability changed | Set it |
| `[17, 15]` | An item was put in a storage | Add it |
| `[11, 9]` | An item as a reward (`byReason`: 2 quest or dungeon, 5 mail, 7 event, 9 PC room, others) | Add it, show a line |
| `[11, 19]` | Dalant and gold now, the full amounts | Set both |
| `[11, 2]` | HP, FP, SP, DP now | Set the gauges |
| `[11, 3]` `[11, 133]` | Highest HP, FP, SP; highest DP | Set the ends of the gauges |
| `[11, 14]` `[17, 13]` `[17, 12]` `[17, 14]` `[11, 12]` `[17, 114]` | One value: HP, HP, FP, SP, SP while running, DP | Set it |
| `[4, 25]` `[4, 41]` | State bits of a player (`dwSerial` may be yourself) | Set the figure: run, sit, combat, ride, siege, hidden, shine |

## 1. Connection

| Client sends | Server answers | Client does |
|---|---|---|
| `[101, 1]` one byte, after 2.5 s without sending | `[101, 2]` | Nothing. When the server sends `[101, 1]`, answer `[101, 2]` |
| `[102, 3]` four numbers, **5.0 to 5.1 s after** `[102, 2]` | Later a new `[102, 2]` | Too early or a wrong key: disconnected |
| `[1, 26]` ask the time | `[1, 27]` | 37 bytes as in the original: ret u8 (0), then nine i32: second, minute, hour, day, month (0 = January), year since 1900, day of the week (0 = Sunday), day of the year, summer time. Servers before 2026-12-29 sent 4 bytes (`u32` Unix time) |
| `[251, 10]` once after spawn (our own) | `[251, 4]` weather and time, `[251, 11]` settings | Read the wire mode. After this also accept `[251, 1]`, `[251, 2]`, `[251, 3]` at any time |

Server alone: `[1, 16]` the reason, just before it closes (0 staff, 1 account server, 2 world exit, 8 lock). `[29, 2]` paid time of
the account. `[29, 4]` asks for it again; silent when the account has no end date.
Keys: `[102, 3]` and `[18, 22]` use the same formula, all in `u32` with overflow:
`m = ((k2 + k0) - (k3 + k1)) * 313210060`, answer `[m^k0, m^k1, m^k2, m^k3]`.

## 2. Login and character list

Order: `[1, 1]` → `[1, 2]` → `[1, 8]` → `[1, 9]` → (password of the interface) → `[1, 14]` → `[1, 15]` → section 3.

| Client sends | Server answers | Codes | Client does |
|---|---|---|---|
| `[1, 1]` enter | `[1, 2]` | Not 0: refused, then closed. Closed without `[1, 2]`: no login ticket, wrong version, account already in, server full, not paid | Ok: send `[1, 8]`. Else back to the login screen |
| `[1, 8]` list | `[1, 9]` | Not 0: database error | Show up to 3 characters. `iLockType` per slot: 1 is moving to another server, 2 tournament: not playable |
| `[1, 10]` make | `[1, 11]` | 9 wrong slot or race, 10 slot used, other race already on the account, or the class is not a first class, 11 busy, 24 database, 25 name used, 47 name not allowed | Ok: add it to the list |
| `[1, 12]` delete | `[1, 13]` | 10 slot is empty, 74 is moving, 76 tournament, 24 database | Ok: clear the slot |
| `[1, 14]` choose | `[8, 5]` map and weather, then `[1, 15]` | 10 empty slot **or the password of the interface is missing**, 76 tournament, 24 database | Ok: keep `dwWorldSerial`: it is you in every later message. Load the map |
| `[1, 22]` bring back | `[1, 23]` | 50 not allowed, 57 not found. On this server always one of them | Show it. Wait 120 s before the next try |
| `[1, 6]` back to the list | `[1, 7]` | - | Clear the world, send `[1, 8]` again |
| `[1, 17]` tutorial | Silent | - | - |

After a good `[1, 9]` can come: `[2, 12]` the account may not chat, `[1, 21]` characters without a slot, `[13, 133]` the interface password.

### Password of the interface

| Client sends | Server answers | Codes | Client does |
|---|---|---|---|
| - | `[13, 133]` | `byInformType` 0 none set yet, 1 ask for it, 2 not needed | 0: offer to make one. 1: ask, and do not send `[1, 14]` before `[13, 130]` is 0 |
| `[13, 127]` make | `[13, 128]` | 1 shorter than 4 or the two are not equal | |
| `[13, 129]` enter | `[13, 130]` | 1 wrong, with the number of tries | **The 5th wrong try closes the connection** |
| `[13, 131]` change | `[13, 132]` | 1 old one wrong, too short or not equal | |
| `[13, 134]` answer the hint | `[13, 135]` | 1 wrong. 0: the password is in the answer | |

## 3. Entering the world

| Step | Client sends | Server answers |
|---|---|---|
| 1 | `[3, 1]` with 0 | `[3, 2]` when the player is in |
| 2 | `[3, 3]` base values | `[3, 4]` |
| 3 | `[3, 5]` bag and worn items | `[3, 6]` |
| 4 | `[3, 7]` masteries | `[3, 8]` |
| 5 | `[3, 9]` forces | `[3, 10]` |
| 6 | `[3, 11]` quests | `[3, 12]` running, `[3, 57]` done |
| 7 | `[3, 13]` special | `[3, 14]` MAUs (Bellato) or `[3, 15]` animus (the others) |
| 8 | `[3, 46]` link board, and the saved window places (from byte 101 on) | `[3, 45]` |
| 9 | `[3, 49]` macros | `[3, 50]` |
| 10 | `[3, 54]` bag of the mining machine | `[3, 55]` |
| 11 | Map is loaded: `[3, 1]` with the `byMapInMode` of the last move, 1 after a portal | `[3, 2]`, then everything in sight |
| 12 | `[27, 5]` guild, `[31, 3]` buddies, `[58, 3]` mail, `[13, 104]` | See their sections. Each is answered once per login |

`byMapInMode` over 8 closes the connection. The exact order of the first messages is in `portal_sequence.md` and
`GODOT_CLIENT_GUIDE.md` section 3. The list requests are silent when no character is loaded.

Things that appear, move and go. Keep one list with kind and serial as the key.

| Object | Appears | Is already there when you arrive | Moves | Goes |
|---|---|---|---|---|
| Player | `[3, 36]` | `[4, 9]`, moving `[4, 21]` | `[4, 4]`, stops `[4, 20]` `[4, 30]` | `[3, 22]`, other map `[3, 39]` |
| Monster | `[3, 16]` | `[4, 11]`, moving `[4, 22]` | `[4, 5]` | `[3, 24]` |
| NPC | `[3, 17]` | `[4, 12]` | - | `[3, 25]` |
| Animus | `[3, 18]` | `[4, 13]` | `[4, 7]` | `[3, 26]` |
| Tower | `[3, 19]` | `[4, 14]` | - | `[3, 27]` |
| Trap | `[3, 213]` | `[4, 168]` | - | `[3, 208]` |
| Item box | `[3, 20]` | `[3, 20]` | - | `[3, 28]` |
| Parked MAU | `[3, 21]` | `[4, 16]` | - | `[3, 29]` |
| Stone, keeper | `[3, 211]`, `[3, 212]` | `[4, 166]`, `[4, 167]` | Keeper like a monster | `[3, 209]`, `[3, 210]` |
| Mining machine | `[14, 45]` | `[14, 59]` | - | `[14, 65]` |
| Return gate | `[8, 7]` | `[4, 170]` | - | `[8, 8]` |
| Dark hole | `[35, 101]` | `[35, 104]` | - | `[35, 102]` |
| Gravity stone (guild battle) | `[3, 51]` | `[4, 171]` | - | `[3, 52]` |
| Goal zone, stone point | `[3, 53]` | `[4, 175]`, `[4, 172]` | - | End of the battle |

`[3, 24]` has two meanings: with a long body it is a list of item serials of a storage (`byStorageCode`, `byItemNum`), with 7 bytes a monster goes.

Looks of others: when `wEquipVer` in a message is not the one you know, ask `[3, 30]` (index, 0 part or 1 all) → `[3, 32]` part, `[3, 31]` all,
`[3, 33]` code 1 not there; silent when hidden. `[3, 34]` one part changed, `[3, 35]` somebody climbs in or out of a MAU, `[3, 61]` new name.

| Client sends | Server answers | Client does |
|---|---|---|
| `[3, 37]` revive, only when dead | `[3, 38]` place and vitals | `byZoneCode` 1: other map, load it and send `[3, 1]`. You leave a dungeon or a guild battle |
| `[3, 41]` leave the game | `[3, 42]` | Close after the answer |

Server alone: `[3, 23]` a player died. `[3, 48]` a player stands up again, `[3, 40]` it was you. `[3, 58]` a jade allows to revive on the spot.
`[3, 47]` you are the best of your race. `[3, 56]` delays of skills, `[3, 60]` delays of potions. `[12, 14]`, `[12, 15]` prices and tax of the race.

## 4. Movement

`[4, 1]`, `[4, 2]` and `[4, 19]` are scrambled with the login keys, and `dwSerial` must rise with every message.

| Client sends | Server answers | Client does |
|---|---|---|
| `[4, 1]` go (0 walk, 1 run, 2 booster; more closes) | `[4, 4]` to you and ⇒ the others. No `[4, 4]` when the target moved less than 10 units | Move the figure |
| | Refused: `[4, 3]` code and place, often `[4, 20]` | **Stop at the place in the message** |
| `[4, 2]` where I am, while walking | Silent when good, else `[4, 3]` | |
| `[4, 19]` stop | ⇒ `[4, 20]` | |
| `[4, 31]` walk, run or booster | `[4, 25]` | More than 2 closes |
| `[13, 21]` peace or combat, stand or sit | ⇒ `[4, 25]` | A value over 1 closes |
| `[13, 22]` gesture | ⇒ `[13, 23]` | Play it |

`[4, 3]` codes: 1 map still loading, 2 held by an effect, 3 may not run, 4 no ground there, 5 no SP or booster, 6 not in this state, 7 trading, 8 dead,
10 sitting, 11 jumped too far (over 100 units; 200 for `[4, 2]` and `[4, 19]`), 12 siege kit is open, 13 stunned.
`[4, 32]` and `[4, 33]` do nothing. A move stops mining (`[14, 4]`).

Server alone: `[4, 34]` which town you stand in, `[8, 6]` region (`0xFF` none), `[4, 29]` moved by the server, `[4, 30]` somebody stopped.

## 5. Changing the map

Every change of the map has the same end:

1. `[8, 5]` map and weather of the new place.
2. The answer of what you did, with map and place: `[8, 2]`, `[3, 38]`, `[4, 27]`, `[4, 29]`, `[25, 25]`, `[27, 105]`, `[27, 107]`, `[35, 204]`, `[35, 206]` or `[35, 208]`.
3. The client clears all objects, loads the map and sends `[3, 1]`.
4. The server sends `[3, 2]` and what is in sight.

It also calls the animus back (`[22, 4]`), ends a trade and stops mining.

| Client sends | Server answers | Client does |
|---|---|---|
| `[8, 1]` portal, up to 3 items to use | `[8, 2]` | Codes below. 0: change the map |
| `[8, 9]` return gate (`wGateInx`) | `[8, 2]` or `[8, 10]` | `[8, 10]`: 1 no gate, 2 the owner left, 3 too far (100), 4 not in the party, 6 guild battle |
| `[4, 26]` home item | `[4, 27]` | 0: change the map |
| `[8, 3]` save the return point | `[8, 4]` | |
| `[4, 28]` go to a player | `[8, 2]` | Staff only |
| `[33, 5]` new ship ticket (serial) | `[33, 6]` | 1 not aboard, not anchored, wrong ticket, 14 level |

`[8, 2]` codes: 1 not in the map or dead, 2 trading, 3 sitting, 4 siege, 5 no such portal, 6 other race, 7 not standing in the portal, 8 leads nowhere now,
9 the ship is sailing, 11 the ship is at the other port, 12 no ship ticket, 14 level too low, 15 other map of the dungeon, 16 not the leader, 17 closed,
18 the party is not together, 19 guild battle, 20 ticket or material missing, 21 level for the ticket, 23 level of the map.

Server alone: `[33, 1]` ship state (anchored, hurry, direction, seconds), `[33, 2]` put ashore, `[33, 3]` a ticket was used, `[33, 4]` tickets left at an NPC,
`[59, 1]` Elan is closing (0 soon, 1 you were moved, 2 no right to be there).

## 6. Chat

| Client sends | Who hears it |
|---|---|
| `[2, 2]` normal | ⇒ `[2, 10]` type 1, three sectors around. Other race: `bFiltering` 1 and no text, show a stranger's bubble |
| `[2, 3]` whisper | `[2, 10]` type 2 to both (12 from staff). Else `[2, 4]`: 0 not found, 1 blocks you |
| `[2, 101]` whisper to up to 4 | `[2, 102]`; per name that failed `[2, 103]`: 1 not found, 2 blocks, 3 other race, 4 yourself, 5 twice |
| `[2, 5]` party | `[2, 10]` type 3 |
| `[2, 99]` guild, 0 = all or a member serial | `[2, 11]` type 7 or 8. Else `[2, 100]`: 202 not in a guild or no such member, 207 not online |
| `[2, 11]` map | `[2, 10]` type 9 |
| `[2, 6]` and `[2, 8]` council to the race | `[2, 11]` type 4 |
| `[2, 12]` council | `[2, 11]` type 10 |
| `[2, 13]` committee of the guild | `[2, 11]` type 11 |
| `[2, 14]` council and guild masters | `[2, 11]` type 13 |
| `[2, 16]` everybody of the race | `[2, 11]` type 14 |
| `[2, 104]` cry of the race boss | `[2, 11]` type 18 |
| `[2, 20]` trade, costs 1,000 dalant | `[2, 11]` type 19, `[12, 13]` new money |
| `[2, 1]` `[2, 7]` `[2, 9]` `[2, 105]` staff | `[2, 10]` type 0, type 5, `[2, 14]` |
| `[2, 17]` `[2, 18]` `[2, 19]` set a greeting (staff, race boss, guild master) | Silent. Players hear it at login: `[2, 11]` types 15, 16, 17 |
| `[2, 10]` `[2, 15]` hear map chat, hear all chat | Silent. Settings of this session |

A normal line that starts with `%` is a staff command; the answer is a system line (`[2, 10]` type 0) that ends with OK, FAIL or ERROR.
Speaking is silent when the chat is locked (`[2, 12]`) or the race punished you (`[13, 117]`). `[2, 15]` from the server is a copy of chat for staff.
The size byte is the length of the text; the text ends with a zero byte.

## 7. Settings that are only saved

No answer. Send them when the player changes something, not every frame.

| Client sends | What |
|---|---|
| `[13, 16]` | Places of the items in the bag |
| `[13, 17]` | Link board, 50 places. A place over 49 or a kind over 6 **closes the connection**; empty is `0xFF` in the kind |
| `[13, 25]` | Windows |
| `[13, 36]` | Macros |
| `[13, 30]` `[13, 31]` `[13, 32]` `[13, 35]` | Block party requests, whispers, trades, guild battle messages |
| `[34, 9]` | Place of an item in the bank |

## 8. Target and marks

| Client sends | Server answers | Client does |
|---|---|---|
| `[13, 26]` select | `[13, 27]`: 1 not there, 2 dead, 3 other serial, 4 hidden | 0: open the target window |
| `[13, 28]` let go | Silent | |
| `[13, 106]` mark for a group (0 party, 1 guild, 2 race; leader only) | ⇒ `[13, 107]`: 1 none, 2 dead, 3 other serial, 4 NPC or hidden. Members also `[13, 111]` name | Draw the mark |
| `[13, 108]` take the mark off | ⇒ `[13, 109]` | |
| `[13, 113]` mark a place on the map | ⇒ `[13, 114]`: 1 not the leader, 2 wait `byRemain` s, 3 race mark only in the mine, 4 no war, 5 no ground | Show it 60 s |

While something is selected: `[13, 29]` HP, `[13, 100]` effects on a monster, `[13, 112]` effects on a player. `[13, 110]` every 10 s where a mark is that you cannot see.
`[13, 99]` anger list, staff only.

## 9. Fighting

| Client sends | Server answers (you and ⇒ all around) | Notes |
|---|---|---|
| `[5, 1]` normal attack | `[5, 7]` | Ammunition serial, or `0xFFFF` |
| `[5, 2]` skill | `[5, 8]` | `byID` `0xFF`: at a place on the ground |
| `[5, 3]` force | `[5, 9]` | `wForceSerial` is the **item serial** from `[3, 10]` |
| `[5, 4]` MAU | `[5, 10]`, to you `[5, 22]` bullets left | Only while riding |
| `[5, 55]` siege | `[5, 122]` | Siege kit must be open |
| `[5, 5]` shot at nothing | `[5, 12]` | Costs a bullet |

Refused: `[5, 6]` with a **signed** byte. You also stop walking: send a new `[4, 1]` to go on.

| Code | Meaning | Code | Meaning |
|---|---|---|---|
| -3 | Too far | -30 | Force is locked |
| -5 | Too fast | -31 | In a town |
| -6 | No good target | -33 | No siege kit |
| -9 | Wrong weapon | -34 | Siege kit is not open |
| -14 | Mastery too low | -35 | Siege kit is empty |
| -15 | Class skill not known | -36 | Outside the map |
| -16 | No such force | -37 | Not possible in your state |
| -17 | No ammunition | -38 | You are hidden |
| -21 | Riding; for `[5, 4]`: not riding | -41 | Flying |
| -24 | Class | -42 | Your own animus |
| -25 | Not enough HP, FP or SP | -50 | Cannot be attacked |
| -26 | Wrong siege bullet | -60 | Siege kit still opens |
| -27 | Launcher | -63 | No effect bullet |
| -29 | Ammunition is locked | | |

What can follow a hit:

| Server sends | Meaning |
|---|---|
| `[5, 11]` | The target hits back |
| `[5, 24]` | 0: hit back worked, 1: the shield was ignored |
| `[5, 21]` | Ammunition left |
| `[3, 43]` `[3, 44]` | A mastery rose; the force item gained experience |
| `[17, 16]` | Stagger: play it, no walking for a moment |
| `[17, 31]` | HP were stolen |
| `[5, 23]` | HP of the MAU |
| `[5, 25]` | A player blew up |
| `[5, 15]` `[5, 151]` `[5, 152]` | A tower, the keeper or a trap hits |
| `[11, 151]` `[11, 152]` `[11, 153]` `[11, 154]` | A monster changes its state, turns, hunts somebody (-1: an animus or a tower), says something |
| `[11, 4]` `[11, 30]` | EXP bar; EXP from the party |
| `[11, 1]` | Level up, also of players around |
| `[11, 10]` `[11, 11]` `[11, 15]` | PvP points, PvP cash, PvP cash of today |
| `[13, 124]` `[13, 125]` `[13, 126]` | PvP score of today, its end, one kill |
| `[59, 5]` | Why a kill paid nothing: 3 this player killed you before, 4 you killed this player before, 9 not a PvP map |

## 10. Skills, forces, effects

| Client sends | Answer to you | ⇒ Around |
|---|---|---|
| `[17, 1]` force | `[17, 2]` code, new experience of the force | `[17, 3]` |
| `[17, 4]` skill | `[17, 5]` | `[17, 6]` |
| `[17, 7]` class skill | `[17, 8]` (2 bytes; the 6 byte form is a class change, section 14) | `[17, 9]` |
| `[17, 99]` throw an effect bullet | `[17, 100]` | `[17, 101]` |
| `[17, 102]` the same from a MAU | `[17, 103]`, `[5, 22]` | `[17, 104]` |
| `[17, 110]` end an own helpful effect (our own) | `[17, 11]`, silent when there is none | |

| Code | Meaning | Code | Meaning |
|---|---|---|---|
| 1 | No such force | 15 | Class skill not known |
| 2 | No target | 16 | Class |
| 3 | Mastery | 17 | Item locked |
| 4 | Race | 18 | In a town |
| 5 | Wrong target | 19 | No bullet (throwing) |
| 6 | Not enough HP, FP, SP | 20 | Bullet locked (throwing) |
| 7 | Sealed, or too many curses | 21 | Switched off by a potion or the map; throwing: no gun |
| 8 | No effect | 22 | No cloak; throwing: wrong weapon |
| 9 | Too early | 23 | Not riding (throwing) |
| 10 | Target is immune | 24, 25, 26 | Stunned or asleep, hidden, about to blow up |
| 11 | A stronger one runs | 28 | Flying |
| 12 | Still running | 29, 30, 31 | The monster got used to it: a little, more, a lot |
| 13 | Cannot be given, or combat mode | 34 | Grade |
| 14 | Riding | 243, 255 | Same effect runs, failed |

Effects: `[17, 25]` one starts on you, `[17, 10]` on a player around, `[17, 11]` ends, `[17, 24]` new times left, `[17, 17]` the newest effect of somebody
(draw this one). `[17, 17]` with 1 byte is your own PvP grade.

### Calling somebody to you

1. Caller: `[17, 40]` force, `[17, 41]` skill or `[17, 42]` class skill, with a name. Or the item: `[7, 63]`. Answer as for the force, the skill or the potion.
2. The other one gets `[17, 33]` with a number and the name. Show yes and no.
3. The other one: `[17, 34]` with the number and **0 yes, 1 no**.
4. Yes: the other one is moved (`[4, 29]`, section 5). The caller gets `[17, 32]`, the other one `[17, 35]` only on an error.

Codes of `[17, 32]` and `[17, 35]`: 3 no target, 4 refused, 5 too late, 6 wrong answer, 9 guild battle, 10 carries the stone, 11 not on this map, 12 the caller left,
13 the target left, 17 no such name, 18 combat mode, 19 level, 20 carries the ore, 21 loading, 22 caller is in a dungeon, 23 closed, 25 other battle, 26 siege.
`[17, 43]` a teleport failed (code, map). `[17, 45]` you cannot act for a moment after a recall potion: 1 starts, 0 ends.

## 11. Items

| Client sends | Server answers | Codes |
|---|---|---|
| `[7, 2]` pick up; `wAddSerial` = stack to add to | `[7, 3]` new item or `[7, 4]` on the stack | 4 gone, 5 belongs to another, 6 too far (100), 8 MAU key, 9 too fast (0.4 s), 11 bag full, 16 played too long |
| `[7, 5]` throw away | `[7, 6]`, ⇒ `[3, 20]` | 2 no item, 4 locked or not allowed |
| `[7, 7]` potion, on you or another | `[7, 8]` gauges and number left; the other gets `[7, 108]` | Table below |
| `[7, 9]` wear | `[7, 10]` | 2 no item, 3 not equipment, 7 not allowed, 10 locked |
| `[7, 11]` jewel or ammunition; `wChangeSerial` = the one to replace | `[7, 12]` | 2 no item, 3 wrong kind, 4 not allowed, 5 no free place, 6 other kind than the old one, 8 stunned, 10 locked |
| `[7, 13]` take off | `[7, 14]` | 2 no item, 3 bag full, 11 locked |
| `[13, 2]` force in or out, `[13, 4]` animus in or out | `[13, 3]`, `[13, 5]` | 1 item, 2 the other item, 3 not the same kind, 4 have it already, 5 no room, 7 class, 8 no such animus, 11 locked, 12 not on this map |
| `[13, 6]` split a stack, potions `[13, 12]` | `[13, 7]`, `[13, 13]` | 1 not found, 2 not a stack, locked or amount, 3 no room |
| `[13, 8]` merge stacks, potions `[13, 14]` | `[13, 9]`, `[13, 15]` | 1 source, 2 target, 3 different, locked, amount or full |
| `[7, 21]` bigger bag | `[7, 22]` | 2 no item, 3 not a bag or locked, 4 has five |
| `[7, 45]` set effect on or off | `[7, 46]` | 1 = switched off, 2 no such set, 3 parts missing, 4 wrong tier, 6 was not on, 8 changed |
| `[7, 26]` win back lost EXP | `[7, 27]` percent as a signed byte | -1 nothing lost, -2 not in the map, -3 dead, -4 sitting, -5 siege, -6 item, -7 stunned, -9 locked or level, -10 nothing to win back |
| `[7, 37]` firework | `[7, 38]`, ⇒ `[7, 39]` | -2 dead, -5 riding, -6 stunned, -7 item, -8 locked |
| `[7, 46]` ball | `[7, 47]`, ⇒ `[7, 48]` | 1 map, 2 dead, 3 sitting, 4 siege, 5 riding, 6 stunned, 7 item, 8 locked |
| `[7, 49]` detector | `[7, 50]` delay, then `[7, 52]` pages | 1 no item, 2 not a detector, 3 dead, 4 locked, 6 riding, 7 siege, 8 wait, 9 failed, item used up, 10 table |
| `[7, 51]` next page, while `bEnd` is 0 | `[7, 52]` | Silent when the detector ran out |
| `[7, 59]` item that calls an NPC window | `[7, 60]` | 1 no item, 2 wrong item, 3 table, 4 empty, 5 guild battle, 6 sitting, 7 siege, 8 riding, 9 dungeon, 10 not in the map, 11 dead, 12 stunned, 13 played too long |

After wearing or taking off come `[11, 3]`, `[11, 2]`, `[11, 13]` SP use, `[11, 20]` resistances, `[11, 35]` level limits, and ⇒ `[3, 34]`. The client
counts the parts of a set itself and asks with `[7, 45]` after each change and once at login.
After a good `[7, 60]` open the NPC window and set the field `bUseNPCLinkIntem` to 1 in its requests.

`[7, 52]` kinds: 0 own race, 1 own boss, 2 enemy, 3 enemy boss, 4 boss monster.

| Potion code | Meaning | Code | Meaning |
|---|---|---|---|
| 2 | No item | 27 | Only in combat mode |
| 3 | Not a potion | 28 | Only in peace mode |
| 6 | Dead | 29 | The target is not dead |
| 7 | Riding | 30 | Has the third potion place already |
| 9 | Wait | 31 | A stronger one runs |
| 11 | Locked | 35, 36 | No race effect to remove, or it is too high |
| 14 | Carries the gravity stone | 37 | Not on this map |
| 17 | Still in chaos | 45 | Carries the ore of the war |
| 18 | Class reset failed | 46 | Nothing to heal |
| 19, 20 | Wrong target, too far | 47 | Nothing to cure |
| 21 | Already full | 23 | No after-effect to remove |
| 25 | Failed, gauge is full, or level | | |

Server alone: `[7, 1]` a box is now free for all. `[7, 53]` the detector still waits. `[7, 71]` an item reached its end and is gone. `[7, 109]` a potion effect ended.
`[7, 110]` time left with a third potion place. `[7, 58]` fanfare for a rare item (0 upgrade, 1 combine, 2 box, 3 found, 4 dungeon, 5 quest, 6 made).
`[13, 149]` golden box (1 bought, 2 starter, 3 found, 4 mined, 5 combined).

### Changing the name

1. `[7, 66]` `bChange` 0 with the name → `[7, 67]` 0: the name is free. Ask "are you sure?".
2. `[7, 66]` `bChange` 1 → `[7, 67]` 0: done. You leave party and guild. ⇒ `[3, 61]`, buddies `[31, 17]`.

Codes: 1 no item, 2 dead, 5 not a good name, 7 guild master, 8 council member, 9 wrong potion, 10 name used, 26 database, 48 no name, and the potion codes.

## 12. Making, upgrading, combining

| Client sends | Server answers | Codes |
|---|---|---|
| `[7, 15]` make from a recipe | `[7, 16]`, then `[17, 15]` item | 1 no tool, 2 not a tool, 3 bag full, 4 material missing, 5 amount, 6 not enough, 7 not at a making place, 8 wrong material, 10 locked, 11 race, 12 recipe, 13 mastery, **100 failed, materials gone** |
| `[7, 17]` upgrade | `[7, 18]` | 1 talic missing, 2 not a talic, 5 no item, 6 jewel missing, 7 not a jewel or twice, 8 dazed, 9 cannot be upgraded, 10 highest level, 11 talic does not fit, 13 locked, **100 failed, 101 failed and all talics lost, 102 item destroyed** |
| `[7, 19]` take a talic out | `[7, 20]` | 1 no stone, 2 wrong stone, 3 no tool, 4 not a tool, 5 item, 7 dazed, 9 not possible, 12 level is 0, 13 locked |
| `[7, 28]` combine at an NPC | `[7, 29]` item, fee, money | 3 bag full, 4, 5, 6, 8, 10 as for making, 11 race, 12 recipe, 14 money, 15 points |
| `[7, 30]` open a box or exchange | `[7, 31]` item | 3 bag full, 4 no item, 10 locked, 12 cannot be exchanged, 21 level |
| `[7, 75]` talics to crystals | `[7, 76]` amounts left, items `[11, 9]` | 3 bag full, 4 item, dead or locked, 5 amount or twice, 8 table, 16 do not fit, 17 empty list |

A success is `[7, 18]` 0: the client raises the level itself. Used talics come as `[20, 3]` or `[7, 23]`. The result of a recipe or box with an end time comes in
`[7, 61]` and `[7, 62]` instead of `[7, 29]` and `[7, 31]`. `[7, 34]` staff: shows the making window.

### Combining at a Hero NPC, two steps

1. `[7, 32]` recipe, up to 5 places, and `clientTimeSerial`, which must be larger every time (else silent) → `[7, 33]`. Codes: 1 recipe, 2 race, 3 money, 4 material missing, 5 locked, 6 amount, 8 wrong material, 9 not enough, 12 cannot be combined, **17 an earlier result still waits**.
2. The materials are gone now. `byDlgType`: 0 the player chooses, 1 the player gets all, 2 it failed. Show the list in `ItemBuff`.
3. For 0 and 1: `[7, 35]` with the **same** `byDlgType` and `dwCheckKey`, and the chosen numbers → `[7, 36]`: 14 nothing waits, 15 wrong key or type. The items come as `[11, 9]`; what does not fit in the bag falls on the ground.
4. For 2 (failed) nothing waits. Do not send `[7, 35]`; `ItemBuff` lists what was lost.

**A `[7, 35]` with a wrong key or type loses the result: the server drops it after any answer.** Without step 3 the next `[7, 32]` answers 17.
A result that waits is sent again after a login: `[7, 33]`.

## 13. Shops

| Client sends | Server answers | Client does |
|---|---|---|
| `[12, 8]` list of shops | `[12, 9]` index and place | Used by all requests as `dwStoreIndex` |
| `[12, 17]` limited goods, when the window opens | `[12, 18]` | Show the numbers left |
| `[12, 1]` buy | `[12, 2]` new money, points and items, or `[12, 3]` | |
| `[12, 4]` sell | `[12, 5]` (`bSucc` **1 is success**) | |
| `[12, 10]` dalant to gold, `[12, 11]` gold to dalant | `[12, 13]`: 1, 3 not enough with the 10 % fee, 2 limit, 13 too far from the bank NPC | |
| `[12, 19]` what talics give back | `[12, 20]` 14 values | |
| `[12, 21]` pay back negative PvP cash with talics | `[12, 22]`: 1 item, 2 nothing to pay back; `[11, 11]` | |
| `[12, 23]` coupon of the PC room | **Not in this server.** Do not send it | |

Codes of `[12, 3]` and `[12, 5]`: 1 no such shop or other map, 2 race, 3 too far (100), 4 no room, 5 place, 6 the shop does not do this, 7 may not wear it or has it,
8 not in the bag, 9 MAU key, 10 locked, 11 twice, 12 amount, 13 dalant, 14 gold, 15 cannot be sold, 16 ship tickets, 17 goods or amount, 18 money limit, 19 sold out,
21 PvP cash, 23 played too long, 25, 26, 27 action points of kind 0, 1, 2, 29 only the race boss, 30 only the race that won, 31 no box of the leader left.

## 14. Class and level

| Client sends | Server answers | Codes |
|---|---|---|
| `[11, 28]` can I choose? | `[11, 29]` 0 yes | 1 level, 3 all done |
| `[11, 6]` choose a class, reward or `0xFF` | `[11, 7]`, ⇒ `[17, 8]` (6 bytes) | 1 level, 2 not from your class, 3 three times done, 4 choose a reward, 5 bag full |
| `[11, 26]` price of a reset | `[11, 27]` | |
| `[11, 24]` reset, type 0 | `[11, 25]` | 1, 2 no first class, 3 gold, 4 MAU is out, 5 animus is out, 6 this type does not work |
| `[11, 33]` gifts of the PC room, after `[11, 32]` | `[11, 9]` items or `[11, 34]`: 1 bag full | |

Server alone: `[11, 5]` a class can be chosen: show the button. `[11, 36]` action points of one kind, `[11, 37]` all three at login.
`[59, 2]` gift of an event at login: 0 you got it, 1 bag full, 2 the old gift was taken back.

## 15. Trade between two players

| Step | A sends | A gets | B gets |
|---|---|---|---|
| 1 | `[18, 1]` ask | `[18, 2]`: 1 busy, 2 too far (100), 3 not possible, 23 you or 24 the other played too long. `[59, 4]` 3: a jade forbids it | `[18, 3]` question |
| 2 | (B sends `[18, 4]` for yes; for no send nothing) | `[18, 6]` start | `[18, 6]` start, or `[18, 5]`: 1 gone, 2 busy, 3 other place, 4 nobody asked, 5 too far, 6 not on this map, 23, 24 |
| 3 | `[18, 13]` add an item | `[18, 14]` | `[18, 15]` item and free places |
| 3 | `[18, 16]` take it out | `[18, 17]` | `[18, 18]` |
| 3 | `[18, 19]` money: 0 dalant, 1 gold | `[18, 20]` | `[18, 21]` |
| 4 | `[18, 10]` lock | `[18, 11]` | `[18, 12]` |
| 5 | `[18, 22]` OK, with the four keys worked out from **your** `[18, 6]` (formula in section 1) | `[18, 23]` | `[18, 24]` |
| 6 | Both sent OK | `[18, 25]` new money, first new serial | `[18, 25]` |
| - | `[18, 7]` cancel | `[18, 8]` | `[18, 9]` |

- **Any refused step in 3, 4 or 5 closes the trade for both: `[18, 26]`.** Check the rules in the client first: both must be locked before OK.
- In `[18, 25]` the items you got have the serials `wStartSerial`, +1, +2 ... in the order they were added.
- Moving to another map, dying or leaving also sends `[18, 26]`.

## 16. Party

| Client sends | Server answers | Notes |
|---|---|---|
| `[16, 1]` invite (index) | The other one gets `[16, 2]` | Refusals: `[16, 66]` level gap over 10, `[59, 4]` 1 jade, `[13, 147]` played too long. Everything else is silent |
| `[16, 3]` yes to an invitation | You: `[16, 7]` everybody, then `[16, 19]` per member. The others: `[16, 8]` | For no, send nothing |
| `[16, 4]` ask a leader to join | The leader gets `[16, 5]` | |
| `[16, 6]` leader says yes | As for `[16, 3]` | |
| `[16, 31]` invite by name from anywhere | `[16, 32]`: 0 asked, 1 no such name, 2 other race, 3 not possible, 4 in a party, 5 level, 6 blocks, 7 party locked, 8 not the leader, 10 refused | |
| `[16, 34]` answer to `[16, 33]`: **0 is yes** | As for `[16, 3]` | |
| `[16, 9]` leave | ⇒ `[16, 10]` serial; `0xFFFFFFFF` failed | |
| `[16, 11]` throw out | ⇒ `[16, 12]` | Leader only |
| `[16, 13]` end the party | `[16, 14]` **1 is success** | Leader only |
| `[16, 15]` new leader | ⇒ `[16, 16]` | Put the new leader in front |
| `[16, 17]` lock | ⇒ `[16, 18]`, `0xFF` refused | |
| `[16, 28]` who gets the loot, 0 to 2 | ⇒ `[16, 29]`, `0xFF` refused; silent when nothing changes | |

Server alone, about members: `[16, 20]` HP, `[16, 21]` FP, `[16, 22]` SP (rates), `[16, 23]` level, `[16, 24]` map and place, `[16, 26]` effect on or off, `[16, 30]` who picked up what.

## 17. Buddies

| Client sends | Server answers | Codes |
|---|---|---|
| `[31, 3]` list, once per login | `[31, 4]` rows: name length, name, serial, online, and if online map and region | |
| `[31, 8]` ask | The other one gets `[31, 11]`. Refused: `[31, 10]` | 1 your list is full, 2 already in it, 3 not found, 4 the other list is full, 7 other race |
| `[31, 12]` answer yes or no | `[31, 13]` to both, `[31, 5]` places | 5 nobody asked, and the codes above |
| `[31, 15]` remove | `[31, 16]` | 6 not in the list |

Server alone: `[31, 1]` online, `[31, 2]` offline (also when the other one removed you), `[31, 5]` new place, `[31, 17]` new name.

## 18. Mail

Costs 5 gold. Gold only, no dalant.

| Client sends | Server answers | Codes |
|---|---|---|
| `[58, 3]` list, once per login | One `[58, 4]` per mail. No mail: silent | |
| `[58, 1]` send; no item = serial `0xFFFF` | `[58, 2]` | 2 cannot be given away, 3 item, 4 gold, 5 amount, 6 locked, 8 dead, trading, or empty name or title, 9 no such receiver, 10 mail box full, 13 other race, 15 too much gold, 17 you or 18 the receiver played too long |
| `[58, 5]` read | `[58, 6]` | Else `[58, 10]` 11 |
| `[58, 9]` take item and gold | `[11, 9]`, `[11, 19]`, then `[58, 10]` | 11 no such mail, 12 nothing attached, 14 bag full, 15 too much gold |
| `[58, 11]` delete | `[58, 12]` | 11 no such mail. **Item and gold in it are lost: ask first** |
| `[58, 14]` confirm a mail that came back | `[58, 15]` always 11 | This server never sends a mail back |

Server alone: `[58, 4]` a new mail.

## 19. Bank

Stand near a bank NPC, else code 13. The first opening makes the account's bank.

| Client sends | Server answers | Codes |
|---|---|---|
| `[34, 24]` price of a new bank | `[34, 25]`: 0 free, 1 costs money, 2 has a bank | |
| `[34, 1]` make, password 2 to 12 letters, hint | `[34, 2]`, then `[34, 4]` | 3 length, 5 has a bank, 6 money (100,000 dalant) |
| `[34, 3]` open with the password | `[34, 4]` items and money | 1 password, 2 no bank |
| `[34, 5]` new password | `[34, 6]` | 1, 3, 14 not open |
| `[34, 7]` more places (500,000 dalant) | `[34, 8]` | 4 largest size, 6 money |
| `[34, 14]` put in or take out | `[34, 17]`, `byCase` 0 | Below |
| `[34, 15]` swap | `[34, 17]`, `byCase` 1 | Below |
| `[34, 16]` onto a stack | `[34, 17]`, `byCase` 2 | Below |
| `[34, 10]` merge in the bank, potions `[34, 12]` | `[34, 11]`, `[34, 13]` | 3 not a stack, 4, 8, 9 amount, 5 not found, 6 different, 11 locked, 14, 23. `[34, 13]` has these as negative numbers when below 13 |
| `[34, 18]` money: 0 put in, else take out | `[34, 19]` | 6, 13, 14, 19 most you may carry, 20 most in the bank, 21 input |
| `[34, 20]` which hint? | `[34, 21]` | 2 no bank, 13 |
| `[34, 22]` answer the hint | `[34, 23]` with the password | 2, 13, 15 wrong answer |

Codes of `[34, 17]`: 6 money, 7 amount, 8 no room, 9 no item, 10 locked, 11 not a stack, 12 other item, 13 too far, 14 not open, 17 other race or not at the own base,
18 cannot be stored, 23 the item has an end time, 44 not from the worn items. `dwConsumDanlant` is what it cost, or would have cost.
`[34, 26]` an item made the bank bigger (2, 4: refused as above).

## 20. Auction

Go to the NPC, or set `bUseNpcLink`. The item stays in the bag, **locked**, until it is sold or taken back.

| Client sends | Server answers | Client does |
|---|---|---|
| `[30, 23]` tax | `[30, 24]` | |
| `[30, 32]` search, page, `dwVer` from the last answer | `[30, 33]`: 2 too far, 3 no such group, 10 nothing changed since `dwVer`, 62 empty, 63 no such page | At 10 keep the list |
| `[30, 3]` offer | `[30, 28]` or `[30, 29]`. Silent for an unknown item table or over 99 pieces | Lock the item. A part of a stack gets the new serial `wSepaSerial` |
| `[30, 9]` new price | `[30, 10]` | |
| `[30, 11]` take back | `[30, 12]` | Unlock it |
| `[30, 30]` buy up to 10, with the prices shown | `[30, 31]`: whole order 2, 51, 52, or `0xFF` = bought in part; else a code per line | Search again at 40, 41, 44, 52 |
| `[30, 34]` offer again or take back after the end | `[30, 37]`, code per line: 0 done, 8 not found, 99 cannot be offered again, item is unlocked, 203 not ended | |

| Code | Meaning | Code | Meaning | Code | Meaning |
|---|---|---|---|---|---|
| 2 | Too far from the shop | 22 | Price | 42 | Bag full |
| 3 | Cannot be traded | 23 | A force item | 43 | Buyer has no money |
| 6 | Your list is full | 25 | Other item under this serial | 44 | Price changed |
| 8 | Not found | 32 | Other race | 51 | No such group |
| 9 | Wrong item | 34 | Seller money, for the fee | 52 | Your list is old |
| 13 | No room to split | 35 | Not with this account | 62, 63 | Empty, no such page |
| 14 | Cash item, or not offered | 37 | Seller item | 70 | No serial left |
| 15 | Locked | 39 | Your own item | 201 | Not enough money |
| 17 | Amount | 40 | Sold already | 203 | Not ended yet |
| 21 | Staff | 41 | Ended | 204 | Played too long |

Server alone: `[30, 9]` sold, with the money. At login `[30, 25]` own offers, `[30, 26]` sold while you were away. `[30, 27]` an offer ended, `[30, 38]` ended
offers that can go on: ask the player and send `[30, 34]`. `[30, 39]` tax. An offer runs 72 hours.

## 21. Cash shop

| Client sends | Server answers | Client does |
|---|---|---|
| `[57, 1]` when it opens | `[57, 2]` balance and running sales | |
| `[57, 3]` buy; send price and discount **exactly as shown** | `[57, 4]` items and new balance, or `[57, 0]` | Can take some seconds. Silent when dead |

`[57, 0]`: 1 tables, 4 not for sale, 5 price differs, 6 amount, 7 discount differs, 11 item, 12 race or sex, 13 balance, 16 bag full, 18 the sale is over, 19 coupon does
not fit, 20 no coupons during a sale, 21 sold out, 22 the limited sale is not running. At 5, 7 and 18 send `[57, 1]` again.

Server alone: `[57, 7]` discount, `[57, 8]` event (1 waits, 2 runs, 3 half an hour left, 4 five minutes left, 5 over), `[57, 9]` event with conditions,
`[57, 10]` pieces left. `[59, 17]` at login: how the shop is paid.
Coupons: at most 3; two need the same percent.

## 22. Mining by hand

1. `[14, 1]` vein, ore, battery → `[14, 2]`. Show the bar.
2. `[14, 6]` after each dig: ore, wear of the tool, battery. Not 0: it ended.
3. For the next dig send `[14, 1]` again. To stop: `[14, 3]` → `[14, 4]`. A move also stops it.

`[14, 2]`: 1 no such vein, 2 not standing at it, 4 no tool, 5 wrong tool, 7 digging already, 8 battery, 9 ore, 12 locked, 25 a machine stands here, 26 no ticket of the war,
27 no ore left, 28 only for machines, 33 played too long. Silent for a wrong vein number.

| Client sends | Server answers | Codes |
|---|---|---|
| `[14, 9]` cut ore at the NPC | `[14, 10]` list of what came out | 1 no ore, 2 amount, 3 money, **4 the last result is not taken yet**, 11 locked |
| `[14, 11]` take one kind; `0xFFFF` = new stack | `[14, 12]` | 2 amount, 4 bag full, 5 no such stack, 6 stack is full, 7 other item, 11 locked |
| `[14, 13]` close the window: the rest is sold | `[14, 14]` new gold | 1 most gold |

Server alone: `[14, 68]` ore left in the mine in percent, `[14, 69]` how often ore was carried over.

## 23. Mining machine of a guild

Only for the master of the guild that owns the settlement, on its map. Every answer without its own message is `[14, 27]`: `byType` is the minor number of the request.

| Client sends | Body | Answer |
|---|---|---|
| `[14, 15]` open | - | `[14, 16]` all, or `[14, 27]` |
| `[14, 17]` close | - | Silent |
| `[14, 18]` start | - | **Silent when it works**, `[14, 27]` 10 no battery |
| `[14, 19]` stop | - | `[14, 27]` |
| `[14, 20]` choose the ore | `u8` ore | `[14, 27]`: 5 |
| `[14, 21]` take ore out | `u8` page, place key (`u8` place, `u8` table, `u16` row), `u8`, `u32`, `u8` amount | `[14, 22]` serial, or `[14, 27]` 12 |
| `[14, 23]` move ore | 4 x `u8`: from page, place, to page, place | `[14, 27]` |
| `[14, 24]` charge | `i32` charge, `i32` gold | `[14, 27]`: 7 guild has not enough gold, 9 the charge does not fit the gold |
| `[14, 26]` put on another stack | `u8` page, place key, `u8` amount | `[14, 27]` |

Codes: 5 no such ore, 6 not the master or not here, 7 gold, 9 charge, 10 battery, 11 machine is full, 12 values. While open: `[14, 25]` one more ore.

## 24. Own mining machine

All refusals come in `[14, 62]`.

| Client sends | Body | Answer |
|---|---|---|
| `[14, 42]` make the storage bag, 250 gold | `u32` own serial | `[14, 43]` |
| `[14, 44]` put it up | `u8` vein, `u16` machine | ⇒ `[14, 45]` |
| `[14, 46]` take it down | `u32` object serial, `u16` machine | `[14, 47]` batteries back, ⇒ `[14, 65]` |
| `[14, 48]` choose the ore | `u32` object, `u8` ore | `[14, 49]` |
| `[14, 50]` put a battery in | `u32` object, `u8` place, `u16` battery | ⇒ `[14, 51]`, `[14, 67]` |
| `[14, 52]` take a battery out | `u32` object, `u8` place, `u8` bag place | `[14, 53]`: 1 bag full or no battery |
| `[14, 56]` ore to the bag, always the whole stack | `u16` serial, `u8` number, `u8`, `u8` | `[14, 57]`, silent when there is none |
| `[14, 61]` storage window open or closed | `u8` | `[14, 55]` when something changed |
| `[14, 63]` info window open or closed | `u8` | `[14, 64]` |

`[14, 62]`: 1 not at a vein, 3 one stands already or you are digging, 4 none stands, 5 wrong item, 9 no such ore, 10 cannot dig, 15 not here, 18 wrong machine, 19 has the bag,
20 no bag yet, 21 bag full, 22 other character, 23 gold, 24 battery, 26 no ticket of the war, 27 no ore left, 33 played too long.

Server alone: `[14, 55]` more ore, `[14, 54]` a battery is empty, `[14, 58]` it stopped (0 no room, 1 no battery, 2 no ore), `[14, 60]` HP, `[14, 66]` it is under attack,
`[14, 67]` state once a minute, `[14, 65]` gone (0 taken down, 1 destroyed, 2 the owner left).

## 25. Quests

| Client sends | Server answers | Client does |
|---|---|---|
| `[24, 20]` what does this NPC offer? | `[24, 21]`. Silent when too far or dead | Show the list |
| `[24, 17]` take one, **only from the last `[24, 21]`** | `[24, 1]` the quest, `[24, 18]` 1 taken, 0 not | |
| `[24, 10]` talk to an NPC, `[24, 11]` look at an NPC, `[24, 14]` briefing was read | `[24, 6]` progress, or silent when no quest needs it | Send it always, the server decides |
| `[24, 3]` choice after `[24, 2]`: number 0 to 4 | `[24, 1]`, or `[24, 4]` failed | |
| `[24, 9]` reward after `[24, 8]`: place of the item, next quest; `0xFF` for none | `[24, 5]` done, `[11, 9]` item, `[24, 19]` for the history, `[24, 111]` the next quest | |
| `[24, 49]` give up | `[24, 50]` place, `0xFF` refused (only quests of an NPC) | |

Server alone: `[24, 1]` an event quest began. `[24, 6]` a goal moved. `[24, 7]` failed: 0 time is over, 5 pushed out by a newer one, 6 level. `[24, 8]` all goals are done:
show the reward window and send `[24, 9]`. A quest without a choice is finished by the server with `[24, 5]`.

## 26. Animus (Cora)

| Client sends | Server answers | Codes |
|---|---|---|
| `[22, 1]` call | `[22, 2]`, ⇒ `[3, 18]` | 1 one is out, 2 no such animus, 3 HP under 30 %, 4 FP, 6 not in the map, 8 table, 9 wait, 10 race, 11 mastery, 12 class, 13 watching or locked, 14 you carry the gravity stone |
| `[22, 3]` call back | `[22, 4]`, ⇒ `[3, 26]` | 7 none is out |
| `[22, 5]` 0 fight, 1 come back to me | `[22, 6]` | Silent when none is out |
| `[22, 7]` attack this | `[22, 8]` | 7 none is out, 8 no good target |

Server alone: `[22, 9]` HP, `[22, 10]` FP, `[22, 11]` EXP, `[22, 12]` level, `[22, 14]` it healed somebody, `[22, 13]` no waiting (staff).
`[22, 4]` `byReturnType`: 0 ordered, 1 beaten or idle for a minute, 2 the master died or left, 3 too far: the next call is free.

## 27. MAU (Bellato)

| Client sends | Server answers |
|---|---|
| `[23, 1]` buy a frame | `[23, 2]` with the key item |
| `[23, 3]` sell | `[23, 4]` |
| `[23, 5]` change parts | `[23, 6]` |
| `[23, 7]` repair; `bUnitRepairOut` 1 asks only for the price | `[23, 8]`, 43 = this is the price |
| `[23, 9]` load the weapons, `[23, 11]` fill the packs | `[23, 10]`, `[23, 12]` |
| `[23, 13]` deliver to a place | `[23, 14]`, ⇒ `[3, 21]` |
| `[23, 15]` send back | `[23, 16]`, ⇒ `[3, 29]` |
| `[23, 17]` climb in (within 50) | `[5, 23]` HP, `[23, 18]`, ⇒ `[3, 35]`, `[3, 29]` |
| `[23, 19]` climb out (within 40) | `[23, 20]`, ⇒ `[3, 21]`, `[3, 35]` |
| `[23, 23]` load from a pack | `[23, 24]` |

Codes: 1 race, 2 in use or none is parked, 3 no place, 4 bag full, 5 no such MAU, 6 part does not fit, 7 money, 8 no such part, 9 no such frame, 10 debt, 11 money for the
delivery, 12 level, 13 mastery, 14 not damaged, 17 no back part, 18 place of the pack, 20 too far, 21 far from the NPC, 22 not riding, 24 place, 25 pack is empty,
26 wrong bullet, 27 not on this map, 28 class, 29 same part, 30 money limit, 32 after-effect of a potion, 34 played too long, 35 no HP left, 36 broken, 37 cannot be
repaired, 38 cannot be changed.

Server alone: `[23, 21]` debt, `[23, 25]` booster, `[23, 26]` destroyed (you die with it), `[23, 27]` sent back by the server after a minute away or at logout.

## 28. Towers, traps, siege kit

| Client sends | Server answers |
|---|---|
| `[17, 18]` build a tower | `[17, 19]`, ⇒ `[3, 19]`, when ready ⇒ `[17, 23]` |
| `[17, 20]` take it back | `[17, 21]` HP left (3 none), ⇒ `[3, 27]` |
| `[17, 27]` lay a trap | `[17, 28]`, `[17, 29]` how many lie, ⇒ `[3, 213]`, when armed `[17, 231]` |
| `[17, 38]` take a trap back | `[17, 39]`: 2 none, 22 too far; `[11, 9]` |
| `[28, 1]` open the siege kit | `[28, 2]`, ⇒ `[28, 3]` |
| `[28, 4]` close it | `[28, 5]`: 11 not open, ⇒ `[28, 6]` |

Tower and trap codes: 1 no room, 2 no item, 3 wrong item, 4 same material twice, 5 no material, 6 wrong material, 7 amount, 8 number of materials, 9 too far, 11 too many,
12 wrong skill, 13 class skill or flying, 14 FP, 15 another one is near, 16 in a town, 17 locked, 18 wait, or an enemy stands in the blast, 19 class.
Siege codes: 1 no kit, 3 open already, 4 kit is empty, 5 no weapon, 6 kind of weapon, 7 race or sex, 8 level or class, 9 riding, 10 locked.

Server alone: `[17, 22]` HP of your tower, `[17, 30]` it stands again after a login within 5 minutes, `[4, 35]` a trap can be seen or not. The server closes the kit itself
when you die (`[28, 5]`).

## 29. Dungeon

1. `[35, 201]` opens a dark hole with an item → `[35, 202]`, ⇒ `[35, 101]`. It stays **15 seconds**, then ⇒ `[35, 102]`. (`[35, 103]` hurry is meant for 40 seconds, so it does not come in practice.)
2. `[35, 203]` each player goes in → `[35, 204]` with map and place (section 5). To all inside `[35, 1]`, `[35, 3]` leader; to you `[35, 4]` quest, `[35, 17]` mission, `[35, 5]` members.
3. Play. The server counts by itself (table below).
4. `[35, 11]` it is done, `[35, 212]` who won what. After 10 seconds everybody is sent out.
5. Out earlier: `[35, 205]` give up → `[35, 206]`, `[35, 207]` when done → `[35, 208]`.

| Server sends | Meaning |
|---|---|
| `[35, 6]` | A job moved (`byJobIndex`, count) |
| `[35, 9]` | A job is done |
| `[35, 7]` `[35, 8]` | One portal, or all of them, are open |
| `[35, 10]` | Mission done, with a text code |
| `[35, 13]` | A new mission. `[35, 17]` is the same for one who comes in |
| `[35, 18]` | Text of the dungeon |
| `[35, 19]` | More time |
| `[35, 16]` | Time is over |
| `[35, 2]` `[35, 3]` | A member left; the leader changed |
| `[35, 12]` | The dungeon closes |

Codes of `[35, 202]`, `[35, 204]`, `[35, 206]`, `[35, 208]`: 1 no item, 2 wrong item, 3 all dungeons are used, 5 the hole is gone, 6 not allowed, 7 no place, 8 loading, 9 not in a dungeon, 11 not on
this map, 13 locked, 16 busy, 17 needs a party, 18 full, 19 level, 20 guild battle, 28 played too long, 100 no quest.
`[35, 210]` go in again → `[35, 211]`: always refused (5, or 28 played too long), as in the original.

## 30. Guild

Codes that many answers share: 70 other race, 101 amount, 102 money, 104 purse of the guild is full, 105 your purse is full, 106 played too long, 200 no such guild,
202 not in a guild, 203 no right, 204 no such applicant, 206 full (50 members).

| Client sends | Server answers | Codes |
|---|---|---|
| `[27, 5]` everything, once per login | `[27, 3]` members, `[27, 4]` applicants (officers), `[27, 24]` a running vote, `[27, 41]` money history, `[27, 43]` who is online where | Silent without a guild |
| `[27, 1]` make one: a party of 8, 24,000,000 dalant | `[27, 2]`; good: all get `[27, 3]`, ⇒ `[27, 39]` | 1 no party, 2 not the leader, 4 name used, 7 one has a guild, 8 one has applied, 9 fewer than 8 or one not in the world, 10 too many guilds, 11 one without a class change, 12 money, 13 staff, 15 name, 70 race or punished |
| `[27, 6]` apply | `[27, 7]`, officers `[27, 8]` | 22 in a guild, 23 applied already, 24 guild is full, 25 too many applicants, 70, 106, 200, 255 |
| `[27, 10]` take it back | `[27, 11]`, officers `[27, 9]` | 204, 106 |
| `[27, 13]` yes or no to an applicant | Yes: all `[27, 15]`, no: the applicant `[27, 12]`. Else `[27, 14]` | Shared |
| `[27, 16]` leave | `[27, 17]`, all `[27, 18]`; the last one `[27, 42]` | |
| `[27, 33]` who are they? (serial of a guild) | `[27, 34]`, silent if unknown | |
| `[27, 35]` give money | `[27, 36]`, all `[27, 37]` | Shared |
| `[27, 115]` guilds of the race (race boss) | `[27, 116]` | |
| `[27, 111]` honour guilds | `[27, 112]` | |
| `[27, 118]` next honour guilds (race boss) | `[27, 119]` | |
| `[27, 113]` name them (race boss, up to 5) | `[27, 114]` | 2 taxes over 50 together, 3 no such guild |
| `[13, 37]` best of all time, `[13, 39]` best of the week | `[13, 38]`, `[13, 40]`, `[13, 41]` empty; silent when `dwVer` is still right | |

### Orders of the master: `[27, 123]` → `[27, 124]`

| `byManageType` | Order | Codes |
|---|---|---|
| 0 | Ask another guild for a battle | Section 31 |
| 1 | Throw a member out (`dwManageDst`) | Shared |
| 2 | Pay money to a member {member, dalant, gold} | Shared |
| 3 | New emblem {-, back, mark}, 3,000,000 dalant, grade 2 | 65 emblem is used |
| 4 | Committee {member, on or off}, up to 3 | 174 is one already, 175 is the master, 176 all seats used, 177 is not one. All get `[27, 32]`, `[27, 125]` |
| 5 | Answer to a battle (`dwManageDst` not 0 = yes) | |

### Vote for a new master

1. The server says it is possible: `[27, 126]`.
2. `[27, 19]` with `byMatterType` **6** and the member → `[27, 20]`: 61 a vote runs, 63 no such member, 67 is the master, 178 not possible now. Other types are silent.
3. All get `[27, 24]`. Each sends `[27, 25]` (0 yes, 1 no) → `[27, 26]`: 62 no vote, 63 other vote, 66 voted already, 203 no right.
4. All get `[27, 27]` after each vote. End: `[27, 29]`. The one who asked can stop it: `[27, 21]` → `[27, 22]`, all `[27, 23]`. `[27, 28]` stopped by the server.

Server alone: `[27, 31]` levels and points, `[27, 32]` ranks, `[27, 37]` money moved, `[27, 39]` a player around has another guild, `[27, 40]` new grade, emblem or record,
`[27, 44]` member online, `[27, 45]` offline, `[27, 46]` new place, `[27, 117]` to the race boss: the honour guilds changed today (all get `[27, 112]`), `[27, 120]` bonus of the master (0 on, 1 off, 2 new grade),
`[27, 122]` mark of an honour guild on a player.

### Guild room

| Client sends | Server answers | Codes, **10 is success** |
|---|---|---|
| `[27, 102]` rent: 0 small, 7 days, 5,000,000 dalant, grade 2; 1 large, 30 days, 20,000,000, grade 3 | `[27, 103]`, all `[27, 110]` | 2 not an officer, 3 has a room, 5 none is free, 6 other guild, 7 kind, 8 money, 9 grade |
| `[27, 104]` go in | `[27, 105]` map, place, time left | 1 not your guild, 2 no room, 3 inside already (sub 2) or 100 are inside (sub 3), 4 map, 5 not in the map, 6 riding, 7 sitting |
| `[27, 106]` go out | `[27, 107]` | 1 not your guild, 2 not inside, 4 not in the map, 5 riding, 6 sitting |
| `[27, 108]` time left | Silent. Count the time of `[27, 105]` yourself | |

`[27, 110]` with 100: the rent is over, everybody is put out with `[27, 107]`.

## 31. Guild battle

Before the day:

1. `[27, 47]` whom can I ask? → `[27, 49]` list, cost, maps. `[27, 48]`: 1 nothing new, 143 no such page, 147 nobody.
2. Master A: `[27, 123]` type 0 {guild, start hour 1 to 22, number, map} → `[27, 124]`. The battle is **tomorrow**. Players per side: (number + 1) x 10, at most 50. The map is the number of the own race. The guild pays 5,000 gold, which come back when the battle is refused. Good: A also gets `[27, 53]` 0.
3. Master B gets `[27, 92]`, answers `[27, 123]` type 5. A gets `[27, 54]` (0 booked, 111 no such guild, 116 B has not enough gold, 119 the hour is taken) or `[27, 93]` refused.

`[27, 124]` for a battle: 111 no such guild, 112 hour is used, 113 own grade too low, 114 their grade too low, 115 grades more than 4 apart, 116 gold, 117 other race, 118 yourself, 120 map,
122 hour over 22, 125 no hour chosen, 126 too many players, 152 you wait for an answer, 153 you have a battle, 162, 163 the same for them, 166 their gold, 173 they have no master, 179 their
master is offline.

On the day:

| Time | Server sends | Client does |
|---|---|---|
| 10 min before | `[27, 88]` to the races | Notice |
| 5 min before | `[27, 55]` to both guilds | Ask: join? Then `[27, 56]` |
| | `[27, 57]`: 0 you are in, 127 full, 141 no battle, 142 not today, 146 you are in already | If the battle runs you are moved at once |
| 1 min before | `[27, 65]` to those who joined | |
| Start | `[4, 29]` moved, `[27, 68]` score and your colour, `[27, 82]` officers. `[27, 66]` instead: you were loading or on the ship and were **not** moved | Load the map |
| After 60 s | `[27, 69]` a stone appears at a portal | Mark it |
| 30 min later | `[27, 77]` won, `[27, 78]` lost, `[27, 76]` draw, `[27, 89]` to the races | |
| Then | `[27, 79]` points, `[27, 87]` end, `[4, 27]` home | |

| Client sends | Server answers |
|---|---|
| `[27, 70]` take the stone at its point (within 100) | All `[27, 72]` |
| `[27, 71]` pick up a stone that fell (within 30) | All `[27, 72]` |
| `[27, 73]` in the goal of the enemy (within 200) | All `[27, 74]`, ⇒ `[4, 174]`, then a new round `[27, 84]` |

A refused one gets `[27, 72]` or `[27, 74]` with **1 byte only**: 110 no battle field, 130 the stone is too far, 131 you do not carry it, 132 the stone is gone, 134 the goal is too far, 135 no stone here,
136 too far, 137 wrong point, 138 wrong goal, 139 riding, 144 not running, 145 not in the battle, 171 animus is out.

Carrying lasts 120 seconds and is slow. `[27, 80]` where the carrier is, `[27, 81]` the stone fell or is gone, `[27, 85]` the time to carry is over, `[27, 86]` the carrier died,
`[27, 75]` points for a kill, `[27, 83]` an officer left, `[27, 91]` you left the battle, `[4, 173]` a stone point is on or off.

Lists: `[27, 58]` plan of today or tomorrow → `[27, 61]`, `[27, 59]` same as before, `[27, 60]` empty. `[27, 50]` ranking → `[27, 52]`, `[27, 90]` empty, silent when nothing is new.
`[27, 62]` the battle that runs → `[27, 64]` or `[27, 63]`.

## 32. Council, votes and play time

The council election has steps. `[56, 255]` answers everything that is refused, and **1 is success** there.

| Client sends | Server answers |
|---|---|
| `[56, 1]` candidates | `[56, 2]` |
| `[56, 3]` be a candidate, 10,000,000 dalant | `[56, 255]` 1, `[56, 2]`, `[11, 19]` |
| `[56, 4]` vote for a name; **your own name = no vote** | ⇒ `[56, 6]` score to the race |
| `[56, 8]` can this one be appointed? | `[56, 9]`: 1 not online or other race, 2 seat is used, 3 has a seat, 4 grade, 5 refused |
| `[56, 10]` offer the seat (0 to 3) | The player gets `[56, 11]` and answers `[56, 12]` (**0 yes**, 1 no). Yes: race `[56, 14]`, `[13, 101]`, boss `[56, 13]`, `[56, 17]`. No: `[56, 9]` 5. **Here `byClassType` is 5 to 8 instead of 0 to 3**, as in the original |
| `[56, 15]` take the seat away | `[56, 17]`, race `[13, 101]` |
| `[56, 16]` my council | `[56, 17]` |

`[56, 255]`: 1 done, 2 not the time to register, 3 registered already, 4 grade, 5 money, 8 no election, 9 not the time to vote, 10 voted already, 11 no right (level 50, second
class), 13 fee paid back, 15 too much money for that, 18 full, 19 no such candidate, 20 only the race boss, 21 not the time to appoint, 22 wrong seat, 23 seat is empty, 24 other name.
Server alone: `[56, 5]` voting paper, `[56, 7]` winners, `[13, 101]` council, settlements and tax, `[13, 123]` record of the race boss.

| Client sends | Server answers | Codes |
|---|---|---|
| `[13, 118]` tax (the council seat for it) | `[13, 119]` | |
| `[13, 120]` new tax, 5 to 20 % | `[13, 121]` | 1 not your seat, 2 wait 60 s, 3 not 5 to 20 |
| `[13, 103]` save a line for the cry | Silent | |
| `[13, 104]` my ten lines | `[13, 105]` | |
| `[52, 1]` text message of the boss | `[52, 2]` 1: not sent. There is no such service | |
| `[26, 1]` ask the race a question | `[26, 2]`, race `[26, 3]` | 1 not the boss, 2 a vote runs |
| `[13, 115]` punish: 0 chat, 1 free target, 2 party | Race `[26, 3]`, or `[26, 2]` | 1, 2, 8 no such name, 9 a party ban is not possible |
| `[26, 5]` vote | `[26, 6]` | 3 no vote, 4 other vote, 5 voted already, 6 grade |

Vote: `[26, 4]` count every 10 s, `[26, 7]` end after 5 minutes, `[26, 33]` a vote that runs, at login. Then `[13, 116]` who is punished, `[13, 117]` told to that player with the minutes left.
`[13, 122]` commission for the council, `[13, 102]` income of the auction for the race boss.

PvP ranking: `[13, 18]` page → `[13, 20]`, or `[13, 19]`: 0 nothing new, 1 empty. `[13, 24]` a new ranking exists, `[17, 18]` your place.

Play time: `[13, 143]` at login, `[13, 144]` when it changes, `[13, 145]` ask how long you were away → `[13, 146]`. `[13, 147]` something was refused for it: 1 party, 2 you left the party,
3 the other one cannot join, 4 loot, 5 mining, 6 guild battle, 7 sent home. `[59, 3]` you do not count in the ranking, `[59, 15]` most PvP cash a day in a PC room.

## 33. War for the mine

| Phase | Server sends |
|---|---|
| One hour before | `[25, 16]` seconds, `byStoneMapMoveInfo` 1: offer the move |
| Start | `[25, 18]`, `[25, 1]` times, `[25, 14]` each stone on, `[25, 10]` your war quest |
| Fight | `[25, 12]` your points and kills, `[13, 33]` HP of the stones for the council |
| A stone falls | `[3, 209]`, `[25, 11]` who broke it, `[25, 19]` winner and loser, `[25, 13]` your quest, `[25, 28]` points |
| Time over, nobody won | `[25, 2]`, `[25, 19]`, both with race 255. The council gets `[13, 34]` at every end |
| The carrier runs | `[25, 17]` arrived or not |
| Keeper | `[25, 3]`, `[25, 22]` can be attacked, `[25, 15]` went wild, `[25, 44]` waiting |
| End | `[25, 27]` the mine was kept or not, `[25, 45]` no war |

At login the server sends what fits the running phase, and `[17, 25]` or `[17, 36]` for the race effect. `[17, 37]` that effect is gone (not 0: it could not be removed).

Going to the own stone: `[25, 26]` 1 = offer it. `[25, 24]` → `[25, 25]`, **50 is success** with map and place (section 5). 1 not allowed, 2 not in the map, 3 riding, 4 sitting,
5 trading, 6 siege, 7 dead, 9 no map, 11 guild battle, 12 not from this map, or stunned.

### Bomb of the war

1. `[60, 1]` bomb item → `[60, 0]` 0 ready: let the player choose a place.
2. `[60, 2]` place → `[60, 0]` 2 on its way. A gesture `[13, 23]` is shown. The own race on the map gets `[60, 4]`, its leaders and guild masters also `[60, 3]` with the place.
3. `[60, 4]` to the enemies 10 s before it falls. `[60, 7]` the place, 6 s before. `[60, 5]` it falls, 4 s before. `[60, 6]` shake, `[60, 8]` it exploded. `[60, 9]` its master died.

`[60, 0]`: 5 not allowed, 6 one is on its way, 7 no control stick, 9 wrong map, 10 hidden, 11 no item, 12 dead. `[60, 10]` bombs in the air when you enter the map.

## 34. Staff and others

| Client sends | Server answers |
|---|---|
| `[20, 1]` where is this object? | `[20, 2]`: 1 kind, 2 gone, 3 other serial. Staff only |
| `[85, 17]` to `[85, 20]`, `[248, 255]` (Synaptix.dll) | Silent; `[248, 255]` comes back the same (ping) |

## 35. Every message and its section

C: the client sends it. S: the server sends it. The numbers after it are the sections of this file.

| Major | Messages |
|---|---|
| 1 | 1 (C: 0, 2); 2, 7, 9, 11, 13, 15, 21, 23 (S: 2); 6, 8, 10, 12, 14, 17, 22 (C: 2); 16 (S: 0, 1); 26 (C: 1); 27 (S: 1) |
| 2 | 1, 2, 3, 5, 6, 7, 8, 9, 13, 16, 17, 18, 19, 20, 99, 101, 104, 105 (C: 6); 4, 100, 102, 103 (S: 6); 10, 11, 14, 15 (CS: 6); 12 (CS: 2, 6) |
| 3 | 1 (C: 3, 5); 2 (S: 0, 3, 5); 3, 5, 7, 9, 11, 13, 30, 37, 41, 46, 49, 54 (C: 3); 4, 6, 8, 12, 14, 15, 16, 17, 22, 23, 24, 25, 28, 31, 32, 33, 36, 39, 40, 42, 45, 47, 48, 50, 51, 52, 53, 55, 56, 57, 58, 60, 208, 210, 211, 212 (S: 3); 10 (S: 3, 9); 18, 26 (S: 3, 26); 19, 27, 213 (S: 3, 28); 20, 34, 61 (S: 3, 11); 21, 29, 35 (S: 3, 27); 38 (S: 3, 5); 43, 44 (S: 9); 209 (S: 3, 33) |
| 4 | 1 (C: 4, 9); 2, 19, 31, 32, 33 (C: 4); 3, 34 (S: 4); 4, 20, 30 (S: 3, 4); 5, 7, 9, 11, 12, 13, 14, 16, 21, 22, 166, 167, 168, 170, 171, 172, 175 (S: 3); 25 (S: 0, 4); 26, 28 (C: 5); 27 (S: 5, 31); 29 (S: 4, 5, 10, 31); 35 (S: 28); 41 (S: 0); 173, 174 (S: 31) |
| 5 | 1, 2, 3, 4, 5, 55 (C: 9); 6, 7, 8, 9, 10, 11, 12, 15, 21, 24, 25, 122, 151, 152 (S: 9); 22 (S: 9, 10); 23 (S: 9, 27) |
| 7 | 1, 3, 4, 6, 8, 10, 12, 14, 22, 27, 38, 39, 47, 48, 50, 52, 53, 58, 60, 67, 71, 108, 109, 110 (S: 11); 2, 5, 7, 11, 13, 21, 26, 37, 45, 49, 51, 59, 66 (C: 11); 9 (C: 0, 11); 15, 17, 19, 28, 30, 32, 35, 75 (C: 12); 16, 18, 20, 29, 31, 33, 34, 36, 61, 62, 76 (S: 12); 23 (S: 0, 12); 25 (S: 0); 46 (CS: 11); 63 (C: 10) |
| 8 | 1, 3, 9 (C: 5); 2, 4, 10 (S: 5); 5 (S: 2, 5); 6 (S: 4); 7, 8 (S: 3) |
| 11 | 1, 4, 10, 15, 30, 151, 152, 153, 154 (S: 9); 2, 3 (S: 0, 11); 5, 7, 25, 27, 29, 32, 34, 36, 37 (S: 14); 6, 24, 26, 28, 33 (C: 14); 9 (S: 0, 12, 14, 18); 11 (S: 9, 13); 12, 14, 133 (S: 0); 13, 20, 35 (S: 11); 19 (S: 0, 18, 32) |
| 12 | 1, 4, 8, 10, 11, 17, 19, 21, 23 (C: 13); 2, 3, 5, 9, 18, 20, 22 (S: 13); 13 (S: 6, 13); 14, 15 (S: 3) |
| 13 | 2, 4, 6, 8, 12, 14 (C: 11); 3, 5, 7, 9, 13, 15, 149 (S: 11); 16, 17, 25, 30, 31, 32, 35, 36 (C: 7); 18, 103, 115, 118, 120, 145 (C: 32); 19, 20, 24, 101, 102, 105, 116, 119, 121, 122, 123, 143, 144, 146 (S: 32); 21, 22 (C: 4); 23 (S: 4, 33); 26, 28, 106, 108, 113 (C: 8); 27, 29, 99, 100, 107, 109, 110, 111, 112, 114 (S: 8); 33, 34 (S: 33); 37, 39 (C: 30); 38, 40, 41 (S: 30); 104 (C: 3, 32); 117 (S: 6, 32); 124, 125, 126 (S: 9); 127, 129, 131, 134 (C: 2); 128, 130, 132, 133, 135 (S: 2); 147 (S: 16, 32) |
| 14 | 1, 3, 9, 11, 13 (C: 22); 2, 6, 10, 12, 14, 68, 69 (S: 22); 4 (S: 4, 22); 15, 17, 18, 19, 20, 21, 23, 24, 26 (C: 23); 16, 22, 25, 27 (S: 23); 42, 44, 46, 48, 50, 52, 56, 61, 63 (C: 24); 43, 47, 49, 51, 53, 54, 55, 57, 58, 60, 62, 64, 66, 67 (S: 24); 45, 65 (S: 3, 24); 59 (S: 3) |
| 16 | 1, 3, 4, 6, 9, 11, 13, 15, 17, 28, 31, 34 (C: 16); 2, 5, 7, 8, 10, 12, 14, 16, 18, 19, 20, 21, 22, 23, 24, 26, 29, 30, 32, 33, 66 (S: 16) |
| 17 | 1, 4, 7, 34, 40, 41, 42, 99, 102 (C: 10); 2, 3, 5, 6, 9, 10, 11, 17, 24, 32, 33, 35, 43, 45, 100, 101, 103, 104 (S: 10); 8 (S: 10, 14); 12, 13, 14, 114 (S: 0); 15 (S: 0, 12); 16, 31 (S: 9); 18 (CS: 28, 32); 19, 21, 22, 23, 28, 29, 30, 39, 231 (S: 28); 20, 27, 38 (C: 28); 25 (S: 10, 33); 36, 37 (S: 33) |
| 18 | 1, 4, 7, 10, 13, 16, 19 (C: 15); 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18, 20, 21, 23, 24, 25, 26 (S: 15); 22 (C: 1, 15) |
| 20 | 1 (C: 34); 2 (S: 34); 3 (S: 0, 12) |
| 22 | 1, 3, 5, 7 (C: 26); 2, 6, 8, 9, 10, 11, 12, 13, 14 (S: 26); 4 (S: 5, 26) |
| 23 | 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 23 (C: 27); 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 21, 24, 25, 26, 27 (S: 27) |
| 24 | 1, 2, 4, 5, 6, 7, 8, 18, 19, 21, 50, 111 (S: 25); 3, 9, 10, 11, 14, 17, 20, 49 (C: 25) |
| 25 | 1, 2, 3, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 22, 26, 27, 28, 44, 45 (S: 33); 24 (C: 33); 25 (S: 5, 33) |
| 26 | 1, 5 (C: 32); 2, 3, 4, 6, 7, 33 (S: 32) |
| 27 | 1, 6, 10, 13, 16, 19, 21, 25, 33, 35, 102, 104, 106, 108, 111, 113, 115, 118 (C: 30); 2, 3, 4, 7, 8, 9, 11, 12, 14, 15, 17, 18, 20, 22, 23, 24, 26, 27, 28, 29, 31, 32, 34, 36, 37, 39, 40, 41, 42, 43, 44, 45, 46, 103, 110, 112, 114, 116, 117, 119, 120, 122, 125, 126 (S: 30); 5 (C: 3, 30); 47, 50, 56, 58, 62, 70, 71, 73 (C: 31); 48, 49, 52, 53, 54, 55, 57, 59, 60, 61, 63, 64, 65, 66, 68, 69, 72, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93 (S: 31); 105, 107 (S: 5, 30); 123 (C: 30, 31); 124 (S: 30, 31) |
| 28 | 1, 4 (C: 28); 2, 3, 5, 6 (S: 28) |
| 29 | 2 (S: 1); 4 (C: 1) |
| 30 | 3, 11, 23, 30, 32, 34 (C: 20); 9 (CS: 20); 10, 12, 24, 25, 26, 27, 28, 29, 31, 33, 37, 38, 39 (S: 20) |
| 31 | 1, 2, 4, 5, 10, 11, 13, 16 (S: 17); 3 (C: 3, 17); 8, 12, 15 (C: 17); 17 (S: 11, 17) |
| 33 | 1, 2, 3, 4, 6 (S: 5); 5 (C: 5) |
| 34 | 1, 3, 5, 7, 10, 12, 14, 15, 16, 18, 20, 22, 24 (C: 19); 2, 4, 6, 8, 11, 13, 17, 19, 21, 23, 25, 26 (S: 19); 9 (C: 7) |
| 35 | 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 16, 17, 18, 19, 103, 202, 211, 212 (S: 29); 101, 102 (S: 3, 29); 104 (S: 3); 201, 203, 205, 207, 210 (C: 29); 204, 206, 208 (S: 5, 29) |
| 52 | 1 (C: 32); 2 (S: 32) |
| 56 | 1, 3, 4, 8, 10, 12, 15, 16 (C: 32); 2, 5, 6, 7, 9, 11, 13, 14, 17, 255 (S: 32) |
| 57 | 0, 2, 4, 7, 8, 9, 10 (S: 21); 1, 3 (C: 21) |
| 58 | 1, 5, 9, 11, 14 (C: 18); 2, 4, 6, 10, 12, 15 (S: 18); 3 (C: 3, 18) |
| 59 | 1 (S: 5); 2 (S: 14); 3, 15 (S: 32); 4 (S: 15, 16); 5 (S: 9); 17 (S: 21) |
| 60 | 0, 3, 4, 5, 6, 7, 8, 9, 10 (S: 33); 1, 2 (C: 33) |
| 101 | 1, 2 (CS: 1) |
| 102 | 2 (S: 1); 3 (C: 1) |
