# SynaptixZoneServer Wire Protocol Reference (native parity stage 6 of 6, schema_version 2.0.0)

> **Machine-Readable Source of Truth:** `docs/contract/protocol.json`
> **Every opcode with its byte layout:** `docs/contract/PACKETS.md` (for people), `docs/contract/native_packets.json` (for programs). When this file and those differ, those are right.
> **Start here as a client developer:** `docs/contract/GODOT_CLIENT_GUIDE.md`
> **Companion Bridge Spec:** `docs/contract/bridge.md`
> **Portal Sequence Spec:** `docs/contract/portal_sequence.md`
> **Release Candidate Notes:** `docs/RELEASE_NOTES_S6_RC.md` · **Deferred 30 Handlers:** `docs/OPEN_QUESTIONS.md` (`OQ-10`)

---

## 1. Global Client Conventions

| Convention | Exact Rule |
|---|---|
| **Endianness** | Little-endian across all headers and fields. |
| **Framing** | LoginServer (`:10001`): plain `[u16 len][u8 type0][u8 type1][payload]`. ZoneServer (`:27780`): `VCAES` AES-192-CBC envelope wrapping the same inner frame. |
| **Protocol Version & Key** | `dwProtocolVer = 100644` (`PROTOCOL_VER_NATIVE_CLIENT_415`, retained alongside `126455` per `OQ-02` during dual-client rollout; toggleable in `zoneserver.toml`), `szClientVerCheckKey = "52072683585349557489054684894512"` (`32B` + NUL). `dwKey[4] = CalcCodeKey(master_keys)`. |
| **Server Tick Rate** | `20 Hz` (`50 ms` per tick). |
| **Keepalive & Anti-SH** | Both sides send `[101, 1]` (1 B) after `2500 ms` without sending; the answer is `[101, 2]` (1 B). The old empty `[101, 0]` is ignored. On every `[102, 2]` the client waits `>= 5000 ms` (bridge: `5050`) and sends `[102, 3]`; the next `[102, 2]` follows at once, for the whole session. `< 4500 ms` or a wrong key: disconnected. |
| **Coordinates & BSP** | Right-handed **Y-up** (`X`, `Y` vertical, `Z`), `1:1` with RF `.bsp`/`.ebn` and `wall_edits.rs`. `f32[3]` in spawn/move/portal packets; `FloatToShort` (`i16[3]`) in AOI broadcasts. |
| **Height Handling** | Server snaps `Y` to BSP floor (`±23.0` unit step tolerance); eye height is `+16.0` units above feet. |
| **Angle Unit** | `u8` (`0..=255`): `radians = yaw * 2π / 256`, `degrees = yaw * 360 / 256`. |
| **Movement Speeds** | Walk `40.0` units/s, Run `60.0` units/s; effective speed `= base * (1 + buff_pct) + flat_add_speed`. |
| **Serials & Actor Kinds** | Characters: `0`=Player, `1`=Monster, `2`=NPC, `3`=Animus, `4`=Tower, `5`=HolyStone, `6`=HolyKeeper, `7`=Trap, `8`=NuclearBomb, `11`=Automine, `12`=NuclearEffect. Things: `0`=ItemBox, `1`=DarkHole, `2`=ParkingUnit (MAU), `4`=GravityStone. |
| **Name Encodings** | Fixed-width NUL-terminated single-byte strings (CP949/Windows-1252/ASCII). `wszCharName` = `17B` (max `16` chars); `szClassCode` = `5B`; chat text max `255B`. |
| **Wire force rule** | `[5, 3]` and `[17, 1]` `wForceSerial` carry the **item serial** of the force from the list `[3, 10]`, not the `m_dwIndex` of `Force.dat`. |

---

## 2. Main messages

Only the messages a client meets first. Sizes are bytes after the 4 byte head.

| Wire | Dir | Struct / Name | Size | System | Status |
|---|---|---|---|---|---|
| `[1, 1]` | C->S | `_enter_world_request_zone` | 58B | 6.1 | `DONE` |
| `[1, 2]` | S->C | `_enter_world_result_zone` | 3B | 6.1 | `DONE` |
| `[1, 6]` / `[1, 7]` | C<->S | `_moveout_user_request/result_zone` (an empty request is accepted) | 1B / 11B | 6.1 | `DONE` |
| `[1, 8]` / `[1, 9]` | C<->S | `_reged_char_request/result_zone` | 0B / 221B | 6.1 | `DONE` |
| `[1, 10]` / `[1, 11]` | C<->S | `_add_char_request/result_zone` | 28B / 2B | 6.1 | `DONE` |
| `[1, 12]` / `[1, 13]` | C<->S | `_del_char_request/result_zone` | 1B / 2B | 6.1 | `DONE` |
| `[1, 14]` / `[1, 15]` | C<->S | `_sel_char_request/result_zone` | 1B / 14B | 6.1 | `DONE` |
| `[1, 22]` / `[1, 23]` | C<->S | `_alive_char_request/result` | 23B / 74B | 6.1 | `DONE` |
| `[1, 26]` / `[1, 27]` | C<->S | `_notify_local_time_request/result_zone` | 0B / 4B | 6.1 | `PARTIAL` |
| `[3, 1]` / `[3, 2]` | C<->S | `_new_pos_start_request/result` | 1B / 1B | 6.2 | `DONE` |
| `[3, 4]` | S->C | `_base_download_result_zocl` | 274B | 6.2 | `DONE` |
| `[3, 6]` | S->C | `_inven_download_result_zocl` | 1B or `3+21N` | 6.2 | `DONE` |
| `[3, 16]` / `[3, 17]` | S->C | `_monster_create_zocl` / `_npc_create_zocl` | 17B / 14B | 6.4 | `DONE` |
| `[3, 20]` / `[3, 28]` | S->C | `_itembox_create_zocl` / `_itembox_destroy_zocl` | 25B / 2B | 6.4 | `DONE` |
| `[3, 22]` / `[3, 24]` / `[3, 25]` | S->C | Player / Monster / NPC destroy | 7B / 7B / 6B | 6.4 | `DONE` |
| `[3, 41]` | C->S | `_exit_save_data_request_clzo` | 0B | 6.1 | `DONE` |
| `[4, 1]` / `[4, 2]` / `[4, 19]` | C->S | Obfuscated move / real-move / stop | 22B / 16B / 16B | 6.3 | `DONE` |
| `[8, 1]` / `[8, 2]` | C<->S | `_move_potal_request/result` | 7B / 15B | 6.3 | `DONE` |
| `[8, 3]` | C->S | Bind point register | 2B | 6.3 | `DONE` |
| `[251, 10]` | C->S | `AtmosphereSyncRequest` (modern opt-in) | `2+N` | 6.4 | `DONE` |
| `[251, 11]` | S->C | `ServerCapabilities` (OQ-04, modern only) | 9B | 6.1 | `DONE` |
| `[5, 1]` / `[5, 2]` / `[5, 3]` | C->S | `_attack_gen/skill/force_request_clzo` | 8B / 20B / 17B | 6.5 | `DONE` |
| `[5, 6]` | S->C | `_attack_error_result_zocl` (native codes: `-3` range, `-5` delay, `-6` target, `-16` no force, `-25` cost, `-37` state, `-41` flying) | 1B | 6.5 | `DONE` |
| `[12, 14]` / `[12, 15]` | S->C | `_economy_history/rate_inform_zocl`, once per spawn (tax for NPC prices) | 72B / 21B | 6.9 | `DONE` |
| `[17, 3]` / `[17, 6]` / `[17, 9]` | S->C | `_force/skill/class_skill_result_other_zocl`, to players nearby | 18B | 6.5 | `DONE` |
| `[7, 2]` / `[7, 3]` | C<->S | `_itembox_take_request_clzo` / `_result_zocl` (`0` OK, `11` BAG_FULL) | 4B / 1B or 23B | 6.9 | `DONE` |
| `[7, 26]` | C->S | `_use_recover_loss_exp_item_request_clzo` | 2B | 6.7 | `PARTIAL` |
| `[11, 1]` / `[11, 4]` / `[11, 13]` / `[11, 19]` | S->C | Level-up / EXP rate (`u32`) / speed of the equipment (`f32`) / money | 5B / 4B / 4B / 9B | 6.7 | `DONE` |
| `[11, 6]` / `[11, 24]` / `[11, 26]` | C->S | SelectClass / InitClass / InitClassCost | 3B / 1B / 0B | 6.7 | `DONE` |
| `[17, 1]` / `[17, 4]` / `[17, 7]` | C->S | Force / Skill / ClassSkill buff cast (`[17, 4]`: `u8` index; the old 16B form is still accepted) | 16B / 15B / 16B | 6.6 | `DONE` |
| `[7, 17]` / `[7, 18]` | C<->S | Talic item upgrade request / result | var / 1B | 6.8 | `DONE` |
| `[12, 1]` / `[12, 4]` / `[12, 10]` / `[12, 11]` | C->S | NPC Store buy/sell & Dalant<->Gold exchange (10% tax) | var / 4B | 6.9 | `DONE` |
| `[18, 1/4/10/13/19/22]` | C->S | Direct Trade ask/answer/lock/add (7B)/bet/ok (`[18, 22]` = 16B `dwKey[4]`, must be the key calculated from `[18, 6]`) | 2..16B | 6.10 | `DONE` |
| `[18, 3/6/15/18/21/25]` | S->C | Direct Trade ask / start with key / item / item removed / money / done | 6 / 30 / 23 / 2 / 5 / 11B | 6.10 | `DONE` |
| `[30, 3/5/9/11/23/30/32]` | C->S | Auction House register / change price / own list / take back / tax / buy / search | 16 / .. / .. / 7 / 0 / 93 / 14B | 6.10 | `DONE` |
| `[34, 1/3/14/18]` | C->S | Account Trunk establish / download / move / money (needs the bank NPC nearby) | var / 5B / 9B | 6.9 | `DONE` |
| `[34, 5/9/10/12]` | C->S | Account Trunk new password / place / split / potion split | 44 / 6 / 7 / 7B | 6.9 | `DONE` |
| `[34, 8/11/13/25]` | S->C | Account Trunk extension / split / potion split / state (2 has one, 1 must pay, 0 free) | 10 / 9 / 9 / 1B | 6.9 | `DONE` |
| `[58, 1/3/5/9/11/14]` | C->S | Post mail send / list / read / claim / delete / return confirm (value = place in the mailbox) | 247B / 4B | 6.10 | `DONE` |
| `[58, 2/4/6/10/12/15]` | S->C | Post mail send result / one row / content / claim / delete / return | 5 / 46 / 225 / 1 / 5 / 5B | 6.10 | `DONE` |
| `[2, 2/3/5/6/7/99]` | C->S | Local / Whisper (`[2, 3]`) / Party / Race / GM / Guild (`[2, 99]`) chat | var | 6.11 | `DONE` |
| `[2, 11]` | S->C | `_announ_message_receipt_udp`: race 4, guild 7, one member 8, committee 11, all 14, trade 19 | 26+N | 6.11 | `DONE` |
| `[2, 13/20/101]` | C->S | Guild committee / Trade (1000 Dalant a line) / Whisper to 4 players | var | 6.11 | `DONE` |
| `[16, 1/3/9/11/13/15/17/28/31]` | C->S | Party invite / answer / leave / kick / disjoint / succession / lock / loot share / away invite | 0..17B | 6.12 | `DONE` |
| `[16, 19..26]` | S->C | Party member state, then HP / FP / SP rate / level / place / effect | 17+3N, 5..9B | 6.12 | `DONE` |
| `[27, x]` | C->S | Guild establish / download / apply / accept / leave / bank / GvG suggest / gravity stone / goal / list | 0..17B | 6.12 | `PARTIAL` |
| `[31, 3/8/12/15]` | C->S | Buddy download / add / add answer (7B) / delete | 1..23B | 6.12 | `DONE` |
| `[31, 1/2/4/5/10/11/13/16]` | S->C | Buddy online / offline / list / moved / refused / question / answer / removed | 6 / 4 / 2+N / 6 / 18 / 23 / 29 / 5B | 6.12 | `DONE` |
| `[24, 3/9/10/11/14/17/49]` | C->S | Quest waited select / reward select / NPC list / NPC dialog / accept / give up | 1 / 3 / 4 / 4 / 1 / 8 / 1B | 6.13 | `DONE` |
| `[24, 1/5/6/18/50]` | S->C | Quest added / finished / progress / NPC result / given up | 14 / 1 / 4 / 1 / 1B | 6.13 | `DONE` |
| `[13, 22/25/30/31/32/35/106/108]` | C->S | Gesture / WindowInfo (56B) / Block flags / Group target | 1..56B | 6.16 | `DONE` |
| `[8, 9]` / `[8, 10]` | C<->S | Return Gate enter request / result | 2B / 1B | 6.14 | `DONE` |
| `[13, 2/4/115/120]` | C->S | Force/Animus Inven Swap (6B) / Patriarch Punishment / Patriarch Tax Rate | 1..20B+N | 6.14–6.15 | `DONE` |
| `[14, 1/3/9/11]` | C->S | Mining start / cancel / ore cutting / ore into bag | 1..5B | 6.14 | `DONE` |
| `[17, 18/20/27/34/38/40..42/99/102]` | C->S | Guard Tower / Trap / Recall Teleport & Decide / ThrowSkill & ThrowUnit | 3..25B | 6.14 | `DONE` |
| `[22, 1/3/5/7]` | C->S | Cora Animus recall / return / command / target | 0..8B | 6.14 | `DONE` |
| `[23, 1/3/5/7/9/13/19]` | C->S | Bellato MAU buy / sell / tune / repair / bullet fill / delivery / leave | 5..15B | 6.14 | `DONE` |
| `[25, 24]` / `[25, 25]` | C<->S | MoveToOwnStoneMap request / result | 0B / 8B | 6.15 | `DONE` |
| `[26, 1/5]` | C->S | Race Vote propose / cast (`[26, 5]` 5B) | 3B+N / 5B | 6.15 | `DONE` |
| `[28, 1/4]` | C->S | Siege Mode transform (2B) / release (1B) | 2B / 1B | 6.14 | `DONE` |
| `[35, 201/203/205/207/210]` | C->S | Dark Hole (`F-DH`) open / enter / exit / reenter answer | 0..7B | 6.14 | `DONE` |
| `[56, 4]` / `[60, 1/2]` | C->S | Patriarch Vote (18B) / Nuclear enable & target | 1..18B | 6.15 | `DONE` |

---

## 3. Golden Hex Fixtures 

The bridge tests still use the older bytes of `[8, 2]`, `[11, 13]`, `[18, 13]`, `[27, 56]` and `[30, 30]`; they change with the bridge.

| Fixture | Opcode | Payload Hex | Meaning |
|---|---|---|---|
| `server_capabilities_251_11` | `[251, 11]` S->C | `01 00 08 04 00 24 89 01 00` | `v1`, `Vanilla415`, `max_party=8`, `flags=0x0004` (`atmosphere_sync`), `proto=100644` |
| `move_portal_request_8_1` | `[8, 1]` C->S | `02 ff ff ff ff ff ff` | `portal_index=2`, `consume_serials=[0xFFFF; 3]` |
| `move_portal_result_8_2` | `[8, 2]` S->C | `00 04 00 00 c8 42 00 00 20 41 00 00 48 c3 00` | `err=0`, `map=4`, `pos=[100.0, 10.0, -200.0]`, `zone=0` |
| `force_buff_request_17_1` | `[17, 1]` C->S | `0c 00 00 00 00 e9 03 00 00 00 ff ff ff ff ff ff` | force item serial `12`, target player `1001` |
| `itembox_take_request_7_2` | `[7, 2]` C->S | `05 00 ff ff` | `box_index=5`, `add_item_serial=0xFFFF` |
| `level_up_11_1` | `[11, 1]` S->C | `e9 03 00 00 1f` | `player_serial=1001`, `new_level=31` |
| `alter_exp_inform_11_13` | `[11, 13]` S->C | `00 00 80 3f` | `fEquipSpeed = 1.0` (not EXP) |
| `attack_error_5_6` | `[5, 6]` S->C | `fd` | `ATTACK_ERR_OUT_OF_RANGE = -3` (`0xFD`) |
| `itembox_take_bag_full_7_3` | `[7, 3]` S->C | `0b` | `sErrorCode = 11` (`BAG_FULL`) |
| `exchange_gold_for_dalant_12_11` | `[12, 11]` C->S | `64 00 00 00` | `dwGold = 100` (S3) |
| `trunk_io_move_34_14` | `[34, 14]` C->S | `00 01 0a 00 00` | Inven->Trunk, `serial=10`, `slot=0` (S3) |
| `dtrade_add_18_13` | `[18, 13]` C->S | `00 0c 00 00 00 00 01` | Inven, `serial=12`, `slot=0`, `amount=1` (S3) |
| `dtrade_bet_18_19` | `[18, 19]` C->S | `00 88 13 00 00` | Dalant, `amount=5000` (S3) |
| `post_claim_58_9` | `[58, 9]` C->S | `01 00 00 00` | `post_serial=1` (S3) |
| `chat_whisper_2_3` | `[2, 3]` C->S | `41 6c 69 63 65 00 00 00 00 00 00 00 00 00 00 00 00 03 48 69 00` | `dst="Alice"`, `text="Hi"` (S4) |
| `party_loot_share_16_28` | `[16, 28]` C->S | `02` | `byLootShareMode=2` (Random) (S4) |
| `guild_establish_27_1` | `[27, 1]` C->S | `56 61 6e 67 75 61 72 64 00 00 00 00 00 00 00 00 00` | `wszGuildName="Vanguard"` (S4) |
| `buddy_add_answer_31_12` | `[31, 12]` C->S | `01 00 00 e9 03 00 00` | `bAccept=true`, `wAskerIndex=0`, `dwAskerSerial=1001` (S4) |
| `quest_npc_accept_24_17` | `[24, 17]` C->S | `01 00 00 00 0a 00 00 00` | `dwStoreIndex=1`, `dwNPCQuestIndex=10` (S4) |
| `darkhole_open_35_201` | `[35, 201]` C->S | `64 00 00 00` | `dwItemSerial=100` (S5) |
| `darkhole_enter_35_203` | `[35, 203]` C->S | `01 00 f4 01 00 00` | `wHoleIndex=1`, `dwHoleSerial=500` (S5) |
| `siege_transform_28_1` | `[28, 1]` C->S | `2a 00` | `wItemSerial=42` (S5) |
| `cast_vote_26_5` | `[26, 5]` C->S | `07 00 00 00 01` | `nVoteSerial=7`, `byCode=1` (S5) |
| `enter_return_gate_8_9` | `[8, 9]` C->S | `03 00` | `wGateInx=3` (S5) |
| `force_inven_change_13_2` | `[13, 2]` C->S | `00 0a 00 01 14 00` | `storage=0`, `serial=10`, `num=1`, `replace=20` (S5) |

> **Milestone S5 Complete:** All S0–S5 wire contracts (including Crag Mine Bridge Floor `SectorRMPlug`, `GmCommandSpec` registry + `world_security_audit_log`, Dark Hole `F-DH`, Chip War/Patriarch/Vote, Animus, MAU, Guard Tower, Trap, Mining, Siege Mode, and Atmosphere `[251, *]`) were cross-tested in both `zs-protocol` and `gdext/synaptix-protocol` at milestone S5. The parity audit changed many layouts after that; see `GODOT_CLIENT_GUIDE.md`.
