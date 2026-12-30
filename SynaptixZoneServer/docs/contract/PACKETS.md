# Every packet of the original 4.15 protocol

Generated on 2026-12-28 from the native ZoneServer source. The same data for programs is in
`native_packets.json`. How a client should use it: `GODOT_CLIENT_GUIDE.md`.

- All numbers are little-endian and **packed**: there are no gaps between the fields.
- A field is written as `offset name: type`. `{...}[n]` is a list of `n` rows; the offsets in a row start
  again at the first byte of the row, in the order that is shown.
- **Size** is the number of bytes after the 4 byte head. "up to n" means that the list at the end is cut
  after its last used row; the count field before it tells how many rows follow.
- For 653 places where the original names a fixed size, the size of the layout here was compared with it. All agree.
- **Server** says what `synaptix-zoned` does. "not sent" and "not handled" are gaps that
  `docs/audit/NATIVE_PARITY_AUDIT.md` lists with the reason. "nearby" marks messages that the players around get too.
- **N** is the line in the native source that sends or dispatches the packet.
- The Synaptix additions are not in this list: `[251, 1..4, 10, 11]`, `[17, 110]` from the client,
  and the empty `[101, 0]`. They are in `PROTOCOL.md` and `protocol.json`.


## 1: Lobby

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[1, 1]` | C→S | `_enter_world_request_zone` | 58 | 0 dwAccountSerial: u32<br>4 dwMasterKey: u32[4]<br>20 bFullMode: u8<br>21 dwProtocolVer: u32<br>25 szClientVerCheckKey: char[33] | handled | 202471 |
| `[1, 2]` | S→C | `_enter_world_result_zone` | 3 | 0 byResult: u8<br>1 byUserGrade: u8<br>2 bySvrType: u8 | sent | 124467 |
| `[1, 6]` | C→S | `_moveout_user_request_zone` | 1 | 0 byNextZoneType: u8 | handled | 202474 |
| `[1, 7]` | S→C | `_moveout_user_result_zone` | 11 | 0 byRetCode: u8<br>1 dwIP: u32<br>5 wPort: u16<br>7 dwZoneMasterKey: u32 | sent | 125422 |
| `[1, 8]` | C→S | `_reged_char_request_zone` | 0 | - | handled | 202477 |
| `[1, 9]` | S→C | `_reged_char_result_zone` | up to 221 | 0 byRetCode: u8<br>1 byCharNum: u8<br>2 iLockType: i32[3]<br>14 RegedList: {m_wszAvatorName: char[17], m_dwRecordNum: u32, m_byRaceSexCode: u8, m_bySlotIndex: u8, m_szClassCode: char[5], m_byLevel: u8, m_dwDalant: u32, m_dwGold: u32, m_dwBaseShape: u32, m_EquipKey: {zItemIndex: i16}[8], m_byEquipLv: u8[8], m_dwLastConnTime: u32}[3] | sent | 124753 |
| `[1, 10]` | C→S | `_add_char_request_zone` | 28 | 0 bySlotIndex: u8<br>1 wszCharName: char[17]<br>18 byRaceSexCode: u8<br>19 szClassCode: char[5]<br>24 dwBaseShape: u32 | handled | 202480 |
| `[1, 11]` | S→C | `_add_char_result_zone` | 2 | 0 byRetCode: u8<br>1 byAddSlotIndex: u8 | sent | 124916 |
| `[1, 12]` | C→S | `_del_char_request_zone` | 1 | 0 bySlotIndex: u8 | handled | 202483 |
| `[1, 13]` | S→C | `_del_char_result_zone` | 2 | 0 byRetCode: u8<br>1 bySlotIndex: u8 | sent | 124962 |
| `[1, 14]` | C→S | `_sel_char_request_zone` | 1 | 0 bySlotIndex: u8 | handled | 202486 |
| `[1, 15]` | S→C | `_sel_char_result_zone` | 14 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 dwWorldSerial: u32<br>6 dwDalant: u32<br>10 dwGold: u32 | sent | 125069 |
| `[1, 16]` | S→C | `_server_notify_inform_zone` | 6 | 0 wMsgCode: u16<br>2 dwPushIP: u32 | sent | 124222 |
| `[1, 17]` | C→S | `_tutorial_process_report_clzo` | 1 | 0 sDum: char | handled | 202489 |
| `[1, 21]` | S→C | `_not_arranged_char_inform_zocl` | up to 3451 | 0 byCharNum: u8<br>1 CharList: {dwSerial: u32, byLv: u8, byRaceSexCode: u8, dwDalant: u32, dwGold: u32, wszName: char[17], szServer: char[33], szClassCode: char[5]}[50] | sent | 124770 |
| `[1, 22]` | C→S | `_alive_char_request_clzo` | 23 | 0 byCase: u8<br>1 dwSerial: u32<br>5 wszNewName: char[17]<br>22 bySlotIndex: u8 | handled | 202492 |
| `[1, 23]` | S→C | `_alive_char_result_zocl` | 74 | 0 byRetCode: u8<br>1 dwSerial: u32<br>5 AliveChar: {m_wszAvatorName: char[17], m_dwRecordNum: u32, m_byRaceSexCode: u8, m_bySlotIndex: u8, m_szClassCode: char[5], m_byLevel: u8, m_dwDalant: u32, m_dwGold: u32, m_dwBaseShape: u32, m_EquipKey: {zItemIndex: i16}[8], m_byEquipLv: u8[8], m_dwLastConnTime: u32} | sent | 129063 |
| `[1, 26]` | C→S | `NotifyLocalTimeRequest` | 0 | - | handled | 202495 |
| `[1, 27]` | S→C | `_notify_local_time_result_zocl` | up to 37 | 0 byRet: u8<br>1 tm_sec: i32<br>5 tm_min: i32<br>9 tm_hour: i32<br>13 tm_mday: i32<br>17 tm_mon: i32<br>21 tm_year: i32<br>25 tm_wday: i32<br>29 tm_yday: i32<br>33 tm_isdst: i32 | sent | 197758 |

## 2: Chat

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[2, 1]` | C→S | `_chat_operator_request_clzo` | 258 | 0 byRaceCode: u8<br>1 bySize: u8<br>2 wszChatData: char[256] | handled | 202507 |
| `[2, 2]` | C→S | `_chat_circle_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202510 |
| `[2, 3]` | C→S | `_chat_far_request_clzo` | 274 | 0 wszName: char[17]<br>17 bySize: u8<br>18 wszChatData: char[256] | handled | 202513 |
| `[2, 4]` | S→C | `_chat_far_failure_zocl` | 1 | 0 bBlock: u8 | sent | 105323 |
| `[2, 5]` | C→S | `_chat_party_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202516 |
| `[2, 6]` | C→S | `_chat_race_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202519 |
| `[2, 7]` | C→S | `_chat_cheat_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202522 |
| `[2, 8]` | C→S | `_chat_race_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202525 |
| `[2, 9]` | C→S | `_chat_mgr_whisper_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202528 |
| `[2, 10]` | C→S | `_chat_map_recv_yesorno_clzo` | 1 | 0 byRecv: u8 | handled | 202531 |
| `[2, 10]` | S→C | `_chat_message_receipt_udp` | up to 282 | 0 byMessageType: u8<br>1 dwSenderSerial: u32<br>5 wszSenderName: char[17]<br>22 byRaceCode: u8<br>23 bFiltering: u8<br>24 byPvpGrade: u8<br>25 bySize: u8<br>26 wszChatData: char[256] | sent | 76817 |
| `[2, 11]` | C→S | `_chat_map_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202534 |
| `[2, 11]` | S→C | `_announ_message_receipt_udp` | up to 282 | 0 byMessageType: u8<br>1 bySenderRace: u8<br>2 dwSenderSerial: u32<br>6 wszSenderName: char[17]<br>23 byPvpGrade: u8<br>24 bySubType: u8<br>25 bySize: u8<br>26 wszChatData: char[256] | sent | 77190 |
| `[2, 12]` | C→S | `_chat_raceboss_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202537 |
| `[2, 12]` | S→C | `_chat_lock_inform_zocl` | 1 | 0 bLock: u8 | sent | 124253 |
| `[2, 13]` | C→S | `_chat_guild_est_sen_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202540 |
| `[2, 13]` | S→C | `_trans_gm_msg_inform_zocl` | up to 1283 | 0 wMsgSize: u16<br>2 wszChatData: char[1281] | not sent | 106091 |
| `[2, 14]` | C→S | `_chat_representation_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202543 |
| `[2, 14]` | S→C | `_trans_gm_msg_inform_zocl` | up to 1283 | 0 wMsgSize: u16<br>2 wszChatData: char[1281] | sent | 213968 |
| `[2, 15]` | C→S | `_chat_all_recv_yesorno_clzo` | 1 | 0 byRecv: u8 | handled | 202546 |
| `[2, 15]` | S→C | `_chat_steal_message_gm_zocl` | up to 282 | 0 byMessageType: u8<br>1 dwSenderSerial: u32<br>5 wszSenderName: char[17]<br>22 byRaceCode: u8<br>23 bFiltering: u8<br>24 byPvpGrade: u8<br>25 bySize: u8<br>26 wszChatData: char[256] | sent | 448537 |
| `[2, 16]` | C→S | `_chat_all_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202549 |
| `[2, 17]` | C→S | `_chat_greeting_gm_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202552 |
| `[2, 18]` | C→S | `_chat_greeting_race_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202555 |
| `[2, 19]` | C→S | `_chat_greeting_guild_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202558 |
| `[2, 20]` | C→S | `_chat_trade_request_clzo` | 258 | 0 bySubType: u8<br>1 bySize: u8<br>2 wszChatData: char[256] | handled | 202561 |
| `[2, 99]` | C→S | `_chat_guild_request_clzo` | 261 | 0 dwDstSerial: u32<br>4 bySize: u8<br>5 wszChatData: char[256] | handled | 202564 |
| `[2, 100]` | S→C | `pc_ChatGuildRequest` | 1 | - | sent | 77170 |
| `[2, 101]` | C→S | `_chat_multi_far_request_clzo` | 502 | 0 wSize: u16<br>2 sData: char[500] | handled | 202567 |
| `[2, 102]` | S→C | `_chat_multi_far_trans_zocl` | up to 502 | 0 wSize: u16<br>2 sData: char[500] | sent | 77952 |
| `[2, 103]` | S→C | `_chat_multi_far_failure_zocl` | 18 | 0 wszDstName: char[17]<br>17 byFailCode: u8 | sent | 77911 |
| `[2, 104]` | C→S | `_chat_raceboss_cry_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202570 |
| `[2, 105]` | C→S | `_chat_gm_notice_request_clzo` | 257 | 0 bySize: u8<br>1 wszChatData: char[256] | handled | 202573 |

## 3: Login download and spawn

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[3, 1]` | C→S | `_new_pos_start_request_clzo` | 1 | 0 byMapInMode: u8 | handled | 202585 |
| `[3, 2]` | S→C | `_new_pos_start_result_zocl` | 1 | 0 byMapInMode: u8 | sent | 104851 |
| `[3, 3]` | C→S | `_base_download_request_clzo` | 0 | - | handled | 202588 |
| `[3, 4]` | S→C | `_base_download_result_zocl` | up to 274 | 0 byRetCode: u8<br>1 wZoneIndex: u16<br>3 dwExpRate: u32<br>7 wClassHistory: u16[3]<br>13 dwHP: u32<br>17 dwSP: u32<br>21 dwFP: u32<br>25 dPvpPoint: f64<br>33 dPvpCashBag: f64<br>41 dPvpTempCash: f64<br>49 dwPvpRank: u32<br>53 byPvpClass: u8<br>54 byPlusKey: u8<br>55 wXorKey: u16<br>57 dwMaxHP: u32<br>61 dwMaxSP: u32<br>65 dwMaxFP: u32<br>69 wMapIndex: u16<br>71 fPos: f32[3]<br>83 EquipList: {sTableCode: char, wItemIndex: u16, dwUptInfo: u32, byCsMethod: u8, dwT: u32}[8]<br>179 EmbellishList: {sTableCode: char, wItemIndex: u16, wNum: u16, sClientIndex: char, byCsMethod: u8, dwT: u32}[7]<br>256 byHolyMasterState: u8<br>257 dwGuildSerial: u32<br>261 byGuildGrade: u8<br>262 byEffectValue: u8[2]<br>264 byUseTrunkSlotNum: u8<br>265 dwMaxDP: u32<br>269 dwDP: u32<br>273 byHonorGuildRank: u8 | sent | 103468 |
| `[3, 5]` | C→S | `_inven_download_request_clzo` | 0 | - | handled | 202591 |
| `[3, 6]` | S→C | `_inven_download_result_zocl` | up to 2103 | 0 byRetCode: u8<br>1 byBagNum: u8<br>2 bySlotNum: u8<br>3 ItemSlotInfo: {byTableCode: u8, wItemIndex: u16, dwDurPoint: u64, sClientIndex: char, dwUptInfo: u32, byCsMethod: u8, dwT: u32}[100] | sent | 103518 |
| `[3, 7]` | C→S | `CumDownloadRequest` | 0 | - | handled | 202594 |
| `[3, 8]` | S→C | `_cum_download_result_zocl` | up to 362 | 0 byRetCode: u8<br>1 Stat: {m_dwDamWpCnt: u32[2], m_dwDefenceCnt: u32, m_dwShieldCnt: u32, m_dwSkillCum: u32[48], m_dwForceCum: u32[24], m_dwMakeCum: u32[3], m_dwSpecialCum: u32}<br>321 byLeftCuttingResNum: u8<br>322 wleftResList: u16[20] | sent | 103598 |
| `[3, 9]` | C→S | `ForceDownloadRequest` | 0 | - | handled | 202597 |
| `[3, 10]` | S→C | `_force_download_result_zocl` | up to 970 | 0 byRetCode: u8<br>1 bySlotNum: u8<br>2 ItemSlotInfo: {wItemIndex: u16, dwCum: u32, byCsMethod: u8, dwT: u32}[88] | sent | 103639 |
| `[3, 11]` | C→S | `_quest_download_request_clzo` | 0 | - | handled | 202600 |
| `[3, 12]` | S→C | `_quest_download_result_zocl` | up to 422 | 0 byRetCode: u8<br>1 bySlotNum: u8<br>2 SlotInfo: {byDBSlotIndex: u8, cont: {byQuestType: u8, wIndex: u16, wNum: u16[3], dwPassSec: u32}}[30] | sent | 103678 |
| `[3, 13]` | C→S | `_special_download_request_clzo` | 0 | - | handled | 202603 |
| `[3, 14]` | S→C | `_unit_download_result_zocl` | up to 253 | 0 byUnitNum: u8<br>1 UnitList: {bySlotIndex: u8, UnitData: {bySlotIndex: u8, byFrame: u8, dwGauge: u32, byPart: u8[6], dwBullet: u32[2], dwSpare: u32[8], nPullingFee: i32, dwCutTime: u32, wBooster: u16}}[4] | sent | 103798 |
| `[3, 15]` | S→C | `_animus_download_result_zocl` | up to 73 | 0 byAnimusNum: u8<br>1 AnimusList: {sItemIndex: char, dwExp: u64, dwParam: u32, byCsMethod: u8, dwT: u32}[4] | sent | 103768 |
| `[3, 16]` | S→C | `_monster_create_zocl` | 17 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 bYAngle: u8<br>15 wStateInfo: u16 | sent, nearby | 147252 |
| `[3, 17]` | S→C | `_npc_create_zocl` | 14 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3] | sent, nearby | 141119 |
| `[3, 18]` | S→C | `_animus_create_zocl` | 19 | 0 wIndex: u16<br>2 wRecIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 byLv: u8<br>15 dwMasterSerial: u32 | sent, nearby | 135075 |
| `[3, 19]` | S→C | `_tower_create_zocl` | 18 | 0 wIndex: u16<br>2 wRecIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 dwMasterSerial: u32 | sent, nearby | 137835 |
| `[3, 20]` | S→C | `_itembox_create_zocl` | 25 | 0 byItemTableCode: u8<br>1 wItemRecIndex: u16<br>3 byAmount: u8<br>4 wBoxIndex: u16<br>6 dwOwerSerial: u32<br>10 idDumber: {byID: u8, wIndex: u16, dwSerial: u32}<br>17 byState: u8<br>18 zPos: i16[3]<br>24 byThrowerRace: u8 | sent, nearby | 158345 |
| `[3, 21]` | S→C | `_parkingunit_create_zocl` | 25 | 0 wObjIndex: u16<br>2 dwObjSerial: u32<br>6 byCreateType: u8<br>7 byFrame: u8<br>8 byPart: u8[6]<br>14 dwOwerSerial: u32<br>18 zPos: i16[3]<br>24 byTransDistCode: u8 | sent, nearby | 158828 |
| `[3, 22]` | S→C | `_player_destroy_zocl` | 7 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 byState: u8 | sent, nearby | 101947 |
| `[3, 23]` | S→C | `_player_die_zocl` | 6 | 0 wIndex: u16<br>2 dwSerial: u32 | sent, nearby | 101968 |
| `[3, 24]` | S→C | `_storage_refresh_inform_zocl` | 202 | 0 byStorageCode: u8<br>1 byItemNum: u8<br>2 wSerial: u16[100] | sent, nearby | 102588 |
| `[3, 24]` | S→C | `_monster_destroy_zocl` | 7 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 byDestroyCode: u8 | sent, nearby | 147430 |
| `[3, 25]` | S→C | `_npc_destroy_zocl` | 6 | 0 wIndex: u16<br>2 dwSerial: u32 | sent, nearby | 141140 |
| `[3, 26]` | S→C | `_animus_destroy_zocl` | 7 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 byDestroyCode: u8 | sent, nearby | 135098 |
| `[3, 27]` | S→C | `_tower_destroy_zocl` | 11 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 byDestroyCode: u8<br>7 dwMasterSerial: u32 | sent, nearby | 137859 |
| `[3, 28]` | S→C | `_itembox_destroy_zocl` | 2 | 0 wIndex: u16 | sent, nearby | 158371 |
| `[3, 29]` | S→C | `_parkingunit_destroy_zocl` | 7 | 0 wObjIndex: u16<br>2 dwObjSerial: u32<br>6 byDestroyCode: u8 | sent, nearby | 158851 |
| `[3, 30]` | C→S | `_other_shape_request_clzo` | 4 | 0 wIndex: u16<br>2 byReqType: u8<br>3 byCashChangeStateFlag: u8 | handled | 202606 |
| `[3, 31]` | S→C | `_other_shape_all_zocl` | up to 68 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 byCashChangeStateFlag: u8<br>9 byRecIndex: u8<br>10 byFaceIndex: u8<br>11 byHairIndex: u8<br>12 ModelPerPart: {wPartIndex: u16, byLv: u8}[8]<br>36 byUserGrade: u8<br>37 dwGuildSerial: u32<br>41 wszName: char[17]<br>58 byColor: u8<br>59 byHonorGuildRank: u8<br>60 bySpecialPart: u8<br>61 byFrameIndex: u8<br>62 byUnitPartIndex: u8[6] | sent | 101823 |
| `[3, 32]` | S→C | `_other_shape_part_zocl` | up to 42 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 byCashChangeStateFlag: u8<br>9 ModelPerPart: {wPartIndex: u16, byLv: u8}[8]<br>33 byHonorGuildRank: u8<br>34 bySpecialPart: u8<br>35 byFrameIndex: u8<br>36 byUnitPartIndex: u8[6] | sent | 101859 |
| `[3, 33]` | S→C | `_other_shape_failure_zocl` | 3 | 0 wOtherIndex: u16<br>2 byErrCode: u8 | sent | 101924 |
| `[3, 34]` | S→C | `_other_shape_change_zocl` | 12 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 byPartIndex: u8<br>9 ModelPerPart: {wPartIndex: u16, byLv: u8} | sent, nearby | 101772 |
| `[3, 35]` | S→C | `_other_unit_ride_change_zocl` | 19 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 bTake: u8<br>9 dwUnitSerial: u32<br>13 zNewPos: i16[3] | sent, nearby | 101798 |
| `[3, 36]` | S→C | `_other_new_view_zocl` | 35 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 zPos: i16[3]<br>14 byRaceCode: u8<br>15 byViewType: u8<br>16 dwStateFlag: u64<br>24 dwStateFlagEx: u64<br>32 wLastEffectCode: u16<br>34 byColor: u8 | sent, nearby | 101374 |
| `[3, 37]` | C→S | `_player_revival_request_clzo` | 0 | - | handled | 202609 |
| `[3, 38]` | S→C | `_player_revival_zocl` | 17 | 0 byRet: u8<br>1 wStartMapIndex: u16<br>3 zPos: i16[3]<br>9 byLevel: u8<br>10 wCurHP: u16<br>12 wCurFP: u16<br>14 wCurST: u16<br>16 byZoneCode: u8 | sent | 102098 |
| `[3, 39]` | S→C | `_other_map_out_zocl` | 6 | 0 byMapOutType: u8<br>1 dwSerial: u32<br>5 byNextMap: u8 | sent, nearby | 102388 |
| `[3, 40]` | S→C | `_player_resurrect_zocl` | 9 | 0 byRet: u8<br>1 byLevel: u8<br>2 wCurHP: u16<br>4 wCurFP: u16<br>6 wCurST: u16<br>8 bQuickPotion: u8 | sent | 102124 |
| `[3, 41]` | C→S | `_exit_world_request_clzo` | 0 | - | handled | 202612 |
| `[3, 42]` | S→C | `_exit_world_result_zocl` | 1 | - | sent | 102504 |
| `[3, 43]` | S→C | `_stat_inform_zocl` | 6 | 0 byStatIndex: u8<br>1 dwNewStat: u32<br>5 byReason: u8 | sent | 102531 |
| `[3, 44]` | S→C | `_fcitem_inform_zocl` | 6 | 0 wItemSerial: u16<br>2 dwNewStat: u32 | sent | 102553 |
| `[3, 45]` | S→C | `_linkboard_download_result_zocl` | 157 | 0 wLinkBoard: u16[50]<br>100 byLinkLock: u8<br>101 dwSkill: u32[2]<br>109 dwForce: u32[2]<br>117 dwCharacter: u32[2]<br>125 dwAnimus: u32[2]<br>133 dwInven: u32<br>137 dwInvenWindow: u32[5] | sent | 103988 |
| `[3, 46]` | C→S | `LinkBoardDownloadRequest` | 0 | - | handled | 202615 |
| `[3, 47]` | S→C | `_race_top_inform_zocl` | 1 | 0 bTop: u8 | sent | 106466 |
| `[3, 48]` | S→C | `_player_resurrect_inform_zocl` | 4 | 0 dwObjSerial: u32 | sent, nearby | 102145 |
| `[3, 49]` | C→S | `MacroDownLoadRequest` | 0 | - | handled | 202618 |
| `[3, 50]` | S→C | `_player_macro_result_zocl` | 954 | 0 potion: u32[3]<br>12 potionvalue: u32[3]<br>24 behavior: u32[30]<br>144 chatting: char[810] | sent | 109399 |
| `[3, 51]` | S→C | `_create_gravity_stone_zocl` | 14 | 0 wIndex: u16<br>2 wRecIndex: u16<br>4 dwObjSerial: u32<br>8 zPos: i16[3] | sent, nearby | 157800 |
| `[3, 52]` | S→C | `_destroy_gravity_stone_zocl` | 6 | 0 wIndex: u16<br>2 dwSerial: u32 | sent, nearby | 157821 |
| `[3, 53]` | S→C | `_create_circle_zone_stone_zocl` | 5 | 0 iPortalInx: i32<br>4 byColor: u8 | sent, nearby | 136513 |
| `[3, 54]` | C→S | `AMP_DownloadRequest` | 0 | - | handled | 202621 |
| `[3, 55]` | S→C | `_personal_automine_download_zocl` | up to 202 | 0 byHaveBag: u8<br>1 byCnt: u8<br>2 list: {byClientSlotIndex: u8, byTblCode: u8, wItemTblIndex: u16, byDur: u8}[40] | sent | 103558 |
| `[3, 56]` | S→C | `_sf_delay_download_result_zocl` | 130 | 0 EFF: {byEffectCode: u8, wEffectIndex: u16, dwRemainTime: u32}[10]<br>70 MAS: {byEffectCode: u8, byMastery: u8, dwRemainTime: u32}[10] | sent | 110641 |
| `[3, 57]` | S→C | `_quest_history_download_result_zocl` | up to 631 | 0 bySlotNum: u8<br>1 SlotInfo: {byIndex: u8, szQuestCode: char[8]}[70] | sent | 103715 |
| `[3, 58]` | S→C | `_inform_revival_jade_effect_zocl` | 1 | - | sent | 110909 |
| `[3, 60]` | S→C | `_potion_delay_time_information_zocl` | 156 | 0 nMaxNum: i32<br>4 dwPotionDelayTime: u32[38] | sent | 111053 |
| `[3, 61]` | S→C | `_other_shape_cash_rename_zocl` | 23 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wszName: char[17] | sent, nearby | 101901 |
| `[3, 208]` | S→C | `_trap_destroy_zocl` | 5 | 0 dwSerial: u32<br>4 byDestroyCode: u8 | sent, nearby | 143580 |
| `[3, 209]` | S→C | `_stone_destroy_zocl` | 9 | 0 dwSerial: u32<br>4 byDestroyCode: u8<br>5 dwDestroyerSerial: u32 | sent, nearby | 140504 |
| `[3, 210]` | S→C | `_keeper_destroy_zocl` | 5 | 0 dwSerial: u32<br>4 byDestroyCode: u8 | sent, nearby | 139562 |
| `[3, 211]` | S→C | `_stone_create_zocl` | 15 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 byMasterRace: u8 | sent, nearby | 140478 |
| `[3, 212]` | S→C | `_keeper_create_zocl` | 14 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3] | sent, nearby | 139540 |
| `[3, 213]` | S→C | `_trap_create_zocl` | 19 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 dwMasterSerial: u32<br>18 byRaceCode: u8 | sent, nearby | 143558 |

## 4: Movement

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[4, 1]` | C→S | `_move_request_clzo` | 22 | 0 byMoveType: u8<br>1 fCur: f32[3]<br>13 dwSerial: u32<br>17 zTar: i16[2]<br>21 byDirect: u8 | handled | 202633 |
| `[4, 2]` | C→S | `_real_movpos_request_clzo` | 16 | 0 dwSerial: u32<br>4 fCur: f32[3] | handled | 202636 |
| `[4, 3]` | S→C | `_move_error_result_zocl` | 13 | 0 byErrCode: u8<br>1 fCur: f32[3] | sent | 102192 |
| `[4, 4]` | S→C | `_player_move_zocl` | 17 | 0 dwSerial: u32<br>4 zCur: i16[3]<br>10 zTar: i16[2]<br>14 nAddSpeed: i16<br>16 byDirect: u8 | sent, nearby | 102068 |
| `[4, 5]` | S→C | `_monster_move_zocl` | 14 | 0 dwSerial: u32<br>4 zCur: i16[3]<br>10 zTar: i16[2] | sent, nearby | 147456 |
| `[4, 6]` | S→C | `_npc_move_zocl` | 14 | 0 dwSerial: u32<br>4 zCur: i16[3]<br>10 zTar: i16[2] | not sent, nearby | 141164 |
| `[4, 7]` | S→C | `_animus_move_zocl` | 18 | 0 dwSerial: u32<br>4 zCur: i16[3]<br>10 zTar: i16[2]<br>14 fSpeed: f32 | sent, nearby | 135123 |
| `[4, 9]` | S→C | `_player_fixpositon_zocl` | 34 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 wEquipVer: u16<br>8 byRaceCode: u8<br>9 zCur: i16[3]<br>15 wLastEffectCode: u16<br>17 dwStateFlag: u64<br>25 dwStateFlagEx: u64<br>33 byColor: u8 | sent | 101999 |
| `[4, 10]` | S→C | `_object_real_fixpositon_zocl` | 8 | 0 byObjKind: u8<br>1 byObjID: u8<br>2 wIndex: u16<br>4 dwSerial: u32 | not sent, nearby | 165325 |
| `[4, 11]` | S→C | `_monster_fixpositon_zocl` | 19 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 wLastEffectCode: u16<br>10 zCur: i16[3]<br>16 bYAngle: u8<br>17 wStateInfo: u16 | sent | 147279 |
| `[4, 12]` | S→C | `_npc_fixpositon_zocl` | 16 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 wLastEffectCode: u16<br>10 zCur: i16[3] | sent | 141281 |
| `[4, 13]` | S→C | `_animus_fixpositon_zocl` | 21 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 byLv: u8<br>15 wLastEffectCode: u16<br>17 dwMasterSerial: u32 | sent | 135153 |
| `[4, 14]` | S→C | `_tower_fixpositon_zocl` | 20 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 wCompLeftSec: u16<br>16 dwMasterSerial: u32 | sent | 137920 |
| `[4, 15]` | S→C | `_itembox_fixpositon_zocl` | 18 | 0 byItemTableCode: u8<br>1 wItemRecIndex: u16<br>3 byAmount: u8<br>4 wItemBoxIndex: u16<br>6 dwOwerSerial: u32<br>10 zPos: i16[3]<br>16 byState: u8<br>17 byThrowerRace: u8 | not sent | 158401 |
| `[4, 16]` | S→C | `_parkingunit_fixpositon_zocl` | 23 | 0 wObjIndex: u16<br>2 dwObjSerial: u32<br>6 byFrame: u8<br>7 byPart: u8[6]<br>13 zPos: i16[3]<br>19 dwMasterSerial: u32 | sent | 158906 |
| `[4, 19]` | C→S | `_player_stop_clzo` | 16 | 0 dwSerial: u32<br>4 fCur: f32[3] | handled | 202639 |
| `[4, 20]` | S→C | `_player_stop_zocl` | 10 | 0 dwSerial: u32<br>4 zCur: i16[3] | sent, nearby | 102168 |
| `[4, 21]` | S→C | `_player_real_move_zocl` | 41 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 dwEquipVer: u16<br>8 byRaceCode: u8<br>9 zCur: i16[3]<br>15 zTar: i16[2]<br>19 wLastEffectCode: u16<br>21 dwStateFlag: u64<br>29 dwStateFlagEx: u64<br>37 nAddSpeed: i16<br>39 byDirect: u8<br>40 byColor: u8 | sent | 102035 |
| `[4, 22]` | S→C | `_monster_real_move_zocl` | 22 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 wLastEffectCode: u16<br>10 zCur: i16[3]<br>16 zTar: i16[2]<br>20 wStateInfo: u16 | sent | 147307 |
| `[4, 23]` | S→C | `_npc_real_move_zocl` | 20 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 wLastEffectCode: u16<br>10 zCur: i16[3]<br>16 zTar: i16[2] | not sent | 141309 |
| `[4, 24]` | S→C | `_animus_real_move_zocl` | 29 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 zTar: i16[2]<br>18 byLv: u8<br>19 wLastEffectCode: u16<br>21 dwMasterSerial: u32<br>25 fSpeed: f32 | not sent | 135186 |
| `[4, 25]` | S→C | `_state_inform_zocl` | 12 | 0 dwSerial: u32<br>4 dwState: u64 | sent, nearby | 91983 |
| `[4, 26]` | C→S | `_goto_baseportal_request_clzo` | 2 | 0 wItemSerial: u16 | handled | 202642 |
| `[4, 27]` | S→C | `_goto_baseportal_result_zocl` | 8 | 0 byRet: u8<br>1 byMapCode: u8<br>2 zPos: i16[3] | sent | 102455 |
| `[4, 28]` | C→S | `_goto_avator_request_clzo` | 17 | 0 wszAvatorName: char[17] | handled | 202645 |
| `[4, 29]` | S→C | `_goto_avator_result_zocl` | 15 | 0 byRet: u8<br>1 byMapCode: u8<br>2 fStartPos: f32[3]<br>14 byMapInType: u8 | sent | 102484 |
| `[4, 30]` | S→C | `_break_stop_result_zocl` | 11 | 0 byObjID: u8<br>1 dwObjSerial: u32<br>5 zCur: i16[3] | sent, nearby | 165350 |
| `[4, 31]` | C→S | `_move_type_change_request_clzo` | 1 | 0 byMoveType: u8 | handled | 202648 |
| `[4, 32]` | C→S | `MoveInfoRequeset` | 0 | - | handled | 202651 |
| `[4, 33]` | C→S | `PlayerInfoResult` | 0 | - | handled | 202654 |
| `[4, 34]` | S→C | `_town_or_field_inform_zocl` | 1 | 0 byTown: u8 | sent | 102609 |
| `[4, 35]` | S→C | `_trap_alter_transpar_inform_zocl` | 5 | 0 dwTrapSerial: u32<br>4 bTranspar: u8 | sent, nearby | 143700 |
| `[4, 40]` | S→C | `_move_limit_map_zone_result_zocl` | 1 | 0 byRet: u8 | not sent | 407317 |
| `[4, 41]` | S→C | `_state_inform_ex_zocl` | 12 | 0 dwSerial: u32<br>4 dwStateEx: u64 | sent, nearby | 102432 |
| `[4, 125]` | S→C | `_keeper_real_move_zocl` | 18 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 zTar: i16[2] | not sent | 139672 |
| `[4, 166]` | S→C | `_stone_fixpositon_zocl` | 21 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 byMasterRace: u8<br>15 bOper: u8<br>16 bChip: u8<br>17 nControlLeftSec: i32 | sent | 140533 |
| `[4, 167]` | S→C | `_keeper_fixpositon_zocl` | 14 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3] | sent | 139646 |
| `[4, 168]` | S→C | `_trap_fixpositon_zocl` | 22 | 0 wRecIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zCur: i16[3]<br>14 wCompLeftSec: u16<br>16 dwMasterSerial: u32<br>20 bTranspar: u8<br>21 byRaceCode: u8 | sent | 143657 |
| `[4, 170]` | S→C | `_return_gate_fix_position_zocl` | 33 | 0 wGateInx: u16<br>2 dwObjSerial: u32<br>6 dwOpenerSerial: u32<br>10 wszOpenerName: char[17]<br>27 zPos: i16[3] | sent | 159225 |
| `[4, 171]` | S→C | `_gravity_stone_fix_position_zocl` | 14 | 0 wObjIndex: u16<br>2 wRecIndex: u16<br>4 dwObjSerial: u32<br>8 zPos: i16[3] | sent | 157734 |
| `[4, 172]` | S→C | `_gravity_stone_regener_fix_position_zocl` | 5 | 0 iPortalInx: i32<br>4 byState: u8 | sent | 137194 |
| `[4, 173]` | S→C | `_gravity_stone_regener_inform_zocl` | 5 | 0 iPortalInx: i32<br>4 byState: u8 | sent, nearby | 137218 |
| `[4, 174]` | S→C | `_circle_zone_goal_inform_zocl` | 4 | 0 iPortalInx: i32 | sent, nearby | 136555 |
| `[4, 175]` | S→C | `_circle_zone_fix_position_zocl` | 5 | 0 iPortalInx: i32<br>4 byColor: u8 | sent | 136534 |
| `[4, 177]` | S→C | `_keeper_move_zocl` | 15 | 0 dwSerial: u32<br>4 zCur: i16[3]<br>10 zTar: i16[2]<br>14 byMoveType: u8 | not sent, nearby | 139622 |

## 5: Attack

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[5, 1]` | C→S | `_attack_gen_request_clzo` | 8 | 0 byID: u8<br>1 wIndex: u16<br>3 byAttPart: u8<br>4 wBulletSerial: u16<br>6 wEffBulletSerial: u16 | handled | 202666 |
| `[5, 2]` | C→S | `_attack_skill_request_clzo` | 20 | 0 byID: u8<br>1 wIndex: u16<br>3 byEffectCode: u8<br>4 wSkillIndex: u16<br>6 wBulletSerial: u16<br>8 zAreaPos: i16[2]<br>12 wConsumeItemSerial: u16[3]<br>18 wEffBulletSerial: u16 | handled | 202669 |
| `[5, 3]` | C→S | `_attack_force_request_clzo` | 17 | 0 byID: u8<br>1 wIndex: u16<br>3 zAreaPos: i16[2]<br>7 wForceSerial: u16<br>9 wConsumeItemSerial: u16[3]<br>15 wEffBulletSerial: u16 | handled | 202672 |
| `[5, 4]` | C→S | `_attack_unit_request_clzo` | 4 | 0 byID: u8<br>1 wIndex: u16<br>3 byWeaponPart: u8 | handled | 202675 |
| `[5, 5]` | C→S | `_attack_test_request_clzo` | 9 | 0 byEffectCode: u8<br>1 byEffectIndex: u8<br>2 wBulletSerial: u16<br>4 byWeaponPart: u8<br>5 zTar: i16[2] | handled | 202678 |
| `[5, 6]` | S→C | `_attack_error_result_zocl` | 1 | 0 sFailureCode: char | sent | 101395 |
| `[5, 7]` | S→C | `_attack_gen_result_zocl` | up to 331 | 0 byAtterID: u8<br>1 dwAtterSerial: u32<br>5 byAttackPart: u8<br>6 wBulletIndex: u16<br>8 bCritical: u8<br>9 bWPActive: u8<br>10 byListNum: u8<br>11 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101434 |
| `[5, 8]` | S→C | `_attack_skill_result_zocl` | up to 339 | 0 byAtterID: u8<br>1 dwAtterSerial: u32<br>5 byEffectCode: u8<br>6 wSkillIndex: u16<br>8 bySkillLv: u8<br>9 byAttackPart: u8<br>10 wBulletIndex: u16<br>12 bCritical: u8<br>13 zAttackPos: i16[2]<br>17 bWPActive: u8<br>18 byListNum: u8<br>19 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101482 |
| `[5, 9]` | S→C | `_attack_force_result_zocl` | up to 335 | 0 byAtterID: u8<br>1 dwAtterSerial: u32<br>5 byForceIndex: u8<br>6 byForceLv: u8<br>7 zAreaPos: i16[2]<br>11 byAttackPart: u8<br>12 bCritical: u8<br>13 bWPActive: u8<br>14 byListNum: u8<br>15 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101524 |
| `[5, 10]` | S→C | `_attack_unit_result_zocl` | up to 332 | 0 dwAtterSerial: u32<br>4 byWeaponPart: u8<br>5 wWeaponIndex: u16<br>7 wBulletIndex: u16<br>9 byAttackPart: u8<br>10 bCritical: u8<br>11 byListNum: u8<br>12 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101565 |
| `[5, 11]` | S→C | `_attack_count_result_zocl` | up to 328 | 0 dwAtterSerial: u32<br>4 byAttackPart: u8<br>5 bCritical: u8<br>6 bWPActive: u8<br>7 byListNum: u8<br>8 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101602 |
| `[5, 12]` | S→C | `_attack_test_result_zocl` | 14 | 0 dwAtterSerial: u32<br>4 wBulletIndex: u16<br>6 byEffectCode: u8<br>7 byEffectIndex: u8<br>8 byEffectLv: u8<br>9 byWeaponPart: u8<br>10 zTar: i16[2] | sent, nearby | 101673 |
| `[5, 15]` | S→C | `_attack_tower_inform_zocl` | 13 | 0 dwAtterSerial: u32<br>4 byAttackPart: u8<br>5 bCritical: u8<br>6 byDstID: u8<br>7 dwDstSerial: u32<br>11 wDamage: u16 | sent, nearby | 137885 |
| `[5, 19]` | S→C | `_breakdown_equip_item_zocl` | 11 | 0 wPlayerIndex: u16<br>2 dwPlayerSerial: u32<br>6 dwEquipVer: u16<br>8 byPartIndex: u8<br>9 wItemSerial: u16 | not sent, nearby | 104879 |
| `[5, 20]` | S→C | `_shield_equip_dur_dec_zocl` | 5 | 0 byPartIndex: u8<br>1 wSerial: u16<br>3 wLeftDurPoint: u16 | not sent | 101734 |
| `[5, 21]` | S→C | `_alter_weapon_bullet_inform_zocl` | 4 | 0 wItemSerial: u16<br>2 wLeftNum: u16 | sent | 106228 |
| `[5, 22]` | S→C | `_alter_unit_bullet_inform_zocl` | 3 | 0 byPart: u8<br>1 wLeftNum: u16 | sent | 106253 |
| `[5, 23]` | S→C | `_alter_unit_hp_inform_zocl` | 5 | 0 bySlotIndex: u8<br>1 dwLeftHP: u32 | sent | 104623 |
| `[5, 24]` | S→C | `_count_succ_inform_zocl` | 11 | 0 byActEffectCode: u8<br>1 byAtterID: u8<br>2 dwAtterSerial: u32<br>6 byDamerID: u8<br>7 dwDamerSerial: u32 | sent, nearby | 164102 |
| `[5, 25]` | S→C | `_attack_selfdestruction_result_zocl` | up to 330 | 0 byAtterID: u8<br>1 dwAtterSerial: u32<br>5 byAttackPart: u8<br>6 wBulletIndex: u16<br>8 bCritical: u8<br>9 byListNum: u8<br>10 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101638 |
| `[5, 55]` | C→S | `_attack_siege_request_clzo` | 12 | 0 byID: u8<br>1 wIndex: u16<br>3 zAttackPos: i16[2]<br>7 byAttPart: u8<br>8 wBulletSerial: u16<br>10 wEffBulletSerial: u16 | handled | 202681 |
| `[5, 122]` | S→C | `_attack_siege_result_zocl` | up to 334 | 0 byAtterID: u8<br>1 dwAtterSerial: u32<br>5 byAttackPart: u8<br>6 wBulletIndex: u16<br>8 bCritical: u8<br>9 zTar: i16[2]<br>13 byListNum: u8<br>14 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 101711 |
| `[5, 151]` | S→C | `_attack_keeper_inform_zocl` | up to 326 | 0 dwAtterSerial: u32<br>4 bCritical: u8<br>5 byListNum: u8<br>6 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 139595 |
| `[5, 152]` | S→C | `_attack_trap_inform_zocl` | up to 326 | 0 dwAtterSerial: u32<br>4 bCritical: u8<br>5 byListNum: u8<br>6 DamList: {byDstID: u8, dwDstSerial: u32, wDamage: u16, bActive: u8, wActiveDamage: u16}[32] | sent, nearby | 143618 |

## 7: Items

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[7, 1]` | S→C | `_itembox_state_change_zocl` | 7 | 0 wItemBoxIndex: u16<br>2 dwOwerSerial: u32<br>6 byState: u8 | sent, nearby | 158427 |
| `[7, 2]` | C→S | `_itembox_take_request_clzo` | 4 | 0 wItemBoxIndex: u16<br>2 wAddSerial: u16 | handled | 202694 |
| `[7, 3]` | S→C | `_itembox_take_new_result_zocl` | up to 23 | 0 sErrorCode: char<br>1 byItemTableCode: u8<br>2 wItemIndex: u16<br>4 dwCurDurPoint: u64<br>12 dwUptInfo: u32<br>16 wItemSerial: u16<br>18 byCsMethod: u8<br>19 dwT: u32 | sent | 102316 |
| `[7, 4]` | S→C | `_itembox_take_add_result_zocl` | up to 4 | 0 sErrorCode: char<br>1 wItemSerial: u16<br>3 byAmount: u8 | sent | 102344 |
| `[7, 5]` | C→S | `_throw_storage_request_clzo` | 4 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202697 |
| `[7, 6]` | S→C | `_throw_storage_result_zocl` | 1 | 0 byErrCode: u8 | sent | 102365 |
| `[7, 7]` | C→S | `_use_potion_request_clzo` | 11 | 0 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>7 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202700 |
| `[7, 8]` | S→C | `_use_potion_result_zocl` | 10 | 0 byErrCode: u8<br>1 wPotionSerial: u16<br>3 wHP: u16<br>5 wFP: u16<br>7 wSP: u16<br>9 byLeftNum: u8 | sent | 102893 |
| `[7, 9]` | C→S | `_equip_part_request_clzo` | 4 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202703 |
| `[7, 10]` | S→C | `_equip_part_result_zocl` | 1 | 0 byErrCode: u8 | sent | 102953 |
| `[7, 11]` | C→S | `_embellish_request_clzo` | 6 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wChangeSerial: u16 | handled | 202706 |
| `[7, 12]` | S→C | `_embellish_result_zocl` | 1 | 0 byErrCode: u8 | sent | 102974 |
| `[7, 13]` | C→S | `_off_part_request_clzo` | 4 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202709 |
| `[7, 14]` | S→C | `_off_part_result_zocl` | 1 | 0 byErrCode: u8 | sent | 102995 |
| `[7, 15]` | C→S | `_make_item_request_clzo` | 407 | 0 ipMakeTool: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wManualIndex: u16<br>6 byMaterialNum: u8<br>7 ipMaterials: {byStorageCode: u8, wItemSerial: u16, byNum: u8}[100] | handled | 202712 |
| `[7, 16]` | S→C | `_make_item_result_zocl` | 1 | 0 byErrCode: u8 | sent | 103042 |
| `[7, 17]` | C→S | `_upgrade_item_request_clzo` | 29 | 0 m_posUpgItem: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 m_posTalik: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>8 m_posToolItem: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>12 byJewelNum: u8<br>13 m_posUpgJewel: {byStorageCode: u8, wItemSerial: u16, byNum: u8}[4] | handled | 202715 |
| `[7, 18]` | S→C | `_upgrade_item_result_zocl` | 1 | 0 byErrCode: u8 | sent | 103236 |
| `[7, 19]` | C→S | `_downgrade_item_request_clzo` | 12 | 0 m_posUpgItem: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 m_posTalik: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>8 m_posToolItem: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202718 |
| `[7, 20]` | S→C | `_downgrade_item_result_zocl` | 1 | 0 byErrCode: u8 | sent | 103257 |
| `[7, 21]` | C→S | `_add_bag_request_clzo` | 2 | 0 wBagItemSerial: u16 | handled | 202721 |
| `[7, 22]` | S→C | `_add_bag_result_zocl` | 1 | 0 byErrCode: u8 | sent | 105009 |
| `[7, 23]` | S→C | `_delete_storage_inform_zocl` | 3 | 0 byStorageCode: u8<br>1 wSerial: u16 | sent | 105034 |
| `[7, 25]` | S→C | `_alter_item_dur_zocl` | 11 | 0 byStorageCode: u8<br>1 wItemSerial: u16<br>3 dwDur: u64 | sent | 106119 |
| `[7, 26]` | C→S | `_use_recover_lossexp_item_request_clzo` | 2 | 0 wItemSerial: u16 | handled | 202724 |
| `[7, 27]` | S→C | `_use_recover_lossexp_item_result_zocl` | 1 | 0 cRet: char | sent | 194918 |
| `[7, 28]` | C→S | `_combine_item_request_clzo` | 405 | 0 wManualIndex: u16<br>2 wOverlapItemSerial: u16<br>4 byMaterialNum: u8<br>5 ipMaterials: {byStorageCode: u8, wItemSerial: u16, byNum: u8}[100] | handled | 202727 |
| `[7, 29]` | S→C | `_combine_item_result_zocl` | 22 | 0 byErrCode: u8<br>1 dwFee: u32<br>5 dwLeftDalant: u32<br>9 NewItem: {byTableCode: u8, wItemIndex: u16, dwDurPoint: u32, wSerial: u16, dwLv: u32} | sent | 103073 |
| `[7, 30]` | C→S | `_exchange_item_request_clzo` | 4 | 0 wManualIndex: u16<br>2 wItemSerial: u16 | handled | 202730 |
| `[7, 31]` | S→C | `_exchange_item_result_zocl` | 14 | 0 byErrCode: u8<br>1 NewItem: {byTableCode: u8, wItemIndex: u16, dwDurPoint: u32, wSerial: u16, dwLv: u32} | sent | 103179 |
| `[7, 32]` | C→S | `_combine_ex_item_request_clzo` | 37 | 0 wManualIndex: u32<br>4 byCombineSlotNum: u8<br>5 iCombineSlot: {byStorageCode: u8, wItemSerial: u16, byAmount: u8}[5]<br>25 bUseNpcLink: i32<br>29 clientTimeSerial: i64 | handled | 202733 |
| `[7, 33]` | S→C | `_combine_ex_item_result_zocl` | 308 | 0 byErrCode: u8<br>1 byDlgType: u8<br>2 dwDalant: u32<br>6 dwCheckKey: u32<br>10 bySelectItemCount: u8<br>11 ItemBuff: {byItemListNum: u8, RewardItemList: {Key: {byRewardIndex: u8, byTableCode: u8, wItemIndex: u16}, dwDur: u32, dwUpt: u32}[24]}<br>300 dwResultEffectType: u32<br>304 dwResultEffectMsgCode: u32 | sent | 103131 |
| `[7, 34]` | S→C | `_make_item_cheatcode_setui_zocl` | 1 | 0 bEnableMakeUiButton: u8 | sent | 103016 |
| `[7, 35]` | C→S | `_combine_ex_item_accept_request_clzo` | 30 | 0 byDlgType: u8<br>1 dwCheckKey: u32<br>5 SelectItemBuff: {bySelectNum: u8, bySelectIndexList: u8[24]} | handled | 202736 |
| `[7, 36]` | S→C | `_combine_ex_item_accept_result_zocl` | 1 | 0 byErrCode: u8 | sent | 103150 |
| `[7, 37]` | C→S | `_use_fire_cracker_item_request_clzo` | 2 | 0 wSerial: u16 | handled | 202739 |
| `[7, 38]` | S→C | `_use_fire_cracker_item_result_zocl` | 3 | 0 cRet: char<br>1 wSerial: u16 | sent | 194961 |
| `[7, 39]` | S→C | `_use_fire_cracker_item_inform_zocl` | 6 | 0 dwUserObjSerial: u32<br>4 wItemIndex: u16 | sent, nearby | 194968 |
| `[7, 45]` | C→S | `_set_item_check_request_clzo` | 7 | 0 bSet: u8<br>1 dwSetIndex: u32<br>5 bySetItemNum: u8<br>6 bySetEffectNum: u8 | handled | 202742 |
| `[7, 46]` | C→S | `_use_soccer_ball_item_request_clzo` | 2 | 0 wSerial: u16 | handled | 202745 |
| `[7, 46]` | S→C | `_set_item_check_result_zocl` | 6 | 0 byResult: u8<br>1 dwSetIndex: u32<br>5 bySetEffectNum: u8 | sent | 109426 |
| `[7, 47]` | S→C | `_use_soccer_ball_item_result_zocl` | 3 | 0 byRet: u8<br>1 wSerial: u16 | sent | 195026 |
| `[7, 48]` | S→C | `_use_soccer_ball_item_inform_zocl` | 7 | 0 dwUserObjSerial: u32<br>4 wItemIndex: u16<br>6 bTakeSoccerBall: u8 | sent, nearby | 195034 |
| `[7, 49]` | C→S | `_use_radar_item_request_clzo` | 10 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wConsumeItemSerial: u16[3] | handled | 202748 |
| `[7, 50]` | S→C | `_use_radar_result_zocl` | 7 | 0 byErrCode: u8<br>1 wRadarSerial: u16<br>3 dwDelay: u32 | sent | 109817 |
| `[7, 51]` | C→S | `_radar_char_list_request_clzo` | 0 | - | handled | 202751 |
| `[7, 52]` | S→C | `_radar_char_list_result_zocl` | up to 452 | 0 bEnd: u8<br>1 byListNum: u8<br>2 CharInfo: {m_byCharType: u8, m_fPos: f32[2]}[50] | sent | 109850 |
| `[7, 53]` | S→C | `_radar_delay_inform_zocl` | 4 | 0 dwDelay: u32 | sent | 109871 |
| `[7, 58]` | S→C | `_item_fanfare_zocl` | 31 | 0 byTakeType: u8<br>1 bySubType: {bitParmaType: bits 0-1, bitGrade: bits 2-7}<br>2 byTableCode: u8<br>3 wItemIndex: u16<br>5 wMonsterIndex: u16<br>7 wMapIndex: u16<br>9 dwCharacterSerial: u32<br>13 strCharacterName: char[17]<br>30 bAllSend: u8 | sent, nearby | 110275 |
| `[7, 59]` | C→S | `_npclink_check_item_request_clzo` | 4 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | handled | 202754 |
| `[7, 60]` | S→C | `_npclink_check_item_result_zocl` | 5 | 0 byRet: u8<br>1 storage: {byStorageCode: u8, wItemSerial: u16, byNum: u8} | sent | 110669 |
| `[7, 61]` | S→C | `_combine_lend_item_result_zocl` | 29 | 0 byErrorCode: u8<br>1 dwFee: u32<br>5 dwLeftDalant: u32<br>9 Item: {byTblCode: u8, wItemIdx: u16, dwDur: u32, dwUp: u32, dwItemSerial: u32, byCsMethod: u8, dwT: u32} | sent | 103112 |
| `[7, 62]` | S→C | `_exchange_lend_item_result_zocl` | 21 | 0 byErrorCode: u8<br>1 Item: {byTblCode: u8, wItemIdx: u16, dwDur: u32, dwUp: u32, dwItemSerial: u32, byCsMethod: u8, dwT: u32} | sent | 103215 |
| `[7, 63]` | C→S | `_use_recall_teleport_item_request_clzo` | 21 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wszRecallName: char[17] | handled | 202757 |
| `[7, 65]` | S→C | `_use_active_jade_result_zocl` | 6 | 0 nErrorCode: i32<br>4 wSerial: u16 | not sent | 110952 |
| `[7, 66]` | C→S | `_character_rename_cash_request_clzo` | 22 | 0 bChange: u8<br>1 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>5 strCharacterName: char[17] | handled | 202760 |
| `[7, 67]` | S→C | `_character_rename_cash_result_zocl` | 2 | 0 bChange: u8<br>1 byErrorCode: u8 | sent | 110974 |
| `[7, 69]` | S→C | `_add_lend_item_result_zocl` | 20 | 0 byTblCode: u8<br>1 wItemIdx: u16<br>3 dwDur: u32<br>7 dwUp: u32<br>11 dwItemSerial: u32<br>15 byCsMethod: u8<br>16 dwT: u32 | not sent | 450914 |
| `[7, 71]` | S→C | `_lend_item_time_expired_zocl` | 3 | 0 byStorageCode: u8<br>1 wSerial: u16 | sent | 111209 |
| `[7, 75]` | C→S | `_talik_crystal_exchange_clzo` | 73 | 0 byExchangeNum: u8<br>1 Item: {wSerial: u16, byItemCount: u8}[24] | handled | 202763 |
| `[7, 76]` | S→C | `_talik_crystal_exchange_zocl` | 25 | 0 byErrorCode: u8<br>1 RemainItem: {byRemainNum: u8}[24] | sent | 474177 |
| `[7, 108]` | S→C | `_use_potion_result_other_zocl` | 23 | 0 byRetCode: u8<br>1 wPotionIndex: u16<br>3 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>10 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>17 wHP: u16<br>19 wFP: u16<br>21 wSP: u16 | sent, nearby | 102930 |
| `[7, 109]` | S→C | `_remove_potion_effect_inform_zocl` | 2 | 0 wPotionIndex: u16 | sent | 405053 |
| `[7, 110]` | S→C | `_remain_potion_buf_use_time_inform_zocl` | 4 | 0 bUse: u8<br>1 byDay: u8<br>2 byHour: u8<br>3 byMin: u8 | sent | 405029 |

## 8: Maps and gates

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[8, 1]` | C→S | `_move_potal_request_clzo` | 7 | 0 byPotalIndex: u8<br>1 wConsumeItemSerial: u16[3] | handled | 202775 |
| `[8, 2]` | S→C | `_move_potal_result_zocl` | 15 | 0 byRet: u8<br>1 byMapIndex: u8<br>2 fStartPos: f32[3]<br>14 byZoneCode: u8 | sent | 103877 |
| `[8, 3]` | C→S | `_regist_bind_request_clzo` | 2 | 0 wNPCIndex: u16 | handled | 202778 |
| `[8, 4]` | S→C | `_regist_bind_result_zocl` | 1 | 0 byRetCode: u8 | sent | 103926 |
| `[8, 5]` | S→C | `_map_env_code_inform_zocl` | 9 | 0 byMapCode: u8<br>1 dwEnvCode: u32<br>5 long_time: i32 | sent | 109308 |
| `[8, 6]` | S→C | `_alter_region_inform_zocl` | 2 | 0 wRegionIndex: u16 | sent | 102630 |
| `[8, 7]` | S→C | `_open_return_gate_inform_zocl` | 33 | 0 wGateInx: u16<br>2 dwObjSerial: u32<br>6 dwOpenerSerial: u32<br>10 wszOpenerName: char[17]<br>27 zPos: i16[3] | sent, nearby | 159268 |
| `[8, 8]` | S→C | `_close_return_gate_inform_zocl` | 4 | 0 dwObjSerial: u32 | sent, nearby | 159288 |
| `[8, 9]` | C→S | `_enter_return_gate_request_clzo` | 2 | 0 wGateInx: u16 | handled | 202781 |
| `[8, 10]` | S→C | `_enter_return_gate_result_zocl` | 1 | 0 byResult: u8 | sent | 250095 |

## 11: Level, class, stats

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[11, 1]` | S→C | `_level_up_zocl` | 5 | 0 dwSerial: u32<br>4 byLevel: u8 | sent, nearby | 102214 |
| `[11, 2]` | S→C | `_recover_zocl` | 8 | 0 wHP: u16<br>2 wFP: u16<br>4 wST: u16<br>6 wDP: u16 | sent | 102261 |
| `[11, 3]` | S→C | `_max_hfsp_zocl` | 6 | 0 wMaxHP: u16<br>2 wMaxFP: u16<br>4 wMaxST: u16 | sent | 102237 |
| `[11, 4]` | S→C | `_exp_alter_zocl` | 4 | 0 dwExpRate: u32 | sent | 106032 |
| `[11, 5]` | S→C | `_change_class_command_zocl` | 2 | 0 wCurClassIndex: u16 | sent | 106140 |
| `[11, 6]` | C→S | `_select_class_request_clzo` | 3 | 0 wSelClassIndex: u16<br>2 bySelectRewardItem: u8 | handled | 202793 |
| `[11, 7]` | S→C | `_select_class_result_zocl` | 1 | 0 byRetCode: u8 | sent | 106167 |
| `[11, 9]` | S→C | `_reward_add_item_zocl` | 23 | 0 byTableCode: u8<br>1 wItemIndex: u16<br>3 dwDur: u64<br>11 dwLv: u32<br>15 wItemSerial: u16<br>17 byReason: u8<br>18 byCsMethod: u8<br>19 dwT: u32 | sent | 106203 |
| `[11, 10]` | S→C | `_alter_pvp_point_zocl` | 8 | 0 dNewPoint: f64 | sent | 106274 |
| `[11, 11]` | S→C | `_alter_pvp_cash_zocl` | 9 | 0 dNewPoint: f64<br>8 byIOCode: u8 | sent | 106295 |
| `[11, 12]` | S→C | `_alter_sp_inform_zocl` | 2 | 0 wNewSP: u16 | sent | 106316 |
| `[11, 13]` | S→C | `_alter_equip_sp_inform_zocl` | 4 | 0 fEquipUseSP: f32 | sent | 106337 |
| `[11, 14]` | S→C | `_alter_hp_inform_zocl` | 2 | 0 wHP: u16 | sent | 106358 |
| `[11, 15]` | S→C | `_alter_pvp_temp_cash_zocl` | 8 | 0 dNewTempPoint: f64 | sent | 448163 |
| `[11, 19]` | S→C | `_alter_money_inform_zocl` | 9 | 0 byReason: u8<br>1 dwGold: u32<br>5 dwDalant: u32 | sent | 106424 |
| `[11, 20]` | S→C | `_alter_tol_inform_zocl` | 8 | 0 zTol: i16[4] | sent | 106445 |
| `[11, 24]` | C→S | `_init_class_request_clzo` | 1 | 0 byInitType: u8 | handled | 202796 |
| `[11, 25]` | S→C | `_init_class_result_zocl` | 1 | 0 byRet: u8 | sent | 167079 |
| `[11, 26]` | C→S | `InitClassCostRequest` | 0 | - | handled | 202799 |
| `[11, 27]` | S→C | `_init_class_cost_result_zocl` | 4 | 0 m_dwCostGold: u32 | sent | 197024 |
| `[11, 28]` | C→S | `CanSelectClassRequest` | 0 | - | handled | 202802 |
| `[11, 29]` | S→C | `_can_select_class_result_zocl` | 2 | 0 byRet: u8<br>1 byIsRealClassUp: u8 | sent | 197051 |
| `[11, 30]` | S→C | `_party_mode_monsterkillexp_inform_zocl` | 4 | 0 fExp: f32 | sent | 159385 |
| `[11, 32]` | S→C | `_pc_room_charclass_info_zocl` | 4 | 0 dwPcRoomIndex: u32 | sent | 111097 |
| `[11, 33]` | C→S | `_pc_room_reward_info_clzo` | 9 | 0 dwPcRoomIndex: u32<br>4 bySelect_ItemIndex: u8[5] | handled | 202805 |
| `[11, 34]` | S→C | `_pc_room_favor_item_error_zocl` | 1 | 0 byErrorCode: u8 | sent | 111118 |
| `[11, 35]` | S→C | `_equip_up_item_lv_limit_zocl` | 8 | 0 byEquipItemNum: u8[8] | sent | 111184 |
| `[11, 36]` | S→C | `_alter_action_point_zocl` | 5 | 0 byActionCode: u8<br>1 dwActionPoint: u32 | sent | 111327 |
| `[11, 37]` | S→C | `_Init_action_point_zocl` | 12 | 0 dwActionPoint: u32[3] | sent | 111351 |
| `[11, 133]` | S→C | `_max_dp_zocl` | 2 | 0 wMaxDP: u16 | sent | 106487 |
| `[11, 151]` | S→C | `_monster_change_state_zocl` | 6 | 0 dwSerial: u32<br>4 wMonsterState: u16 | sent, nearby | 147329 |
| `[11, 152]` | S→C | `_monster_change_rotate_zocl` | 5 | 0 dwSerial: u32<br>4 byAngle: u8 | sent, nearby | 147351 |
| `[11, 153]` | S→C | `_monster_change_target_player_zocl` | 8 | 0 dwSerial: u32<br>4 dwTargetSerial: u32 | sent, nearby | 147375 |
| `[11, 154]` | S→C | `_monster_present_emotion_zocl` | 9 | 0 dwSerial: u32<br>4 byType: u8<br>5 wIndex: u16<br>7 wRIndex: u16 | sent, nearby | 147405 |

## 12: NPC store and economy

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[12, 1]` | C→S | `_buy_store_request_clzo` | 609 | 0 dwStoreIndex: u32<br>4 byBuyNum: u8<br>5 bUseNPCLinkIntem: i32<br>9 OfferList: {byStorageCode: u8, dwGoodSerial: u32, byAmount: u8}[100] | handled | 202817 |
| `[12, 2]` | S→C | `_buy_store_success_zocl` | up to 750 | 0 dwLeftDalant: u32<br>4 dwLeftGold: u32<br>8 dwConsumDanlant: u32<br>12 dwConsumGold: u32<br>16 dwLeftPoint: u32<br>20 dwConsumPoint: u32<br>24 dwLeftActPoint: u32[3]<br>36 dwConsumActPoint: u32[3]<br>48 byDiscountRate: u8<br>49 byBuyNum: u8<br>50 OfferList: {wSerial: u16, byCsMethod: u8, dwT: u32}[100] | sent | 102712 |
| `[12, 3]` | S→C | `_buy_store_failure_zocl` | 29 | 0 dwDalant: u32<br>4 dwGold: u32<br>8 dPoint: f64<br>16 dwActPoint: u32[3]<br>28 byRetCode: u8 | sent | 102680 |
| `[12, 4]` | C→S | `_sell_store_request_clzo` | 409 | 0 dwStoreIndex: u32<br>4 bySellNum: u8<br>5 bUseNPCLinkIntem: i32<br>9 Item: {byStorageCode: u8, wSerial: u16, byAmount: u8}[100] | handled | 202820 |
| `[12, 5]` | S→C | `_sell_store_result_zocl` | 19 | 0 bSucc: u8<br>1 dwLeftDalant: u32<br>5 dwLeftGold: u32<br>9 dwProfitDanlant: u32<br>13 dwProfitGold: u32<br>17 byDiscountRate: u8<br>18 byRetCode: u8 | sent | 102740 |
| `[12, 8]` | C→S | `StoreListRequest` | 0 | - | handled | 202823 |
| `[12, 9]` | S→C | `_store_list_result_zocl` | up to 1601 | 0 byStoreNum: u8<br>1 StorePos: {dwStoreIndex: u32, fPos: f32[3]}[100] | sent | 103845 |
| `[12, 10]` | C→S | `_exchange_dalant_for_gold_request_clzo` | 4 | 0 dwDalant: u32 | handled | 202826 |
| `[12, 11]` | C→S | `_exchange_gold_for_dalant_request_clzo` | 4 | 0 dwGold: u32 | handled | 202829 |
| `[12, 13]` | S→C | `_exchange_money_result_zocl` | 9 | 0 byErrCode: u8<br>1 dwLeftGold: u32<br>5 dwLeftDalant: u32 | sent | 102797 |
| `[12, 14]` | S→C | `_economy_history_inform_zocl` | 72 | 0 wEconomyGuide: u16[36] | sent | 102826 |
| `[12, 15]` | S→C | `_economy_rate_inform_zocl` | 21 | 0 bStart: u8<br>1 fPayExgRate: f32<br>5 fTexRate: f32<br>9 wMgrValue: u16<br>11 wEconomyGuide: u16[3]<br>17 fOreSellRate: f32 | sent | 102863 |
| `[12, 16]` | S→C | `_start_trade_inform_zocl` | 1 | 0 s: char | not sent | 107795 |
| `[12, 17]` | C→S | `_limit_item_num_request_clzo` | 4 | 0 dwStoreIndex: u32 | handled | 202832 |
| `[12, 18]` | S→C | `_limit_item_num_info_zocl` | up to 101 | 0 dwStoreIndex: u32<br>4 byLimitItemNum: u8<br>5 LimitItemInfo: {dwLimitItemIndex: u32, wLimitNum: u16}[16] | sent | 102774 |
| `[12, 19]` | C→S | `TalikRecorverList` | 0 | - | handled | 202835 |
| `[12, 20]` | S→C | `_pvp_cash_recover_itemlist_result_zocl` | up to 57 | 0 byItemNum: u8<br>1 nTalikInfo: i32[14] | sent | 447118 |
| `[12, 21]` | C→S | `_pvp_cash_point_recorver_request_clzo` | 5 | 0 dwItemSerial: u32<br>4 byItemCnt: u8 | handled | 202838 |
| `[12, 22]` | S→C | `_pvp_cash_point_recover_result_zocl` | 5 | 0 byRetCode: u8<br>1 nRecvrPoint: i32 | sent | 447144 |
| `[12, 23]` | C→S | `_pcbang_primium_coupon_request_clzo` | 0 | - | not handled | 202841 |

## 13: Player settings, ranks, council marks

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[13, 2]` | C→S | `_force_inven_change_request_clzo` | 6 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wReplaceSerial: u16 | handled | 202854 |
| `[13, 3]` | S→C | `_force_inven_change_result_zocl` | 1 | 0 byErrCode: u8 | sent | 104900 |
| `[13, 4]` | C→S | `_animus_inven_change_request_clzo` | 6 | 0 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>4 wReplaceSerial: u16 | handled | 202857 |
| `[13, 5]` | S→C | `_animus_inven_change_result_zocl` | 1 | 0 byErrCode: u8 | sent | 104921 |
| `[13, 6]` | C→S | `_res_separation_request_clzo` | 3 | 0 wStartSerial: u16<br>2 byMoveAmount: u8 | handled | 202860 |
| `[13, 7]` | S→C | `_res_separation_result_zocl` | 7 | 0 byErrCode: u8<br>1 wParentSerial: u16<br>3 byParentAmount: u8<br>4 wChildSerial: u16<br>6 byChildAmount: u8 | sent | 104953 |
| `[13, 8]` | C→S | `_res_division_request_clzo` | 5 | 0 wStartSerial: u16<br>2 wTarSerial: u16<br>4 byMoveAmount: u8 | handled | 202863 |
| `[13, 9]` | S→C | `_res_division_result_zocl` | 7 | 0 byErrCode: u8<br>1 wParentSerial: u16<br>3 byParentAmount: u8<br>4 wChildSerial: u16<br>6 byChildAmount: u8 | sent | 104988 |
| `[13, 12]` | C→S | `_potionsocket_separation_request_clzo` | 3 | 0 wStartSerial: u16<br>2 byMoveAmount: u8 | handled | 202866 |
| `[13, 13]` | S→C | `_potionsocket_separation_result_zocl` | 7 | 0 sErrorCode: char<br>1 wParentSerial: u16<br>3 byParentAmount: u8<br>4 wChildSerial: u16<br>6 byChildAmount: u8 | sent | 103287 |
| `[13, 14]` | C→S | `_potionsocket_division_request_clzo` | 5 | 0 wStartSerial: u16<br>2 wTarSerial: u16<br>4 byMoveAmount: u8 | handled | 202869 |
| `[13, 15]` | S→C | `_potionsocket_division_result_zocl` | 7 | 0 sErrorCode: char<br>1 wSerial: u16<br>3 byParentAmount: u8<br>4 wChildSerial: u16<br>6 byChildAmount: u8 | sent | 103318 |
| `[13, 16]` | C→S | `_alter_item_slot_request_clzo` | 601 | 0 byNum: u8<br>1 list: {byStorageIndex: u8, dwItemSerial: u32, byClientSlotIndex: u8}[100] | handled | 202872 |
| `[13, 17]` | C→S | `_alter_link_slot_request_clzo` | 202 | 0 byLinkLock: u8<br>1 byNum: u8<br>2 list: {bySlotIndex: u8, byLinkCode: u8, wIndex: u16}[50] | handled | 202875 |
| `[13, 18]` | C→S | `_pvp_rank_list_request_clzo` | 3 | 0 byRace: u8<br>1 byVersion: u8<br>2 byPage: u8 | handled | 202878 |
| `[13, 19]` | S→C | `_pvp_rank_list_result_nodata_zocl` | 3 | 0 byRace: u8<br>1 byPage: u8<br>2 byRet: u8 | sent | 348541 |
| `[13, 20]` | S→C | `_pvp_rank_list_result_data_zocl` | up to 4005 | 0 byRace: u8<br>1 byVersion: u8<br>2 byPage: u8<br>3 wRankDataLen: u16<br>5 szPvpRankData: char[4000] | sent | 348582 |
| `[13, 21]` | C→S | `_mode_change_request_clzo` | 2 | 0 byModeCode: u8<br>1 byStandCode: u8 | handled | 202881 |
| `[13, 22]` | C→S | `_gesture_request_clzo` | 1 | 0 byGestureType: u8 | handled | 202884 |
| `[13, 23]` | S→C | `_gesture_inform_zocl` | 5 | 0 dwActorSerial: u32<br>4 byGestureType: u8 | sent, nearby | 104011 |
| `[13, 24]` | S→C | `_pvp_rank_list_version_up_zocl` | 1 | 0 byVersion: u8 | sent | 108074 |
| `[13, 25]` | C→S | `_alter_window_info_request_clzo` | 56 | 0 dwSkill: u32[2]<br>8 dwForce: u32[2]<br>16 dwCharacter: u32[2]<br>24 dwAnimus: u32[2]<br>32 dwInven: u32<br>36 dwInvenBag: u32[5] | handled | 202887 |
| `[13, 26]` | C→S | `_set_target_object_request_clzo` | 8 | 0 byKind: u8<br>1 byID: u8<br>2 wIndex: u16<br>4 dwSerial: u32 | handled | 202890 |
| `[13, 27]` | S→C | `_set_target_object_result_zocl` | 11 | 0 byRetCode: u8<br>1 byKind: u8<br>2 byID: u8<br>3 dwSerial: u32<br>7 wHPRate: u16<br>9 byGrade: u8<br>10 bForce: u8 | sent | 108132 |
| `[13, 28]` | C→S | `_release_target_object_request_clzo` | 1 | 0 sDum: char | handled | 202893 |
| `[13, 29]` | S→C | `_target_object_hp_inform_clzo` | 8 | 0 byKind: u8<br>1 byID: u8<br>2 dwSerial: u32<br>6 wHPRate: u16 | sent | 108098 |
| `[13, 30]` | C→S | `_party_req_block_report_clzo` | 1 | 0 bBlock: u8 | handled | 202896 |
| `[13, 31]` | C→S | `_whisper_block_report_clzo` | 1 | 0 bBlock: u8 | handled | 202899 |
| `[13, 32]` | C→S | `_trade_block_report_clzo` | 1 | 0 bBlock: u8 | handled | 202902 |
| `[13, 33]` | S→C | `_holy_stone_hp_inform_zocl` | 6 | 0 wHPRate: u16[3] | sent | 266555 |
| `[13, 34]` | S→C | `_notify_holy_stone_destroyed_zocl` | 1 | 0 byDummy: u8 | sent | 267025 |
| `[13, 35]` | C→S | `_guild_battle_block_report_clzo` | 1 | 0 bBlock: u8 | handled | 202905 |
| `[13, 36]` | C→S | `_player_macro_update_request_clzo` | 954 | 0 potion: u32[3]<br>12 potionvalue: u32[3]<br>24 behavior: u32[30]<br>144 chatting: char[810] | handled | 202908 |
| `[13, 37]` | C→S | `_total_guild_rank_request_clzo` | 5 | 0 dwVer: u32<br>4 byRace: u8 | handled | 202911 |
| `[13, 38]` | S→C | `_total_guild_rank_result_zocl` | up to 403 | 0 dwVer: u32<br>4 byRace: u8<br>5 byExistSelfRankInfo: u8<br>6 byCnt: u8<br>7 list: {byRank: u8, wszGuildName: char[17], byGrade: u8, wszMasterName: char[17]}[11] | sent | 302787 |
| `[13, 39]` | C→S | `_weekly_guild_rank_request_clzo` | 5 | 0 dwVer: u32<br>4 byRace: u8 | handled | 202914 |
| `[13, 40]` | S→C | `_weekly_guild_rank_result_zocl` | up to 260 | 0 dwVer: u32<br>4 byRace: u8<br>5 byExistSelfRankInfo: u8<br>6 byCnt: u8<br>7 list: {byRank: u8, wszGuildName: char[17], byGrade: u8, dwPvpPoint: u32}[11] | sent | 303630 |
| `[13, 41]` | S→C | `_weekly_guild_rank_result_no_data_zocl` | 5 | 0 dwVer: u32<br>4 byRace: u8 | sent | 303646 |
| `[13, 99]` | S→C | `_target_monster_aggro_inform_zocl` | 458 | 0 dwSerial: u32<br>4 m_AggroNode: {m_IsData: u8, m_Name: char[32], m_nAggroData: i32, m_nDamageData: i32, m_nKingPowerDamage: i32}[10]<br>454 fTimer: f32 | sent | 109490 |
| `[13, 100]` | S→C | `_target_monster_contsf_allinform_zocl` | up to 21 | 0 dwSerial: u32<br>4 byContCount: u8<br>5 m_MonContSf: {wSfcode: u16}[8] | sent | 109553 |
| `[13, 101]` | S→C | `_notify_race_leader_s_owner_u_taxrate` | 222 | 0 wszRaceLeaderName: char[153]<br>153 wszSettlement1OwnerGuildName: char[17]<br>170 wszSettlement1OwnerGuildMasterName: char[17]<br>187 wszSettlement2OwnerGuildName: char[17]<br>204 wszSettlement2OwnerGuildMasterName: char[17]<br>221 byTaxRate: u8 | sent | 131211 |
| `[13, 102]` | S→C | `_notify_unmanned_trader_weekly_daily_income_zocl` | 25 | 0 ui64TotalIncome: u64<br>8 wszRaceLeaderName: char[17] | sent | 398472 |
| `[13, 103]` | C→S | `_set_raceboss_cry_msg_request_clzo` | 66 | 0 bySlot: u8<br>1 wszCryMsg: char[65] | handled | 202917 |
| `[13, 104]` | C→S | `_raceboss_cry_msg_request_clzo` | 1 | 0 sDum: char | handled | 202920 |
| `[13, 105]` | S→C | `_notify_raceboss_cry_msg_request_zocl` | 650 | 0 wszCryMsg: char[650] | sent | 110311 |
| `[13, 106]` | C→S | `_set_group_target_object_request_clzo` | 8 | 0 byGroupType: u8<br>1 byID: u8<br>2 wIndex: u16<br>4 dwSerial: u32 | handled | 202923 |
| `[13, 107]` | S→C | `_set_group_target_object_result_zocl` | 20 | 0 byRetCode: u8<br>1 byGroupType: u8<br>2 byMapCode: u8<br>3 byID: u8<br>4 dwSerial: u32<br>8 fPos: f32[3] | sent | 108164 |
| `[13, 108]` | C→S | `_release_group_target_object_request_clzo` | 1 | 0 byGroupType: u8 | handled | 202926 |
| `[13, 109]` | S→C | `_release_group_target_object_request_zocl` | 1 | 0 byGroupType: u8 | sent | 108185 |
| `[13, 110]` | S→C | `_refresh_group_target_position_zocl` | 19 | 0 byGroupType: u8<br>1 byMapCode: u8<br>2 byID: u8<br>3 dwSerial: u32<br>7 fPos: f32[3] | sent | 108210 |
| `[13, 111]` | S→C | `_group_target_inform_zocl` | 66 | 0 byGroupType: u8<br>1 wszTargetName: char[65] | sent | 108232 |
| `[13, 112]` | S→C | `_target_player_damage_contsf_allinform_zocl` | up to 29 | 0 dwSerial: u32<br>4 byContCount: u8<br>5 m_PlayerContSf: {wSfcode: u16, byContCount: u8}[8] | sent | 109609 |
| `[13, 113]` | C→S | `_set_group_map_point_request_clzo` | 9 | 0 byGroupType: u8<br>1 zPos: f32[2] | handled | 202932 |
| `[13, 114]` | S→C | `_set_group_map_point_result_zocl` | 12 | 0 byRetCode: u8<br>1 byGroupType: u8<br>2 byMapCode: u8<br>3 byRemain: u8<br>4 zPos: f32[2] | sent | 110389 |
| `[13, 115]` | C→S | `_pt_request_punishment_clzo` | 1300 | 0 byType: u8<br>1 wContentSize: u16<br>3 wszCharName: char[17]<br>20 wszContent: char[1280] | handled | 202935 |
| `[13, 116]` | S→C | `_pt_result_punishment_zocl` | 18 | 0 byType: u8<br>1 wszCharName: char[17] | sent | 292072 |
| `[13, 117]` | S→C | `_pt_inform_punishment_zocl` | 5 | 0 byType: u8<br>1 nRemainMin: i32 | sent | 62280 |
| `[13, 118]` | C→S | `RequestTaxRate` | 0 | - | handled | 202938 |
| `[13, 119]` | S→C | `_pt_inform_tax_rate_zocl` | 2 | 0 byCurrTax: u8<br>1 byNextTax: u8 | sent | 309361 |
| `[13, 120]` | C→S | `_pt_request_change_tax_rate_clzo` | 1 | 0 byNextTax: u8 | handled | 202941 |
| `[13, 121]` | S→C | `_pt_result_change_tax_rate_zocl` | 2 | 0 byRet: u8<br>1 byNextTax: u8 | sent | 110444 |
| `[13, 122]` | S→C | `_pt_inform_commission_income_zocl` | 7 | 0 byRet: u8<br>1 byMonth: u8<br>2 byDay: u8<br>3 dwCommission: u32 | sent | 110480 |
| `[13, 123]` | S→C | `_notify_race_boss_winrate_zocl` | 10 | 0 byTotalCnt: u8<br>1 byCurWinCnt: u8<br>2 dwAccTotalCnt: u32<br>6 dwAccWinCnt: u32 | sent | 248004 |
| `[13, 124]` | S→C | `_pvp_order_view_inform_zocl` | 24 | 0 nKillCnt: i32<br>4 nDeahtCnt: i32<br>8 dTodayPvpPoint: f64<br>16 dOriginalPvpPoint: f64 | sent | 448091 |
| `[13, 125]` | S→C | `_pvp_order_view_end_zocl` | 1 | - | sent | 448142 |
| `[13, 126]` | S→C | `_pvp_order_view_point_inform_zocl` | 12 | 0 dwSerial: u32<br>4 dPvpPoint: f64 | sent | 448120 |
| `[13, 127]` | C→S | `_uilock_init_request_clzo` | 44 | 0 uszUILockPW: char[13]<br>13 uszUILockPW_Confirm: char[13]<br>26 byUILock_HintIndex: u8<br>27 uszUILock_HintAnswer: char[17] | handled | 202944 |
| `[13, 128]` | S→C | `_uilock_init_result_zocl` | 2 | 0 byRet: u8<br>1 byUILock_HintIndex: u8 | sent | 110755 |
| `[13, 129]` | C→S | `_uilock_user_certify_request_clzo` | 13 | 0 szUILockPW: char[13] | handled | 202947 |
| `[13, 130]` | S→C | `_uilock_user_certify_result_zocl` | 2 | 0 byRet: u8<br>1 byFailCount: u8 | sent | 110777 |
| `[13, 131]` | C→S | `_uilock_update_info_request_clzo` | 57 | 0 uszUILockPW_Old: char[13]<br>13 uszUILockPW: char[13]<br>26 uszUILockPW_Confirm: char[13]<br>39 byHintIndex: u8<br>40 uszHintAnswer: char[17] | handled | 202950 |
| `[13, 132]` | S→C | `_uilock_update_info_result_zocl` | 1 | 0 byRet: u8 | sent | 110798 |
| `[13, 133]` | S→C | `_uilock_inform_request_zocl` | 4 | 0 byInformType: u8<br>1 byFailCount: u8<br>2 byHintIndex: u8<br>3 byFindPassFailCount: u8 | sent | 127950 |
| `[13, 134]` | C→S | `_uilock_find_pw_request_clzo` | 17 | 0 uszHintAnswer: char[17] | handled | 202953 |
| `[13, 135]` | S→C | `_uilock_find_pw_result_zocl` | 15 | 0 byRet: u8<br>1 byFindPassFailCount: u8<br>2 uszUILockPW: char[13] | sent | 110827 |
| `[13, 143]` | S→C | `_notify_player_time_limit_Info_zocl` | 14 | 0 dwFatigue: u32<br>4 wStatus: u16<br>6 dwRemainTime: u32<br>10 dwAccumPlayTime: u32 | sent | 111246 |
| `[13, 144]` | S→C | `_notify_update_player_time_limit_Info_zocl` | 14 | 0 dwFatigue: u32<br>4 wStatus: u16<br>6 dwRemainTime: u32<br>10 dwAccumPlayTime: u32 | sent | 111283 |
| `[13, 145]` | C→S | `RequestTLLogoutTime` | 0 | - | handled | 202956 |
| `[13, 146]` | S→C | `_time_limit_accum_logouttime_result_zocl` | 8 | 0 bEnable: i32<br>4 dwAccumLogoutTime: u32 | sent | 212499 |
| `[13, 147]` | S→C | `_notify_time_limit_panalty_status_zocl` | 1 | 0 byRetCode: u8 | sent | 111304 |
| `[13, 149]` | S→C | `_notify_gold_box_event_status_zocl` | 26 | 0 byBoxType: u8<br>1 byTableCode: u8<br>2 wItemIndex: u16<br>4 byBoxDur: u8<br>5 dwCharSerial: u32<br>9 szCharacterName: char[17] | sent, nearby | 111382 |
| `[13, 150]` | S→C | `_notify_effect_for_get_gold_box_item_zocl` | 26 | 0 byBoxType: u8<br>1 byTableCode: u8<br>2 wItemIndex: u16<br>4 byBoxDur: u8<br>5 dwCharSerial: u32<br>9 szCharacterName: char[17] | not sent, nearby | 111467 |

## 14: Mining

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[14, 1]` | C→S | `_mine_start_request_clzo` | 4 | 0 byMineIndex: u8<br>1 byOreIndex: u8<br>2 wBatterySerial: u16 | handled | 202968 |
| `[14, 2]` | S→C | `_mine_start_result_zocl` | 1 | 0 byErrCode: u8 | sent | 105103 |
| `[14, 3]` | C→S | `_mine_cancle_request_clzo` | 1 | 0 sDum: char | handled | 202971 |
| `[14, 4]` | S→C | `_mine_cancle_result_zocl` | 1 | 0 sDum: char | sent | 105123 |
| `[14, 6]` | S→C | `_mine_complete_result_zocl` | 9 | 0 byErrCode: u8<br>1 wEquipLeftDur: u16<br>3 wBatteryLeftDur: u16<br>5 byOreIndex: u8<br>6 wOreSerial: u16<br>8 byOreDur: u8 | sent | 105155 |
| `[14, 9]` | C→S | `_ore_cutting_request_clzo` | 4 | 0 byCuttingHouse: u8<br>1 wOreSerial: u16<br>3 byProcessNum: u8 | handled | 202974 |
| `[14, 10]` | S→C | `_ore_cutting_result_zocl` | up to 311 | 0 byErrCode: u8<br>1 byLeftNum: u8<br>2 dwLeftDalant: u32<br>6 dwConsumDalant: u32<br>10 byCuttingNum: u8<br>11 ResList: {wResIndex: u16, byAddAmount: u8}[100] | sent | 105202 |
| `[14, 11]` | C→S | `_ore_into_bag_request_clzo` | 5 | 0 wResIndex: u16<br>2 wSerial: u16<br>4 byAddAmount: u8 | handled | 202977 |
| `[14, 12]` | S→C | `_ore_into_bag_result_zocl` | 8 | 0 byErrCode: u8<br>1 wNewSerial: u16<br>3 byCsMethod: u8<br>4 dwT: u32 | sent | 105231 |
| `[14, 13]` | C→S | `_cutting_complete_request_clzo` | 1 | 0 byNpcRace: u8 | handled | 202980 |
| `[14, 14]` | S→C | `_cutting_complete_result_zocl` | 5 | 0 dwLeftGold: u32<br>4 byRet: u8 | sent | 105253 |
| `[14, 15]` | C→S | `OpenUI` | 0 | - | handled | 202984 |
| `[14, 16]` | S→C | `_pt_automine_info_zocl` | up to 977 | 0 INFO: {byCollisionType: u8, byRace: u8, dwGuildSerial: u32, dwGMasterSerial: u32, bWorking: u8, bySelectedOre: u8, dwBatteryGage: u32, bySlotCnt: u8, slot: {nLumpIndex: i32, item: {bySlotIndex: u8, byTableCode: u8, wItemIndex: u16}, nOverlapNum: i32}[80]} | sent | 306810 |
| `[14, 17]` | C→S | `CloseUI` | 0 | - | handled | 202988 |
| `[14, 18]` | C→S | `StartWorkMachine` | 0 | - | handled | 202992 |
| `[14, 19]` | C→S | `StopWorkMachine` | 0 | - | handled | 202996 |
| `[14, 20]` | C→S | `_pt_automine_selectore_clzo` | 1 | 0 bySelected: u8 | handled | 203000 |
| `[14, 21]` | C→S | `_pt_automine_getoutore_clzo` | 11 | 0 bySrcPage: u8<br>1 dwSrcK.bySlotIndex: u8<br>2 dwSrcK.byTableCode: u8<br>3 dwSrcK.wItemIndex: u16<br>5 byDstBag: u8<br>6 dwDstKey: u32<br>10 byOverlapNum: u8 | handled | 203004 |
| `[14, 22]` | S→C | `_pt_automine_getoutore_zocl` | 3 | 0 byRetCode: u8<br>1 wItemSerial: u16 | sent | 306427 |
| `[14, 23]` | C→S | `_pt_automine_moveore_clzo` | 4 | 0 bySrcPage: u8<br>1 bySrcSlot: u8<br>2 byDstPage: u8<br>3 byDstSlot: u8 | handled | 203008 |
| `[14, 24]` | C→S | `_pt_automine_charge_clzo` | 8 | 0 nCharge: i32<br>4 nGold: i32 | handled | 203012 |
| `[14, 25]` | S→C | `_pt_automine_state_zocl` | 10 | 0 bySelectOre: u8<br>1 dwGage: u32<br>5 byPage: u8<br>6 item: {bySlotIndex: u8, byTableCode: u8, wItemIndex: u16} | sent | 306612 |
| `[14, 26]` | C→S | `_pt_automine_merge_clzo` | 6 | 0 byPage: u8<br>1 item.bySlotIndex: u8<br>2 item.byTableCode: u8<br>3 item.wItemIndex: u16<br>5 byOverlapNum: u8 | handled | 203016 |
| `[14, 27]` | S→C | `_pt_automine_result_zocl` | 2 | 0 byType: u8<br>1 byRetCode: u8 | sent | 306642 |
| `[14, 28]` | S→C | `_pt_automine_charge_money_db_update_fail_zocl` | up to 4 | 0 nCharge: i32 | not sent | 306721 |
| `[14, 42]` | C→S | `_personal_amine_make_storage_clzo` | 4 | 0 dwAvatorSerial: u32 | handled | 203020 |
| `[14, 43]` | S→C | `_personal_amine_make_storage_zocl` | 8 | 0 dwAvatorSerial: u32<br>4 dwTotGold: u32 | sent | 312890 |
| `[14, 44]` | C→S | `_personal_automine_install_clzo` | 3 | 0 byMineDummyIndex: u8<br>1 wItemSerial: u16 | handled | 203024 |
| `[14, 45]` | S→C | `_personal_automine_install_zocl` | 27 | 0 dwObjSerial: u32<br>4 wObjIndex: u16<br>6 dwOwnerSerial: u32<br>10 wItemTblIndex: u16<br>12 wItemSerial: u16<br>14 fPos: f32[3]<br>26 byFilledSlotCnt: u8 | sent, nearby | 311084 |
| `[14, 46]` | C→S | `_personal_automine_uninstall_clzo` | 6 | 0 dwObjSerial: u32<br>4 wItemSerial: u16 | handled | 203028 |
| `[14, 47]` | S→C | `_personal_automine_uninstall_zocl` | up to 24 | 0 dwObjSerial: u32<br>4 byActType: u8<br>5 dwOwnerSerial: u32<br>9 wItemSerial: u16<br>11 byCnt: u8<br>12 battery: {dwDur: u32, wSerial: u16}[2] | sent | 310536 |
| `[14, 48]` | C→S | `_personal_automine_selore_clzo` | 5 | 0 dwObjSerial: u32<br>4 bySelectOre: u8 | handled | 203032 |
| `[14, 49]` | S→C | `_personal_automine_selore_zocl` | 5 | 0 dwObjSerial: u32<br>4 bySelectOre: u8 | sent | 312238 |
| `[14, 50]` | C→S | `_personal_automine_battery_insert_clzo` | 7 | 0 dwObjSerial: u32<br>4 byInPos: u8<br>5 wItemSerial: u16 | handled | 203036 |
| `[14, 51]` | S→C | `_personal_automine_battery_insert_zocl` | 10 | 0 dwObjSerial: u32<br>4 dwOwnerSerial: u32<br>8 wItemSerial: u16 | sent, nearby | 312286 |
| `[14, 52]` | C→S | `_personal_automine_battery_extract_clzo` | 6 | 0 dwObjSerial: u32<br>4 byPos: u8<br>5 bySlotIdx: u8 | handled | 203040 |
| `[14, 53]` | S→C | `_personal_automine_battery_extract_zocl` | 11 | 0 dwObjSerial: u32<br>4 wSerial: u16<br>6 dwDur: u32<br>10 byRetCode: u8 | sent | 312351 |
| `[14, 54]` | S→C | `_personal_automine_delbattery_zocl` | 5 | 0 dwObjSerial: u32<br>4 bySlot: u8 | sent | 310959 |
| `[14, 55]` | S→C | `_personal_amine_mineore_zocl` | up to 330 | 0 dwObjSerial: u32<br>4 m_byUseBattery: u8<br>5 dwBattery: u32<br>9 byChangedNum: u8<br>10 change: {wItemIndex: u16, dwDur: u32, wItemSerial: u16}[40] | sent | 281592 |
| `[14, 56]` | C→S | `_personal_automine_popore_clzo` | 5 | 0 wItemSerial: u16<br>2 byNum: u8<br>3 byStorageIndex_L: u8<br>4 byStorageIndex_R: u8 | handled | 203044 |
| `[14, 57]` | S→C | `_personal_automine_popore_zocl` | 3 | 0 wItemSerial: u16<br>2 byNum: u8 | sent | 312651 |
| `[14, 58]` | S→C | `_personal_automine_stop_zocl` | 11 | 0 dwObjSerial: u32<br>4 dwOwnerSerial: u32<br>8 byStopType: u8<br>9 wItemSerial: u16 | sent, nearby | 310985 |
| `[14, 59]` | S→C | `_personal_amine_fixpos_zocl` | 27 | 0 dwObjSerial: u32<br>4 wObjIndex: u16<br>6 fFixPos: f32[3]<br>18 byAct: u8<br>19 wItemTblIndex: u16<br>21 wItemSerial: u16<br>23 dwOwnerSeiral: u32 | sent | 311187 |
| `[14, 60]` | S→C | `_personal_automine_alter_dur_zocl` | 6 | 0 dwObjSerial: u32<br>4 wHPRate: u16 | sent, nearby | 311114 |
| `[14, 61]` | C→S | `_personal_automine_ui_open_clzo` | 1 | 0 bIsOpen: u8 | handled | 203048 |
| `[14, 62]` | S→C | `_personal_amine_errmsg_zocl` | 1 | 0 byErrCode: u8 | sent | 311153 |
| `[14, 63]` | C→S | `_personal_automine_ui_open_clzo` | 1 | 0 bIsOpen: u8 | handled | 203052 |
| `[14, 64]` | S→C | `_personal_amine_infoui_open_zocl` | 12 | 0 dwObjSerial: u32<br>4 dwBattery: u32[2] | sent | 310970 |
| `[14, 65]` | S→C | `_personal_automine_uninstall_circle_zocl` | 5 | 0 dwObjSerial: u32<br>4 byActType: u8 | sent, nearby | 310543 |
| `[14, 66]` | S→C | `_personal_automine_attacked_zocl` | 2 | 0 wItemSerial: u16 | sent | 311120 |
| `[14, 67]` | S→C | `_personal_automine_current_state_zocl` | 7 | 0 wItemSerial: u16<br>2 byFilledSlotCnt: u8<br>3 dwBatteryGage: u32 | sent | 311219 |
| `[14, 68]` | S→C | `_mine_ore_deposit_inform_zocl` | 1 | 0 byDepositRate: u8 | sent | 111019 |
| `[14, 69]` | S→C | `_ore_carry_forword_count_zocl` | 1 | 0 byOreTransferCount: u8 | sent | 111076 |

## 16: Party

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[16, 1]` | C→S | `_party_join_invitation_clzo` | 2 | 0 wDstIndex: u16 | handled | 203064 |
| `[16, 2]` | S→C | `_party_join_invitation_question_zocl` | 6 | 0 idBoss: {wIndex: u16, dwSerial: u32} | sent | 105344 |
| `[16, 3]` | C→S | `_party_join_invitation_answer_clzo` | 6 | 0 idBoss: {wIndex: u16, dwSerial: u32} | handled | 203067 |
| `[16, 4]` | C→S | `_party_join_application_clzo` | 2 | 0 wBossIndex: u16 | handled | 203070 |
| `[16, 5]` | S→C | `_party_join_application_question_zocl` | 6 | 0 idApplicant: {wIndex: u16, dwSerial: u32} | sent | 105432 |
| `[16, 6]` | C→S | `_party_join_application_answer_clzo` | 6 | 0 idApplicant: {wIndex: u16, dwSerial: u32} | handled | 203073 |
| `[16, 7]` | S→C | `_party_join_joiner_result_zocl` | up to 186 | 0 byLootShareMode: u8<br>1 byListNum: u8<br>2 List: {wIndex: u16, dwSerial: u32, wszAvatorName: char[17]}[8] | sent | 105410 |
| `[16, 8]` | S→C | `_party_join_member_result_zocl` | 24 | 0 dwJoinerSerial: u32<br>4 wszJoinerName: char[17]<br>21 byLootShareMode: u8<br>22 wIndex: u16 | sent | 105371 |
| `[16, 9]` | C→S | `_party_leave_self_request_clzo` | 0 | - | handled | 203076 |
| `[16, 10]` | S→C | `_party_leave_self_result_zocl` | 5 | 0 dwExiterSerial: u32<br>4 bWorldExit: u8 | sent | 105477 |
| `[16, 11]` | C→S | `_party_leave_compulsion_request_clzo` | 4 | 0 dwExiterSerial: u32 | handled | 203079 |
| `[16, 12]` | S→C | `_party_leave_compulsion_result_zocl` | 4 | 0 dwExiterSerial: u32 | sent | 105501 |
| `[16, 13]` | C→S | `_party_disjoint_request_clzo` | 0 | - | handled | 203082 |
| `[16, 14]` | S→C | `_party_disjoint_result_zocl` | 1 | 0 bySuccess: u8 | sent | 105522 |
| `[16, 15]` | C→S | `_party_succession_request_clzo` | 4 | 0 dwSuccessorSerial: u32 | handled | 203085 |
| `[16, 16]` | S→C | `_party_succession_result_zocl` | 4 | 0 dwSuccessorSerial: u32 | sent | 105546 |
| `[16, 17]` | C→S | `_party_lock_request_clzo` | 1 | 0 bLock: u8 | handled | 203088 |
| `[16, 18]` | S→C | `_party_lock_result_zocl` | 1 | 0 byLock: u8 | sent | 105567 |
| `[16, 19]` | S→C | `_party_member_info_upd` | up to 65 | 0 dwMemSerial: u32<br>4 wHPRate: u16<br>6 wFPRate: u16<br>8 wSPRate: u16<br>10 byLv: u8<br>11 byMapCode: u8<br>12 zPos: i16[2]<br>16 byContEffectNum: u8<br>17 Effect: {wEffectCode: u16, byEffectLv: u8}[16] | sent | 105630 |
| `[16, 20]` | S→C | `_party_member_hp_upd` | 6 | 0 dwMemSerial: u32<br>4 wHPRate: u16 | sent | 105719 |
| `[16, 21]` | S→C | `_party_member_fp_upd` | 6 | 0 dwMemSerial: u32<br>4 wFPRate: u16 | sent | 105756 |
| `[16, 22]` | S→C | `_party_member_sp_upd` | 6 | 0 dwMemSerial: u32<br>4 wSPRate: u16 | sent | 105793 |
| `[16, 23]` | S→C | `_party_member_lv_upd` | 5 | 0 dwMemSerial: u32<br>4 byLv: u8 | sent | 105830 |
| `[16, 24]` | S→C | `_party_member_pos_upd` | 9 | 0 dwMemSerial: u32<br>4 byMapCode: u8<br>5 zPos: i16[2] | sent | 105869 |
| `[16, 25]` | S→C | `_party_member_max_hfsp_upd` | 10 | 0 dwMemSerial: u32<br>4 wMaxHP: u16<br>6 wMaxFP: u16<br>8 wMaxSP: u16 | not sent | 105908 |
| `[16, 26]` | S→C | `_party_member_effect_upd` | 8 | 0 dwMemSerial: u32<br>4 byAlterCode: u8<br>5 wEffectCode: u16<br>7 byEffectLv: u8 | sent | 105951 |
| `[16, 28]` | C→S | `_alter_party_loot_share_request_clzo` | 1 | 0 byLootShareMode: u8 | handled | 203091 |
| `[16, 29]` | S→C | `_alter_party_loot_share_result_zocl` | 1 | 0 byLootShareMode: u8 | sent | 105975 |
| `[16, 30]` | S→C | `_take_loot_item_inform_zocl` | 8 | 0 dwTakerSerial: u32<br>4 byItemTableCode: u8<br>5 wItemIndex: u16<br>7 byNum: u8 | sent | 106010 |
| `[16, 31]` | C→S | `_away_party_invitation_request_clzo` | 17 | 0 wszCharName: char[17] | handled | 203094 |
| `[16, 32]` | S→C | `_away_party_invitation_result_zocl` | 1 | 0 byRetCode: u8 | sent | 110332 |
| `[16, 33]` | S→C | `_away_party_join_invitation_question_zocl` | 23 | 0 idBoss: {wIndex: u16, dwSerial: u32}<br>6 wszCharName: char[17] | sent | 110357 |
| `[16, 34]` | C→S | `_away_party_join_invitation_answer_clzo` | 7 | 0 byRetCode: u8<br>1 idBoss: {wIndex: u16, dwSerial: u32} | handled | 203097 |
| `[16, 66]` | S→C | `_party_join_fail_level_inform_zocl` | 1 | 0 sDum: char | sent | 105452 |

## 17: Force, skill, tower, trap, recall

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[17, 1]` | C→S | `_force_request_clzo` | 16 | 0 wForceSerial: u16<br>2 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>9 byAttackSerial: u8<br>10 wConsumeItemSerial: u16[3] | handled | 203109 |
| `[17, 2]` | S→C | `_force_result_one_zocl` | 6 | 0 byErrCode: u8<br>1 dwItemCum: u32<br>5 byAttackSerial: u8 | sent | 106648 |
| `[17, 3]` | S→C | `_force_result_other_zocl` | 18 | 0 byRetCode: u8<br>1 byForceIndex: u8<br>2 byForceLv: u8<br>3 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>10 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>17 byAttackSerial: u8 | sent, nearby | 106664 |
| `[17, 4]` | C→S | `_skill_request_clzo` | 15 | 0 bySkillIndex: u8<br>1 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>8 byAttackSerial: u8<br>9 wConsumeItemSerial: u16[3] | handled | 203112 |
| `[17, 5]` | S→C | `_skill_result_one_zocl` | 2 | 0 byErrCode: u8<br>1 byAttackSerial: u8 | sent | 106693 |
| `[17, 6]` | S→C | `_skill_result_other_zocl` | 18 | 0 byRetCode: u8<br>1 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>8 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>15 bySkillIndex: u8<br>16 bySkillLv: u8<br>17 byAttackSerial: u8 | sent, nearby | 106706 |
| `[17, 7]` | C→S | `_class_skill_request_clzo` | 16 | 0 wSkillIndex: u16<br>2 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>9 byAttackSerial: u8<br>10 wConsumeItemSerial: u16[3] | handled | 203115 |
| `[17, 8]` | S→C | `(after a class change)` | 6 | 0 dwObjSerial: u32<br>4 wClassIndex: u16 | sent, nearby | 106174 |
| `[17, 8]` | S→C | `_class_skill_result_one_zocl` | 2 | 0 byErrCode: u8<br>1 byAttackSerial: u8 | sent, nearby | 106734 |
| `[17, 9]` | S→C | `_class_skill_result_other_zocl` | 18 | 0 byRetCode: u8<br>1 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>8 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>15 wSkillIndex: u16<br>17 byAttackSerial: u8 | sent, nearby | 106746 |
| `[17, 10]` | S→C | `_effect_add_inform_zocl` | 26 | 0 byLv: u8<br>1 wEffectCode: u16<br>3 wDurSec: u16<br>5 dwPlayerSerial: u32<br>9 wszPlayerName: char[17] | sent | 107161 |
| `[17, 11]` | S→C | `_effect_remove_inform_zocl` | 6 | 0 wEffectCode: u16<br>2 dwPlayerSerial: u32 | sent, nearby | 107190 |
| `[17, 12]` | S→C | `_set_fp_inform_zocl` | 2 | 0 wFP: u16 | sent | 106870 |
| `[17, 13]` | S→C | `_set_hp_inform_zocl` | 2 | 0 wHP: u16 | sent | 106891 |
| `[17, 14]` | S→C | `_set_sp_inform_zocl` | 2 | 0 wSP: u16 | sent | 106912 |
| `[17, 15]` | S→C | `_insert_item_inform_zocl` | 14 | 0 byStorageCode: u8<br>1 byTableCode: u8<br>2 wItemIndex: u16<br>4 dwDurPoint: u32<br>8 wSerial: u16<br>10 dwLv: u32 | sent | 106962 |
| `[17, 16]` | S→C | `_stun_inform_zocl` | 7 | 0 idStun: {byID: u8, wIndex: u16, dwSerial: u32} | sent, nearby | 164054 |
| `[17, 17]` | S→C | `_alter_grade_inform_zocl` | 1 | 0 byGrade: u8 | sent, nearby | 106379 |
| `[17, 17]` | S→C | `_last_effect_change_inform_zocl` | 7 | 0 byObjID: u8<br>1 dwSerial: u32<br>5 wLastContEffect: u16 | sent, nearby | 164077 |
| `[17, 18]` | C→S | `_make_tower_request_clzo` | 137 | 0 wSkillIndex: u16<br>2 zPos: i16[3]<br>8 wTowerItemSerial: u16<br>10 wConsumeItemSerial: u16[3]<br>16 byMaterialNum: u8<br>17 Material: {wItemSerial: u16, byMaterSlotIndex: u8, byAmount: u8}[30] | handled | 203118 |
| `[17, 18]` | S→C | `_alter_ranking_inform_zocl` | 6 | 0 wRankRate: u16<br>2 dwRank: u32 | sent | 106401 |
| `[17, 19]` | S→C | `_make_tower_result_zocl` | 7 | 0 byErrCode: u8<br>1 dwTowerObjSerial: u32<br>5 wLeftFP: u16 | sent | 107012 |
| `[17, 20]` | C→S | `_back_tower_request_clzo` | 4 | 0 dwTowerObjSerial: u32 | handled | 203121 |
| `[17, 21]` | S→C | `_back_tower_result_zocl` | 5 | 0 byErrCode: u8<br>1 wItemSerial: u16<br>3 wLeftHP: u16 | sent | 107039 |
| `[17, 22]` | S→C | `_alter_tower_hp_zocl` | 4 | 0 wItemSerial: u16<br>2 wLeftHP: u16 | sent | 107061 |
| `[17, 23]` | S→C | `_tower_complete_inform_zocl` | 8 | 0 dwTowerObjSerial: u32<br>4 dwMasterSerial: u32 | sent, nearby | 137942 |
| `[17, 24]` | S→C | `_alter_cont_effect_time_zocl` | up to 33 | 0 byEffectNum: u8<br>1 List: {wEffectCode: u16, zLeftSec: i16}[8] | sent | 107106 |
| `[17, 25]` | S→C | `_effect_start_inform_zocl` | 5 | 0 byLv: u8<br>1 wEffectCode: u16<br>3 wDurSec: u16 | sent | 107129 |
| `[17, 27]` | C→S | `_make_trap_request_clzo` | 16 | 0 wSkillIndex: u16<br>2 zPos: i16[3]<br>8 wTrapItemSerial: u16<br>10 wConsumeItemSerial: u16[3] | handled | 203124 |
| `[17, 28]` | S→C | `_make_trap_result_zocl` | 7 | 0 byErrCode: u8<br>1 dwTrapObjSerial: u32<br>5 wLeftFP: u16 | sent | 107246 |
| `[17, 29]` | S→C | `_made_trap_num_inform_zocl` | 1 | 0 byNum: u8 | sent | 107267 |
| `[17, 30]` | S→C | `_continue_tower_inform` | 10 | 0 wItemSerial: u16<br>2 wTwrRecIndex: u16<br>4 wTwrIndex: u16<br>6 dwTwrSerial: u32 | sent | 107291 |
| `[17, 31]` | S→C | `_robed_hp_inform_zocl` | 16 | 0 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>7 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>14 wRobedHP: u16 | sent, nearby | 164885 |
| `[17, 32]` | S→C | `_recall_request_result_zocl` | 18 | 0 byRet: u8<br>1 wszDestName: char[17] | sent | 249342 |
| `[17, 33]` | S→C | `_notify_recall_request_zocl` | 19 | 0 wRequestID: u16<br>2 wszPerformerName: char[17] | sent | 249370 |
| `[17, 34]` | C→S | `_decide_recall_request_clzo` | 3 | 0 wRequestID: u16<br>2 byAgree: u8 | handled | 203127 |
| `[17, 35]` | S→C | `_decide_recall_error_result_zocl` | 5 | 0 byErr: u8<br>1 nMapCode: i32 | sent | 249396 |
| `[17, 36]` | S→C | `_notify_set_race_buff_by_holy_quest_zocl` | 7 | 0 byLv: u8<br>1 wEffectIndex: u16<br>3 dwDestSerial: u32 | sent, nearby | 415066 |
| `[17, 37]` | S→C | `_notify_release_race_buff_by_holy_quest_zocl` | 4 | 0 nError: i32 | sent | 167535 |
| `[17, 38]` | C→S | `_back_trap_request_clzo` | 6 | 0 dwTrapObjSerial: u32<br>4 wAddSerial: u16 | handled | 203130 |
| `[17, 39]` | S→C | `_back_trap_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107312 |
| `[17, 40]` | C→S | `_force_recall_teleport_request_clzo` | 25 | 0 wForceSerial: u16<br>2 wszRecallName: char[17]<br>19 wConsumeItemSerial: u16[3] | handled | 203133 |
| `[17, 41]` | C→S | `_skill_recall_teleport_request_clzo` | 25 | 0 wSkillIndex: u16<br>2 wszRecallName: char[17]<br>19 wConsumeItemSerial: u16[3] | handled | 203136 |
| `[17, 42]` | C→S | `_class_skill_recall_teleport_request_clzo` | 25 | 0 wSkillIndex: u16<br>2 wszRecallName: char[17]<br>19 wConsumeItemSerial: u16[3] | handled | 203139 |
| `[17, 43]` | S→C | `_teleport_error_result_zocl` | 5 | 0 byErrorCode: u8<br>1 dwMapIndex: u32 | sent | 110712 |
| `[17, 45]` | S→C | `_newmovepotion_stone_result_zocl` | 1 | 0 bStone: u8 | sent | 111557 |
| `[17, 99]` | C→S | `_thorw_skill_request_clzo` | 16 | 0 wBulletSerial: u16<br>2 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>9 byAttackSerial: u8<br>10 wConsumeItemSerial: u16[3] | handled | 203145 |
| `[17, 100]` | S→C | `_throw_skill_result_one_zocl` | 250 | 0 byErrCode: u8<br>1 byAttackSerial: u8<br>2 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>9 byEffectedNum: u8<br>10 list: {byObjID: u8, dwObjSerial: u32, byRetCode: u8, wEffectValue: u16}[30] | sent | 106785 |
| `[17, 101]` | S→C | `_throw_skill_result_other_zocl` | 258 | 0 byRetCode: u8<br>1 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>8 bySkillIndex: u8<br>9 byAttackSerial: u8<br>10 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>17 byEffectedNum: u8<br>18 list: {byObjID: u8, dwObjSerial: u32, byRetCode: u8, wEffectValue: u16}[30] | sent, nearby | 106797 |
| `[17, 102]` | C→S | `_thorw_unit_request_clzo` | 14 | 0 idDst: {byID: u8, wIndex: u16, dwSerial: u32}<br>7 byAttackSerial: u8<br>8 wConsumeItemSerial: u16[3] | handled | 203148 |
| `[17, 103]` | S→C | `_throw_unit_result_one_zocl` | 250 | 0 byErrCode: u8<br>1 byAttackSerial: u8<br>2 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>9 byEffectedNum: u8<br>10 list: {byObjID: u8, dwObjSerial: u32, byRetCode: u8, wEffectValue: u16}[30] | sent | 106836 |
| `[17, 104]` | S→C | `_throw_unit_result_other_zocl` | 259 | 0 byRetCode: u8<br>1 idPerformer: {byID: u8, wIndex: u16, dwSerial: u32}<br>8 wBulletIndex: u16<br>10 byAttackSerial: u8<br>11 idDster: {byID: u8, wIndex: u16, dwSerial: u32}<br>18 byEffectedNum: u8<br>19 list: {byObjID: u8, dwObjSerial: u32, byRetCode: u8, wEffectValue: u16}[30] | sent, nearby | 106848 |
| `[17, 114]` | S→C | `_set_dp_inform_zocl` | 2 | 0 wDP: u16 | sent | 106933 |
| `[17, 231]` | S→C | `_trap_complete_inform_zocl` | 4 | 0 dwTrapObjSerial: u32 | sent, nearby | 143678 |

## 18: Direct trade

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[18, 1]` | C→S | `_d_trade_ask_request_clzo` | 2 | 0 wDstIndex: u16 | handled | 203160 |
| `[18, 2]` | S→C | `_d_trade_ask_result_clzo` | 1 | 0 byErrCode: u8 | sent | 107333 |
| `[18, 3]` | S→C | `_d_trade_ask_inform_zocl` | 6 | 0 idAsker: {wIndex: u16, dwSerial: u32} | sent | 107354 |
| `[18, 4]` | C→S | `_d_trade_answer_request_clzo` | 6 | 0 idAsker: {wIndex: u16, dwSerial: u32} | handled | 203163 |
| `[18, 5]` | S→C | `_d_trade_answer_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107375 |
| `[18, 6]` | S→C | `_d_trade_start_inform_zocl` | 30 | 0 idAsker: {wIndex: u16, dwSerial: u32}<br>6 byAskerEmptyNum: u8<br>7 idAnswer: {wIndex: u16, dwSerial: u32}<br>13 byAnswerEmptyNum: u8<br>14 dwKey: u32[4] | sent | 107406 |
| `[18, 7]` | C→S | `_d_trade_cancle_request_clzo` | 0 | - | handled | 203166 |
| `[18, 8]` | S→C | `_d_trade_cancle_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107427 |
| `[18, 9]` | S→C | `_d_trade_cancle_inform_zocl` | 1 | - | sent | 107447 |
| `[18, 10]` | C→S | `_d_trade_lock_request_clzo` | 0 | - | handled | 203169 |
| `[18, 11]` | S→C | `_d_trade_lock_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107468 |
| `[18, 12]` | S→C | `_d_trade_lock_inform_zocl` | 1 | - | sent | 107488 |
| `[18, 13]` | C→S | `_d_trade_add_request_clzo` | 7 | 0 byStorageCode: u8<br>1 dwSerial: u32<br>5 bySlotIndex: u8<br>6 byAmount: u8 | handled | 203172 |
| `[18, 14]` | S→C | `_d_trade_add_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107509 |
| `[18, 15]` | S→C | `_d_trade_add_inform_zocl` | 23 | 0 bySlotIndex: u8<br>1 byTableCode: u8<br>2 wItemIndex: u16<br>4 dwDurPoint: u64<br>12 dwUdtInfo: u32<br>16 byAmount: u8<br>17 byEmptyInvenNum: u8<br>18 byCsMethod: u8<br>19 dwT: u32 | sent | 107542 |
| `[18, 16]` | C→S | `_d_trade_del_request_clzo` | 1 | 0 bySlotIndex: u8 | handled | 203175 |
| `[18, 17]` | S→C | `_d_trade_del_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107563 |
| `[18, 18]` | S→C | `_d_trade_del_inform_zocl` | 2 | 0 bySlotIndex: u8<br>1 byEmptyInvenNum: u8 | sent | 107585 |
| `[18, 19]` | C→S | `_d_trade_bet_request_clzo` | 5 | 0 byMoneyUnit: u8<br>1 dwBetAmount: u32 | handled | 203178 |
| `[18, 20]` | S→C | `_d_trade_bet_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107606 |
| `[18, 21]` | S→C | `_d_trade_bet_inform_zocl` | 5 | 0 byMoneyUnit: u8<br>1 dwBetAmount: u32 | sent | 107628 |
| `[18, 22]` | C→S | `_d_trade_ok_request_clzo` | 16 | 0 dwKey: u32[4] | handled | 203181 |
| `[18, 23]` | S→C | `_d_trade_ok_result_zocl` | 1 | 0 byErrCode: u8 | sent | 107649 |
| `[18, 24]` | S→C | `_d_trade_ok_inform_zocl` | 1 | - | sent | 107669 |
| `[18, 25]` | S→C | `_d_trade_accomplish_inform_zocl` | 11 | 0 dwDalant: u32<br>4 dwGold: u32<br>8 wStartSerial: u16<br>10 bSucc: u8 | sent | 107693 |
| `[18, 26]` | S→C | `_d_trade_close_inform_zocl` | 1 | 0 byCloseCode: u8 | sent | 107714 |
| `[18, 27]` | S→C | `_d_trade_unit_info_inform_zocl` | 56 | 0 byTradeSlotIndex: u8<br>1 byFrame: u8<br>2 dwGauge: u32<br>6 byPart: u8[6]<br>12 dwBullet: u32[2]<br>20 dwSpare: u32[8]<br>52 nDebtFee: i32 | not sent | 107744 |
| `[18, 28]` | S→C | `_d_trade_unit_add_inform_zocl` | 58 | 0 wUnitKeySerial: u16<br>2 bySlotIndex: u8<br>3 byFrame: u8<br>4 dwGauge: u32<br>8 byPart: u8[6]<br>14 dwBullet: u32[2]<br>22 dwSpare: u32[8]<br>54 nPullingFee: i32 | not sent | 107775 |

## 20: Billing and count

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[20, 1]` | C→S | `_object_server_pos_request_clzo` | 8 | 0 byObjKind: u8<br>1 byObjID: u8<br>2 wObjIndex: u16<br>4 dwObjSerial: u32 | handled | 203191 |
| `[20, 2]` | S→C | `_object_server_pos_result_zocl` | 21 | 0 byErrCode: u8<br>1 byObjKind: u8<br>2 byObjID: u8<br>3 wObjIndex: u16<br>5 dwObjSerial: u32<br>9 fServerPos: f32[3] | sent | 196175 |
| `[20, 3]` | S→C | `_adjust_amount_inform_zocl` | 7 | 0 byStorageCode: u8<br>1 wSerial: u16<br>3 dwNewDur: u32 | sent | 105061 |

## 22: Animus

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[22, 1]` | C→S | `_animus_recall_request_clzo` | 8 | 0 dwAnimusItemSerial: u32<br>4 wAnimusClientHP: u16<br>6 wAnimusClientFP: u16 | handled | 203200 |
| `[22, 2]` | S→C | `_animus_recall_result_zocl` | 19 | 0 byResultCode: u8<br>1 dwAnimusSerial: u32<br>5 wAnimusHP: u16<br>7 wAnimusFP: u16<br>9 dwAnimusExp: u64<br>17 wLeftFP: u16 | sent | 104656 |
| `[22, 3]` | C→S | `_animus_return_request_clzo` | 0 | - | handled | 203203 |
| `[22, 4]` | S→C | `_animus_return_result_zocl` | 4 | 0 byResultCode: u8<br>1 wAnimusItemSerial: u16<br>3 byReturnType: u8 | sent | 104683 |
| `[22, 5]` | C→S | `_animus_command_request_clzo` | 1 | 0 byCommandCode: u8 | handled | 203206 |
| `[22, 6]` | S→C | `_animus_command_inform_zocl` | 1 | 0 byStateCode: u8 | sent | 104809 |
| `[22, 7]` | C→S | `_animus_target_request_clzo` | 7 | 0 byObjectID: u8<br>1 wObjectIndex: u16<br>3 dwObjectSerial: u32 | handled | 203209 |
| `[22, 8]` | S→C | `_animus_target_result_zocl` | 1 | 0 byResultCode: u8 | sent | 104704 |
| `[22, 9]` | S→C | `_animus_hp_inform_zocl` | 4 | 0 wAnimusItemSerial: u16<br>2 wLeftHP: u16 | sent | 94298 |
| `[22, 10]` | S→C | `_animus_fp_inform_zocl` | 4 | 0 wAnimusItemSerial: u16<br>2 wLeftFP: u16 | sent | 94303 |
| `[22, 11]` | S→C | `_animus_exp_inform_zocl` | 10 | 0 wAnimusItemSerial: u16<br>2 dwExp: u64 | sent | 92798 |
| `[22, 12]` | S→C | `_animus_lvup_inform_zocl` | 7 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 byLv: u8 | sent, nearby | 135248 |
| `[22, 13]` | S→C | `_animus_recall_wait_time_free_inform_zocl` | 1 | 0 bFree: u8 | sent | 92759 |
| `[22, 14]` | S→C | `_animus_act_heal_inform_zocl` | 10 | 0 dwAnimusSerial: u32<br>4 dwDstSerial: u32<br>8 wAddHP: u16 | sent, nearby | 135271 |

## 23: MAU

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[23, 1]` | C→S | `_unit_frame_buy_request_clzo` | 5 | 0 byFrameCode: u8<br>1 bUseNPCLinkIntem: i32 | handled | 203221 |
| `[23, 2]` | S→C | `_unit_frame_buy_result_zocl` | 62 | 0 byRetCode: u8<br>1 byFrameCode: u8<br>2 byAddUnitSlot: u8<br>3 byKeyIndex: u8<br>4 wKeySerial: u16<br>6 dwLeftMoney: u32[7]<br>34 dwConsumMoney: u32[7] | sent | 104252 |
| `[23, 3]` | C→S | `_unit_sell_request_clzo` | 5 | 0 bySlotIndex: u8<br>1 bUseNPCLinkIntem: i32 | handled | 203224 |
| `[23, 4]` | S→C | `_unit_sell_result_zocl` | 64 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 wKeySerial: u16<br>4 dwNonPayDalant: u32<br>8 nAddMoney: i32[7]<br>36 dwLeftMoney: u32[7] | sent | 104288 |
| `[23, 5]` | C→S | `_unit_part_tuning_request_clzo` | 18 | 0 bySlotIndex: u8<br>1 byTuningNum: u8<br>2 bUseNPCLinkIntem: i32<br>6 TuningList: {byPartCode: u8, byPartIndex: u8}[6] | handled | 203227 |
| `[23, 6]` | S→C | `_unit_part_tuning_result_zocl` | 72 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 byPart: u8[6]<br>8 dwBullet: u32[2]<br>16 nCost: i32[7]<br>44 dwLeftMoney: u32[7] | sent | 104320 |
| `[23, 7]` | C→S | `_unit_frame_repair_request_clzo` | 9 | 0 bySlotIndex: u8<br>1 bUseNPCLinkIntem: i32<br>5 bUnitRepairOut: i32 | handled | 203230 |
| `[23, 8]` | S→C | `_unit_frame_repair_result_zocl` | 14 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 dwNewGauge: u32<br>6 dwConsumDalant: u32<br>10 dwLeftDalant: u32 | sent | 104350 |
| `[23, 9]` | C→S | `_unit_bullet_fill_request_clzo` | 9 | 0 bySlotIndex: u8<br>1 bUseNPCLinkIntem: i32<br>5 wBulletIndex: u16[2] | handled | 203233 |
| `[23, 10]` | S→C | `_unit_bullet_fill_result_zocl` | 62 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 wBulletIndex: u16[2]<br>6 dwComsumMoney: u32[7]<br>34 dwLeftMoney: u32[7] | sent | 104382 |
| `[23, 11]` | C→S | `_unit_pack_fill_request_clzo` | 30 | 0 bySlotIndex: u8<br>1 byFillNum: u8<br>2 bUseNPCLinkIntem: i32<br>6 List: {bySpareIndex: u8, wBulletIndex: u16}[8] | handled | 203236 |
| `[23, 12]` | S→C | `_unit_pack_fill_result_zocl` | 83 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 dwComsumMoney: u32[7]<br>30 dwLeftMoney: u32[7]<br>58 byFillNum: u8<br>59 List: {bySpareIndex: u8, wBulletIndex: u16}[8] | sent | 104417 |
| `[23, 13]` | C→S | `_unit_delivery_request_clzo` | 15 | 0 bySlotIndex: u8<br>1 dwStoreIndex: u32<br>5 zUnitNewPos: i16[3]<br>11 bUseNPCLinkIntem: i32 | handled | 203239 |
| `[23, 14]` | S→C | `_unit_delivery_result_zocl` | 15 | 0 byRetCode: u8<br>1 bySlotIndex: u8<br>2 byTransDistCode: u8<br>3 dwParkingUnitSerial: u32<br>7 dwPayDalant: u32<br>11 dwLeftDalant: u32 | sent | 104447 |
| `[23, 15]` | C→S | `_unit_return_request_clzo` | 0 | - | handled | 203242 |
| `[23, 16]` | S→C | `_unit_return_result_zocl` | 9 | 0 byRetCode: u8<br>1 dwPayDalant: u32<br>5 dwNewDalant: u32 | sent | 104470 |
| `[23, 17]` | C→S | `_unit_take_request_clzo` | 0 | - | handled | 203245 |
| `[23, 18]` | S→C | `_unit_take_result_zocl` | 1 | 0 byRetCode: u8 | sent | 104491 |
| `[23, 19]` | C→S | `_unit_leave_request_clzo` | 6 | 0 zPlayerNewPos: i16[3] | handled | 203248 |
| `[23, 20]` | S→C | `_unit_leave_result_zocl` | 1 | 0 byRetCode: u8 | sent | 104512 |
| `[23, 21]` | S→C | `_unit_alter_fee_inform_zocl` | 5 | 0 bySlotIndex: u8<br>1 dwPullingFee: u32 | sent | 104537 |
| `[23, 22]` | S→C | `_parkingunit_change_owner_zocl` | 15 | 0 wObjIndex: u16<br>2 dwObjSerial: u32<br>6 dwOldOwnerSerial: u32<br>10 dwNewOwnerSerial: u32<br>14 byNewOwnerUnitSlotIndex: u8 | not sent | 158879 |
| `[23, 23]` | C→S | `_unit_bullet_replace_request_clzo` | 3 | 0 bySlotIndex: u8<br>1 byPackIndex: u8<br>2 byBulletPart: u8 | handled | 203251 |
| `[23, 24]` | S→C | `_unit_bullet_replace_result_zocl` | 1 | 0 byRetCode: u8 | sent | 104558 |
| `[23, 25]` | S→C | `_unit_booster_charge_inform_zocl` | 3 | 0 bySlotIndex: u8<br>1 wBoosterGauge: u16 | sent | 102283 |
| `[23, 26]` | S→C | `_unit_destroy_inform_zocl` | 1 | 0 bySlotIndex: u8 | sent | 104579 |
| `[23, 27]` | S→C | `_unit_force_return_inform_zocl` | 5 | 0 bySlotIndex: u8<br>1 dwDebt: u32 | sent | 104601 |

## 24: Quest

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[24, 1]` | S→C | `_insert_new_quest_inform_zocl` | 14 | 0 byQuestDBSlot: u8<br>1 NewQuestData: {byQuestType: u8, wIndex: u16, wNum: u16[3], dwPassSec: u32} | sent | 107821 |
| `[24, 2]` | S→C | `_select_waited_quest_command_zocl` | 6 | 0 byEventType: u8<br>1 dwEventIndex: u32<br>5 byEventNodeIndex: u8 | sent | 107874 |
| `[24, 3]` | C→S | `_select_waited_quest_report_clzo` | 1 | 0 bySelectQuestIndex: u8 | handled | 203264 |
| `[24, 4]` | S→C | `_insert_quest_failure_zocl` | 6 | 0 byEventType: u8<br>1 dwEventIndex: u32<br>5 byEventNodeIndex: u8 | sent | 107901 |
| `[24, 5]` | S→C | `_quest_complete_inform_zocl` | 1 | 0 byQuestDBSlot: u8 | sent | 107922 |
| `[24, 6]` | S→C | `_quest_process_inform_zocl` | 4 | 0 byQuestDBSlot: u8<br>1 byActIndex: u8<br>2 wCount: u16 | sent | 107949 |
| `[24, 7]` | S→C | `_quest_fail_inform_zocl` | 2 | 0 byFailCode: u8<br>1 byQuestDBSlot: u8 | sent | 107971 |
| `[24, 8]` | S→C | `_quest_select_reward_inform_zocl` | 1 | 0 byQuestDBSlot: u8 | sent | 108013 |
| `[24, 9]` | C→S | `_quest_select_reward_repart_clzo` | 3 | 0 byQuestDBSlot: u8<br>1 bySelectItemSlotIndex: u8<br>2 byLinkQuestIndex: u8 | handled | 203267 |
| `[24, 10]` | C→S | `_npc_dialog_request_clzo` | 4 | 0 dwStoreIndex: u32 | handled | 203270 |
| `[24, 11]` | C→S | `_npc_watching_request_clzo` | 4 | 0 dwStoreIndex: u32 | handled | 203273 |
| `[24, 14]` | C→S | `_brief_pass_report_clzo` | 1 | 0 bySlotIndex: u8 | handled | 203276 |
| `[24, 15]` | S→C | `_insert_quest_item_inform_zocl` | 11 | 0 byTableCode: u8<br>1 wItemIndex: u16<br>3 dwDurPoint: u32<br>7 dwLv: u32 | not sent | 106986 |
| `[24, 17]` | C→S | `_npc_quest_request_clzo` | 8 | 0 dwStoreIndex: u32<br>4 dwNPCQuestIndex: u32 | handled | 203279 |
| `[24, 18]` | S→C | `_npc_quest_result_zocl` | 1 | 0 bSuccess: u8 | sent | 106569 |
| `[24, 19]` | S→C | `_npc_quest_history_inform_zocl` | 9 | 0 byIndex: u8<br>1 szQuestCode: char[8] | sent | 106593 |
| `[24, 20]` | C→S | `_npc_quest_list_request_clzo` | 4 | 0 dwStoreIndex: u32 | handled | 203282 |
| `[24, 21]` | S→C | `_npc_quest_list_result_zocl` | 121 | 0 byQuestNum: u8<br>1 QuestIndexList: u32[30] | sent | 106618 |
| `[24, 44]` | S→C | `_quest_no_complete_from_npc_zocl` | 1 | 0 byQuestDBSlot: u8 | not sent | 271247 |
| `[24, 46]` | S→C | `_quest_return_item_after_quest_zocl` | 4 | 0 byQuestDBSlot: u8<br>1 wSerial: u16<br>3 byNum: u8 | not sent | 271226 |
| `[24, 47]` | S→C | `_quest_no_have_return_item_zocl` | 1 | 0 byQuestDBSlot: u8 | not sent | 271268 |
| `[24, 48]` | S→C | `_quest_no_have_give_item_zocl` | 1 | 0 byQuestDBSlot: u8 | not sent | 271289 |
| `[24, 49]` | C→S | `_quest_give_up_request_clzo` | 1 | 0 byQuestDBSlot: u8 | handled | 203285 |
| `[24, 50]` | S→C | `_quest_give_up_result_zocl` | 1 | 0 byQuestDBSlot: u8 | sent | 107992 |
| `[24, 111]` | S→C | `_insert_next_quest_inform_zocl` | 14 | 0 byQuestDBSlot: u8<br>1 NewQuestData: {byQuestType: u8, wIndex: u16, wNum: u16[3], dwPassSec: u32} | sent | 107847 |

## 25: Chip war

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[25, 1]` | S→C | `_stone_enter_inform_zocl` | 9 | 0 bNow: u8<br>1 wTotalSecTime: u16<br>3 zHurrySecTime: i16<br>5 zExitSecTime: i16<br>7 wElapseTime: u16 | sent | 266984 |
| `[25, 2]` | S→C | `_stone_exit_inform_zocl` | 1 | 0 byMasterRace: u8 | sent | 266582 |
| `[25, 3]` | S→C | `_keeper_enter_inform_zocl` | 10 | 0 bNow: u8<br>1 wTotalSecTime: u16<br>3 zHurrySecTime: i16<br>5 zExitSecTime: i16<br>7 byMasterRace: u8<br>8 bChaos: u8<br>9 byAttackAbleType: u8 | sent | 266869 |
| `[25, 10]` | S→C | `_recv_hsk_quest_inform_zocl` | 8 | 0 byHSKQuestCode: u8<br>1 nPvpPoint: i32<br>5 wKillPoint: u16<br>7 byHolyMentalCount: u8 | sent | 108053 |
| `[25, 11]` | S→C | `_create_holy_master_zocl` | 28 | 0 byHolyStoneRaceCode: u8<br>1 byPlayerRaceCode: u8<br>2 byNameLen: u8<br>3 wszName: char[17]<br>20 nControlSec: i32<br>24 dwObjSerial: u32 | sent | 266782 |
| `[25, 12]` | S→C | `_add_holyquest_actcum_inform_zocl` | 7 | 0 nPvpPoint: i32<br>4 wKillPoint: u16<br>6 byHolyMentalCount: u8 | sent | 106526 |
| `[25, 13]` | S→C | `_holyquest_succ_inform_zocl` | 2 | 0 byQuestCode: u8<br>1 bSucc: u8 | sent | 106548 |
| `[25, 14]` | S→C | `_holystone_alter_oper_circle_inform_zocl` | 7 | 0 dwSerial: u32<br>4 bOper: u8<br>5 wCurHPRate: u16 | sent, nearby | 140556 |
| `[25, 15]` | S→C | `_holy_keeper_change_chaos_inform` | 5 | 0 dwKeeperSerial: u32<br>4 byMasterRace: u8 | sent | 267081 |
| `[25, 16]` | S→C | `_notice_next_quest_inform_zocl` | 3 | 0 wLeftSec: u16<br>2 byStoneMapMoveInfo: u8 | sent | 267197 |
| `[25, 17]` | S→C | `_notice_is_arrive_master` | 23 | 0 byArrive: u8<br>1 byRaceCode: u8<br>2 wszCharName: char[17]<br>19 dwObjSerial: u32 | sent | 266511 |
| `[25, 18]` | S→C | `_notice_start_quest_inform_zocl` | 1 | 0 sDum: char | sent | 267053 |
| `[25, 19]` | S→C | `_notice_end_quest_inform_zocl` | 2 | 0 byWinRace: u8<br>1 byLoseRace: u8 | sent | 266611 |
| `[25, 22]` | S→C | `_holy_keeper_attackable_inform_zocl` | 6 | 0 dwKeeperSerial: u32<br>4 byMasterRace: u8<br>5 bAttackAbleState: u8 | sent | 267109 |
| `[25, 24]` | C→S | `MoveToOwnStoneMapRequest` | 0 | - | handled | 203295 |
| `[25, 25]` | S→C | `_move_to_own_stonemap_result_zocl` | 8 | 0 byRetCode: u8<br>1 byMapIndex: u8<br>2 sNewPos: i16[3] | sent | 109746 |
| `[25, 26]` | S→C | `_move_to_own_stonemap_inform_zocl` | 1 | 0 byStoneMapMoveInfo: u8 | sent | 109769 |
| `[25, 27]` | S→C | `_notify_holy_keeper_attack_time_be_keep_keeper_zocl` | 1 | 0 bKeepKeeper: u8 | sent | 265677 |
| `[25, 28]` | S→C | `_notify_race_battle_penelty_zocl` | 5 | 0 byLoseType: u8<br>1 nAlterPoint: i32 | sent | 110576 |
| `[25, 44]` | S→C | `_kepper_wait_inform_zocl` | 2 | 0 byWaitType: u8<br>1 byMasterRace: u8 | sent | 266907 |
| `[25, 45]` | S→C | `_stone_wait_inform_zocl` | 1 | 0 sDum: char | sent | 266939 |

## 26: Race vote

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[26, 1]` | C→S | `_propose_vote_request_clzo` | 1283 | 0 byLimGrade: u8<br>1 wContentSize: u16<br>3 wszContent: char[1280] | handled | 203303 |
| `[26, 2]` | S→C | `_propose_vote_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108253 |
| `[26, 3]` | S→C | `_starting_vote_inform_zocl` | up to 1289 | 0 nVoteSerial: i32<br>4 byLimGrade: u8<br>5 wLeftSec: u16<br>7 wContentSize: u16<br>9 wszContent: char[1280] | sent | 291936 |
| `[26, 4]` | S→C | `_progress_vote_inform_zocl` | 11 | 0 nVoteSerial: i32<br>4 wPoint: u16[3]<br>10 bHurry: u8 | sent | 292246 |
| `[26, 5]` | C→S | `_cast_vote_request_clzo` | 5 | 0 nVoteSerial: i32<br>4 byCode: u8 | handled | 203307 |
| `[26, 6]` | S→C | `_cast_vote_result_zocl` | 11 | 0 byRetCode: u8<br>1 nVoteSerial: i32<br>5 wPoint: u16[3] | sent | 108285 |
| `[26, 7]` | S→C | `_complete_vote_inform_zocl` | 10 | 0 nVoteSerial: i32<br>4 wPoint: u16[3] | sent | 292170 |
| `[26, 33]` | S→C | `_started_vote_inform_zocl` | up to 1297 | 0 nVoteSerial: i32<br>4 byLimGrade: u8<br>5 wLeftSec: u16<br>7 bActed: u8<br>8 wPoint: u16[3]<br>14 bHurry: u8<br>15 wContentSize: u16<br>17 wszContent: char[1280] | sent | 292279 |

## 27: Guild

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[27, 1]` | C→S | `_guild_establish_request_clzo` | 17 | 0 wszGuildName: char[17] | handled | 203319 |
| `[27, 2]` | S→C | `_guild_establish_fail_zocl` | 1 | 0 byRetCode: u8 | sent | 108675 |
| `[27, 3]` | S→C | `_guild_member_download_zocl` | up to 10051 | 0 byDownType: u8<br>1 dwGuildSerial: u32<br>5 byGuildGrade: u8<br>6 dwEmblemBack: u32<br>10 dwEmblemMark: u32<br>14 dDalant: f64<br>22 dGold: f64<br>30 byGuildRoomType: u8<br>31 GuildRoomRestTime: i32<br>35 byCurTax: u8<br>36 dwTotWin: u32<br>40 dwTotDraw: u32<br>44 dwTotLose: u32<br>48 bPossibleElectMaster: u8<br>49 wDataSize: u16<br>51 sData: char[10000] | sent | 251876 |
| `[27, 4]` | S→C | `_guild_applier_download_zocl` | up to 10002 | 0 wDataSize: u16<br>2 sData: char[10000] | sent | 251887 |
| `[27, 5]` | C→S | `_guild_download_request_clzo` | 1 | 0 sDum: char | handled | 203322 |
| `[27, 6]` | C→S | `_guild_join_apply_request_clzo` | 17 | 0 wszGuildName: char[17] | handled | 203325 |
| `[27, 7]` | S→C | `_guild_join_apply_result_zocl` | 26 | 0 byRetCode: u8<br>1 dwRemainingTime: u32<br>5 dwGuildSerial: u32<br>9 wszGuildName: char[17] | sent | 108718 |
| `[27, 8]` | S→C | `_guild_add_join_applier_inform_zocl` | 30 | 0 dwApplierSerial: u32<br>4 wszName: char[17]<br>21 byLv: u8<br>22 dwPvpPoint: u32<br>26 dwApplyTime: u32 | sent | 252354 |
| `[27, 9]` | S→C | `_guild_del_join_applier_inform_zocl` | 5 | 0 dwApplierSerial: u32<br>4 byDelCode: u8 | sent | 252390 |
| `[27, 10]` | C→S | `_guild_join_apply_cancel_request_clzo` | 1 | 0 sDum: char | handled | 203328 |
| `[27, 11]` | S→C | `_guild_join_apply_cancel_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108739 |
| `[27, 12]` | S→C | `_guild_join_apply_reject_inform_zocl` | 1 | 0 sDum: char | sent | 108869 |
| `[27, 13]` | C→S | `_guild_join_accept_request_clzo` | 5 | 0 bAccept: u8<br>1 dwApplierSerial: u32 | handled | 203331 |
| `[27, 14]` | S→C | `_guild_join_accept_fail_zocl` | 5 | 0 byRetCode: u8<br>1 dwApplierSerial: u32 | sent | 108849 |
| `[27, 15]` | S→C | `_guild_join_accept_inform_zocl` | 32 | 0 dwAccepterSerial: u32<br>4 dwApplierSerial: u32<br>8 wszName: char[17]<br>25 byClassInGuild: u8<br>26 byLv: u8<br>27 dwPvpPoint: u32<br>31 byGuildRank: u8 | sent | 252432 |
| `[27, 16]` | C→S | `_guild_self_leave_request_clzo` | 1 | 0 sDum: char | handled | 203334 |
| `[27, 17]` | S→C | `_guild_self_leave_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108760 |
| `[27, 18]` | S→C | `_guild_leave_inform_zocl` | 6 | 0 bSelf: u8<br>1 bPunised: u8<br>2 dwMemberSerial: u32 | sent | 252033 |
| `[27, 19]` | C→S | `_guild_offer_suggest_request_clzo` | 83 | 0 byMatterType: u8<br>1 dwMatterDst: u32<br>5 dwMatterObj1: u32<br>9 dwMatterObj2: u32<br>13 dwMatterObj3: u32<br>17 byCommentLen: u8<br>18 wszComment: char[65] | handled | 203337 |
| `[27, 20]` | S→C | `_guild_offer_suggest_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108781 |
| `[27, 21]` | C→S | `_guild_cancel_suggest_request_clzo` | 4 | 0 dwMatterVoteSynKey: u32 | handled | 203340 |
| `[27, 22]` | S→C | `_guild_cancel_suggest_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108802 |
| `[27, 23]` | S→C | `_guild_cancel_suggest_inform_zocl` | 4 | 0 dwMatterVoteSynKey: u32 | sent | 252253 |
| `[27, 24]` | S→C | `_guild_vote_process_inform_zocl` | up to 116 | 0 bStart: u8<br>1 byMatterType: u8<br>2 dwMatterDst: u32<br>6 dwMatterObj1: u32<br>10 dwMatterObj2: u32<br>14 dwMatterObj3: u32<br>18 dwMatterVoteSynKey: u32<br>22 dwSuggesterSerial: u32<br>26 byLoginSeniorNum: u8<br>27 byTotalSeniorNum: u8<br>28 bActed: u8<br>29 byApprPoint: u8<br>30 byOppoPoint: u8<br>31 wszDestGuildName: char[17]<br>48 byDestGuildGrade: u8<br>49 byDestGuildRace: u8<br>50 byCommentLen: u8<br>51 wszComment: char[65] | sent | 252107 |
| `[27, 25]` | C→S | `_guild_vote_request_clzo` | 5 | 0 dwMatterVoteSynKey: u32<br>4 byVoteCode: u8 | handled | 203343 |
| `[27, 26]` | S→C | `_guild_vote_result_zocl` | 5 | 0 dwMatterVoteSynKey: u32<br>4 byRetCode: u8 | sent | 108824 |
| `[27, 27]` | S→C | `_guild_vote_state_zocl` | 8 | 0 dwMatterVoteSynKey: u32<br>4 byApprPoint: u8<br>5 byOppoPoint: u8<br>6 byLoginSeniorNum: u8<br>7 byTotalSeniorNum: u8 | sent | 252222 |
| `[27, 28]` | S→C | `_guild_vote_stop_zocl` | 4 | 0 dwMatterVoteSynKey: u32 | sent | 252284 |
| `[27, 29]` | S→C | `_guild_vote_complete_zocl` | 7 | 0 dwMatterVoteSynKey: u32<br>4 byApprPoint: u8<br>5 byOppoPoint: u8<br>6 bPassed: u8 | sent | 252318 |
| `[27, 31]` | S→C | `_guild_alter_member_state_inform_zocl` | up to 451 | 0 byAlterMemberNum: u8<br>1 MemberList: {dwMemberSerial: u32, byLv: u8, dwPvpPoint: u32}[50] | sent | 252714 |
| `[27, 32]` | S→C | `_guild_alter_member_grade_inform_zocl` | up to 301 | 0 byAlterMemberNum: u8<br>1 MemberList: {dwMemberSerial: u32, byRank: u8, byGrade: u8}[50] | sent | 250899 |
| `[27, 33]` | C→S | `_guild_query_info_request_clzo` | 4 | 0 dwGuildSerial: u32 | handled | 203346 |
| `[27, 34]` | S→C | `_guild_query_info_result_zocl` | 43 | 0 dwGuildSerial: u32<br>4 wszGuildName: char[17]<br>21 byGrade: u8<br>22 dwEmblemBack: u32<br>26 dwEmblemMark: u32<br>30 dwTotWin: u32<br>34 dwTotDraw: u32<br>38 dwTotLose: u32<br>42 byCurTax: u8 | sent | 252003 |
| `[27, 35]` | C→S | `_guild_push_money_request_clzo` | 8 | 0 dwPushGold: u32<br>4 dwPushDalant: u32 | handled | 203349 |
| `[27, 36]` | S→C | `_guild_push_money_result_zocl` | 9 | 0 byRetCode: u8<br>1 dwLeftDalant: u32<br>5 dwLeftGold: u32 | sent | 108892 |
| `[27, 37]` | S→C | `_guild_io_money_inform_zocl` | 42 | 0 dwIOerSerial: u32<br>4 byKind: u8<br>5 bInPut: u8<br>6 dIODalant: f64<br>14 dIOGold: f64<br>22 dTotalDalant: f64<br>30 dTotalGold: f64<br>38 byDate: u8[4] | sent | 252479 |
| `[27, 38]` | S→C | `_guild_pop_money_fail_zocl` | 4 | 0 dwIOerSerial: u32 | not sent | 252513 |
| `[27, 39]` | S→C | `_guild_join_other_inform_zocl` | 10 | 0 dwAvatorSerial: u32<br>4 dwGuildSerial: u32<br>8 wVisualVersion: u16 | sent, nearby | 108918 |
| `[27, 40]` | S→C | `_guild_info_update_inform_zocl` | 25 | 0 dwGuildSerial: u32<br>4 byGrade: u8<br>5 dwEmblemBack: u32<br>9 dwEmblemMark: u32<br>13 dwTotWin: u32<br>17 dwTotDraw: u32<br>21 dwTotLose: u32 | sent | 250735 |
| `[27, 41]` | S→C | `_guild_money_io_download_zocl` | up to 10002 | 0 wDataSize: u16<br>2 sData: char[10000] | sent | 251899 |
| `[27, 42]` | S→C | `_guild_disjoint_inform_zocl` | 4 | 0 dwGuildSerial: u32 | sent | 252552 |
| `[27, 43]` | S→C | `_guild_member_buddy_download_zocl` | up to 902 | 0 wDataSize: u16<br>2 sData: char[900] | sent | 251909 |
| `[27, 44]` | S→C | `_guild_member_login_inform_zocl` | 7 | 0 dwSerial: u32<br>4 wMapCode: u16<br>6 byRegionIndex: u8 | sent | 252591 |
| `[27, 45]` | S→C | `_guild_member_logoff_inform_zocl` | 4 | 0 dwSerial: u32 | sent | 252625 |
| `[27, 46]` | S→C | `_guild_member_pos_inform_zocl` | 7 | 0 dwSerial: u32<br>4 wMapCode: u16<br>6 byRegionIndex: u8 | sent | 252665 |
| `[27, 47]` | C→S | `_possible_battle_guild_list_request_clzo` | 5 | 0 byPage: u8<br>1 dwCurVer: u32 | handled | 203352 |
| `[27, 48]` | S→C | `_possible_battle_guild_list_error_result_zocl` | 1 | 0 byRet: u8 | sent | 426076 |
| `[27, 49]` | S→C | `_possible_battle_guild_list_result_zocl` | up to 204 | 0 byPage: u8<br>1 byMaxPage: u8<br>2 dwCurVer: u32<br>6 dwBattleCost: u32<br>10 byMapCnt: u8<br>11 byMapInx: u8[100]<br>111 byCount: u8<br>112 DestGuild: {wszName: char[17], byGrade: u8, byRace: u8, dwGuildSerial: u32}[4] | sent | 426051 |
| `[27, 50]` | C→S | `_guild_battle_rank_list_request_clzo` | 6 | 0 dwCurVer: u32<br>4 byRace: u8<br>5 byPage: u8 | handled | 203358 |
| `[27, 52]` | S→C | `_guild_battle_rank_list_result_zocl` | up to 427 | 0 dwCurVer: u32<br>4 byRace: u8<br>5 byCurPage: u8<br>6 byMaxPage: u8<br>7 byExistSelfGuildInfo: u8<br>8 byCnt: u8<br>9 list: {nRank: i32, byGrade: u8, wszName: char[17], dwWin: u32, dwLose: u32, dwDraw: u32, dwScore: u32}[11] | sent | 426350 |
| `[27, 53]` | S→C | `_guild_battle_suggest_request_result_zocl` | up to 18 | 0 byRet: u8<br>1 wszDestGuildName: char[17] | sent | 253196 |
| `[27, 54]` | S→C | `_guild_battle_apply_build_battle_result_zocl` | 18 | 0 byRet: u8<br>1 wszDestGuildName: char[17] | sent | 253229 |
| `[27, 55]` | S→C | `_ask_join_guild_battle_request_zocl` | 17 | 0 wszDestGuildName: char[17] | sent | 438572 |
| `[27, 56]` | C→S | `GuildBattleJoinGuildBattleRequest` | 0 | - | handled | 203361 |
| `[27, 57]` | S→C | `_join_guild_battle_result_zocl` | 1 | 0 byRet: u8 | sent | 431114 |
| `[27, 58]` | C→S | `_guild_battle_reserved_schedule_request_clzo` | 6 | 0 dwVer: u32<br>4 byDay: u8<br>5 byPage: u8 | handled | 203364 |
| `[27, 59]` | S→C | `_guild_battle_reserved_schedule_same_result_zocl` | 4 | 0 dwCurVer: u32 | sent | 426825 |
| `[27, 60]` | S→C | `_guild_battle_reserved_schedule_no_data_result_zocl` | 3 | 0 byToday: u8<br>1 byTommorow: u8<br>2 byDayId: u8 | sent | 427479 |
| `[27, 61]` | S→C | `_guild_battle_reserved_schedule_result_zocl` | up to 211 | 0 dwVer: u32<br>4 byToDay: u8<br>5 byTomorrow: u8<br>6 byDate: u8<br>7 byPage: u8<br>8 byMaxPage: u8<br>9 bySelfScheduleInx: u8<br>10 byCnt: u8<br>11 List: {wsz1PName: char[17], by1PRace: u8, wsz2PName: char[17], by2PRace: u8, byStartHour: u8, byStartMin: u8, byEndHour: u8, byEndMin: u8}[5] | sent | 426856 |
| `[27, 62]` | C→S | `_guild_battle_current_battle_info_request_clzo` | 1 | 0 byDummy: u8 | handled | 203370 |
| `[27, 63]` | S→C | `_guild_battle_current_battle_info_error_result_zocl` | 1 | 0 byRet: u8 | sent | 428337 |
| `[27, 64]` | S→C | `_guild_battle_current_battle_info_result_zocl` | 53 | 0 wszLeftRedName: char[17]<br>17 wszRightBlueName: char[17]<br>34 dwLeftRedScore: u32<br>38 dwRighBluetScore: u32<br>42 dwLeftRedGoalCnt: u32<br>46 dwRighBluetGoalCnt: u32<br>50 byLeftHour: u8<br>51 byLeftMin: u8<br>52 byLeftSec: u8 | sent | 428342 |
| `[27, 65]` | S→C | `_guild_battle_left_minute_before_start_zocl` | 1 | 0 byLeftMinute: u8 | sent | 438614 |
| `[27, 66]` | S→C | `_guild_battle_notify_start_zocl` | 1 | 0 byDummy: u8 | sent | 438084 |
| `[27, 68]` | S→C | `_guild_battle_start_zocl` | 40 | 0 byColorInx: u8<br>1 dwLeftRedScore: u32<br>5 dwRightBlueScore: u32<br>9 dwLeftRedGoalCnt: u32<br>13 dwRightBlueGoalCnt: u32<br>17 byLeftHour: u8<br>18 byLeftMin: u8<br>19 byLeftSec: u8<br>20 iRedPortalInx: i32<br>24 iBluePortalInx: i32<br>28 iRegenPortalInx: i32[3] | sent | 439944 |
| `[27, 69]` | S→C | `_guild_battle_notify_regen_ball_zocl` | 4 | 0 iPortalInx: i32 | sent | 433162 |
| `[27, 70]` | C→S | `_guild_battle_take_gravity_stone_request_clzo` | 4 | 0 iPortalInx: i32 | handled | 203376 |
| `[27, 71]` | C→S | `_guild_battle_get_gravity_stone_request_clzo` | 6 | 0 wIndex: u16<br>2 dwObjSerial: u32 | handled | 203382 |
| `[27, 72]` | S→C | `_guild_battle_get_gravity_stone_result_zocl` | 40 | 0 byRet: u8<br>1 wszGuildName: char[17]<br>18 wszCharName: char[17]<br>35 iTakePortalInx: i32<br>39 byColor: u8 | sent | 431236 |
| `[27, 72]` | S→C | `_guild_battle_get_gravity_stone_result_zocl` | up to 40 | 0 byRet: u8<br>1 wszGuildName: char[17]<br>18 wszCharName: char[17]<br>35 iTakePortalInx: i32<br>39 byColor: u8 | sent | 438786 |
| `[27, 73]` | C→S | `_guild_battle_goal_request_clzo` | 4 | 0 iPortalInx: i32 | handled | 203388 |
| `[27, 74]` | S→C | `_guild_battle_goal_result_zocl` | 58 | 0 byRet: u8<br>1 wszGuildName: char[17]<br>18 dwObjSerial: u32<br>22 wszCharName: char[17]<br>39 dwLeftRedScore: u32<br>43 dwRightBlueScore: u32<br>47 dwLeftRedGoalCnt: u32<br>51 dwRightBlueGoalCnt: u32<br>55 byLeftHour: u8<br>56 byLeftMin: u8<br>57 byLeftSec: u8 | sent | 431306 |
| `[27, 74]` | S→C | `_guild_battle_goal_result_zocl` | up to 58 | 0 byRet: u8<br>1 wszGuildName: char[17]<br>18 dwObjSerial: u32<br>22 wszCharName: char[17]<br>39 dwLeftRedScore: u32<br>43 dwRightBlueScore: u32<br>47 dwLeftRedGoalCnt: u32<br>51 dwRightBlueGoalCnt: u32<br>55 byLeftHour: u8<br>56 byLeftMin: u8<br>57 byLeftSec: u8 | sent | 441280 |
| `[27, 75]` | S→C | `_guild_battle_pvp_inform_zocl` | 11 | 0 dwLeftRedScore: u32<br>4 dwRightBlueScore: u32<br>8 byLeftHour: u8<br>9 byLeftMin: u8<br>10 byLeftSec: u8 | sent | 441344 |
| `[27, 76]` | S→C | `_guild_battle_fin_draw_result_zocl` | 34 | 0 wsz1PGuildName: char[17]<br>17 wsz2PGuildName: char[17] | sent | 441450 |
| `[27, 77]` | S→C | `_guild_battle_fin_win_result_zocl` | 34 | 0 wszWinGuildName: char[17]<br>17 wszLoseGuildName: char[17] | sent | 441484 |
| `[27, 78]` | S→C | `_guild_battle_fin_win_result_zocl` | 34 | 0 wszWinGuildName: char[17]<br>17 wszLoseGuildName: char[17] | sent | 441490 |
| `[27, 79]` | S→C | `_guild_battle_fin_pvppoint_result_zocl` | 9 | 0 byWin: u8<br>1 dPvpPoint: f64 | sent | 438324 |
| `[27, 80]` | S→C | `_guild_battle_notify_ball_position_zocl` | 9 | 0 zPos: i16[2]<br>4 byColor: u8<br>5 dwOwnerObjSerial: u32 | sent | 440292 |
| `[27, 81]` | S→C | `_guild_battle_notify_destroy_ball_zocl` | 4 | 0 dwOwnerObjSerial: u32 | sent | 443404 |
| `[27, 82]` | S→C | `_guild_battle_notify_committee_member_position_zocl` | 9 | 0 zPos: i16[2]<br>4 byColor: u8<br>5 dwObjSerial: u32 | sent | 438738 |
| `[27, 83]` | S→C | `_guild_battle_notify_position_member_delete_zocl` | 4 | 0 dwObjSerial: u32 | sent | 439048 |
| `[27, 84]` | S→C | `_guild_battle_restart_zocl` | 40 | 0 byColorInx: u8<br>1 dwLeftRedScore: u32<br>5 dwRightBlueScore: u32<br>9 dwLeftRedGoalCnt: u32<br>13 dwRightBlueGoalCnt: u32<br>17 byLeftHour: u8<br>18 byLeftMin: u8<br>19 byLeftSec: u8<br>20 iRedPortalInx: i32<br>24 iBluePortalInx: i32<br>28 iRegenPortalInx: i32[3] | sent | 439842 |
| `[27, 85]` | S→C | `NotifyPassGravityStoneLimitTime` | 1 | - | sent | 440388 |
| `[27, 86]` | S→C | `_guild_battle_notify_gravity_stone_owner_die_zocl` | 5 | 0 byObjID: u8<br>1 dwObjSerial: u32 | sent, nearby | 108940 |
| `[27, 87]` | S→C | `NotifyAllProcessEnd` | 0 | - | sent | 440408 |
| `[27, 88]` | S→C | `_guild_battle_notify_before_start_zocl` | 35 | 0 byLeftMinutes: u8<br>1 wszGuildNameRed: char[17]<br>18 wszGuildNameBlue: char[17] | sent | 440257 |
| `[27, 89]` | S→C | `_guild_battle_notify_battle_result_zocl` | 35 | 0 byResult: u8<br>1 wszGuildNameRed: char[17]<br>18 wszGuildNameBlue: char[17] | sent | 441033 |
| `[27, 90]` | S→C | `_guild_battle_rank_list_result_no_data_zocl` | 5 | 0 byRace: u8<br>1 dwCurVer: u32 | sent | 426359 |
| `[27, 91]` | S→C | `GuildBattleMember` | 0 | - | sent | 438217 |
| `[27, 92]` | S→C | `_guild_battle_propose_notify_zocl` | 17 | 0 wszGuildName: char[17] | sent | 254061 |
| `[27, 93]` | S→C | `_guild_battle_refuse_notify_zocl` | 17 | 0 wszGuildName: char[17] | sent | 254088 |
| `[27, 100]` | S→C | `_guild_atrade_tax_zocl` | 5 | 0 dwGSerial: u32<br>4 byTax: u8 | not sent | 251943 |
| `[27, 102]` | C→S | `_guildroom_rent_request_clzo` | 5 | 0 dwGuildSerial: u32<br>4 byRoomType: u8 | handled | 203391 |
| `[27, 103]` | S→C | `_guildroom_rent_result_zocl` | 3 | 0 byRetCode: u8<br>1 bySubRetCode: u8<br>2 byRoomType: u8 | sent | 109644 |
| `[27, 104]` | C→S | `_guildroom_enter_request_clzo` | 4 | 0 dwGuildSerial: u32 | handled | 203394 |
| `[27, 105]` | S→C | `_guildroom_enter_result_zocl` | 15 | 0 byRetCode: u8<br>1 byRetSubCode: u8<br>2 byMapIndex: u8<br>3 wMapLayerIndex: u16<br>5 sNewPos: i16[3]<br>11 restTime: i32 | sent | 109679 |
| `[27, 106]` | C→S | `_guildroom_out_request_clzo` | 4 | 0 dwGuildSerial: u32 | handled | 203397 |
| `[27, 107]` | S→C | `_guildroom_out_result_zocl` | 10 | 0 byRetCode: u8<br>1 byMapIndex: u8<br>2 wMapLayerIndex: u16<br>4 sNewPos: i16[3] | sent | 109711 |
| `[27, 108]` | C→S | `_guildroom_resttime_request_clzo` | 4 | 0 dwGuildSerial: u32 | handled | 203400 |
| `[27, 110]` | S→C | `_guildroom_rented_inform_zocl` | 1 | 0 byRoomType: u8 | sent | 253259 |
| `[27, 111]` | C→S | `_guild_honor_list_requst_clzo` | 1 | 0 byUI: u8 | handled | 203403 |
| `[27, 112]` | S→C | `_guild_honor_list_result_zocl` | up to 237 | 0 byListNum: u8<br>1 byUI: u8<br>2 GuildList: {dwGuildSerial: u32, dwEmblemBack: u32, dwEmblemMark: u32, wszGuildName: char[17], wszMasterName: char[17], byTaxRate: u8}[5] | sent | 255273 |
| `[27, 113]` | C→S | `_guild_honor_set_request_clzo` | 91 | 0 byListNum: u8<br>1 GuildList: {wszGuildName: char[17], byTaxRate: u8}[5] | handled | 203406 |
| `[27, 114]` | S→C | `_guild_honor_set_result_zocl` | 1 | 0 byRetCode: u8 | sent | 110501 |
| `[27, 115]` | C→S | `_guild_list_request_clzo` | 1 | 0 byPage: u8 | handled | 203409 |
| `[27, 116]` | S→C | `_guild_list_result_zocl` | up to 143 | 0 byPage: u8<br>1 byMaxPage: u8<br>2 byListCnt: u8<br>3 GuildList: {byGrade: u8, wszGuildName: char[17], wszMasterName: char[17]}[4] | sent | 254823 |
| `[27, 117]` | S→C | `_guild_patriarch_honor_set_inform` | 1 | 0 byResult: u8 | sent | 255570 |
| `[27, 118]` | C→S | `GuildNextHonorListRequest` | 0 | - | handled | 203412 |
| `[27, 119]` | S→C | `_guild_honor_list_result_zocl` | up to 237 | 0 byListNum: u8<br>1 byUI: u8<br>2 GuildList: {dwGuildSerial: u32, dwEmblemBack: u32, dwEmblemMark: u32, wszGuildName: char[17], wszMasterName: char[17], byTaxRate: u8}[5] | sent | 255297 |
| `[27, 120]` | S→C | `_guild_master_info_zocl` | 6 | 0 byState: u8<br>1 byGrade: u8<br>2 byEffectValue: u8[4] | sent | 110534 |
| `[27, 121]` | S→C | `_guild_force_leave_boradori` | 1 | 0 sDum: char | not sent | 110554 |
| `[27, 122]` | S→C | `_guild_honorguild_mark_zocl` | 5 | 0 byHonorRank: u8<br>1 dwSerial: u32 | sent, nearby | 110598 |
| `[27, 123]` | C→S | `_guild_manage_request_clzo` | 17 | 0 byManageType: u8<br>1 dwManageDst: u32<br>5 dwManageObj1: u32<br>9 dwManageObj2: u32<br>13 dwManageObj3: u32 | handled | 203415 |
| `[27, 124]` | S→C | `_guild_manage_result_zocl` | 1 | 0 byRetCode: u8 | sent | 109790 |
| `[27, 125]` | S→C | `_guild_manage_committee_inform_zocl` | 18 | 0 bAppoint: u8<br>1 wszName: char[17] | sent | 253841 |
| `[27, 126]` | S→C | `_guild_master_election_possible_zocl` | 1 | 0 bPossible: u8 | sent | 253922 |

## 28: Siege mode

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[28, 1]` | C→S | `_transform_siege_mode_request_clzo` | 2 | 0 wItemSerial: u16 | handled | 203426 |
| `[28, 2]` | S→C | `_transform_siege_mode_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108968 |
| `[28, 3]` | S→C | `_transform_siege_mode_other_inform_zocl` | 9 | 0 dwAvatorSerial: u32<br>4 wWeaponItemIndex: u16<br>6 bySiegeItemIndex: u8<br>7 wVisualVer: u16 | sent, nearby | 108979 |
| `[28, 4]` | C→S | `_release_siege_mode_request_clzo` | 1 | 0 sDum: char | handled | 203430 |
| `[28, 5]` | S→C | `_release_siege_mode_result_zocl` | 1 | 0 byRetCode: u8 | sent | 109004 |
| `[28, 6]` | S→C | `_release_siege_mode_other_inform_zocl` | 6 | 0 dwAvatorSerial: u32<br>4 wVisualVer: u16 | sent, nearby | 109011 |

## 29: Play time

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[29, 1]` | S→C | `_remaintime_inform_zocl` | 23 | 0 iType: i16<br>2 byPaymentType: u8<br>3 lRemainMin: i32<br>7 stEndDate: {wYear: u16, wMonth: u16, wDayOfWeek: u16, wDay: u16, wHour: u16, wMinute: u16, wSecond: u16, wMilliseconds: u16} | not sent | 109040 |
| `[29, 1]` | S→C | `_billing_start_request_zobi` | 33 | 0 szWorldName: char[33] | not sent | 271737 |
| `[29, 2]` | S→C | `_current_billing_type_inform_zocl` | 23 | 0 iType: i16<br>2 byPaymentType: u8<br>3 lRemainMin: i32<br>7 stEndDate: {wYear: u16, wMonth: u16, wDayOfWeek: u16, wDay: u16, wHour: u16, wMinute: u16, wSecond: u16, wMilliseconds: u16} | sent | 127816 |
| `[29, 3]` | S→C | `_change_billing_type_inform_zocl` | 25 | 0 iCurrentType: i16<br>2 iChangeType: i16<br>4 lRemainMin: i32<br>8 stEndDate: {wYear: u16, wMonth: u16, wDayOfWeek: u16, wDay: u16, wHour: u16, wMinute: u16, wSecond: u16, wMilliseconds: u16}<br>24 byReason: u8 | not sent | 109071 |
| `[29, 4]` | C→S | `_billing_info_request_clzo` | 0 | - | handled | 203440 |
| `[29, 4]` | S→C | `_billing_login_request_zobi` | 66 | 0 szID: char[21]<br>21 szIP: char[16]<br>37 szCMS: char[7]<br>44 iType: i16<br>46 lRemainTime: i32<br>50 stEndDate: {wYear: u16, wMonth: u16, wDayOfWeek: u16, wDay: u16, wHour: u16, wMinute: u16, wSecond: u16, wMilliseconds: u16} | not sent | 271713 |
| `[29, 5]` | S→C | `_billing_expire_inform_zocl` | 3 | 0 byKind: u8<br>1 wWaitSec: u16 | not sent | 109093 |
| `[29, 5]` | S→C | `_billing_alive_request_zobi` | 47 | 0 szID: char[21]<br>21 szIP: char[16]<br>37 szCMS: char[7]<br>44 iType: i16<br>46 bIsPcBang: u8 | not sent | 271474 |
| `[29, 6]` | S→C | `_billing_logout_request_zobi` | 46 | 0 szID: char[21]<br>21 szIP: char[16]<br>37 szCMS: char[7]<br>44 iType: i16 | not sent | 271506 |
| `[29, 91]` | S→C | `_zoneserver_alive_check_result_zobi` | 4 | 0 dwSeq: u32 | not sent | 271801 |

## 30: Auction house

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[30, 3]` | C→S | `_a_trade_reg_item_request_clzo` | 16 | 0 byStoreIndex: u8<br>1 wItemSerial: u16<br>3 byAmount: u8<br>4 byItemTableCode: u8<br>5 wItemIndex: u16<br>7 dwPrice: u32<br>11 byTax: u8<br>12 bUseNpcLink: i32 | handled | 203450 |
| `[30, 9]` | C→S | `_a_trade_adjust_price_request_clzo` | 12 | 0 byStoreIndex: u8<br>1 wItemSerial: u16<br>3 dwNewPrice: u32<br>7 dwRegistSerial: u32<br>11 byTaxRate: u8 | handled | 203453 |
| `[30, 9]` | S→C | `_a_trade_sell_inform_zocl` | 14 | 0 wItemSerial: u16<br>2 dwAddDalant: u32<br>6 dwTaxDalant: u32<br>10 dwTotalDalant: u32 | sent | 369182 |
| `[30, 10]` | S→C | `_a_trade_adjust_price_result_zocl` | up to 20 | 0 byRetCode: u8<br>1 byTaxRate: u8<br>2 dwLeftDalant: u32<br>6 dwTax: u32<br>10 wItemSerial: u16<br>12 dwNewPrice: u32<br>16 dwRegistSerial: u32 | sent | 369035 |
| `[30, 11]` | C→S | `_a_trade_clear_item_request_clzo` | 7 | 0 byStoreIndex: u8<br>1 wItemSerial: u16<br>3 dwRegistSerial: u32 | handled | 203456 |
| `[30, 12]` | S→C | `_a_trade_clear_item_result_zocl` | up to 7 | 0 byRetCode: u8<br>1 wItemSerial: u16<br>3 dwRegistSerial: u32 | sent | 369096 |
| `[30, 23]` | C→S | `ATradeTaxRateRequest` | 0 | - | handled | 203459 |
| `[30, 24]` | S→C | `_atrade_taxrate_result_zocl` | 26 | 0 byTaxRate: u8<br>1 dwEmblemBack: u32<br>5 dwEmblemMark: u32<br>9 wszGuildName: char[17] | sent | 309336 |
| `[30, 25]` | S→C | `_unmannedtrader_Regist_item_inform_zocl` | up to 191 | 0 byNum: u8<br>1 List: {bWaitingRegister: u8, wItemSerial: u16, dwRegistSerial: u32, dwPrice: u32, dwLeftSec: u32, dwListIndex: u32}[10] | sent | 370351 |
| `[30, 26]` | S→C | `_unmannedtrader_Sell_Wait_item_inform_zocl` | up to 113 | 0 byNum: u8<br>1 dwTotalSellDalant: u32<br>5 dwTotalTaxDalant: u32<br>9 dwCurInvenDalant: u32<br>13 List: {wItemSerial: u16, dwSellDalant: u32, dwTax: u32}[10] | sent | 369808 |
| `[30, 27]` | S→C | `_unmannedtrader_close_item_inform_zocl` | 11 | 0 byTaxRate: u8<br>1 wItemSerial: u16<br>3 dwRegistSerial: u32<br>7 dwPrice: u32 | sent | 368939 |
| `[30, 28]` | S→C | `_unmannedtrader_regist_item_success_result_zocl` | up to 25 | 0 wItemSerial: u16<br>2 dwPrice: u32<br>6 dwRegedSerial: u32<br>10 dwListIndex: u32<br>14 dwTax: u32<br>18 dwLeftDalant: u32<br>22 wSepaSerial: u16<br>24 bySepaAmount: u8 | sent | 369007 |
| `[30, 29]` | S→C | `_unmannedtrader_regist_item_error_result_zocl` | 7 | 0 byRet: u8<br>1 wItemSerial: u16<br>3 dwRetParam1: u32 | sent | 368971 |
| `[30, 30]` | C→S | `_unmannedtrader_buy_item_request_clzo` | 93 | 0 byDivision: u8<br>1 byClass: u8<br>2 bySubClass: u8<br>3 dwVer: u32<br>7 byStoreIndex: u8<br>8 byNum: u8<br>9 List: {dwRegistSerial: u32, dwPrice: u32}[10]<br>89 bUseNpcLink: i32 | handled | 203462 |
| `[30, 31]` | S→C | `_unmannedtrader_buy_item_result_zocl` | up to 230 | 0 byRetCode: u8<br>1 dwPayDalant: u32<br>5 dwLeftDalant: u32<br>9 byNum: u8<br>10 List: {byRet: u8, dwPrice: u32, dwNewItemSerial: u16, byItemTableCode: u8, wItemIndex: u16, dwDur: u64, dwLv: u32}[10] | sent | 365680 |
| `[30, 32]` | C→S | `_unmannedtrader_search_list_request_clzo` | 14 | 0 byStoreIndex: u8<br>1 byDivision: u8<br>2 byClass: u8<br>3 bySubClass: u8<br>4 bySortType: u8<br>5 dwVer: u32<br>9 byPage: u8<br>10 bUseNpcLink: i32 | handled | 203465 |
| `[30, 33]` | S→C | `_unmannedtrader_search_list_result_zocl` | 499 | 0 byRet: u8<br>1 dwListIndex: u32<br>5 byDivision: u8<br>6 byClass: u8<br>7 bySubClass: u8<br>8 bySortType: u8<br>9 dwVer: u32<br>13 byPage: u8<br>14 dwMaxPage: u32<br>18 byCnt: u8<br>19 List: {dwRegistSerial: u32, byTableCode: u8, wItemIndex: u16, dwD: u64, dwU: u32, dwPrice: u32, dwOwner: u32, wszOwnerName: char[17], dwLeftSec: u32}[10] | sent | 369206 |
| `[30, 34]` | C→S | `_unmannedtrader_re_regist_request_clzo` | 152 | 0 byTaxRate: u8<br>1 byRegedNum: u8<br>2 List: {bRegist: u8, wItemSerial: u16, byAmount: u8, byItemTableCode: u8, wItemIndex: u16, dwPrice: u32, dwRegistSerial: u32}[10] | handled | 203468 |
| `[30, 36]` | S→C | `_unmannedtrader_re_regist_taxrate_update_inform_zocl` | 1 | 0 byTaxRate: u8 | not sent | 371646 |
| `[30, 37]` | S→C | `_unmannedtrader_re_regist_result_zocl` | up to 205 | 0 dwLeftDalant: u32<br>4 byNum: u8<br>5 List: {byRet: u8, bRegist: u8, wItemSerial: u16, dwPrice: u32, dwRegedSerial: u32, dwListIndex: u32, dwTax: u32}[10] | sent | 368152 |
| `[30, 38]` | S→C | `_unmannedtrader_continue_item_inform_zocl` | up to 102 | 0 byTaxRate: u8<br>1 byNum: u8<br>2 List: {wItemSerial: u16, dwRegistSerial: u32, dwPrice: u32}[10] | sent | 370672 |
| `[30, 39]` | S→C | `_unmannedtrader_taxrate_inform_zocl` | 1 | 0 byTaxRate: u8 | sent | 309382 |
| `[30, 40]` | S→C | `_unmannedtrader_waiting_register_item_notify_register_success_zocl` | 6 | 0 dwRegedSerial: u32<br>4 wItemSerial: u16 | not sent | 369994 |

## 31: Buddies

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[31, 1]` | S→C | `_buddy_in_reged_player_inform_zocl` | 6 | 0 dwSerial: u32<br>4 byMapIndex: u8<br>5 byPositionCode: u8 | sent | 109120 |
| `[31, 2]` | S→C | `_buddy_off_reged_player_inform_zocl` | 4 | 0 dwSerial: u32 | sent | 109141 |
| `[31, 3]` | C→S | `_buddy_download_request_clzo` | 1 | 0 sDum: char | handled | 203480 |
| `[31, 4]` | S→C | `_buddy_download_result_zocl` | up to 10002 | 0 wDataSize: u16<br>2 sData: char[10000] | sent | 76468 |
| `[31, 5]` | S→C | `_buddy_pos_inform_zocl` | 6 | 0 dwSerial: u32<br>4 byMapIndex: u8<br>5 byPositionCode: u8 | sent | 109276 |
| `[31, 8]` | C→S | `_buddy_add_request_clzo` | 23 | 0 wDstIndex: u16<br>2 dwDstSerial: u32<br>6 wszDstName: char[17] | handled | 203483 |
| `[31, 10]` | S→C | `_buddy_add_fail_zocl` | 18 | 0 byRetCode: u8<br>1 wszDstName: char[17] | sent | 109190 |
| `[31, 11]` | S→C | `_buddy_add_ask_zocl` | 23 | 0 wAskerIndex: u16<br>2 dwAskerSerial: u32<br>6 wszAskerName: char[17] | sent | 109168 |
| `[31, 12]` | C→S | `_buddy_add_answer_clzo` | 7 | 0 bAccept: u8<br>1 wAskerIndex: u16<br>3 dwAskerSerial: u32 | handled | 203486 |
| `[31, 13]` | S→C | `_buddy_add_result_zocl` | 29 | 0 byRetCode: u8<br>1 bAccept: u8<br>2 dwAskerSerial: u32<br>6 wAdderIndex: u16<br>8 dwAdderSerial: u32<br>12 wszAdderName: char[17] | sent | 109227 |
| `[31, 15]` | C→S | `_buddy_del_request_clzo` | 4 | 0 dwSerial: u32 | handled | 203489 |
| `[31, 16]` | S→C | `_buddy_del_result_clzo` | 5 | 0 byRetCode: u8<br>1 dwSerial: u32 | sent | 109249 |
| `[31, 17]` | S→C | `_buddy_renewal_zocl` | 21 | 0 dwSerial: u32<br>4 wszBuddyName: char[17] | sent | 110996 |

## 33: Transport ship

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[33, 1]` | S→C | `_trans_ship_state_inform_zocl` | 7 | 0 bAnchor: u8<br>1 bHurry: u8<br>2 byDirect: u8<br>3 dwPassSec: u32 | sent | 257657 |
| `[33, 2]` | S→C | `_trans_ship_kick_inform_zocl` | 1 | 0 sDum: char | sent | 257625 |
| `[33, 3]` | S→C | `_trans_ship_ticket_pass_inform_zocl` | 3 | 0 bPass: u8<br>1 wTicketSerial: u16 | sent | 257605 |
| `[33, 4]` | S→C | `_trans_ship_ticket_inform_zocl` | 10 | 0 dwNpcSerial: u32<br>4 TicketList: {byDirectCode: u8, wLeftTicketNum: u16}[2] | sent | 141245 |
| `[33, 5]` | C→S | `_trans_ship_renew_ticket_request_clzo` | 2 | 0 wTicketItemSerial: u16 | handled | 203499 |
| `[33, 6]` | S→C | `_trans_ship_renew_ticket_result_zocl` | 1 | 0 byErrCode: u8 | sent | 105082 |

## 34: Bank

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[34, 1]` | C→S | `_trunk_est_request_clzo` | 31 | 0 wszPassword: char[13]<br>13 byHintIndex: u8<br>14 wszHintAnswer: char[17] | handled | 203508 |
| `[34, 2]` | S→C | `_trunk_est_result_zocl` | 21 | 0 byRetCode: u8<br>1 dwLeftDalant: u32<br>5 szPW: char[16] | sent | 108403 |
| `[34, 3]` | C→S | `_trunk_download_request_clzo` | 13 | 0 wszPassword: char[13] | handled | 203511 |
| `[34, 4]` | S→C | `_trunk_download_result_zocl` | up to 3381 | 0 byRetCode: u8<br>1 dDalant: f64<br>9 dGold: f64<br>17 byListNum: u8<br>18 byPackNum: u8<br>19 byExtListNum: u8<br>20 byExtPackNum: u8<br>21 ExtList: {wSerial: u16, byTableCode: u8, wItemIndex: u16, dwDurPoint: u64, byClientIndex: u8, dwUptInfo: u32, byRace: u8, byCsMethod: u8, dwT: u32}[40]<br>981 List: {wSerial: u16, byTableCode: u8, wItemIndex: u16, dwDurPoint: u64, byClientIndex: u8, dwUptInfo: u32, byRace: u8, byCsMethod: u8, dwT: u32}[100] | sent | 108372 |
| `[34, 5]` | C→S | `_trunk_change_passwd_request_clzo` | 44 | 0 wszPrevPasswd: char[13]<br>13 wszChngPasswd: char[13]<br>26 byHintIndex: u8<br>27 wszHintAnswer: char[17] | handled | 203514 |
| `[34, 6]` | S→C | `_trunk_change_passwd_result_zocl` | 1 | 0 byRetCode: u8 | sent | 108424 |
| `[34, 7]` | C→S | `_trunk_extend_request_clzo` | 1 | 0 byDummy: u8 | handled | 203517 |
| `[34, 8]` | S→C | `_trunk_extend_result_zocl` | 10 | 0 byRetCode: u8<br>1 byPackNum: u8<br>2 dwLeftDalant: u32<br>6 dwConsumDanlant: u32 | sent | 108451 |
| `[34, 9]` | C→S | `_trunk_alter_item_slot_request_clzo` | 6 | 0 dwItemSerial: u32<br>4 byClientSlotIndex: u8<br>5 byStorageIndex: u8 | handled | 203520 |
| `[34, 10]` | C→S | `_trunk_res_division_request_clzo` | 7 | 0 wStartSerial: u16<br>2 wTarSerial: u16<br>4 wMoveAmount: u16<br>6 byStorageIndex: u8 | handled | 203523 |
| `[34, 11]` | S→C | `_trunk_res_division_result_zocl` | 9 | 0 byErrCode: u8<br>1 wParentSerial: u16<br>3 wParentAmount: u16<br>5 wChildSerial: u16<br>7 wChildAmount: u16 | sent | 108513 |
| `[34, 12]` | C→S | `_trunk_potionsocket_division_request_clzo` | 7 | 0 wStartSerial: u16<br>2 wTarSerial: u16<br>4 wMoveAmount: u16<br>6 byStorageIndex: u8 | handled | 203526 |
| `[34, 13]` | S→C | `_trunk_potionsocket_division_result_zocl` | 9 | 0 sErrorCode: char<br>1 wSerial: u16<br>3 wParentAmount: u16<br>5 wChildSerial: u16<br>7 wChildAmount: u16 | sent | 108544 |
| `[34, 14]` | C→S | `_trunk_io_move_request_clzo` | 5 | 0 byStartStorageIndex: u8<br>1 byTarStorageIndex: u8<br>2 wItemSerial: u16<br>4 byClientSlotIndex: u8 | handled | 203529 |
| `[34, 15]` | C→S | `_trunk_io_swap_request_clzo` | 6 | 0 byStartStorageIndex: u8<br>1 byTarStorageIndex: u8<br>2 wStartItemSerial: u16<br>4 wTarItemSerial: u16 | handled | 203532 |
| `[34, 16]` | C→S | `_trunk_io_merge_request_clzo` | 8 | 0 byStartStorageIndex: u8<br>1 byTarStorageIndex: u8<br>2 wStartItemSerial: u16<br>4 wTarItemSerial: u16<br>6 wMoveAmount: u16 | handled | 203535 |
| `[34, 17]` | S→C | `_trunk_io_result_zocl` | 10 | 0 byCase: u8<br>1 byRetCode: u8<br>2 dwLeftDalant: u32<br>6 dwConsumDanlant: u32 | sent | 108573 |
| `[34, 18]` | C→S | `_trunk_io_money_request_clzo` | 9 | 0 byCase: u8<br>1 dwDalant: u32<br>5 dwGold: u32 | handled | 203538 |
| `[34, 19]` | S→C | `_trunk_io_money_result_zocl` | 29 | 0 byRetCode: u8<br>1 dTrunkDalant: f64<br>9 dTrunkGold: f64<br>17 dwCharDalant: u32<br>21 dwCharGold: u32<br>25 dwFeeDalant: u32 | sent | 108606 |
| `[34, 20]` | C→S | `_trunk_pw_hint_index_request_clzo` | 1 | 0 byDummy: u8 | handled | 203541 |
| `[34, 21]` | S→C | `_trunk_pw_hint_index_result_zocl` | 2 | 0 byRetCode: u8<br>1 byHintIndex: u8 | sent | 108631 |
| `[34, 22]` | C→S | `_trunk_hint_answer_request_clzo` | 17 | 0 wszAnswer: char[17] | handled | 203544 |
| `[34, 23]` | S→C | `_trunk_hint_answer_result_zocl` | 14 | 0 byRetCode: u8<br>1 wszPassword: char[13] | sent | 108654 |
| `[34, 24]` | C→S | `TrunkCreateCostIsFreeRequest` | 0 | - | handled | 203547 |
| `[34, 25]` | S→C | `_trunk_create_cost_is_free_result_zocl` | 1 | 0 byRet: u8 | sent | 200049 |
| `[34, 26]` | S→C | `_Exttrunk_extend_result_zocl` | 3 | 0 byRetCode: u8<br>1 byPackNum: u8<br>2 byExtendNum: u8 | sent | 108478 |

## 35: Dungeon

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[35, 1]` | S→C | `_darkhole_new_member_inform_zocl` | 22 | 0 dwNewMemberSerial: u32<br>4 wszNewMemberName: char[17]<br>21 bReconnect: u8 | sent | 260041 |
| `[35, 2]` | S→C | `_darkhole_outof_member_inform_zocl` | 5 | 0 dwMemberSerial: u32<br>4 bDisconnect: u8 | sent | 260079 |
| `[35, 3]` | S→C | `_darkhole_leader_change_inform_zocl` | 4 | 0 dwNewLeaderSerial: u32 | sent | 260116 |
| `[35, 4]` | S→C | `_darkhole_quest_info_inform_zocl` | 41 | 0 szDescirptCode: char[17]<br>17 dwLimTimeSec: u32<br>21 dwPassTimeSec: u32<br>25 dRwExp: f64<br>33 dwRwPvp: u32<br>37 dwRwDalant: u32 | sent | 260159 |
| `[35, 5]` | S→C | `_darkhole_member_info_inform_zocl` | up to 678 | 0 dwLeaderSerial: u32<br>4 wMemberNum: u16<br>6 List: {wszName: char[17], dwSerial: u32}[32] | sent | 260257 |
| `[35, 6]` | S→C | `_darkhole_job_count_inform_zocl` | 3 | 0 byJobIndex: u8<br>1 wJobCount: u16 | sent | 260291 |
| `[35, 7]` | S→C | `_darkhole_open_portal_by_react_inform_zocl` | 2 | 0 wPortalIndex: u16 | sent | 260328 |
| `[35, 8]` | S→C | `_darkhole_open_all_portal_by_result_inform_zocl` | up to 129 | 0 byCnt: u8<br>1 byPotalIndex: u8[128] | sent | 260386 |
| `[35, 9]` | S→C | `_darkhole_job_pass_inform_zocl` | 1 | 0 byJobIndex: u8 | sent | 260423 |
| `[35, 10]` | S→C | `_darkhole_mission_pass_inform_zocl` | 17 | 0 szCompleteMsgCode: char[17] | sent | 260465 |
| `[35, 11]` | S→C | `_darkhole_mission_quest_inform_zocl` | 1 | 0 sDum: char | sent | 260501 |
| `[35, 12]` | S→C | `_darkhole_channel_close_inform_zocl` | 1 | 0 sDum: char | sent | 260537 |
| `[35, 13]` | S→C | `_darkhole_new_mission_inform_zocl` | up to 3095 | 0 szDescirptCode: char[17]<br>17 dwLimTimeSec: u32<br>21 byOrder: u8<br>22 byJobNum: u8<br>23 Job: {byType: u8, byTableCode: u8, wRecordIndex: u16, zNeedCount: i16, szDescirptCode: char[17], bDisable: u8}[128] | sent | 260602 |
| `[35, 16]` | S→C | `_darkhole_timeout_inform_zocl` | 1 | 0 sDum: char | sent | 260638 |
| `[35, 17]` | S→C | `_darkhole_mission_info_inform_zocl` | up to 3483 | 0 szDescirptCode: char[17]<br>17 dwLimTimeSec: u32<br>21 dwPassTimeSec: u32<br>25 byOrder: u8<br>26 byJobNum: u8<br>27 Job: {byType: u8, byTableCode: u8, wRecordIndex: u16, zNeedCount: i16, szDescirptCode: char[17], bPass: u8, wCurCount: u16, bDisable: u8}[128] | sent | 260214 |
| `[35, 18]` | S→C | `_darkhole_real_msg_inform_zocl` | 17 | 0 szMsg: char[17] | sent | 260699 |
| `[35, 19]` | S→C | `_darkhole_real_add_time_inform_zocl` | 25 | 0 nAddSec: i32<br>4 dwTotalLimSec: u32<br>8 szMsg: char[17] | sent | 260744 |
| `[35, 101]` | S→C | `_darkhole_create_zocl` | 36 | 0 wQuestIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 bHurry: u8<br>15 wszOpenerName: char[17]<br>32 dwOpenerSerial: u32 | sent, nearby | 157297 |
| `[35, 102]` | S→C | `_darkhole_destroy_zocl` | 6 | 0 wIndex: u16<br>2 dwSerial: u32 | sent, nearby | 157340 |
| `[35, 103]` | S→C | `_darkhole_state_change_zocl` | 7 | 0 wIndex: u16<br>2 dwSerial: u32<br>6 bHurry: u8 | sent, nearby | 157384 |
| `[35, 104]` | S→C | `_darkhole_fixpositon_zocl` | 36 | 0 wQuestIndex: u16<br>2 wIndex: u16<br>4 dwSerial: u32<br>8 zPos: i16[3]<br>14 bHurry: u8<br>15 wszOpenerName: char[17]<br>32 dwOpenerSerial: u32 | sent | 157412 |
| `[35, 201]` | C→S | `_darkhole_open_request_clzo` | 4 | 0 dwItemSerial: u32 | handled | 203559 |
| `[35, 202]` | S→C | `_darkhole_open_result_zocl` | 7 | 0 byRetCode: u8<br>1 wHoleIndex: u16<br>3 dwHoleSerial: u32 | sent, nearby | 104055 |
| `[35, 203]` | C→S | `_darkhole_enter_request_clzo` | 6 | 0 wHoleIndex: u16<br>2 dwHoleSerial: u32 | handled | 203562 |
| `[35, 204]` | S→C | `_darkhole_enter_result_zocl` | 12 | 0 byRetCode: u8<br>1 dwHoleSerial: u32<br>5 byMapCode: u8<br>6 zPos: i16[3] | sent | 104116 |
| `[35, 205]` | C→S | `DarkHoleGiveupOutRequest` | 0 | - | handled | 203565 |
| `[35, 206]` | S→C | `_darkhole_giveup_out_result_zocl` | 9 | 0 byRetCode: u8<br>1 wTarMapIndex: u16<br>3 zTarPos: i16[3] | sent | 104141 |
| `[35, 207]` | C→S | `DarkHoleClearOutRequest` | 0 | - | handled | 203568 |
| `[35, 208]` | S→C | `_darkhole_clear_out_result_zocl` | 9 | 0 byRetCode: u8<br>1 wTarMapIndex: u16<br>3 zTarPos: i16[3] | sent | 104166 |
| `[35, 209]` | S→C | `_darkhole_ask_reenter_inform_zocl` | 6 | 0 wChannelIndex: u16<br>2 dwChannelSerial: u32 | not sent | 104216 |
| `[35, 210]` | C→S | `_darkhole_answer_reenter_request_clzo` | 7 | 0 bEnter: u8<br>1 wChannelIndex: u16<br>3 dwChannelSerial: u32 | handled | 203571 |
| `[35, 211]` | S→C | `_darkhole_answer_reenter_result_zocl` | 1 | 0 byRetCode: u8 | sent | 104189 |
| `[35, 212]` | S→C | `_darkhole_reward_message_inform_zocl` | 11 | 0 bIsRewarded: i32<br>4 dwPartyMemberIndex: u32<br>8 byTableCode: u8<br>9 wItemIndex: u16 | sent | 110417 |

## 52: Race boss SMS

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[52, 1]` | C→S | `_boss_sms_msg_request_clzo` | 50 | 0 bySize: u8<br>1 wszChatData: char[49] | handled | 203581 |
| `[52, 2]` | S→C | `_boss_sms_msg_result_zocl` | 1 | 0 byRetCode: u8 | sent | 287028 |
| `[52, 3]` | S→C | `_boss_sms_refuse_inform_zocl` | 1 | 0 sDum: char | not sent | 287212 |
| `[52, 4]` | S→C | `_boss_sms_send_inform_zocl` | 1 | 0 byRemainCnt: u8 | not sent | 287135 |
| `[52, 5]` | S→C | `_boss_sms_cancel_result_zocl` | 22 | 0 byRetCode: u8<br>1 dwMsgID: u32<br>5 wszBossName: char[17] | not sent | 287246 |

## 55: GM call

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[55, 4]` | S→C | `_gm_msg_gmcall_response_zocl` | 4 | 0 m_bCall: i32 | not sent | 290109 |
| `[55, 5]` | S→C | `_gm_msg_gmcall_list_response_zocl` | 226 | 0 m_nCurrPageIndex: i32<br>4 m_MaxPage: i32<br>8 m_nCurrPageUserNum: i32<br>12 m_nMaxUser: i32<br>16 m_arCallNode: {dwSerial: u32, m_wszUserName: char[17]}[10] | not sent | 290185 |
| `[55, 6]` | S→C | `_gm_msg_gm_accept_response_zocl` | 4 | 0 m_nResultCode: i32 | not sent | 290211 |

## 56: Council election

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[56, 1]` | C→S | `Doit` | 0 | - | handled | 203592 |
| `[56, 2]` | S→C | `_pt_result_fcandidacy_list_zocl` | up to 23501 | 0 byCnt: u8<br>1 Candidacy: {byGrade: u8, dPvpPoint: f64, dwWinCnt: u32, wszAvatorName: char[17], wszGuildName: char[17]}[500] | sent | 294383 |
| `[56, 3]` | C→S | `Doit` | 0 | - | handled | 203597 |
| `[56, 4]` | C→S | `_pt_request_vote_clzo` | 18 | 0 byRank: u8<br>1 wszAvatorName: char[17] | handled | 203602 |
| `[56, 5]` | S→C | `_pt_trans_votepaper_zocl` | up to 313 | 0 byCnt: u8<br>1 body: {byRank: u8, wszAvatorName: char[17], wszGuildName: char[17], dwWinCnt: u32}[8] | sent | 297941 |
| `[56, 6]` | S→C | `_pt_notify_vote_score_zocl` | up to 156 | 0 byRace: u8<br>1 byVoteRate: u8<br>2 byNonvoteRate: u8<br>3 byCnt: u8<br>4 body: {byRank: u8, wszAvatorName: char[17], byScoreRate: u8}[8] | sent | 297980 |
| `[56, 7]` | S→C | `_pt_notify_final_decision` | 85 | 0 wszAvatorName: char[85] | sent | 297540 |
| `[56, 8]` | C→S | `_pt_query_appoint_clzo` | 18 | 0 byClassType: u8<br>1 wszAvatorName: char[17] | handled | 203607 |
| `[56, 9]` | S→C | `_pt_query_appoint_zocl` | 19 | 0 byClassType: u8<br>1 byRet: u8<br>2 wszAvatorName: char[17] | sent | 295305 |
| `[56, 10]` | C→S | `_pt_request_appoint_clzo` | 18 | 0 byClassType: u8<br>1 wszAvatorName: char[17] | handled | 203612 |
| `[56, 11]` | S→C | `_pt_propose_appoint_zocl` | 1 | 0 byClassType: u8 | sent | 295052 |
| `[56, 12]` | C→S | `_pt_response_appoint_clzo` | 1 | 0 byResponse: u8 | handled | 203617 |
| `[56, 13]` | S→C | `_pt_result_appoint_zocl` | 27 | 0 byLevel: u8<br>1 byClassType: u8<br>2 dPvpPoint: f64<br>10 wszAvatorName: char[17] | sent | 296795 |
| `[56, 14]` | S→C | `_pt_inform_appoint_zocl` | 18 | 0 byClassType: u8<br>1 wszAvatorName: char[17] | sent | 296779 |
| `[56, 15]` | C→S | `_pt_discharge_request_clzo` | 18 | 0 byClassType: u8<br>1 wszAvatorName: char[17] | handled | 203622 |
| `[56, 16]` | C→S | `Doit` | 0 | - | handled | 203627 |
| `[56, 17]` | S→C | `_pt_appoint_inform_request_zocl` | 108 | 0 body: {byLevel: u8, byClassType: u8, dPvpPoint: f64, wszAvatorName: char[17]}[4] | sent | 295337 |
| `[56, 255]` | S→C | `_pt_result_code_zocl` | 1 | 0 byRetCode: u8 | sent | 296335 |

## 57: Cash shop

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[57, 0]` | S→C | `_result_csi_error_zocl` | 1 | 0 byRetCode: u8 | sent | 331846 |
| `[57, 1]` | C→S | `_request_csi_goods_list_clzo` | 0 | - | handled | 203639 |
| `[57, 2]` | S→C | `_result_csi_goods_list_zocl` | 13 | 0 nCashAmount: i32<br>4 bAdjustDiscountRate: u8<br>5 bOneNOne: u8<br>6 bSetDiscount: u8<br>7 bySetDiscount: u8[4]<br>11 bLimSale: u8<br>12 byLimDiscount: u8 | sent | 327412 |
| `[57, 3]` | C→S | `_request_csi_buy_clzo` | 895 | 0 nNum: u8<br>1 bySetKind: u8<br>2 byCouponNum: u8<br>3 CouponItem: {byStorageCode: u8, wItemSerial: u16, byNum: u8}[3]<br>15 item: {nPrice: i32, byDiscount: u8, byTblCode: u8, wItemIdx: u16, wStoreIdx: u16, byOverlapNum: u8, nEvent: i32[8], byEventType: u8}[20] | handled | 203644 |
| `[57, 4]` | S→C | `_result_csi_buy_zocl` | up to 806 | 0 nCashAmount: i32<br>4 nNum: u8<br>5 bAdjustDiscount: u8<br>6 item: {byTblCode: u8, wItemIdx: u16, dwDur: u32, dwUp: u32, dwItemSerial: u32, byCsMethod: u8, dwT: u32}[40] | sent | 321152 |
| `[57, 7]` | S→C | `_cash_discount_event_inform_zocl` | 15 | 0 byEventType: u8<br>1 wCsDiscount: u16<br>3 wYear: u16[2]<br>7 byMonth: u8[2]<br>9 byDay: u8[2]<br>11 byHour: u8[2]<br>13 byMinute: u8[2] | sent | 332003 |
| `[57, 8]` | S→C | `_cash_event_inform_zocl` | 156 | 0 byEventType: u8<br>1 byEventStatus: u8<br>2 wYear: u16[2]<br>6 byMonth: u8[2]<br>8 byDay: u8[2]<br>10 byHour: u8[2]<br>12 byMinute: u8[2]<br>14 LimitedSale: {byCount: u8, byDiscount: u8, item: {byTableCode: u8, dwIndex: u32, wNum: u16}[20]} | sent | 332085 |
| `[57, 9]` | S→C | `_conditional_event_inform_zocl` | 12 | 0 byEventType: u8<br>1 byEventStatus: u8<br>2 szMsgCode: char[8]<br>10 wCsDiscount: u16 | sent | 332118 |
| `[57, 10]` | S→C | `_limitedsale_event_inform_zocl` | 7 | 0 byTableCode: u8<br>1 dwIndex: u32<br>5 wNum: u16 | sent | 332149 |

## 58: Mail

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[58, 1]` | C→S | `_post_request_clzo` | 247 | 0 wszRecvName: char[17]<br>17 wszTitle: char[21]<br>38 wszContent: char[201]<br>239 Item: {byStorageCode: u8, wItemSerial: u16, byNum: u8}<br>243 dwGold: u32 | handled | 203656 |
| `[58, 2]` | S→C | `_post_result_zocl` | 5 | 0 byErrCode: u8<br>1 dwGold: u32 | sent | 110003 |
| `[58, 3]` | C→S | `PostListRequest` | 0 | - | handled | 203659 |
| `[58, 4]` | S→C | `_post_recv_delivery_zocl` | 46 | 0 byIndex: u8<br>1 dwPostSerial: u32<br>5 wszSendName: char[17]<br>22 wszTitle: char[21]<br>43 bItem: u8<br>44 bGold: u8<br>45 byState: u8 | sent | 110038 |
| `[58, 5]` | C→S | `_post_content_request_clzo` | 4 | 0 dwPostSerial: u32 | handled | 203662 |
| `[58, 6]` | S→C | `_post_content_result_zocl` | 225 | 0 byErrCode: u8<br>1 dwPostSerial: u32<br>5 wszContent: char[201]<br>206 Item: {byTableCode: u8, wItemIndex: u16, dwDur: u64, dwLv: u32}<br>221 dwGold: u32 | sent | 110120 |
| `[58, 9]` | C→S | `_post_itemgold_request_clzo` | 4 | 0 dwPostSerial: u32 | handled | 203665 |
| `[58, 10]` | S→C | `SendMsg_PostItemGold` | 1 | - | sent | 110140 |
| `[58, 11]` | C→S | `_post_delete_request_clzo` | 4 | 0 dwPostSerial: u32 | handled | 203668 |
| `[58, 12]` | S→C | `_post_delete_reply_zocl` | 5 | 0 dwPostSerial: u32<br>4 byErrCode: u8 | sent | 110162 |
| `[58, 13]` | S→C | `_post_return_zocl` | 263 | 0 byErrCode: u8<br>1 dwPostSerial: u32<br>5 wszRecvName: char[17]<br>22 wszTitle: char[21]<br>43 wszContent: char[201]<br>244 Item: {byTableCode: u8, wItemIndex: u16, dwDur: u64, dwLv: u32}<br>259 dwGold: u32 | not sent | 110079 |
| `[58, 14]` | C→S | `_post_return_confirm_clzo` | 4 | 0 dwSerial: u32 | handled | 203671 |
| `[58, 15]` | S→C | `_post_return_confirm_result_zocl` | 5 | 0 byErrCode: u8<br>1 dwPostSerial: u32 | sent | 110184 |

## 59: Notices

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[59, 1]` | S→C | `_notice_move_limit_map_msg_zocl` | 1 | 0 byType: u8 | sent | 407352 |
| `[59, 2]` | S→C | `_notice_buddha_event_msg_zocl` | 1 | 0 byErrorCode: u8 | sent | 110690 |
| `[59, 3]` | S→C | `_notify_excepted_from_raceranking` | 4 | 0 bExcepted: i32 | sent | 110733 |
| `[59, 4]` | S→C | `_notify_jade_effect_error_zocl` | 1 | 0 byErrorCode: u8 | sent | 110930 |
| `[59, 5]` | S→C | `_notify_pvp_cash_point_error_zocl` | 1 | 0 byRetCode: u8 | sent | 447167 |
| `[59, 6]` | S→C | `_notify_coupon_ensure_time_zocl` | 1 | 0 byCouponTime: u8 | not sent | 450806 |
| `[59, 7]` | S→C | `_notify_cont_play_time_zocl` | 2 | 0 byContTime: u8<br>1 byContMin: u8 | not sent | 450834 |
| `[59, 8]` | S→C | `_notify_coupon_error_zocl` | 1 | 0 byRetCode: u8 | not sent | 450857 |
| `[59, 9]` | S→C | `_notify_remain_coupon_zocl` | 1 | 0 byRemainCoupon: u8 | not sent | 450882 |
| `[59, 15]` | S→C | `_notify_max_pvp_point_zocl` | 4 | 0 nMaxPoint: i32 | sent | 111513 |
| `[59, 16]` | S→C | `_notify_not_use_premium_cashitem_zocl` | 2 | 0 wItemSerial: u16 | not sent | 111536 |
| `[59, 17]` | S→C | `_notify_buy_cashitem_mode` | 1 | 0 byMode: u8 | sent | 111580 |

## 60: Nuclear bomb

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[60, 0]` | S→C | `_nuclear_result_code_zocl` | 1 | 0 byRetCode: u8 | sent | 141991 |
| `[60, 1]` | C→S | `_enable_nuclear_control_request_clzo` | 2 | 0 wNuclearSerial: u16 | handled | 203683 |
| `[60, 2]` | C→S | `_select_nuclear_pos_request_clzo` | 12 | 0 zPos: f32[3] | handled | 203688 |
| `[60, 3]` | S→C | `_nuclear_position_result_zocl` | 17 | 0 dwMasterSerial: u32<br>4 zPos: f32[3]<br>16 byUseClass: u8 | sent | 141886 |
| `[60, 4]` | S→C | `_nuclear_find_rader_result_zocl` | 2 | 0 byRaceCode: u8<br>1 byUseClass: u8 | sent | 142496 |
| `[60, 5]` | S→C | `_nuclear_bomb_drop_result_zocl` | 5 | 0 byRaceCode: u8<br>1 byItemTableCode: u8<br>2 wItemRecIndex: u16<br>4 byUseClass: u8 | sent, nearby | 142556 |
| `[60, 6]` | S→C | `_nuclear_bomb_explosion_result_zocl` | 2 | 0 byRaceCode: u8<br>1 byUseClass: u8 | sent | 142588 |
| `[60, 7]` | S→C | `_nuclear_bomb_position_inform_zocl` | 14 | 0 byRaceCode: u8<br>1 byUseClass: u8<br>2 zPos: f32[3] | sent | 142529 |
| `[60, 8]` | S→C | `_nuclear_explosion_success_zocl` | 2 | 0 byRaceCode: u8<br>1 byUseClass: u8 | sent | 142634 |
| `[60, 9]` | S→C | `_nuclear_bomb_destruction_zocl` | 2 | 0 byRaceCode: u8<br>1 byUseClass: u8 | sent | 142674 |
| `[60, 10]` | S→C | `_nuclear_bomb_current_state_zocl` | up to 127 | 0 nNum: u8<br>1 nuclear: {byRaceCode: u8, byUseClass: u8, zPos: f32[3]}[9] | sent | 141688 |

## 101: Keep alive

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[101, 1]` | S→C | `Keepalive` | 1 | - | sent | 521755 |
| `[101, 2]` | S→C | `KeepaliveAnswer` | 1 | - | sent | 522048 |

## 102: Speed check

| Opcode | Way | Name | Size | Fields | Server | N |
|---|---|---|---|---|---|---|
| `[102, 2]` | S→C | `_check_speed_hack_ask` | 16 | 0 dwSrcKey: u32[4] | sent | 521674 |
| `[102, 3]` | S→C | `_check_speed_hack_ans` | 16 | 0 dwKey: u32[4] | sent | 522216 |
