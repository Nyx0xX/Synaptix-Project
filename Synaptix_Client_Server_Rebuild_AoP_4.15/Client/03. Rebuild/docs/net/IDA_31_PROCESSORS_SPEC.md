# IDA_31_PROCESSORS_SPEC.md — 1:1 Ground-Truth Audit of All 31 `CNetMsgProcessor_*` Classes

Audited directly against `00. OriginalSource (IDA)/RF_Online_415.bin.c` (AoP 4.15 native client) and cross-referenced against `03. Rebuild/src/net/{WirePackets.h, PacketCodecs.cpp, ZoneSession.cpp}`.

All wire frames use the 4-byte native header `{ u16 wSize, u8 byType, u8 bySubType }` followed by `wSize - 4` payload bytes (packed 1-byte alignment, little-endian), sent via `CNetMsgProcessor_Base::SendNetMessage` (`sub_55F830`, `.c:327456`).

---

## 1. Executive Summary & Coverage Overview

- **31 RTTI `CNetMsgProcessor_*` classes** listed in `IDA_PARITY_AUDIT.md` (1 base class + 30 concrete RTTI processors).
- **10 additional non-RTTI / shared-vftable processors** (`Item` 7, `ItemArrangement` 13, `Resource` 14, `ItemTrade(P2P)` 18, `Journal` 24, `ItemTrade(Exch)` 30, `Trunk` 34, `BattleDungeon` 35, `CashShop` 57, `Post`/Mail 58) also dispatch via `sub_55F830` and are tabulated in §3 so zero wire types are missed.
- **Native AoP 4.15 Stubs Discovered**:
  - `CNetMsgProcessor_DynamicPortal` (`61`): S2C `[61,1..3,5]` are `OutputDebugStringA` stubs; only C2S `[61,6]` (5 B) sends data.
  - `CNetMsgProcessor_HolyGem` (`62`): S2C `[62,1..3]` are `OutputDebugStringA` stubs (0 C2S).
  - `CNetMsgProcessor_HolyGuardian` (`63`): S2C `[63,1..4]` are `OutputDebugStringA` stubs (0 C2S).
  - `CNetMsgProcessor_GroupEnchant` (`65`): `sub_5A81B0` is a 1-line stub (`return *(BYTE*)(a1 + 2) == 65;`), 0 S2C/C2S.

---

## 2. Master Table — All 31 RTTI `CNetMsgProcessor_*` Classes

| # | Class Name | Vftable | `byType` | Send Wrapper | Dispatcher (`AnalysisServerPacket`) | `.c` Line | Native S2C / C2S | Covered in `src/net/` | Missing / Gap Status | Priority |
|---:|---|---:|---:|---|---|---:|---:|---|---|---|
| 1 | `CNetMsgProcessor_Base` | `0x00AA4C24` | — | `sub_55F830` | — (base class) | `327425` | 0 / 0 | `CryptFrame` / `ZoneSession::SendEncrypted` | Complete (core transport base) | Base |
| 2 | `CNetMsgProcessor_Chat` | `0x00AA6F78` | `2` | `sub_5A3920` | `sub_5A3950` | `367684` | 11 / 21 | C2S: 1,2,3,4,5,7,8,11,13,105; S2C: 10,14 | S2C: 4(far fail),11(whisper/sys),13,15,102,103,114,115,117; C2S: 6,9,10,12,14,16..20,99,101,104 | P2 |
| 3 | `CNetMsgProcessor_Position` | `0x00AA65AC` | `4` | `sub_59E100` | `sub_59E130` | `364609` | 39 / 12 | C2S: 1,2,19; S2C: 3,4,5,7,9,10,11,12,13,14,15,16,17,18,20,21,22,24,25 | S2C: 27,29,30,34,35,40+ (tower/trap/mine/animus fixpos); C2S: 26,28,31,32,33,39,42 | P2 |
| 4 | `CNetMsgProcessor_Combat` | `0x00AA5AA8` | `5` | `sub_582750` | `sub_582780` | `348200` | 21 / 6 | C2S: 1,2,3,4; S2C: 7,8,9,25 | C2S: 5(counter),55(siege/trap); S2C: 6(err),10(unit),11..16(die/counter/stiff),19..24(tower/trap/force),122,151,152 | P2 |
| 5 | `CNetMsgProcessor_Map` | `0x00AA4D18` | `8` | `sub_560ED0` | `sub_560F00` | `328321` | 7 / 3 | C2S: 1(portal); S2C: 2(portal res) | C2S: 3(bind),9(recall); S2C: 4,5,6,7,8,10 (bind/recall/map-event) | P2 |
| 6 | `CNetMsgProcessor_Event` | `0x00AA5BA4` | `11` | `sub_584140` | `sub_584170` | `349199` | 32 / 5 | S2C: 1(lvup),2(recover),3(maxHFSP),4(exp),12(sp),14(hp),19(money),133(maxDP) | S2C: 5,7,8,9(class/skill/stat),10,11,15(PvP pt),13(fp),17,18,20,25,27,29,30,32,34,35,36(GP/PP/KP),37(all pts),151..154; C2S: 6,24,26,28,33 | **P1** |
| 7 | `CNetMsgProcessor_ItemTrade` | `0x00AA565C` | `12` | `sub_5770F0` | `sub_577120` | `341681` | 10 / 9 | C2S: 1(buy),4(sell); S2C: 2(buy ok),3(buy fail),5(sell res) | C2S: 8(store list),10/11(exchange),17(stock),19,21,23; S2C: 9,13,14,15,18,20,22 (Note: repair `sub_578170` is stubbed in 4.15) | P2 |
| 8 | `CNetMsgProcessor_Party` | `0x00AA4C84` | `16` | `sub_55F910` | `sub_55F940` | `327499` | 23 / 11 | C2S: 1(invite),3(accept),9(leave); S2C: 2(invite Q),19..27(member updates) | C2S: 4,6(join app),11(kick),15(leader),17(lock),28(loot mode); S2C: 5,7(join list),8(member joined),10(leave),12(kick),14(disband),16,18,29,30,32,33,66 | **P1** |
| 9 | `CNetMsgProcessor_Assist` | `0x00AA59C4` | `17` | `sub_57E440` | `sub_57E470` | `345669` | 36 / 11 | C2S: 110(cancel); S2C: 10(insert),11(delete) | S2C: 13(HP tick),14(FP tick),36(other buff), force/skill cast results & cooldown resets | P2 |
| 10 | `CNetMsgProcessor_Dungeon` | `0x00AA4EF8` | `19` | `sub_563DB0` | `sub_563DE0` | `330039` | 9 / 0 | **None** | **ALL 9 S2C missing** (gate create/destroy/fixpos, enter/exit result, timer, kill count) | **P1 (Wave 1)** |
| 11 | `CNetMsgProcessor_Summon` | `0x00AA5300` | `22` | `sub_5718D0` | `sub_571900` | `338298` | 9 / 4 | `kTypeAnimus=22` constant only | **ALL 9 S2C + 4 C2S missing** (summon, recall, target, attack, HP/FP/exp/lvup) | **P1** |
| 12 | `CNetMsgProcessor_Unit` | `0x00AA53FC` | `23` | `sub_572A70` | `sub_572AA0` | `339106` | 15 / 11 | C2S: 9(repair); S2C: 10(repair res) | C2S: 1(buy frame),3(buy part),5(tune),7(sell),11(bullet),13(delivery),15(take),17(leave),19(booster),23; S2C: 2,4,6,8,12,14,16,18,20,21,24..27 | **P1** |
| 13 | `CNetMsgProcessor_HSKQuest` | `0x00AA5CC0` | `25` | `sub_586B30` | `sub_586B60` | `350813` | 19 / 1 | S2C: 1(chip HP only) | S2C: 2,3,4,10..19,25..28,44 (Chip War start/end, keeper, chip holder, mine control); C2S: 24 | P2 |
| 14 | `CNetMsgProcessor_Vote` | `0x00AA5C4C` | `26` | `sub_5860A0` | `sub_5860D0` | `350379` | 6 / 2 | `kTypeVote=26` constant only | **ALL 6 S2C + 2 C2S missing** (poll start, cast vote, live tally, finish) | **P1 (Wave 1)** |
| 15 | `CNetMsgProcessor_Guild` | `0x00AA5F0C` | `27` | `sub_58C6C0` | `sub_58C6F0` | `354522` | 88 / 25 | `kTypeGuild=27` constant only | **ALL 88 S2C + 25 C2S missing** (establish, member dl, join/leave/kick, emblem, rank, grade, money, alliance, guild battle, notice) | **P1 (Wave 1)** |
| 16 | `CNetMsgProcessor_Siege` | `0x00AA537C` | `28` | `sub_572520` | `sub_572550` | `338868` | 4 / 2 | `kTypeSiege=28` constant only | **ALL 4 S2C + 2 C2S missing** (enter/exit siege mode + broadcast) | **P1** |
| 17 | `CNetMsgProcessor_Billing` | `0x00AA6170` | `29` | `sub_595460` | `sub_595490` | `359386` | 4 / 0 | **None** | S2C: 1(remain time),2(billing type),3,4 (PC bang / premium) | P3 |
| 18 | `CNetMsgProcessor_Buddy` | `0x00AA63A0` | `31` | `sub_596D20` | `sub_596D50` | `360426` | 9 / 4 | **None** | **ALL 9 S2C + 4 C2S missing** (download list, login/logout/move, add/ask/answer, delete, rename) | **P1 (Wave 1)** |
| 19 | `CNetMsgProcessor_TransportShip` | `0x00AA4DD4` | `33` | — | `sub_561CD0` | `328853` | 4 / 0 | **None** | **ALL 4 S2C missing** (ship schedule/arrival/depart, ticket consume) | **P1** |
| 20 | `CNetMsgProcessor_BossSms` | `0x00AA62A8` | `52` | `sub_595CD0` | `sub_595D00` | `359716` | 4 / 1 | **None** | **ALL 4 S2C + 1 C2S missing** (race boss SMS broadcast/result) | **P1** |
| 21 | `CNetMsgProcessor_Patriarch` | `0x00AA6410` | `56` | `sub_597A20` | `sub_597A50` | `360931` | 10 / 8 | `kTypePatriarch=56` constant only | **ALL 10 S2C + 8 C2S missing** (candidate list, vote, tally, elected list, archon appoint, council) | **P1 (Wave 1)** |
| 22 | `CNetMsgProcessor_Notify` | `0x00AA6318` | `59` | — | `sub_596150` | `359901` | 12 / 0 | **None** | S2C: 1..3,5..9,15..17(CashShopMode),22 (server notices / event flags) | P2 |
| 23 | `CNetMsgProcessor_Nuclear` | `0x00AA697C` | `60` | `sub_5A2490` | `sub_5A24C0` | `366966` | 9 / 2 | `kTypeNuclear=60` constant only | **ALL 9 S2C + 2 C2S missing** (arm, target xyz, warning, impact, position, sync) | **P1 (Wave 1)** |
| 24 | `CNetMsgProcessor_DynamicPortal` | `0x00AA6A80` | `61` | `sub_5A2FA0` | `sub_5A2FD0` | `367363` | 4* / 1 | **None** | S2C `[61,1..3,5]` are **native stubs** (`OutputDebugStringA`); C2S `[61,6]` (5 B) missing | **P1 (Wave 1)** |
| 25 | `CNetMsgProcessor_HolyGem` | `0x00AA6C3C` | `62` | — | `sub_5A3380` | `367452` | 3* / 0 | **None** | S2C `[62,1..3]` are **native stubs** (`OutputDebugStringA`) — safe no-op ack | **P1 (Wave 1)** |
| 26 | `CNetMsgProcessor_HolyGuardian` | `0x00AA6D54` | `63` | — | `sub_5A3560` | `367518` | 4* / 0 | **None** | S2C `[63,1..4]` are **native stubs** (`OutputDebugStringA`) — safe no-op ack | **P1 (Wave 1)** |
| 27 | `CNetMsgProcessor_GroupEnchant` | `0x00AA700C` | `65` | — | `sub_5A81B0` | `369835` | 0* / 0 | **None** | **Native stub** (`return byType == 65;`) — safe no-op ack | P3 (Stub) |
| 28 | `CNetMsgProcessor_Security` | `0x00AA70B8` | `96` | — | `sub_5A8660` | `369867` | 1 / 0 | **None** | S2C `[96,1]` legacy security check (modernized via SynaptixGuard) | P3 (Skip) |
| 29 | `CNetMsgProcessor_GameGuard` | `0x00AA6EC8` | `97` | `sub_5A3760` | `sub_5A3790` | `367610` | 1 / 1 | **None** | nProtect GameGuard (modernized via SynaptixGuard) | P3 (Skip) |
| 30 | `CNetMsgProcessor_HackShield` | `0x00AA5B18` | `98` | `sub_583F20` | `sub_583F50` | `349119` | 2 / 1 | Handled (`kTypeAntiTamper=98` `[98,1..4]`) | Complete (zone AES handshake + anti-tamper bridge) | Done |
| 31 | `CNetMsgProcessor_Apex` | `0x00AA69F0` | `99` | raw `sub_553C40` | `sub_5A2E00` | `367299` | 1 / 2 | **None** | Legacy Apex anti-cheat (`[99,3]` S2C, `[99,1/2]` C2S; modernized via SynaptixGuard) | P3 (Skip) |

---

## 3. Sibling / Shared-Vftable `CNetMsgProcessor_*` Dispatchers (10 Additional `byType`s)

| Class Name | `byType` | Send Wrapper | Dispatcher | `.c` Line | S2C / C2S | Coverage Notes |
|---|---:|---|---|---:|---:|---|
| `CNetMsgProcessor_Item` | `7` | `sub_5648C0` | `sub_5648F0` | `330434` | 38 / 22 | Loot `[7,2/3]`, Drop, Potion, Equip `[7,9..14]` covered; Craft/Upgrade `[7,15..20]`, Talic, Linker missing |
| `CNetMsgProcessor_ItemArrangement` | `13` | `sub_569CB0` | `sub_569CE0` | `333809` | 37 / 28 | Storage move/split/combine covered; bag extensions/ext storage missing |
| `CNetMsgProcessor_Resource` | `14` | `sub_588D60` | `sub_588D90` | `352134` | 32 / 24 | Ore cutting covered; mining battery/auto-mining/ore process missing |
| `CNetMsgProcessor_ItemTrade` (P2P) | `18` | `sub_5786A0` | `sub_5786D0` | `342520` | 18 / 8 | Trade OK `[18,22]` covered; ask/accept/add/lock/money missing |
| `CNetMsgProcessor_Journal` | `24` | `sub_587F70` | `sub_587FA0` | `351599` | 13 / 7 | `[24,1,5,6,7,8,17,111]` covered; `[24,9,18,20,21,49,50]` (reward select, NPC list, give-up) missing |
| `CNetMsgProcessor_ItemTrade` (Exch/UTS) | `30` | `sub_579970` | `sub_5799A0` | `343343` | 17 / 7 | `kTypeUts=30` constant only; Auction House / UTS register/buy/search missing |
| `CNetMsgProcessor_Trunk` | `34` | `sub_56F780` | `sub_56F7B0` | `337093` | 12 / 16 | `kTypeTrunk=34` constant only; Bank open/passwd/deposit/withdraw/extend missing |
| `CNetMsgProcessor_BattleDungeon` | `35` | `sub_562340` | `sub_562370` | `329100` | 28 / 2 | Missing (Battle Dungeon key use, party warp, kill mission, reward) |
| `CNetMsgProcessor_CashShop` | `57` | `sub_574740` | `sub_574770` | `340205` | 8 / 2 | Missing (Cash Shop catalog/buy/gift) |
| **`CNetMsgProcessor_Post` (Mail)** | **`58`** | **`sub_59C4C0`** | **`sub_59C4F0`** | **`363457`** | **8 / 7** | **`kTypePost=58` constant only — Wave-1 target! Full wire layout in §4.6** |

---

## 4. Byte-Exact 1:1 Wire Specs for Wave-1 Priority Processors

### 4.1 `CNetMsgProcessor_Buddy` (`byType = 31`, `sub_596D50` `.c:360426`)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| C2S | `[31, 3]` | `sub_596E80` `.c:360472` | 1 B | `@0 u8 pad` (Request buddy list download) |
| S2C | `[31, 4]` | `sub_596EB0` `.c:360482` | var | `@0 u16 reserved, @2 u8 count`, then `count` variable entries: `u8 nameLen, char name[nameLen], u32 serial, u8 bOnline` (+ if `bOnline != 0`: `u8 mapIndex, u8 regionIndex`) |
| S2C | `[31, 1]` | `sub_5970D0` `.c:360535` | 6 B | `@0 u32 buddySerial, @4 u8 mapIndex, @5 u8 regionIndex` (Buddy login) |
| S2C | `[31, 2]` | `sub_597170` `.c:360564` | 4 B | `@0 u32 buddySerial` (Buddy logout) |
| S2C | `[31, 5]` | `sub_597210` `.c:360593` | 6 B | `@0 u32 buddySerial, @4 u8 mapIndex, @5 u8 regionIndex` (Buddy map move) |
| C2S | `[31, 8]` | `sub_597280` `.c:360614` | 23 B | `@0 u16 dstIndex, @2 u32 dstSerial, @6 char dstName[17]` (Add buddy request) |
| S2C | `[31, 10]` | `sub_5972F0` `.c:360629` | 1 B | `@0 u8 errCode` (`0`=ok; `1..7` -> `sub_597850`) |
| S2C | `[31, 11]` | `sub_597330` `.c:360636` | 23 B | `@0 u16 askerIndex, @2 u32 askerSerial, @6 char askerName[17]` (Incoming buddy invite) |
| C2S | `[31, 12]` | `sub_597490` `.c:360684` | 7 B | `@0 u8 bAccept (1/0), @1 u16 askerIndex, @3 u32 askerSerial` (Answer buddy invite) |
| S2C | `[31, 13]` | `sub_5974F0` `.c:360704` | 29 B | `@0 u8 errCode, @1 u8 bAccepted, @2 u32 askerSerial, @6 u16 buddyIndex, @8 u32 buddySerial, @12 char buddyName[17]` |
| C2S | `[31, 15]` | `sub_5976C0` `.c:360773` | 4 B | `@0 u32 buddySerial` (Remove buddy) |
| S2C | `[31, 16]` | `sub_597710` `.c:360789` | 5 B | `@0 u8 errCode, @1 u32 buddySerial` (Remove buddy result) |
| S2C | `[31, 17]` | `sub_5977C0` `.c:360822` | 21 B | `@0 u32 buddySerial, @4 char newName[17]` (Buddy rename notify) |

### 4.2 `CNetMsgProcessor_Guild` (`byType = 27`, `sub_58C6F0` `.c:354522` — Core / Emblem / Rank / Money)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| C2S | `[27, 1]` | `sub_58D210` `.c:354903` | 17 B | `@0 char guildName[17]` (Establish guild; max 16 chars + NUL) |
| S2C | `[27, 2]` | `sub_58D280` `.c:354915` | 1 B | `@0 u8 errCode` (`0`=ok; else `sub_594420`) |
| C2S | `[27, 5]` | `sub_58D2C0` `.c:354922` | 1 B | `@0 u8 pad` (Request guild member download) |
| S2C | `[27, 3]` | `sub_58D2F0` `.c:354932` | var | `@0 u8 mode, @1 u32 guildSerial, @5 u8 grade, @6 u32 emblemBack, @10 u32 emblemMark, @14 f64 guildDalant, @22 f64 guildGold, @30 u8[5], @35 u8 rankFlag, @36 u32[3] rankStats, @48 u8 flag48, @49 u16 rsv, @51 u8 guildNameLen, @52 char[guildNameLen], then u8 memberNum, then memberNum × (u8 nameLen, char[nameLen], u32 serial, u8 level, u32 pvpPt, i8 classCode, u8 rankMinus1)` |
| C2S | `[27, 6]` | `sub_58E2C0` `.c:355396` | 17 B | `@0 char guildName[17]` (Apply to join guild) |
| S2C | `[27, 7]` | `sub_58E340` `.c:355413` | 22 B | `@0 u8 errCode, @1 u32 guildSerial, @5 char guildName[17]` (Join apply result) |
| S2C | `[27, 8]` | `sub_58DF00` `.c:355246` | 26 B | `@0 u32 applierSerial, @4 char applierName[17], @21 u8 level, @22 u32 classOrPvp` (Incoming join application) |
| C2S | `[27, 10]` | `sub_58E690` `.c:355520` | 1 B | `@0 u8 pad` (Leave guild) |
| S2C | `[27, 11]` | `sub_58E6E0` `.c:355535` | 1 B | `@0 u8 errCode` (`0`=left guild) |
| C2S | `[27, 13]` | `sub_58EA50` `.c:355663` | 5 B | `@0 u8 bAcceptOrAction, @1 u32 memberSerial` (Accept/Reject join or kick) |
| C2S | `[27, 21]` | `sub_58FB20` `.c:356195` | 4 B | `@0 u32 emblemCode` (Buy/change guild emblem) |
| S2C | `[27, 24]` | `sub_58F810` `.c:356087` | 26+ B | `@0 u8 action, @1 u8 sub, ..., @18 u32 param1, @22 u32 guildOrMemberSerial` (Guild emblem/vote state inform) |
| C2S | `[27, 25]` | `sub_58FD80` `.c:356282` | 5 B | `@0 u32 memberSerial, @4 u8 newGrade` (Change member grade/rank) |
| C2S | `[27, 33]` | `sub_58CF10` `.c:354805` | 4 B | `@0 u32 guildSerial` (Query guild info) |
| S2C | `[27, 34]` | `sub_58CF50` `.c:354815` | 43 B | `@0 u32 guildSerial, @4 char guildName[17], @21 u8 grade, @22 u32 emblemBack, @26 u32 emblemMark, @30 u32 stat0, @34 u32 stat1, @38 u32 stat2, @42 u8 allianceFlag` |
| C2S | `[27, 35]` | `sub_58EAB0` `.c:355682` | 8 B | `@0 u32 gold, @4 u32 dalant` (Guild bank money I/O) |
| S2C | `[27, 36]` | `sub_58EB10` `.c:355699` | 9 B | `@0 u8 errCode, @1 u32 newDalant, @5 u32 newGold` (Money I/O result) |
| S2C | `[27, 40]` | `sub_58D040` `.c:354844` | 25 B | `@0 u32 guildSerial, @4 u8 grade, @5 u32 emblemBack, @9 u32 emblemMark, @13 u32 rankStat0, @17 u32 rankStat1, @21 u32 rankStat2` (Guild rank/emblem broadcast update) |
| S2C | `[27, 43]` | `sub_58E060` `.c:355293` | var | `@0 u16 rsv, @2 u8 count`, then `count × 7 B`: `@0 u32 memberSerial, @4 u8 mapIdx, @5 u8 rsv, @6 u8 regionIdx` (Online guild members location) |
| C2S | `[27, 47]` | `sub_590550` `.c:356527` | 5 B | `@0 u8 voteChoice, @1 u32 voteSerial` (Guild vote) |
| C2S | `[27, 102]` | `sub_593110` `.c:358064` | 5 B | `@0 u32 param, @4 u8 flag` (Guild room/notice action) |
| C2S | `[27, 113]` | `sub_593550` `.c:358248` | 91 B | `@0 u8 count, @1 count × (char name[17], u8 flag)` (Guild battle/honor list) |

### 4.3 `CNetMsgProcessor_Vote` (`byType = 26`, `sub_5860D0` `.c:350379`)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| C2S | `[26, 1]` | `sub_5861D0` `.c:350416` | `4 + msgLen` B | `@0 u8 targetScope (0..7), @1 u16 msgLen (<=1280), @3 char msg[msgLen+1]` (Propose race vote) |
| S2C | `[26, 2]` | `sub_5865D0` `.c:350556` | 1 B | `@0 u8 errCode` (`0`=vote started; else `sub_586930`) |
| S2C | `[26, 3]` | `sub_586630` `.c:350574` | `9 + msgLen` B | `@0 u32 voteSerial, @4 u8 voteType, @5 u16 msgLen, @7 u16 rsv, @9 char msg[msgLen]` (Vote question broadcast) |
| S2C | `[26, 33]` | `sub_586680` `.c:350590` | `17 + msgLen` B | `@0 u32 voteSerial, @4 u8 voteType, @5 u16 msgLen, @7 u8 votedFlag, @8 u16 yesCnt, @10 u16 noCnt, @12 u8[5], @17 char msg[msgLen]` (Active vote sync on login) |
| S2C | `[26, 4]` | `sub_586720` `.c:350621` | 8 B | `@0 u32 voteSerial, @4 u16 yesCnt, @6 u16 noCnt` (Live tally update) |
| C2S | `[26, 5]` | `sub_586850` `.c:350681` | 5 B | `@0 u32 voteSerial, @4 u8 choice` (Cast vote) |
| S2C | `[26, 6]` | `sub_586890` `.c:350696` | 9 B | `@0 u8 errCode, @1 u32 voteSerial, @5 u16 yesCnt, @7 u16 noCnt` (Cast vote result) |
| S2C | `[26, 7]` | `sub_5867C0` `.c:350654` | 8 B | `@0 u32 voteSerial, @4 u16 yesCnt, @6 u16 noCnt` (Vote closed/final tally) |

### 4.4 `CNetMsgProcessor_Patriarch` (`byType = 56`, `sub_597A50` `.c:360931`)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| C2S | `[56, 1]` | `sub_597C90` `.c:360980` | 0 B | Request patriarch candidate ranking list |
| S2C | `[56, 2]` | `sub_597CC0` `.c:360986` | `1 + 47*N` B | `@0 u8 count`, `N × 47 B`: `@0 u8 classCode, @1 f64 pvpPt, @9 u32 winCnt, @13 char name[17], @30 char guildName[17]` |
| C2S | `[56, 3]` | `sub_5984B0` `.c:361207` | 0 B | Request ballot / registered candidates |
| S2C | `[56, 5]` | `sub_597F00` `.c:361043` | `1 + 39*N` B | `@0 u8 count`, `N × 39 B`: `@0 u8 rankIdx, @1 char name[17], @18 char guildName[17], @35 u32 score` |
| C2S | `[56, 4]` | `sub_5984F0` `.c:361218` | 18 B | `@0 u8 classSlot, @1 char candidateName[17]` (Vote for patriarch candidate) |
| S2C | `[56, 6]` | `sub_598120` `.c:361099` | `4 + 19*N` B | `@0 u8 flag, @1 u8 totalPct, @2 u8 castPct, @3 u8 count`, `N × 19 B`: `@0 u8 rankIdx, @1 char name[17], @18 u8 pct` |
| S2C | `[56, 7]` | `sub_5982E0` `.c:361149` | 85 B | `5 × char name[17]` (Elected Patriarch + 4 Archons) |
| C2S | `[56, 8]` | `sub_598590` `.c:361239` | 18 B | `@0 u8 archonSlot, @1 char charName[17]` (Appoint archon request) |
| S2C | `[56, 9]` | `sub_598630` `.c:361260` | 19 B | `@0 u8 archonSlot, @1 u8 errCode (0=prompt confirm via [56,10]), @2 char charName[17]` |
| C2S | `[56, 10]` | `sub_598780` `.c:361315` | 18 B | `@0 u8 archonSlot, @1 char charName[17]` (Confirm archon appointment) |
| S2C | `[56, 11]` | `sub_598820` `.c:361336` | 1 B | `@0 u8 resultFlag` |
| C2S | `[56, 12]` | `sub_598990` `.c:361395` | 1 B | `@0 u8 slot` (Query council member) |
| S2C | `[56, 13]` | `sub_598860` `.c:361348` | 27 B | `@0 u8 status, @1 u8 slot, @2 f64 pvpPt, @10 char name[17]` |
| S2C | `[56, 14]` | `sub_598A00` `.c:361414` | 18 B | `@0 u8 titleIdx, @1 char name[17]` (Archon appointment announcement) |
| C2S | `[56, 15]` / `[56, 16]` | `sub_598A90`/`sub_598B30` | 18 B / 0 B | `[56,15]`: `@0 u8 slot, @1 char name[17]`; `[56,16]`: request council roster |
| S2C | `[56, 17]` | `sub_598B60` `.c:361465` | 108 B | `4 × 27 B`: `@0 u8 grade (0xFF=vacant), @1 u8 slot, @2 f64 pvpPt, @10 char name[17]` |
| S2C | `[56, 255]` | `sub_598470` `.c:361200` | 1 B | `@0 u8 errCode` (`sub_598CC0`) |

### 4.5 `CNetMsgProcessor_Dungeon` (`byType = 19`, `sub_563DE0` `.c:330039`, S2C-only)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| S2C | `[19, 2]` | `sub_563F40` `.c:330085` | 1 B | `@0 u8 errCode` (`0`=dungeon gate open ok; else `sub_564680`) |
| S2C | `[19, 3]` | `sub_563FB0` `.c:330103` | 19 B | `@0 u16 gateIndex, @2 u32 gateSerial, @6 u32 ownerSerial, @10 u16 recIndex, @12 u8 state, @13 i16 pos[3]` (Gate create) |
| S2C | `[19, 4]` | `sub_564120` `.c:330157` | 6 B | `@0 u16 gateIndex, @2 u32 gateSerial` (Gate destroy) |
| S2C | `[19, 5]` | `sub_564170` `.c:330169` | 19 B | Same 19 B layout as `[19, 3]` (Gate fixposition) |
| S2C | `[19, 6]` | `sub_5642F0` `.c:330228` | 7 B | `@0 u8 newState, @1 u16 gateIndex, @3 u32 gateSerial` (Gate state change) |
| S2C | `[19, 8]` | `sub_5643D0` `.c:330246` | 8 B | `@0 u8 errCode, @1 u8 mapCode, @2 i16 pos[3]` (Enter dungeon result -> map warp) |
| S2C | `[19, 9]` | `sub_5644C0` `.c:330277` | 1 B | `@0 u8 bSuccess (0=clear, 1=fail)` (Dungeon mission complete/close) |
| S2C | `[19, 11]` | `sub_564540` `.c:330291` | 8 B | `@0 u8 errCode, @1 u8 mapCode, @2 i16 pos[3]` (Exit dungeon warp) |
| S2C | `[19, 12]` | `sub_564620` `.c:330319` | 4 B | `@0 u16 remainSec, @2 u16 remainMonsters` (Dungeon timer & monster count) |

### 4.6 `CNetMsgProcessor_Post` (Mail, `byType = 58`, `sub_59C4F0` `.c:363457`)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| C2S | `[58, 1]` | `sub_59C600` `.c:363500` | 247 B | `0xF7` B send-mail struct (recipient, title, body, item serial/slot, attached gold) |
| S2C | `[58, 2]` | `sub_59C630` `.c:363506` | 5 B | `@0 u8 errCode, @1 u32 newGold` (`sub_41A670`) |
| C2S | `[58, 3]` | `sub_59C720` `.c:363550` | 0 B | Request inbox headers |
| S2C | `[58, 4]` | `sub_59C750` `.c:363556` | 46 B | `@0 u8 listIdx, @1 u32 postSerial, @5 char sender[17], @22 char title[21], @43 u8 state, @44 u8 hasAttach, @45 u8 mode` |
| C2S | `[58, 5]` | `sub_59C9C0` `.c:363667` | 4 B | `@0 u32 postSerial` (Read mail content) |
| S2C | `[58, 6]` | `sub_59C9F0` `.c:363677` | 225 B | `@0 u8 errCode, @1 u32 postSerial, @5 char content[201], @206 u8 itemTable, @207 u16 itemIdx (0xFFFF=none), @209 u32 durOrQty, @213 u32 maxDur, @217 u32 lvBit, @221 u32 goldAttach` |
| C2S | `[58, 7]` | `sub_59CC00` `.c:363762` | 4 B | `@0 u32 postSerial` (Return mail) -> S2C `[58, 8]` `sub_59CC30` (1 B `@0 u8 errCode`) |
| C2S | `[58, 9]` | `sub_59CC90` `.c:363786` | 4 B | `@0 u32 postSerial` (Take item/gold) -> S2C `[58, 10]` `sub_59CCC0` (1 B `@0 u8 errCode`) |
| C2S | `[58, 11]` | `sub_59CE10` `.c:363860` | 4 B | `@0 u32 postSerial` (Delete mail) -> S2C `[58, 12]` `sub_59CE40` (5 B `@0 u32 postSerial, @4 u8 errCode`) |
| S2C | `[58, 13]` | `sub_59CEA0` `.c:363890` | 263 B | `0x107` B new-mail arrival push (`@0 u8 errOrFlag, @1 u32 postSerial, ...`) |
| C2S | `[58, 14]` | `sub_59CFF0` `.c:364005` | 4 B | `@0 u32 postSerial` (Mark read/ack) -> S2C `[58, 15]` `sub_59D020` (5 B `@0 u8 errCode, @1 u32 postSerial`) |

### 4.7 `CNetMsgProcessor_Nuclear` (`byType = 60`, `sub_5A24C0` `.c:366966`)
| Dir | Opcode | Fn & Line | Size | Exact Wire Layout (packed) |
|---|---|---|---:|---|
| S2C | `[60, 0]` | `sub_5A25D0` `.c:367012` | 1 B | `@0 u8 state` (`0`=armed, `1`=client sends `[60,1]`, `2`=launch ready, `>2`=error) |
| C2S | `[60, 1]` | `sub_5A26D0` `.c:367056` | 2 B | `@0 u16 itemSerial` (Arm nuclear control item) |
| C2S | `[60, 2]` | `sub_5A27D0` `.c:367101` | 12 B | `@0 f32 targetPos[3]` (Designate nuclear drop coordinates) |
| S2C | `[60, 3]` | `sub_5A2A30` `.c:367187` | 17 B | `@0 u32 rsv, @4 f32 pos[3], @16 u8 slot` (Target confirmed) |
| S2C | `[60, 4]` | `sub_5A28F0` `.c:367151` | 2 B | `@0 u8 race, @1 u8 slot` (Incoming nuclear strike warning) |
| S2C | `[60, 5]` | `sub_5A2A90` `.c:367203` | 5 B | `@0 u8 race, @1 u8[3], @4 u8 slot` (Nuclear detonation/impact) |
| S2C | `[60, 6]` | `sub_5A2AD0` `.c:367212` | 2 B | `@0 u8 race, @1 u8 slot` (Strike ended) |
| S2C | `[60, 7]` | `sub_5A29D0` `.c:367177` | 14 B | `@0 u8 race, @1 u8 slot, @2 f32 pos[3]` (Missile position update) |
| S2C | `[60, 8]`/`[60, 9]` | `sub_5A2B70`/`sub_5A2BD0` | 2 B | `@0 u8 race, @1 u8 slot` (Strike cancelled/expired) |
| S2C | `[60, 10]` | `sub_5A2C30` `.c:367246` | `1 + 14*N` B | `@0 u8 count (<=9)`, `N × 14 B`: `@0 u8 race, @1 u8 slot, @2 f32 pos[3]` (Active nuclear sync) |

### 4.8 `DynamicPortal` (`61`), `HolyGem` (`62`), `HolyGuardian` (`63`), `GroupEnchant` (`65`)
- **`DynamicPortal` (`61`, `sub_5A2FD0` `.c:367363`)**:
  - C2S `[61, 6]` `sub_5A3260` (`.c:367424`, 5 B): `@0 u32 portalSerial, @4 u8 outIndex`.
  - S2C `[61, 1]` (`sub_5A3090`), `[61, 2]` (`sub_5A30C0`), `[61, 3]` (`sub_5A30F0`), `[61, 5]` (`sub_5A3170`): native AoP 4.15 stubs (`OutputDebugStringA` only).
- **`HolyGem` (`62`, `sub_5A3380` `.c:367452`)**: S2C `[62, 1]` (`sub_5A3410`), `[62, 2]` (`sub_5A3440`), `[62, 3]` (`sub_5A3470`) are native `OutputDebugStringA` stubs (0 C2S).
- **`HolyGuardian` (`63`, `sub_5A3560` `.c:367518`)**: S2C `[63, 1]` (`sub_5A3620`), `[63, 2]` (`sub_5A3650`), `[63, 3]` (`sub_5A3680`), `[63, 4]` (`sub_5A36A0`) are native `OutputDebugStringA` stubs (0 C2S).
- **`GroupEnchant` (`65`, `sub_5A81B0` `.c:369835`)**: native 1-line stub (`return byType == 65;`), 0 S2C/C2S.

### 4.9 Secondary Gameplay Processors (`Siege` 28, `Summon` 22, `Unit` 23, `TransportShip` 33, `BossSms` 52, `Event` 11)
- **`Siege` (`28`, `sub_572550` `.c:338868`)**: C2S `[28,1]` `sub_572600` (2 B `@0 u16 kitSerial`, enter siege) -> S2C `[28,2]` `sub_572660` (1 B `u8 errCode`), S2C `[28,3]` `sub_5726D0` (9 B `@0 u32 serial, @4 u16 rsv, @6 u8 mode, @7 u16 kitIdx`, broadcast); C2S `[28,4]` `sub_572740` (1 B pad, exit siege) -> S2C `[28,5]` (1 B `u8 errCode`), S2C `[28,6]` `sub_5727F0` (6 B `@0 u32 serial, @4 u16 kitIdx`, exit broadcast).
- **`Summon` (`22`, `sub_571900` `.c:338298`)**: C2S `[22,1]` `sub_571A20` (8 B, summon animus) -> S2C `[22,2]` `sub_571AA0` (`@0 u8 err, @1 u32 serial, @5 u16 hp, @7 u16 fp, @9 u64 exp, @17 u16 lv`); C2S `[22,3]` (0 B, recall) -> S2C `[22,4]` (`@0 u8 err, ...`); C2S `[22,5]` (1 B `u8 mode`, AI mode) -> S2C `[22,6]`; C2S `[22,7]` (7 B, attack target) -> S2C `[22,8]` (1 B `u8 err`); S2C `[22,9]`/`[22,10]` (HP/FP alter), `[22,11]` (exp), `[22,12]` (`@2 u32 serial`, level up), `[22,14]` (unsummon).
- **`Unit` (`23`, `sub_572AA0` `.c:339106`)**: `[23,9/10]` MAU repair already covered; remaining opcodes: `[23,1/2]` buy frame (5 B C2S), `[23,3/4]` buy part (5 B C2S), `[23,5/6]` tune parts (var C2S), `[23,7/8]` sell unit (9 B C2S), `[23,11/12]` bullet refill (var C2S; S2C `@30 u32 dalant, @34 u32 gold`), `[23,13/14]` delivery (15 B C2S), `[23,15/16]` take unit (0 B C2S), `[23,17/18]` leave unit (0 B C2S), `[23,19/20]` booster (6 B C2S), `[23,21]` destroy, `[23,23/24]` return (3 B C2S), `[23,25..27]` gauge/durability.
- **`TransportShip` (`33`, `sub_561CD0` `.c:328853`, S2C-only)**: `[33,1]` `sub_561DD0` (7 B: `@0 u8 state, @1 u8 bArrive, @2 u8 portIdx, @3 u32 remainSec`), `[33,2]` `sub_5620A0` (depart notice), `[33,3]` `sub_5620F0` (1 B `u8 state`, dock notice), `[33,4]` `sub_562180` (consume ship ticket).
- **`BossSms` (`52`, `sub_595D00` `.c:359716`)**: C2S `[52,1]` `sub_595DB0` (`2 + len` B: `@0 u8 len (<=48), @1 char msg[len+1]`) -> S2C `[52,2]` `sub_595E90` (1 B `u8 errCode`), `[52,3]` `sub_595EF0` (notice), `[52,4]` `sub_595F20` (1 B `u8 flag`), `[52,5]` `sub_595F80` (`@0 u8 err, @1 u32 val, @5 char text[]`).
- **`Event` (`11`, `sub_584170` `.c:349199` missing highlights)**: S2C `[11,10]`/`[11,11]`/`[11,15]` PvP points (`@0 f64`, `[11,11]` + `@8 u8`), `[11,13]` AlterFP (`@0 f32`), `[11,36]` (`0x24`, 5 B: `@0 u8 kind [0=GP,1=PP,2=KP], @1 u32 val`), `[11,37]` (`0x25`, 12 B: `@0 u32 gp, @4 u32 pp, @8 u32 kp`).

---

## 5. Verified `sub_XXXXXX` Symbol Claims Summary (for `symbol_claims.tsv`)

All 31 RTTI dispatchers & wrappers verified directly in `RF_Online_415.bin.c`:
- Base/Transport: `0x0055F7A0` (`CNetMsgProcessor_Base::ctor`), `0x0055F830` (`SendNetMessage`).
- Core Covered Dispatchers: `0x005A3950` (`Chat`), `0x0059E130` (`Position`), `0x00582780` (`Combat`), `0x00560F00` (`Map`), `0x00584170` (`Event`), `0x00577120` (`ItemTrade`), `0x0055F940` (`Party`), `0x0057E470` (`Assist`), `0x00586B60` (`HSKQuest`), `0x00583F50` (`HackShield`), `0x00572AA0` (`Unit`).
- Wave-1 Priority Dispatchers: `0x00596D50` (`Buddy`), `0x0058C6F0` (`Guild`), `0x005860D0` (`Vote`), `0x00597A50` (`Patriarch`), `0x00563DE0` (`Dungeon`), `0x0059C4F0` (`Post`), `0x005A24C0` (`Nuclear`), `0x00572550` (`Siege`), `0x00571900` (`Summon`), `0x00561CD0` (`TransportShip`), `0x00595D00` (`BossSms`), `0x00596150` (`Notify`), `0x00595490` (`Billing`).
- Native AoP 4.15 Stubs / Legacy Anti-Cheat (eligible for `SKIPPED`/`MODERNIZE` triage): `0x005A2FD0` (`DynamicPortal`, S2C stubs `0x005A3090`/`0x005A30C0`/`0x005A30F0`/`0x005A3170`), `0x005A3380` (`HolyGem`, stubs `0x005A3410`/`0x005A3440`/`0x005A3470`), `0x005A3560` (`HolyGuardian`, stubs `0x005A3620`/`0x005A3650`/`0x005A3680`/`0x005A36A0`), `0x005A81B0` (`GroupEnchant`, 1-line stub), `0x005A8660` (`Security`), `0x005A3790` (`GameGuard`), `0x005A2E00` (`Apex`).
