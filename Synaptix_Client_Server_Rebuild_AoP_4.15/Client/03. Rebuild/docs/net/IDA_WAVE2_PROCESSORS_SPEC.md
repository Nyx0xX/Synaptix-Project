# IDA_WAVE2_PROCESSORS_SPEC.md — Byte-Exact 4.15 Wire Spec for Wave-2 `CNetMsgProcessor_*` Classes

Audited directly against `00. OriginalSource (IDA)/RF_Online_415.bin.c` (Tier-1 authority) and cross-checked read-only against `.aether/Specs/` (Tier-2: `NetworkProtocol.md`, `Done - Client Stat Uncap`, `Done - Right-Click Remove Buff`).

All frames use the native 4-byte header `{ u16 wSize, u8 byType, u8 bySubType }` followed by packed little-endian payload bytes (`#pragma pack(push, 1)`).
Currency setters in `CAvatar`: `sub_41A6B0` = **Dalant** (`this[5656]`), `sub_41A670` = **Gold** (`this[5655]`).

---

## 1. `CNetMsgProcessor_Siege` (`byType = 28`, vft `0x00AA537C`, send `sub_572520`, disp `sub_572550` `.c:338868`)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| C2S | `[28, 1]` | `sub_572600` `.c:338899` | 2 B | `@0 u16 kitItemSerial` (Enter Siege Mode) |
| S2C | `[28, 2]` | `sub_572660` `.c:338920` | 1 B | `@0 u8 byErrCode` (`0`=ok; else `sub_572850`) |
| S2C | `[28, 3]` | `sub_5726D0` `.c:338941` | 9 B | `@0 u32 playerSerial, @4 u16 rsv, @6 u8 siegeState, @7 u16 kitItemRecIdx` (Enter Siege broadcast) |
| C2S | `[28, 4]` | `sub_572740` `.c:338959` | 1 B | `@0 u8 pad` (Exit Siege Mode) |
| S2C | `[28, 5]` | `sub_572770` `.c:338971` | 1 B | `@0 u8 byErrCode` (`0`=ok; else `sub_572850`) |
| S2C | `[28, 6]` | `sub_5727F0` `.c:338995` | 6 B | `@0 u32 playerSerial, @4 u16 kitItemRecIdx` (Exit Siege broadcast) |

---

## 2. `CNetMsgProcessor_Summon` / Animus (`byType = 22`, vft `0x00AA5300`, send `sub_5718D0`, disp `sub_571900` `.c:338298`)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| C2S | `[22, 1]` | `sub_571A20` `.c:338344` | 8 B | `@0 u32 animusItemSerial, @4 u16 animusItemIdx, @6 u16 extraSlot` (Summon Animus) |
| S2C | `[22, 2]` | `sub_571AA0` `.c:338371` | 19 B | `@0 u8 errCode (0=ok), @1 u32 animusSerial, @5 u16 hp, @7 u16 fp, @9 u64 exp, @17 u16 masterFp` |
| C2S | `[22, 3]` | `sub_571BE0` `.c:338420` | 0 B | Recall Animus |
| S2C | `[22, 4]` | `sub_571C10` `.c:338428` | 4 B | `@0 u8 errCode, @1 u16 rsv, @3 u8 recallReason (0=manual, 3=pending/wait, other=auto-dismiss)` |
| C2S | `[22, 5]` | `sub_571D50` `.c:338491` | 1 B | `@0 u8 aiMode (0=defensive/follow, 1=aggressive/attack)` |
| S2C | `[22, 6]` | `sub_571DD0` `.c:338520` | 0 B | AI mode ack (no-op) |
| C2S | `[22, 7]` | `sub_571DF0` `.c:338526` | 7 B | `@0 u8 targetObjId, @1 u16 targetObjIdx, @3 u32 targetSerial` (Order Animus attack target) |
| S2C | `[22, 8]` | `sub_571E50` `.c:338543` | 1 B | `@0 u8 errCode (0=ok)` |
| S2C | `[22, 9]` | `sub_571EB0` `.c:338564` | 4 B | `@0 u16 animusItemSerial, @2 u16 newHp` (Animus HP update) |
| S2C | `[22, 10]` | `sub_571FE0` `.c:338622` | 4 B | `@0 u16 animusItemSerial, @2 u16 newFp` (Animus FP update) |
| S2C | `[22, 11]` | `sub_572080` `.c:338655` | 10 B | `@0 u16 animusItemSerial, @2 u64 newExp` (Animus EXP update) |
| S2C | `[22, 12]` | `sub_572120` `.c:338688` | 6 B | `@0 u16 rsv, @2 u32 animusSerial` (Animus Level Up broadcast) |
| S2C | `[22, 14]` | `sub_572180` `.c:338705` | 10 B | `@0 u32 animusSerial, @4 u32 targetPlayerSerial, @8 u16 healAmount` (Inanna heal VFX/action) |

---

## 3. `CNetMsgProcessor_Unit` / MAU (`byType = 23`, vft `0x00AA53FC`, send `sub_572A70`, disp `sub_572AA0` `.c:339106`)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| C2S | `[23, 1]` | `sub_572C60` `.c:339170` | 5 B | `@0 u8 frameCode, @1 u32 npcSerial` (Buy MAU frame) |
| S2C | `[23, 2]` | `sub_572CB0` `.c:339185` | 42 B | `@0 u8 err, @1 u8 frameCode, @2 u8 keySlot, @3 u8 keyNum, @4 u16 keySerial, @6 u32 newDalant, @10 u32 newGold, @14..33 rsv, @34 u32 storeDalant, @38 u32 storeGold` |
| C2S | `[23, 3]` | `sub_572F80` `.c:339270` | 5 B | `@0 u8 keySlot, @1 u32 npcSerial` (Sell MAU key) |
| S2C | `[23, 4]` | `sub_572FD0` `.c:339285` | 44 B | `@0 u8 err, @1 u8 keySlot, @2 u16 pad, @4 u32 sellPrice, @8 u32 storeDalant, @12 u32 storeGold, @16..35 rsv, @36 u32 newDalant, @40 u32 newGold` |
| C2S | `[23, 5]` | `sub_573140` `.c:339344` | `6 + 2*N` B | `@0 u8 keySlot, @1 u8 partCnt (<=6), @2 u32 npcSerial, @6 partCnt × { u8 partType, u8 partRecIdx }` (Tune MAU parts) |
| S2C | `[23, 6]` | `sub_573340` `.c:339426` | 52 B | `@0 u8 err, @1..43 partState, @44 u32 newDalant, @48 u32 newGold` |
| C2S | `[23, 7]` | `sub_573850` `.c:339619` | 9 B | `@0 u8 keySlot, @1 u32 npcSerial, @5 u32 repairOrPriceFlag` (Full MAU frame repair at NPC) |
| S2C | `[23, 8]` | `sub_5738C0` `.c:339638` | 15 B | `@0 u8 err (43=price confirm), @1 u8 pad, @2 u32 newGauge, @6 u32 confirmPrice, @10 u8 confirmFlag, @11 u32 newDalant` |
| C2S | `[23, 9]` | `sub_5733D0` `.c:339449` | 9 B | `@0 u8 keySlot, @1 u32 npcSerial, @5 u16 bulletIdx[2]` (MAU bullet fill; already covered as `UnitRepairReq`) |
| S2C | `[23, 10]` | `sub_573550` `.c:339499` | 42 B | `@0 u8 err, @1..33 unitData, @34 u32 newDalant, @38 u32 newGold` (already covered) |
| C2S | `[23, 11]` | `sub_5735E0` `.c:339522` | `6 + 3*N` B | `@0 u8 keySlot, @1 u8 spareCnt (<=8), @2 u32 npcSerial, @6 spareCnt × { u8 spareSlot, u16 bulletRecIdx }` (MAU spare bullets) |
| S2C | `[23, 12]` | `sub_5737C0` `.c:339596` | 38 B | `@0 u8 err, @1..29 spareData, @30 u32 newDalant, @34 u32 newGold` |
| C2S | `[23, 13]` | `sub_5739B0` `.c:339682` | 15 B | `@0 u8 keySlot, @1 u32 storeIndex, @5 i16 pos[3], @11 u32 npcSerial` (Deliver/Spawn MAU) |
| S2C | `[23, 14]` | `sub_573AC0` `.c:339728` | 15 B | `@0 u8 err, @1 u8 keySlot, @2..10 rsv, @11 u32 newDalant` |
| C2S | `[23, 15]` | `sub_573B90` `.c:339763` | 0 B | Return MAU to garage |
| S2C | `[23, 16]` | `sub_573BF0` `.c:339785` | 9 B | `@0 u8 err, @1 u32 rsv, @5 u32 newDalant` |
| C2S | `[23, 17]` | `sub_573C60` `.c:339804` | 0 B | Board / Take MAU |
| S2C | `[23, 18]` | `sub_573CB0` `.c:339820` | 1 B | `@0 u8 err (0=boarded)` |
| C2S | `[23, 19]` | `sub_573D00` `.c:339831` | 6 B | `@0 i16 pos[3]` (Leave / Dismount MAU) |
| S2C | `[23, 20]` | `sub_573D80` `.c:339846` | 1 B | `@0 u8 err (0=dismounted)` |
| S2C | `[23, 21]` | `sub_573DD0` `.c:339857` | 5 B | `@0 u8 keySlot, @1 u32 newHpGauge` (MAU HP gauge update) |
| C2S | `[23, 23]` | `sub_573EF0` `.c:339906` | 3 B | `@0 u8 keySlot, @1 u8 spareSlot, @2 u8 weaponIdx` (Reload MAU bullet from spare) |
| S2C | `[23, 24]` | `sub_573F40` `.c:339921` | 1 B | `@0 u8 err (0=reloaded)` |
| S2C | `[23, 25]` | `sub_573E30` `.c:339875` | 3 B | `@0 u8 keySlot, @1 u16 newSpOrBooster` (MAU booster/SP gauge; `0` disables boost) |
| S2C | `[23, 26]` | `sub_573FA0` `.c:339937` | 1 B | `@0 u8 keySlot` (MAU destroyed!) |
| S2C | `[23, 27]` | `sub_574000` `.c:339954` | 5 B | `@0 u8 keySlot, @1 u32 forceReturnCostDalant` (Force-returned MAU notice) |

---

## 4. `CNetMsgProcessor_TransportShip` (`byType = 33`, vft `0x00AA4DD4`, disp `sub_561CD0` `.c:328853`, S2C-only)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| S2C | `[33, 1]` | `sub_561DD0` `.c:328898` | 7 B | `@0 u8 shipState (0=docked, 1=departed), @1 u8 bInTransit, @2 u8 portIdx (0/1), @3 u32 remainSec` |
| S2C | `[33, 2]` | `sub_5620A0` `.c:328987` | 0 B | Ship departing announcement (uses cached `portIdx`) |
| S2C | `[33, 3]` | `sub_5620F0` `.c:328999` | 1 B | `@0 u8 bEnter (0=departing, 1=arriving)` |
| S2C | `[33, 4]` | `sub_562180` `.c:329019` | 0 B | Consume boarding ticket (`table 0x1C`) |

---

## 5. `CNetMsgProcessor_BossSms` (`byType = 52`, vft `0x00AA62A8`, send `sub_595CD0`, disp `sub_595D00` `.c:359716`)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| C2S | `[52, 1]` | `sub_595DB0` `.c:359747` | `2 + len` B | `@0 u8 msgLen (<=48), @1 char msg[msgLen+1]` (Race Boss SMS send) |
| S2C | `[52, 2]` | `sub_595E90` `.c:359778` | 1 B | `@0 u8 errCode (0=sent; else sub_595FE0)` |
| S2C | `[52, 3]` | `sub_595EF0` `.c:359795` | 0 B | Boss SMS quota/notice message |
| S2C | `[52, 4]` | `sub_595F20` `.c:359805` | 1 B | `@0 u8 remainCount` (`0`=exhausted) |
| S2C | `[52, 5]` | `sub_595F80` `.c:359826` | `5 + len` B | `@0 u8 errCode, @1 u32 senderParam, @5 char text[]` (NUL-terminated broadcast text) |

---

## 6. `CNetMsgProcessor_Event` (`byType = 11`, vft `0x00AA5BA4`, send `sub_584140`, disp `sub_584170` `.c:349199`)

> **Tier-2 Stat Uncap Note (`Done - Client Stat Uncap`):** Native 4.15 wire structs for `[11, 2]`, `[11, 3]`, `[11, 12]`, `[11, 14]`, `[11, 133]` use `u16`; Synaptix custom `WireMode` widens them to `u32` (already handled in `PacketCodecs.cpp`).

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout (Missing / Uncovered Highlighted) |
|---|---|---|---:|---|
| S2C | `[11, 1]` | `sub_584510` `.c:349314` | 5 B | **Covered.** `@0 u32 serial, @4 u8 newLevel` |
| S2C | `[11, 2]` | `sub_584690` `.c:349369` | 8 B | **Covered.** `@0 u16 hp, @2 u16 fp, @4 u16 sp, @6 u16 dp` |
| S2C | `[11, 3]` | `sub_584830` `.c:349429` | 6 B | **Covered.** `@0 u16 maxHp, @2 u16 maxFp, @4 u16 maxSp` |
| S2C | `[11, 4]` | `sub_584A10` `.c:349497` | 4 B | **Covered.** `@0 u32 expRate` (`pct = expRate / 1000000.0`) |
| S2C | `[11, 5]` | `sub_584A70` `.c:349507` | 0 B | Class-change prompt notification (triggers UI when `classGrade < 3`) |
| C2S | `[11, 6]` | `sub_584B50` `.c:349540` | 3 B | `@0 u16 newClassIndex, @2 u8 selectRewardIdx` (Class Change request!) |
| S2C | `[11, 7]` | `sub_584BB0` `.c:349557` | 1 B | `@0 u8 errCode (0=ok; 1..5=class change error)` (Class Change result!) |
| S2C | `[11, 8]` | `sub_584CE0` `.c:349610` | 4 B | `@0 u32 playerSerial` (Class Change VFX broadcast) |
| S2C | `[11, 9]` | `sub_584D30` `.c:349622` | 14+ B | `@0 u8 itemTable, @1 u16 itemRecIdx, @3 u32 dur, @7 u32 maxDur, ...` (Class-change reward item grant) |
| S2C | `[11, 10]` | `sub_5853F0` `.c:349887` | 8 B | `@0 f64 pvpPointTotal` (`sub_41A7D0`) |
| S2C | `[11, 11]` | `sub_585430` `.c:349893` | 9 B | `@0 f64 pvpCashPoint, @8 u8 reason (1=gain, 2=loss)` (`sub_41A950`) |
| S2C | `[11, 12]` | `sub_585530` `.c:349927` | 2 B | **Covered.** `@0 u16 newSp` |
| S2C | `[11, 13]` | `sub_585560` `.c:349933` | 4 B | `@0 f32 alterFpOrContribution` (`sub_41A780`) |
| S2C | `[11, 14]` | `sub_585590` `.c:349939` | 2 B | **Covered.** `@0 u16 newHp` |
| S2C | `[11, 15]` | `sub_5854F0` `.c:349921` | 8 B | `@0 f64 tempPvpPoint` (`sub_41A860`) |
| S2C | `[11, 17]` | `sub_585840` `.c:350040` | 1 B | `@0 u8 raceRankOrGrade` (Updates `CAvatar` + rank window `0x18`) |
| S2C | `[11, 18]` | `sub_5858B0` `.c:350056` | 2 B | `@0 u16 contribRank` (Updates `CAvatar` + rank window `0x18`) |
| S2C | `[11, 19]` | `sub_585910` `.c:350072` | 9 B | **Covered.** `@0 u8 reason, @1 u32 gold, @5 u32 dalant` |
| S2C | `[11, 20]` | `sub_585980` `.c:350080` | 8 B | `@0 i16 elemTol[4]` (Fire, Water, Terra, Wind; clamped `[-200, 200]`) |
| C2S | `[11, 24]` | `sub_585B00` `.c:350127` | 1 B | `@0 u8 param` -> S2C `[11, 25]` `sub_585B60` (1 B `u8`) |
| C2S | `[11, 26]` | `sub_585A60` `.c:350096` | 1 B | `@0 u8 pad` -> S2C `[11, 27]` `sub_585AB0` (4 B `u32`) |
| C2S | `[11, 28]` | `sub_585BB0` `.c:350159` | 1 B | `@0 u8 pad` -> S2C `[11, 29]` `sub_585C00` (2 B `u8 a, u8 b`) |
| S2C | `[11, 30]` | `sub_585CA0` `.c:350196` | 4 B | `@0 f32 expBonusRate` |
| S2C | `[11, 32]` | `sub_585CF0` `.c:350211` | 4 B | `@0 u32 eventRewardParam` |
| C2S | `[11, 33]` | `sub_585D60` `.c:350234` | 9 B | `@0 u32 itemIdx, @4 u8 slots[5]` -> S2C `[11, 34]` `sub_585E80` (1 B `u8`) |
| S2C | `[11, 35]` | `sub_585F00` `.c:350306` | 8 B | `@0 u8 expiredEquipFlags[8]` (Timed equipment expiry notices) |
| S2C | `[11, 36]` | `sub_585320` `.c:349864` | 5 B | `@0 u8 kind (0=GoldPt, 1=ProcPt, 2=KillPt), @1 u32 value` |
| S2C | `[11, 37]` | `sub_5853A0` `.c:349879` | 12 B | `@0 u32 goldPoint, @4 u32 procPoint, @8 u32 killPoint` |
| S2C | `[11, 133]` | `sub_584970` `.c:349477` | 2 B | **Covered.** `@0 u16 maxDp` |
| S2C | `[11, 151]` | `sub_5855C0` `.c:349945` | 6 B | `@0 u32 monsterSerial, @4 u16 stateFlags` (Monster combat/aggro flags) |
| S2C | `[11, 152]` | `sub_5856A0` `.c:349974` | 5 B | `@0 u32 monsterSerial, @4 u8 yawByte` (`deg = yawByte * 360/255 + 180`) |
| S2C | `[11, 153]` | `sub_585720` `.c:349990` | 8 B | `@0 u32 monsterSerial, @4 u32 targetPlayerSerial (-1=none)` |
| S2C | `[11, 154]` | `sub_585790` `.c:350012` | 9 B | `@0 u32 monsterSerial, @4 u8 mode (0=speech, 1=anim), @5 u16 id, @7 u16 lineIdx` |

---

## 7. `CNetMsgProcessor_Notify` (`byType = 59`, vft `0x00AA6318`, disp `sub_596150` `.c:359901`, S2C-only)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| S2C | `[59, 1]` | `sub_5962D0` `.c:359959` | 1 B | `@0 u8 eventState (0=10min warn, 1=start, 2=end)` |
| S2C | `[59, 2]` | `sub_5963C0` `.c:359998` | 1 B | `@0 u8 bannerCode (0/1/2)` |
| S2C | `[59, 3]` | `sub_596460` `.c:360029` | 4 B | `@0 u32 bFlag` (30-min countdown notice when non-zero) |
| S2C | `[59, 5]` | `sub_5964B0` `.c:360042` | 1 B | `@0 u8 sysMsgCode (1..9)` (System broadcast message ID) |
| S2C | `[59, 6]` | `sub_596620` `.c:360102` | 1 B | `@0 u8 fatigueStage` (Anti-addiction / fatigue stage) |
| S2C | `[59, 7]` | `sub_5966A0` `.c:360124` | 2 B | `@0 u8 hours, @1 u8 minutes` (Playtime sync) |
| S2C | `[59, 8]` | `sub_5967E0` `.c:360195` | 1 B | `@0 u8 fatigueNoticeCode (1..4)` |
| S2C | `[59, 9]` | `sub_596930` `.c:360248` | 1 B | `@0 u8 restHours` |
| S2C | `[59, 15]` | `sub_596A70` `.c:360298` | 4 B | `@0 u32 param` (Numeric system notice) |
| S2C | `[59, 16]` | `sub_596AB0` `.c:360310` | 2 B | `@0 u16 itemSerial (0xFFFF=expired/none)` (Item expiry notice) |
| S2C | `[59, 17]` | `sub_596B40` `.c:360341` | 1 B | `@0 u8 cashShopMode` (`CashShopMode (%d)`) |
| S2C | `[59, 22]` | `sub_596BC0` `.c:360359` | 9 B | `@0 u8 bKind (0/1), @1 u32 monsterRecIdx, @5 u32 mapIndex` (Boss/Event monster spawn/kill world notice!) |

---

## 8. `CNetMsgProcessor_Billing` (`byType = 29`, vft `0x00AA6170`, send `sub_595460`, disp `sub_595490` `.c:359386`, S2C-only)

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| S2C | `[29, 1]` | `sub_595640` `.c:359442` | 19 B | `@0 i16 billingType, @2 u8 mode (1=date, 2=remainMin), @3 i32 remainSecOrMin, @7 u16 year, @9 u16 month, @11 u16 rsv, @13 u16 day, @15 u16 hour, @17 u16 min` (`RemaintimeInform_zocl`) |
| S2C | `[29, 2]` | `sub_595AA0` `.c:359622` | 19 B | Same 19 B layout as `[29, 1]` (`CurrentBillingTypeInform_zocl`) |
| S2C | `[29, 3]` | `sub_595C00` `.c:359678` | 25 B | `@0..23 rsv, @24 u8 newBillingType` (`ChangeBillingTypeInform_zocl`) |
| S2C | `[29, 5]` | `sub_5959B0` `.c:359586` | 3 B | `@0 u8 expireType (2/3=disconnect warn), @1 u16 remainSec` (`BillingExpireInform_zocl`) |

---

## 9. `CNetMsgProcessor_Assist` (`byType = 17`, vft `0x00AA59C4`, send `sub_57E440`, disp `sub_57E470` `.c:345669`)

> **Tier-2 Cross-Check (`Done - Right-Click Remove Buff`):** Native 4.15 has **10 C2S** opcodes (`1,4,7,18,20,27,34,38,99,102`) and **39 S2C** opcodes. `[17, 110]` (`kSubAssistCancelReq`, 4 B) is a **Synaptix-custom** C2S extension (already in `PacketCodecs.cpp`); retail ZoneServer disconnects on unknown `[17, 110]` unless server-patched.

| Dir | Opcode | Handler & `.c` Line | Wire Size | Exact Packed Layout |
|---|---|---|---:|---|
| C2S | `[17, 1]` | `sub_57EAE0` `.c:345889` | 16 B | `@0 u16 forceItemSerial, @2 u8 dstId, @3 u16 dstIdx, @5 u32 dstSerial, @9 u8 pad, @10 u16 domainCrc[3]` (Cast Force) |
| S2C | `[17, 2]` | `sub_57EBF0` `.c:345930` | 1 B | `@0 u8 errCode` (Cast Force self result) |
| S2C | `[17, 3]` | `sub_57EC90` `.c:345956` | 17 B | `@0 u8 err, @1 u8 forceIdx, @2 u8 lv, @3 u8 srcId, @4 u16 srcIdx, @6 u32 srcSerial, @10 u8 dstId, @11 u16 dstIdx, @13 u32 dstSerial` (Force broadcast) |
| C2S | `[17, 4]` | `sub_57ED40` `.c:345986` | 15 B | `@0 u8 skillIdx, @1 u8 dstId, @2 u16 dstIdx, @4 u32 dstSerial, @8 u8 pad, @9 u16 domainCrc[3]` (Cast Skill) |
| S2C | `[17, 5]` | `sub_57EEB0` `.c:346040` | 1 B | `@0 u8 errCode` (Cast Skill self result) |
| S2C | `[17, 6]` | `sub_57EF50` `.c:346065` | 17 B | `@0 u8 err, @1 u8 srcId, @2 u16 srcIdx, @4 u32 srcSerial, @8 u8 dstId, @9 u16 dstIdx, @11 u32 dstSerial, @15 u8 skillIdx, @16 u8 lv` (Skill broadcast) |
| C2S | `[17, 7]` | `sub_57F000` `.c:346094` | 16 B | `@0 u16 classSkillIdx, @2 u8 dstId, @3 u16 dstIdx, @5 u32 dstSerial, @9 u8 pad, @10 u16 domainCrc[3]` (Cast Class Skill) |
| S2C | `[17, 8]`/`[17, 9]` | `sub_57F110`/`sub_57F1B0` | 1 B / 17 B | Class Skill self result / broadcast (`@15 u16 classSkillIdx`) |
| S2C | `[17, 10]` | `sub_57F770` `.c:346382` | 25 B | **Covered.** `@0 u8 contType, @1 u16 effectBit (code<<12\|idx), @3 u16 durSec, @5 u32 casterSerial, @9 char casterName[16]` |
| S2C | `[17, 11]` | `sub_57F850` `.c:346404` | 6 B | **Covered.** `@0 u16 effectBit, @2 u32 targetSerial` (Buff/Debuff remove) |
| S2C | `[17, 12..14, 114]` | `sub_57F970/9A0/9D0/A00` | 2 B each | `SetFP` (`12`), `SetHP` (`13`), `SetSP` (`14`), `SetDP` (`114`) (`u16` retail / `u32` Stat Uncap) |
| S2C | `[17, 15]` | `sub_57FA30` `.c:346451` | 14 B | `@0 u8 err, @1 u8 table, @2 u16 itemIdx, @4 u32 durOrQty, @8 u16 itemSerial, @10 u32 lvBit` (Skill-made item) |
| S2C | `[17, 16]`/`[17, 17]` | `sub_57FB30`/`sub_57FB80` | 7 B each | `[17,16]`: `@0 u8 objId, @1 u16 idx, @3 u32 serial` (Clear all effects); `[17,17]`: `@0 u8 objId, @1 u32 serial, @5 u16 effectBit` |
| C2S | `[17, 18]`/`[17, 20]` | `sub_57FC30`/`sub_57FF90` | var / 4 B | Guard Tower build (`[17,18]`, `@0 u16 kitSerial, @2 i16 pos[3], @8 u16 kitIdx, @10 u16 crc[3], @16 u8 matCnt, ...`) & destroy (`[17,20]`, `u32 towerSerial`) |
| S2C | `[17, 19,21,22,23,30]` | `sub_57FE80..5802B0` | 7/3/4/10/10 B | Guard Tower build res (`19`), destroy res (`21`), HP update (`22`, `@0 u16 serial, @2 u16 hp10k`), complete (`23`), rebuild (`30`) |
| S2C | `[17, 24]`/`[17, 25]` | `sub_580C50`/`sub_580CD0` | var / 5 B | Buff duration sync list (`[17,24]`: `@0 u8 cnt, cnt×{u16 bit, i16 sec}`) & single buff refresh (`[17,25]`) |
| S2C | `[17, 26]`/`[17, 31]` | `sub_580D30`/`sub_580DB0` | 10 B / 16 B | Stealth/link VFX (`[17,26]`: `@0 u32 monSerial, @4 u32 plrSerial, @8 u16 eff`; `[17,31]`: generic two-object link) |
| C2S | `[17, 27]`/`[17, 38]` | `sub_5806B0`/`sub_5816D0` | 16 B / 6 B | Trap deploy (`[17,27]`) & Trap disarm (`[17,38]`) -> S2C `[17,28,29,39,231]` |
| S2C | `[17, 32,33,35]` / C2S `[17, 34]` | `sub_580E40..581230` | 1/19/5 / 3 B | Party/Guild Recall invite (`[17,33]`: `@0 u16 idx, @2 char callerName[17]`), accept C2S `[17,34]` (`@0 u16 idx, @2 u8 bAccept`), results (`32,35`) |
| S2C | `[17, 36]`/`[17, 37]` | `sub_581610`/`sub_581690` | 7 B / 4 B | `[17,36]` other/race buff (`@0 u8 type, @1 u16 effBit, @3 u32 plrSerial`); `[17,37]` clear buff (`@0 u32 flag`) |
| C2S | `[17, 99]`/`[17, 102]` | `sub_57F260`/`sub_57F4C0` | 16 B / 14 B | Bullet/Rune skill cast (`[17,99]`/`[17,102]`) -> S2C `[17,100,101,103,104]` |
| S2C | `[17, 43]`/`[17, 45]` | `sub_581420`/`sub_5815E0` | 1 B each | Skill error code (`43`), unlock movement/casting flag (`45`) |

---

## 10. Verified `sub_XXXXXX` Symbol Claims Summary (for `@lead-qa-tsv`)

- **Siege (`28`)**: `0x00572520`, `0x00572550`, `0x00572600`, `0x00572660`, `0x005726D0`, `0x00572740`, `0x00572770`, `0x005727F0`.
- **Summon/Animus (`22`)**: `0x005718D0`, `0x00571900`, `0x00571A20`, `0x00571AA0`, `0x00571BE0`, `0x00571C10`, `0x00571D50`, `0x00571DF0`, `0x00571E50`, `0x00571EB0`, `0x00571FE0`, `0x00572080`, `0x00572120`, `0x00572180`.
- **Unit/MAU (`23`)**: `0x00572A70`, `0x00572AA0`, `0x00572C60`, `0x00572CB0`, `0x00572F80`, `0x00572FD0`, `0x00573140`, `0x00573340`, `0x005733D0`, `0x00573550`, `0x005735E0`, `0x005737C0`, `0x00573850`, `0x005738C0`, `0x005739B0`, `0x00573AC0`, `0x00573B90`, `0x00573BF0`, `0x00573C60`, `0x00573CB0`, `0x00573D00`, `0x00573D80`, `0x00573DD0`, `0x00573E30`, `0x00573EF0`, `0x00573F40`, `0x00573FA0`, `0x00574000`.
- **TransportShip (`33`)**: `0x00561CD0`, `0x00561DD0`, `0x005620A0`, `0x005620F0`, `0x00562180`.
- **BossSms (`52`)**: `0x00595CD0`, `0x00595D00`, `0x00595DB0`, `0x00595E90`, `0x00595EF0`, `0x00595F20`, `0x00595F80`.
- **Event (`11`)**: `0x00584140`, `0x00584170`, `0x00584510`, `0x00584690`, `0x00584830`, `0x00584970`, `0x00584A10`, `0x00584B50`, `0x00584BB0`, `0x00584CE0`, `0x00585320`, `0x005853A0`, `0x005853F0`, `0x00585430`, `0x005854F0`, `0x00585530`, `0x00585560`, `0x00585590`, `0x00585840`, `0x005858B0`, `0x00585910`, `0x00585980`.
- **Notify (`59`)**: `0x00596150`, `0x005962D0`, `0x005963C0`, `0x00596460`, `0x005964B0`, `0x00596620`, `0x005966A0`, `0x005967E0`, `0x00596930`, `0x00596A70`, `0x00596AB0`, `0x00596B40`, `0x00596BC0`.
- **Billing (`29`)**: `0x00595460`, `0x00595490`, `0x00595640`, `0x005959B0`, `0x00595AA0`, `0x00595C00`.
- **Assist (`17`)**: `0x0057E440`, `0x0057E470`, `0x0057EAE0`, `0x0057EBF0`, `0x0057EC90`, `0x0057ED40`, `0x0057EEB0`, `0x0057EF50`, `0x0057F000`, `0x0057F110`, `0x0057F1B0`, `0x0057F770`, `0x0057F850`, `0x0057F970`, `0x0057F9A0`, `0x0057F9D0`, `0x0057FA00`, `0x0057FC30`, `0x0057FE80`, `0x0057FF90`, `0x00580040`, `0x005800E0`, `0x005801A0`, `0x005806B0`, `0x005807A0`, `0x00580C50`, `0x00580CD0`, `0x00581100`, `0x005811C0`, `0x00581610`.
