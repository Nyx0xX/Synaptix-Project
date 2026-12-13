# Wave 4 Native Network Processors — Byte-Exact Wire Specification (`RF_Online_415.bin.c`)

- **Authority Hierarchy**:
  - **Tier-1 (Authoritative)**: `Client/00. OriginalSource (IDA)/RF_Online_415.bin.c` (AoP 4.15 native client decompilation).
  - **Tier-2 (Cross-Check Only)**: `.aether/Specs/` — tagged `[C]` (confirmed match), `[A]` (amended/contradicted by Tier-1), or `[N]` (no Tier-2 spec; Tier-1 only).
- **Framing**: All packets below use the standard 4-byte native header (`#pragma pack(push, 1)`):
  `{ uint16_t wSize; uint8_t byType; uint8_t bySubType; }` where `wSize = 4 + bodyLen`.
  All offsets (`@0`, `@1`, …) are **body-relative** (after the 4-byte header). Little-endian, `#pragma pack(push, 1)` throughout.
- **Key Discovery — 2nd Password / UILock (`CGUILock*`)**:
  - `CNetMsgProcessor_Security` (`byType = 96`, `sub_5A8660` `.c:369867`) is a 1-case stub (`[96,1]` returns `1`).
  - All native **2nd-Password / UILock** packets (`CGUILockCreate`, `CGUILockLogin`, `CGUILockChangePasswd`, `CGUILockForgetPasswd`) live inside **`CNetMsgProcessor_ItemArrangement` (`byType = 13`, `[13,127..137]`)** — documented in §1.3 below.
  - SynaptixGuard's custom Item Lock mod (`.aether/Specs/Done - Item Lock/research_reverse_engineering.md`) uses custom opcode `[85,17]` (`0x1155`) outside native AoP 4.15 (`[C]`), while confirming `[13,16]` (`AlterItemSlotRequest`) and `[12,4]` (`SellStoreRequest`).

---

## Summary Table — Wave 4 Final Wire Gaps

| # | Processor Class | `byType` | Dispatcher (`sub_XXXXXX`) | `.c` Line | Sender (`sub_XXXXXX`) | Wave-4 Scope | Tier-2 Tag |
|---|---|---|---|---|---|---|---|
| 1 | `CNetMsgProcessor_ItemArrangement` | `13` | `sub_569CE0` | `333809` | `sub_569CB0` | Split/merge/slot/hotbar/combat-mode/gesture/rankings + **UILock `[13,127..137]`** | `[C]` Item Lock (`[13,16]`) |
| 2 | `CNetMsgProcessor_Journal` | `24` | `sub_587FA0` | `351599` | `sub_587F70` | Full `[24,1..21,49,50,111]` (reward choice, NPC quest list, abort, timed quest) | `[N]` |
| 3 | `CNetMsgProcessor_ItemTrade` (Store) | `12` | `sub_577120` | `341681` | `sub_5770F0` | Store list `[12,8/9]`, buy/sell `[12,1..5]`, exchange `[12,10..15]`, stock `[12,17..23]` | `[C]` Item Lock (`[12,4]`) |
| 4 | `CNetMsgProcessor_Position` | `4` | `sub_59E130` | `364609` | `sub_59E100` | C2S `[4,19,26,28,31..33,39,42]` + S2C `[4,20..43,125,166..180]` (fixpos/portal/follow) | `[N]` |
| 5 | `CNetMsgProcessor_Guild` | `27` | `sub_58C6F0` | `354522` | `sub_58C6C0` | `[27,40..126]` Guild Battle/Scramble, Guild Room, Master Election, Alliance/Manage | `[N]` |
| 6 | `CNetMsgProcessor_Event` | `11` | `sub_584170` | `349199` | `sub_584140` | Class Change `[11,5..9]`, Class Init/PvP Reset `[11,24..37]`, Points, Monster `[11,151..154]` | `[N]` |
| 7 | `CNetMsgProcessor_Security` | `96` | `sub_5A8660` | `369867` | *(none)* | `[96,1]` anti-cheat stub (returns `1`) | `[N]` |

---

## 1. `CNetMsgProcessor_ItemArrangement` (`byType = 13`) + UILock `[C]/[N]`

- **Dispatcher**: `sub_569CE0` (`.c:333809..333971`, 47 S2C cases), **Sender**: `sub_569CB0` (`.c:333803`, wraps `sub_55F830(13, sub, src, size)`).

### 1.1 Inventory / Storage / Hotbar / Mode / Gesture / Ranking C2S (`byType = 13`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `2` | `sub_56A8A0` | `334292` | `6` | `@0 u8 bySrcStore; @1 u16 wSrcSerial; @3 u8 byPad; @4 u16 wDstSerial` (`0xFFFF`) | Move item <-> Force storage (`3`) |
| `4` | `sub_56A760` | `334231` | `6` | `@0 u8 bySrcStore; @1 u16 wSrcSerial; @3 u8 byPad; @4 u16 wDstSerial` (`0xFFFF`) | Move item <-> Animus/Bullet storage (`4`) |
| `6` | `sub_56A580` | `334146` | `3` | `@0 u16 wItemSerial; @2 u8 bySplitQty` | Split bag stack |
| `8` | `sub_56A660` | `334184` | `5` | `@0 u16 wSrcSerial; @2 u16 wDstSerial; @4 u8 byMoveQty` | Merge bag stack |
| `12` | `sub_56A210` | `333989` | `3` | `@0 u16 wItemSerial; @2 u8 bySplitQty` | Split extended/alt stack |
| `14` | `sub_56A3B0` | `334062` | `5` | `@0 u16 wSrcSerial; @2 u16 wDstSerial; @4 u8 byMoveQty` | Merge extended/alt stack |
| `16` | `sub_56AD70` | `334525` | `1 + 6*N` (`N<=100`) | `@0 u8 byCount; @1 SlotMove[N]` where `SlotMove = { u8 byStorage(0=inv,2=emb); u32 dwSerial; u8 byClientSlot; }` (`sub_56B110`: `601-6*(100-N)`) | Alter item slot layout `[C]` |
| `17` | `sub_56B150` | `334640` | `2 + 4*N` (`N<=50`) | `@0 u8 byActivePage; @1 u8 byCount; @2 LinkSlot[N]` where `LinkSlot = { u8 bySlotIdx(0..49); u8 byLinkType; u16 wLinkKey; }` (`sub_56B3E0`: `202-4*(50-N)`) | Hotbar / LinkBoard save |
| `18` | `sub_56A9E0` | `334353` | `3` | `@0 u8 byListType; @1 u8 byParam; @2 u8 byPage` | Request Buddy/Social list |
| `21` | `sub_56B880` | `334909` | `2` | `@0 u8 byCombatMode` (`0`=peace, `1`=combat); `@1 u8 bySubFlag` | Toggle Combat / Peace mode |
| `22` | `sub_56B9A0` | `334969` | `1` | `@0 u8 byGestureId` | Play character emote/gesture |
| `25` | `sub_56B420` | `334717` | `56` (`0x38`) | `@0 u32 chatCfg[2]; @8 u32 chat2[2]; @16 u32 hudCfg[2]; @24 u32 optCfg[2]; @32 u32 eqCfg; @36 u8 extra[20]` | Save client UI/chat options |
| `26` | `sub_56B4C0` | `334747` | `8` | `@0 u8 bIsKeeper; @1 u8 byObjId; @2 u16 wObjIdx; @4 u32 dwObjSerial` | Query selected target HP/info |
| `28` | `sub_56B610` | `334809` | `1` | `@0 u8 byPad` | Refresh target HP |
| `30/31/32` | `sub_56B7F0`/`820`/`850` | `334876`+ | `1` | `@0 u8 bEnable` (`0`/`1`) | Toggle auto-loot / trade-block / party-block |
| `35` | `sub_56BBB0` | `335056` | `1` | `@0 u8 bEnable` | Toggle race chip HUD |
| `37`/`39` | `sub_56BBF0`/`56BE50` | `335067`/`335128` | `5` | `@0 u32 dwVersion; @4 u8 byTab` | Query PvP / Race ranking board |
| `106` | `sub_56C9B0` | `335417` | `8` | `@0 u8 byMarkType; @1 u8 byObjId; @2 u16 wObjIdx; @4 u32 dwObjSerial` | Set Patriarch target beacon |
| `108` | `sub_56CAF0` | `335467` | `1` | `@0 u8 byMarkType` | Clear Patriarch target beacon |
| `113` | `sub_56CE50` | `335590` | `9` | `@0 u8 byPingType; @1 f32 fWorldX; @5 f32 fWorldZ` | Tactical minimap ping |
| `120` | `sub_56D250` | `335757` | `1` | `@0 u8 byCandidateIdx` | Patriarch vote submit |
| `145` | `sub_56E6D0` | `336499` | `1` | `@0 u8 byPad` | Query fatigue / bonus-time status |

### 1.2 Core S2C Handlers (`byType = 13`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `3`/`5` | `sub_56A900`/`56A7C0` | `334311`/`334250` | `1` | `@0 u8 byErr` (`0`=ok) | Force/Animus storage move result |
| `7`/`13` | `sub_56A5E0`/`56A270` | `334165`/`334008` | `7` | `@0 u8 byErr; @1 u16 wOrigSerial; @3 u8 byOrigRem; @4 u16 wNewSerial; @6 u8 byNewQty` | Split stack result |
| `9`/`15` | `sub_56A6E0`/`56A430` | `334206`/`334084` | `7` | `@0 u8 byErr; @1 u16 wSrcSerial; @3 u8 bySrcRem; @4 u16 wDstSerial; @6 u8 byDstQty` | Merge stack result |
| `19` | `sub_56AA30` | `334368` | `3` | `@0 u8 byListType; @1 u8 byPage; @2 u8 byOp` (`0`=open, `1`=clear) | Buddy list open/clear |
| `20` | `sub_56AAB0` | `334402` | `5 + wLen` | `@0 u8 byType; @1 u8 byState; @2 u8 byPage; @3 u16 wDataLen; @5 u8 entries[]` | Buddy list packed string entries |
| `23` | `sub_56B9E0` | `334982` | `5` | `@0 u32 dwPlayerSerial; @4 u8 byGestureId` | Broadcast player gesture |
| `24` | `sub_56AD30` | `334513` | `1` | `@0 u8 byState` | Buddy status flag |
| `27` | `sub_56B530` | `334774` | `11` | `@0 u8 byErr; @1 u8 bKeeper; @2 u8 byObjId; @3 u32 dwSerial; @7 u16 wHpRate10k; @9 u8 byFlag9; @10 u8 byFlag10` | Target HP/info reply |
| `29` | `sub_56B640` | `334819` | `8` | `@0 u8 byPad; @1 u8 byObjId; @2 u32 dwSerial; @6 u16 wHpRate10k` (`hpRatio = wHpRate10k / 10000.0`) | Target HP update |
| `33`/`34` | `sub_56BAA0`/`56BB60` | `335013`/`335040` | `6`/`0` | `[13,33]`: `@0 u16 wChipHp10k[3]` (Bell/Cora/Acc); `[13,34]`: hide HUD | Race Chip HP bar |
| `38`/`40`/`41` | `sub_56BC30`/`BE90`/`C0C0` | `335080`+ | `var`/`5` | `[13,38]` (`36B` entries + self `@367`), `[13,40]` (`23B` entries + self `@237`), `[13,41]` (`@0 u32 ver; @4 u8 tab`) | Ranking tables |
| `100`/`112` | `sub_56C100`/`56C260` | `335196`/`335240` | `5+2*N`/`5+3*N` | `@0 u32 dwTargetSerial; @4 u8 byBuffCnt; @5 { u16 wPackedCode(hi4=type,lo12=idx); [u8 byLv]; }[N]` | Target active buffs |
| `101`/`102`/`105`/`123` | `sub_56C3A0`..`C800` | `335275`+ | `var` | Race Council/Patriarch roster (`221B`), Tax pool (`u64+name`), 10×65B notices, War ratio (`10B`) | Council & War HUD |
| `107`/`109`/`110`/`114` | `sub_56CA00`..`CE90` | `335433`+ | `20`/`1`/`19`/`16` | Target beacon add/del/update & minimap ping (`@0 err, @1 type, @2..3 flags, @4 f32[3]`) | Tactical radar & pings |
| `116..122` | `sub_56D070`..`D370` | `335677`+ | `var` | Patriarch election candidate/vote/tax/result notices | Election notices |
| `124`/`125`/`126` | `sub_56D4F0`/`D7B0`/`D820` | `335870`+ | `24`/`0`/`12` | `[13,124]`: `@0 u32 kills; @4 u32 deaths; @8 f64 pvpPt; @16 f64 tempPt`; `[13,126]`: `@0 u32 serial; @4 f64 deltaPt` | PvP Kill/Death/Point HUD |
| `143`/`144`/`146`/`147`/`149` | `sub_56E530`..`E950` | `336439`+ | `14`/`8`/`1`/`var` | Fatigue/PC-Cafe bonus state (`[13,146]`: `@0 u32 bDone; @4 u32 dwRemainSec`) | Fatigue & event notices |

### 1.3 2nd-Password / UILock (`CGUILock*`, `[13,127..137]`) `[N]`

| Dir | Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|---|
| C2S | `127` | `sub_56DB40` | `336081` | `44` (`0x2C`) | `@0 char szPassword[13]; @13 char szConfirmPw[13]; @26 u8 byHintIdx; @27 char szHintAns[17]` | Create 2nd password (`CGUILockCreate`) |
| S2C | `128` | `sub_56DBD0` | `336101` | `2` | `@0 u8 byErr` (`0`=ok); `@1 u8 byHintIdx` | Create lock password result |
| C2S | `129` | `sub_56DC30` | `336117` | `33` (`0x21`) | `@0 char szPassword[33]` (`sub_56F6B0` `strcpy_s(..., 0x21)`) | Certify / unlock (`CGUILockLogin`) |
| S2C | `130` | `sub_56DCB0` | `336138` | `2` | `@0 u8 byErr` (`0`=ok, `1`/`2`/`4`=fail); `@1 u8 byFailCount` | Certify result (`UILock User Certify Result`) |
| C2S | `131` | `sub_56DE10` | `336190` | `57` (`0x39`) | `@0 char szOldPw[13]; @13 char szNewPw[13]; @26 char szConfirmPw[13]; @39 u8 byHintIdx; @40 char szHintAns[17]` | Change 2nd password (`CGUILockChangePasswd`) |
| S2C | `132` | `sub_56DEB0` | `336212` | `1` | `@0 u8 byErr` (`0`=ok) | Change lock password result |
| S2C | `133` | `sub_56DA50` | `336043` | `4` | `@0 u8 bHasLock; @1 u8 byFailCount; @2 u8 byHintIdx; @3 u8 byHintFailCount` | Initial lock state (`UILock Inform Request`) |
| C2S | `134` | `sub_56DF30` | `336233` | `17` (`0x11`) | `@0 char szHintAns[17]` | Forget password hint submit (`CGUILockForgetPasswd`) |
| S2C | `135` | `sub_56DFA0` | `336248` | `15` | `@0 u8 byErr` (`0`=ok, `1`/`3`/`5`=fail); `@1 u8 byHintFailCount; @2 char szPassword[13]` | Recovered password reply |
| C2S | `136` | `sub_56E110` | `336300` | `17` (`0x11`) | `@0 char szHintAns[17]` | Verify/reset hint |
| S2C | `137` | `sub_56E180` | `336315` | `2` | `@0 u8 byErr` (`0`=ok, `1`/`3`/`5`=fail); `@1 u8 byHintFailCount` | Verify/reset hint result |

---

## 2. `CNetMsgProcessor_Journal` (`byType = 24`) `[N]`

- **Dispatcher**: `sub_587FA0` (`.c:351599..351656`, 13 S2C cases), **Sender**: `sub_587F70` (`.c:351590`).

### 2.1 C2S Packets (`byType = 24`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `9` | `sub_588790` | `351870` | `3` | `@0 u8 byQuestSlot; @1 u8 byActIndex; @2 u8 byRewardChoiceIdx` | Select quest reward / confirm step |
| `10` | `sub_588A20` | `351995` | `4` | `@0 u32 dwQuestCode` | Quest accept/trigger A |
| `11` | `sub_588A50` | `352005` | `4` | `@0 u32 dwQuestCode` | Quest complete/trigger B |
| `14` | `sub_588A80` | `352015` | `1` | `@0 u8 byQuestSlot` | Quest event step ack |
| `17` | `sub_5888A0` | `351924` | `8` | `@0 u32 dwNpcSerial; @4 u32 dwQuestIdx` | Accept quest from NPC list |
| `20` | `sub_588B20` | `352042` | `4` | `@0 u32 dwNpcSerial` | Request NPC available quest list |
| `49` | `sub_5887D0` | `351883` | `1` | `@0 u8 byQuestSlot` | Give up / abort active quest |

### 2.2 S2C Packets (`byType = 24`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1`/`111` | `sub_588180`/`5882D0` | `351657`/`351695` | `4` | `@0 u8 byQuestSlot; @1 u8 byQuestType; @2 u16 wQuestIdx` | Insert new quest into journal |
| `2` | `sub_588420` | `351733` | `5` | `@0 u8 byQuestSlot; @1 u32 dwRemainSec` | Timed quest countdown sync |
| `4` | `sub_588490` | `351740` | `0` | *(no-op)* | Reserved |
| `5` | `sub_5884B0` | `351746` | `1` | `@0 u8 byQuestSlot` | Quest completed (clears or opens finish dialog) |
| `6` | `sub_5885C0` | `351794` | `4` | `@0 u8 byQuestSlot; @1 u8 byActIndex; @2 u16 wProgressCount` | Objective counter update |
| `7` | `sub_588610` | `351810` | `2` | `@0 u8 byFailReason` (`<=4` or `6`=msg); `@1 u8 byQuestSlot` | Quest failed / expired |
| `8` | `sub_5886C0` | `351842` | `1` | `@0 u8 byQuestSlot` | Quest reward choice ready (opens select dialog) |
| `15` | `sub_588AB0` | `352026` | `3` | `@0 u8 byTableCode` (`byte_AA5D10[]`); `@1 u16 wItemIndex` | Quest item granted chat notice |
| `18` | `sub_588950` | `351957` | `1` | `@0 u8 bSuccess` (`1`=ok, `0`=fail) | NPC quest accept reply |
| `19` | `sub_5889D0` | `351982` | `1 + var` | `@0 u8 byQuestSlot; @1 u8 timerState[]` | Quest timer state sync |
| `21` | `sub_588B50` | `352052` | `1 + 4*N` | `@0 u8 byCount; @1 u32 dwQuestIdx[N]` | NPC available quest list |
| `50` | `sub_588800` | `351894` | `1` | `@0 u8 byQuestSlot` (`0xFF`=abort failed) | Quest give-up / abort result |

---

## 3. `CNetMsgProcessor_ItemTrade` — NPC Store & Currency Exchange (`byType = 12`) `[C]/[N]`

- **Dispatcher**: `sub_577120` (`.c:341681..341729`, 10 S2C cases), **Sender**: `sub_5770F0` (`.c:341672`).

### 3.1 C2S Packets (`byType = 12`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_577380` | `341767` | `9 + 6*N` (`N<=100`) | `@0 u32 dwStoreIdx; @4 u8 byCount; @5 u32 dwNpcSerial; @9 BuyEntry[N]` (`{ u8 byStoreSlot; u32 dwItemIdx; u8 byQty; }`, `sub_5775A0`: `609-6*(100-N)`) | Buy cart from NPC store |
| `4` | `sub_577BE0` | `342094` | `9 + 4*N` (`N<=100`) | `@0 u32 dwStoreIdx; @4 u8 byCount; @5 u32 dwNpcSerial; @9 SellEntry[N]` (`{ u8 byStorage; u16 wSerial; u8 byQty; }`, `sub_577D90`: `409-4*(100-N)`) | Sell cart to NPC store `[C]` |
| `8` | `sub_577270` | `341730` | `0` | *(empty)* | Request map NPC store list |
| `10` | `sub_5781B0` | `342311` | `4` | `@0 u32 dwDalantAmount` | Exchange Dalant -> Gold |
| `11` | `sub_5781F0` | `342325` | `4` | `@0 u32 dwGoldAmount` | Exchange Gold -> Dalant |
| `17` | `sub_577A10` | `342013` | `4` | `@0 u32 dwNpcSerial` | Query NPC limited-stock counts |
| `19` | `sub_578480` | `342422` | `0` | *(empty)* | Request rental/buff store list |
| `21` | `sub_5784E0` | `342437` | `5` | `@0 u32 dwGoodsIndex; @4 u8 byOption` | Buy buff/rental store item |
| `23` | `sub_5785B0` | `342482` | `0` | *(empty)* | Close buff/rental store |

### 3.2 S2C Packets (`byType = 12`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `2` | `sub_5775E0` | `341859` | `50 + 7*N` | `@0 u32 dwDalant; @4 u32 dwGold; @8 u32 dwP8; @12 u32 dwP12; @16 u32 dwPvpPt; @20 u32 dwP20; @24 u32 dwPt[3]; @36 u32 dwP36; @40 u32 dwP40; @44 u32 dwP44; @48 u8 byPad; @49 u8 byCount; @50 Bought[N]` (`{ u16 wNewSerial; u8 byCsMethod; u32 dwCsEndTime; }`) | Buy success + new balances & serials |
| `3` | `sub_577940` | `341989` | `29` | `@0 u32 dwDalant; @4 u32 dwGold; @8 f64 dPvpPt; @16 u32 dwPt[3]; @28 u8 byErr` | Buy failure + resynced balances |
| `5` | `sub_577DD0` | `342164` | `19` | `@0 u8 bSuccess` (`1`=ok); `@1 u32 dwDalant; @5 u32 dwGold; @9 u32 dwStoreP9; @13 u32 dwStoreP13; @17 u8 byPad; @18 u8 byErr` | Sell result |
| `9` | `sub_5772A0` | `341737` | `1 + 16*N` | `@0 u8 byStoreCnt; @1 StorePos[N]` (`{ u32 dwStoreIdx; f32 fPos[3]; }`) | Map NPC store positions |
| `13` | `sub_578230` | `342339` | `9` | `@0 u8 byErr` (`0`=ok); `@1 u32 dwNewDalant; @5 u32 dwNewGold` | Currency exchange result |
| `14` | `sub_578300` | `342363` | `72` | `@0 u8 byRaceHistory[3][24]` (`12 × u16` history per race) | Exchange rate graph history |
| `15` | `sub_578350` | `342379` | `21` | `@0 u8 bSkipRaceRates; @1 f32 fGoldRate; @5 f32 fDalantRate; @9 u16 wTaxRate; @11 u16 wRaceRate[3]; @17 f32 fFeeRate` | Current currency exchange rates |
| `18` | `sub_577A50` | `342026` | `5 + 6*N` | `@0 u32 dwNpcSerial; @4 u8 byCount; @5 Stock[N]` (`{ u32 dwItemSlotKey; u8 byPad; u8 byRemainStock; }`) | Limited-stock update & open shop |
| `20` | `sub_5784B0` | `342428` | `1 + var` | `@0 u8 byPad; @1 u8 buffGoodsList[]` | Buff/rental store catalog |
| `22` | `sub_578520` | `342452` | `1` | `@0 u8 byErr` (`0`=ok, `1`/`2`=err) | Buff/rental purchase result |

---

## 4. `CNetMsgProcessor_Position` (`byType = 4`) — Wave 4 Extended `[N]`

- **Dispatcher**: `sub_59E130` (`.c:364609..364744`, 37 S2C cases), **Sender**: `sub_59E100` (`.c:364603`).

### 4.1 Extended C2S Packets (`byType = 4`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `19` | `sub_5A0790` | `365827` | `16` (`0x10`) | `@0 u32 dwMoveSeq; @4 f32 fCurPos[3]` *(XOR-obfuscated via `sub_553EB0(..., key+19)`)* | Player stop movement (`PlayerStop_clzo`) |
| `26` | `sub_5A1010` | `366114` | `2` | `@0 u16 wPortalIndex` | Enter base portal (`GotoBaseportalRequest`) |
| `28` | `sub_5A1210` | `366191` | `17` (`0x11`) | `@0 char szTargetName[17]` | Warp/goto avatar by name (`GotoAvatorRequest`) |
| `31` | `sub_5A15A0` | `366339` | `1` | `@0 u8 byMoveType` (`0`=walk, `1`=run) | Change move mode (`MoveTypeChangeRequest`) |
| `32` | `sub_5A1610` | `366363` | `4` | `@0 u32 dwParam` | Follow / mode action A |
| `33` | `sub_5A1650` | `366373` | `4` | `@0 u32 dwParam` | Follow / mode action B |
| `39` | `sub_5A1EC0` | `366721` | `4` | `@0 u32 dwTargetSerial` | Portal/follow target query |
| `42` | `sub_5A1FD0` | `366765` | `1` | `@0 u8 byPad` | Limit-map exit to base portal |

### 4.2 Extended S2C Packets (`byType = 4`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `20` | `sub_5A0940` | `365876` | `10` | `@0 u32 dwSerial; @4 i16 sPos[3]` | Stop / snap correction |
| `21` | `sub_5A0A20` | `365917` | `41` | `@0 u16 wIdx; @2 u32 dwSerial; @6 u16 wEqIdx; @8 u8 byRace; @9 i16 sCur[3]; @15 i16 sTar[2]; @19 u16 wHp; @21 u64 qwState1; @29 u64 qwState2; @37 u16 wSpd; @39 u8 byMode; @40 u8 byGvgSide` | Player full fixpos |
| `22` | `sub_5A0BB0` | `365967` | `22` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 u16 wHp; @10 i16 sCur[3]; @16 i16 sTar[2]; @20 u16 wFlags` | Monster fixpos |
| `24` | `sub_5A0D60` | `366019` | `29` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sCur[3]; @14 i16 sTar[2]; @18 u8 byLv; @19 u16 wHp; @21 u32 dwMasterSerial; @25 f32 fSpeed` | Animus fixpos |
| `25` | `sub_5A0FB0` | `366097` | `12` | `@0 u32 dwSerial; @4 u64 qwStateFlag` | Player status flag 1 update |
| `27` | `sub_5A10D0` | `366147` | `8` | `@0 u8 byErr; @1 u8 byMapCode; @2 i16 sPos[3]` | Base portal warp result |
| `29` | `sub_5A1290` | `366206` | `15` | `@0 u8 byErr; @1 u8 byMapCode; @2 f32 fPos[3]; @14 u8 byWarpMode` | Goto avatar warp result |
| `30` | `sub_5A1420` | `366269` | `11` | `@0 u8 byObjId; @1 u32 dwSerial; @5 i16 sPos[3]` | Break stop (forced stop) |
| `34` | `sub_5A1690` | `366383` | `1` | `@0 u8 byState` | Local player state sync |
| `35` | `sub_5A16F0` | `366399` | `5` | `@0 u32 dwTowerSerial; @4 u8 byState` | Guard tower state update |
| `40` | `sub_5A1EF0` | `366731` | `1` | `@0 u8 byErrCode` (`30`/`31`=special msg) | Follow/portal failure notice |
| `41` | `sub_5A21F0` | `366850` | `12` | `@0 u32 dwSerial; @4 u64 qwStateFlagEx` | Player status flag 2 (ex) update |
| `43` | `sub_5A2080` | `366800` | `8` | `@0 u8 byErr; @1 u8 byMapCode; @2 i16 sPos[3]` | Limit-map forced base warp |
| `125` | `sub_5A0E80` | `366063` | `18` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sCur[3]; @14 i16 sTar[2]` | Holy Stone Keeper (`objId=6`) fixpos |
| `166` | `sub_5A0480` | `365718` | `21` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sPos[3]; @14 u8 byRace; @15 u8 byState; @16 u8 byHpByte; @17 u32 dwOwnerId` | Holy Stone (`objId=5`) fixpos |
| `167` | `sub_5A05A0` | `365759` | `14` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sPos[3]` | Static Keeper (`objId=6`) fixpos |
| `168` | `sub_5A0090` | `365560` | `22` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sPos[3]; @14 u16 wBuildSec; @16 u32 dwMasterSerial; @20 u8 byState; @21 u8 byRace` | Guard Tower (`objId=7`) fixpos |
| `170` | `sub_5A1750` | `366416` | `33` | `@0 u16 wRecIdx; @2 u32 dwSerial; @6 u32 dwOwner; @10 char szName[17]; @27 i16 sPos[3]` | Auto-Mine / Gate box (`tbl=23`) fixpos |
| `171` | `sub_5A1A40` | `366532` | `14` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 i16 sPos[3]` | Trap (`tbl=20`) fixpos |
| `172`/`173` | `sub_5A1B70`/`5A1CA0` | `366576`/`366630` | `5` | `@0 u32 dwGateIdx; @4 u8 bActive` (`0`=open, `1`=barrier VFX `0x11FF1007`) | Battle gate barrier open/close |
| `174`/`175` | `sub_5A1DD0`/`5A19E0` | `366684`/`366516` | `4`/`5` | `[4,174]`: `@0 u32 dwGateIdx`; `[4,175]`: `@0 u32 dwGateIdx; @4 u8 bySide` | Battle gate VFX & side owner |
| `177` | `sub_59FA80` | `365345` | `14` | `@0 u32 dwSerial; @4 i16 sCur[3]; @10 i16 sTar[2]` | Keeper (`objId=6`) move |
| `180` | `sub_5A18E0` | `366477` | `16` | `@0 u16 wRecIdx; @2 u16 wIdx; @4 u32 dwSerial; @8 u16 wHp; @10 i16 sPos[3]` | Nuclear / Special Object (`objId=10`) fixpos |

---

## 5. `CNetMsgProcessor_Guild` (`byType = 27`) — Wave 4 `[27,40..126]` `[N]`

- **Dispatcher**: `sub_58C6F0` (`.c:354522..354804`, 88 S2C cases), **Sender**: `sub_58C6C0` (`.c:354513`).

### 5.1 Wave-4 C2S Packets (`byType = 27`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `47` | `sub_590550` | `356527` | `5` | `@0 u8 byMode; @1 u32 dwParam` | Request Guild Battle list/info |
| `50` | `sub_591AA0` | `357252` | `6` | `@0 u32 dwTargetGuildSerial; @4 u8 byMapIdx; @5 u8 byOption` | Challenge guild to Guild Battle |
| `56` | `sub_590D00` | `356772` | `1` | `@0 u8 byPad=0` | Cancel Guild Battle request |
| `58` | `sub_591AF0` | `357267` | `6` | `@0 u32 dwChallengerGuildSerial; @4 u8 byAccept; @5 u8 byOption` | Reply to Guild Battle challenge |
| `62` | `sub_5912D0` | `356963` | `1` | `@0 u8 byPad` | Guild Battle ready / enter |
| `70`/`73` | `sub_592950`/`592910` | `357776`/`357766` | `4` | `@0 u32 dwTargetOrGoalId` | Guild Battle scramble / respawn action |
| `71` | `sub_591FD0` | `357436` | `6` | `@0 u16 wGoalIdx; @2 u32 dwParam` | Capture / score goal in Guild Battle |
| `102` | `sub_593110` | `358064` | `5` (`sub_593150`) | `@0 u32 dwRoomId; @4 u8 byRoomType` | Rent / query Guild Room |
| `104` | `sub_5931F0` | `358112` | `4` (`sub_593230`) | `@0 u32 dwRoomId` | Enter Guild Room |
| `113` | `sub_593550` | `358248` | `91` (`0x5B`) | `@0 u8 byCount` (`<=5`); `@1 Entry[5]` (`{ char szName[17]; u8 byRank; }` = `18B × 5`) | Submit Committee / Master Election slate |
| `115` | `sub_5936F0` | `358310` | `1` | `@0 u8 byPage` | Query Guild Election / Committee status |
| `123` | `sub_593E60`/`594220` | `358600`/`358731` | `17` (`0x11`) | `@0 u8 byOpCode` (`0`=manage, `1`=expel/opt, `2`=grade, `3`=emblem, `4`=alliance, `5`=honor/vote); `@1 u32 dwParams[4]` | Unified Guild Manage / Alliance / Vote command |

### 5.2 Wave-4 S2C Packets (`byType = 27`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `40` | `sub_58D040` | `354844` | `25` | `@0 u32 dwGuildSerial; @4 u8 byGrade; @5 u32 dwEmblemBack; @9 u32 dwEmblemMark; @13 u32 dwWin; @17 u32 dwLose; @21 u32 dwDraw` | Guild grade/emblem/record update |
| `41` | `sub_58EB90` | `355717` | `var` | `@0 u16 wRsv; @2 u8 byCnt; @3` var entries (`u8 nameLen, char[], f64 dDalant, f64 dGold, f64 balD, f64 balG, u32 time`) | Guild money I/O history |
| `42` | `sub_58D160` | `354879` | `4` | `@0 u32 dwGuildSerial` | Guild dissolved / removed |
| `43` | `sub_58E060` | `355293` | `3 + 7*N` | `@0 u16 wRsv; @2 u8 byCnt; @3 { u32 dwSerial; u8 byMap; u8 pad; u8 byClass; }[N]` | Guild online member list |
| `44`/`45`/`46` | `sub_58E150`/`1D0`/`250` | `355327`+ | `7`/`4`/`7` | `@0 u32 dwSerial; [@4 u8 byMap; @5 u8 pad; @6 u8 byClass]` | Member login / logout / map-change |
| `49` | `sub_5905A0` | `356540` | `112 + 23*N` | `@0 u8 p0; @1 u8 p1; @2 u32 dwSerial; @6 u32 dwScore; @10 u8 byFlagCnt; @11 u8 flags[100]; @111 u8 byCnt; @112 { char name[17]; u8 lv; u8 cls; u32 serial; }[N]` | Guild Battle roster/status |
| `51`/`52` | `sub_5908A0`/`590990` | `356633`/`356668` | `4`/`427` | `[27,52]`: `@0 u32 ver; @4 u8 tab; @5 u8 page; @6 u8 maxP; @7 u8 bSelf; @8 u8 cnt; @9 Entry[10]` (`38B` each); `@389 SelfEntry` (`38B`) | Guild Battle ranking board |
| `53`/`54`/`55`/`57` | `sub_591B40`..`0D40` | `357282`+ | `18`/`18`/`17`/`1` | `@0 u8 byErr` (`0`=ok, `170`/`172`=decline); `@1 char szGuildName[17]` | Battle challenge / reply / prompt |
| `59`/`60`/`61` | `sub_590D80`..`0FC0` | `356790`+ | `4`/`3`/`211` | `[27,61]`: `@0 u32 ver; @4..10 header[7]; @11 ScheduleEntry[4]` (`40B` each) + self `@171` (`40B`) | Guild Battle schedule table |
| `64` | `sub_591390` | `357001` | `53` | `@0 char szGuildA[17]; @17 char szGuildB[17]; @34 u32 scoreA; @38 u32 scoreB; @42 u32 killA; @46 u32 killB; @50 u8 t[3]` | Battle scoreboard sync |
| `68`/`84` | `sub_5916A0`/`592B40` | `357115`/`357844` | `40` | `@0 u8 bySide; @1 u32 sA; @5 u32 sB; @9 u32 kA; @13 u32 kB; @17 u8 t[3]; @20 u32 goalA; @24 u32 goalB; @28 u32 subGoals[3]` | Battle start / rejoin HUD + map markers |
| `69`/`72`/`74`/`75` | `sub_591E30`..`24A0` | `357374`+ | `4`/`40`/`58`/`11` | Goal capture (`[27,69]` gate VFX), battle goal/score updates (`[27,72/74/75]`) | Scramble goal & score ticks |
| `76`/`77`/`78`/`79` | `sub_592500`..`2810` | `357624`+ | `34`/`34`/`34`/`9` | Battle win/lose/draw (`char guildA[17], char guildB[17]`), `[27,79]` (`@0 u8 byWinSide; @1 f64 dReward`) | Battle completion & reward |
| `80..83`/`85..93` | `sub_592990`..`4350` | `357786`+ | `9`/`4`/`var` | Minimap ally/enemy icons (`@0 i16 x; @2 i16 z; @4 u8 side; @5 u32 serial`), 60s warn, global ticker `[27,88/89]` (`@0 u8 code; @1 char g1[17]; @18 char g2[17]`) | Live battle radar & broadcasts |
| `100`/`103`/`105`/`107`/`110` | `sub_5930D0`..`3410` | `358053`+ | `5`/`3`/`15`/`11`/`1` | Guild Room: `[27,103]` (`@0 u8 res(10/3=ok); @2 u8 state`), `[27,105]` enter (`@0 res(10); @2 map; @5 i16 pos[3]; @11 u32 time`), `[27,107]` exit (`@0 res(10); @1 map; @4 i16 pos[3]`) | Guild Room rent/enter/exit |
| `112`/`114`/`116`/`117`/`119` | `sub_5934B0`..`3B00` | `358224`+ | `var` | `[27,112]` (`@0 u8 cnt; @6+47*i`), `[27,114]` (`1B err`), `[27,116]` (`@0 u8 s0; @1 u8 s1; @2 u8 cnt; @3+35*i`), `[27,117]` (`1B res`), `[27,119]` (`47B` stride) | Election / Committee sync |
| `120`/`121`/`122`/`124`/`125`/`126` | `sub_593D10`..`41F0` | `358504`+ | `6`/`0`/`5`/`1`/`18`/`1` | Election timer, guild disband (`[27,121]`), member grade (`[27,122]`: `@0 u8 grade; @1 u32 serial`), manage ack (`[27,124]`), alliance/vote (`[27,125]`: `@0 u8 ok; @1 char[17]`), flag (`[27,126]`) | Guild governance & alliance |

---

## 6. `CNetMsgProcessor_Event` (`byType = 11`) — Wave 4 Extended `[N]`

- **Dispatcher**: `sub_584170` (`.c:349199..349313`, 32 S2C cases), **Sender**: `sub_584140` (`.c:349190`).

### 6.1 C2S Packets (`byType = 11`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `6` | `sub_584B50` | `349540` | `3` | `@0 u16 wNewClassIdx; @2 u8 byRewardItemChoice` | Class Change request (Lv30/40) |
| `24` | `sub_585B00` | `350127` | `1` | `@0 u8 byBaseClassIdx` | Class Initialize / Reset confirm |
| `26` | `sub_585A60` | `350096` | `1` | `@0 u8 byPad=0` | Request Class Initialize fee/eligibility |
| `28` | `sub_585BB0` | `350159` | `1` | `@0 u8 byPad=0` | Request PvP point reset |
| `33` | `sub_585D60` | `350234` | `9` | `@0 u32 dwItemOrSkillId; @4 u8 bySlotData[5]` | Skill/Stat/Item mastery upgrade |

### 6.2 S2C Packets (`byType = 11`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_584510` | `349314` | `5` | `@0 u32 dwPlayerSerial; @4 u8 byNewLevel` | Level up (`40` triggers unlock notice; `56`/`61` limit-map exit) |
| `2` | `sub_584690` | `349369` | `8` | `@0 u16 wHp; @2 u16 wFp; @4 u16 wSp; @6 u16 wDp` | Recover HP/FP/SP/DP |
| `3`/`133` | `sub_584830`/`584970` | `349429`/`349477` | `6`/`2` | `[11,3]`: `@0 u16 wMaxHp; @2 u16 wMaxFp; @4 u16 wMaxSp`; `[11,133]`: `@0 u16 wMaxDp` | Max HP/FP/SP & Max DP |
| `4` | `sub_584A10` | `349497` | `4` | `@0 u32 dwExpMicro` (`expPct = dwExpMicro / 1000000.0`) | EXP progress update |
| `5` | `sub_584A70` | `349507` | `0` | *(empty)* | Prompt Class Change UI (when tier `< 3`) |
| `7` | `sub_584BB0` | `349557` | `1` | `@0 u8 byErr` (`0`=ok, `1..5`=error) | Class Change result |
| `8` | `sub_584CE0` | `349610` | `4` | `@0 u32 dwPlayerSerial` | Broadcast Class Change VFX |
| `9` | `sub_584D30` | `349622` | `23` | `@0 u8 byTableCode; @1 u16 wItemIdx; @3 u32 dwDurOrQty; @7 u32 dwMaxDur; @11 u32 dwLvBit; @15 u16 wNewSerial; @17 u8 pad; @18 u8 byCsMethod; @19 u32 dwCsEndTime` | Class Change reward item grant |
| `10`/`11`/`15` | `sub_5853F0`/`430`/`4F0` | `349887`+ | `8`/`9`/`8` | `[11,10]`: `f64 dContrib`; `[11,11]`: `@0 f64 dPvpPt; @8 u8 byMode(1/2)`; `[11,15]`: `f64 dVal` | Contribution & PvP points |
| `12`/`13`/`14` | `sub_585530`/`560`/`590` | `349927`+ | `2`/`4`/`2` | `[11,12]`: `u16 wSp`; `[11,13]`: `f32 fVal`; `[11,14]`: `u16 wHp` | Direct SP/stat/HP set |
| `17`/`18` | `sub_585840`/`5858B0` | `350040`/`350056` | `1`/`2` | `[11,17]`: `@0 u8 byPvpGrade`; `[11,18]`: `@0 u16 wPvpRank` | PvP grade (caste) & rank |
| `19` | `sub_585910` | `350072` | `9` | `@0 u8 byPad; @1 u32 dwGold; @5 u32 dwDalant` | Money sync (note Gold `@1`, Dalant `@5`) |
| `20` | `sub_585980` | `350080` | `8` | `@0 i16 sResist[4]` (clamped `[-200, 200]`) | Elemental resistances (Fire/Aqua/Terra/Wind) |
| `25`/`27`/`29` | `sub_585B60`/`AB0`/`C00` | `350112`+ | `1`/`4`/`2` | `[11,25]`: `u8 err` (ClassInit res); `[11,27]`: `u32 dwFee` (ClassInit check); `[11,29]`: `@0 u8 err; @1 u8 param` (PvP reset res) | Class Init & PvP Reset replies |
| `30`/`32`/`34`/`35` | `sub_585CA0`..`5F00` | `350196`+ | `4`/`4`/`1`/`8` | `[11,30]`: `f32`; `[11,32]`: `u32`; `[11,34]`: `u8 err`; `[11,35]`: `u8 equipWarn[8]` | Bonus/Mastery/Equip break alerts |
| `36`/`37` | `sub_585320`/`5853A0` | `349864`/`349879` | `5`/`12` | `[11,36]`: `@0 u8 byPtIdx(0..2); @1 u32 dwVal`; `[11,37]`: `u32 dwPt[3]` | Special currency/point sync |
| `151` | `sub_5855C0` | `349945` | `6` | `@0 u32 dwMonSerial; @4 u16 wStatusBits` | Monster status bitmask update |
| `152` | `sub_5856A0` | `349974` | `5` | `@0 u32 dwMonSerial; @4 u8 byDirByte` (`deg = byDirByte * 1.4117647 + 180.0`) | Monster facing direction |
| `153` | `sub_585720` | `349990` | `8` | `@0 u32 dwMonSerial; @4 i32 dwTargetSerial` (`-1`=clear) | Monster aggro target |
| `154` | `sub_585790` | `350012` | `9` | `@0 u32 dwMonSerial; @4 u8 byMode` (`0`=chat, `1`=emotion); `@5 u16 wId; @7 u16 wLineIdx` | Monster chat / emotion |

---

## 7. Verified `sub_XXXXXX` Symbol Claims Matrix (For Stage 3 `symbol_claims.tsv`)

All addresses and `.c` line numbers below were directly inspected in `Client/00. OriginalSource (IDA)/RF_Online_415.bin.c`:

| Symbol | `.c` Line | Role |
|---|---|---|
| `sub_569CB0` / `sub_569CE0` | `333803` / `333809` | `CNetMsgProcessor_ItemArrangement` (`byType=13`) send / dispatch |
| `sub_56A210` / `sub_56A270` / `sub_56A3B0` / `sub_56A430` | `333989` / `334008` / `334062` / `334084` | ItemArrangement `[13,12..15]` alt split / merge |
| `sub_56A580` / `sub_56A5E0` / `sub_56A660` / `sub_56A6E0` | `334146` / `334165` / `334184` / `334206` | ItemArrangement `[13,6..9]` bag split / merge |
| `sub_56A760` / `sub_56A7C0` / `sub_56A8A0` / `sub_56A900` | `334231` / `334250` / `334292` / `334311` | ItemArrangement `[13,2..5]` force/animus storage move |
| `sub_56AD70` / `sub_56B110` / `sub_56B150` / `sub_56B3E0` | `334525` / `334633` / `334640` / `334710` | ItemArrangement `[13,16/17]` alter item slots & hotbar links |
| `sub_56B420` / `sub_56B4C0` / `sub_56B530` / `sub_56B880` / `sub_56B9A0` / `sub_56B9E0` | `334717` / `334747` / `334774` / `334909` / `334969` / `334982` | ItemArrangement `[13,25/26/27/21/22/23]` UI cfg / target HP / combat mode / gesture |
| `sub_56DA50` / `sub_56DB40` / `sub_56DBD0` / `sub_56DC30` / `sub_56DCB0` | `336043` / `336081` / `336101` / `336117` / `336138` | UILock `[13,133/127/128/129/130]` inform / create / certify |
| `sub_56DE10` / `sub_56DEB0` / `sub_56DF30` / `sub_56DFA0` / `sub_56E110` / `sub_56E180` | `336190` / `336212` / `336233` / `336248` / `336300` / `336315` | UILock `[13,131/132/134/135/136/137]` change pw / forget / reset |
| `sub_587F70` / `sub_587FA0` | `351590` / `351599` | `CNetMsgProcessor_Journal` (`byType=24`) send / dispatch |
| `sub_588180` / `sub_588420` / `sub_5884B0` / `sub_5885C0` / `sub_588610` / `sub_5886C0` | `351657` / `351733` / `351746` / `351794` / `351810` / `351842` | Journal `[24,1/2/5/6/7/8]` insert / timer / complete / progress / fail / reward |
| `sub_588790` / `sub_5887D0` / `sub_588800` / `sub_5888A0` / `sub_588950` / `sub_588B20` / `sub_588B50` | `351870` / `351883` / `351894` / `351924` / `351957` / `352042` / `352052` | Journal `[24,9/49/50/17/18/20/21]` reward choice / abort / NPC quest list |
| `sub_5770F0` / `sub_577120` | `341672` / `341681` | `CNetMsgProcessor_ItemTrade` Store (`byType=12`) send / dispatch |
| `sub_577270` / `sub_5772A0` / `sub_577380` / `sub_5775E0` / `sub_577940` | `341730` / `341737` / `341767` / `341859` / `341989` | Store `[12,8/9/1/2/3]` store list & buy cart |
| `sub_577A10` / `sub_577A50` / `sub_577BE0` / `sub_577DD0` | `342013` / `342026` / `342094` / `342164` | Store `[12,17/18/4/5]` limited stock & sell cart |
| `sub_5781B0` / `sub_5781F0` / `sub_578230` / `sub_578300` / `sub_578350` | `342311` / `342325` / `342339` / `342363` / `342379` | Store `[12,10/11/13/14/15]` currency exchange & rates |
| `sub_59E100` / `sub_59E130` | `364603` / `364609` | `CNetMsgProcessor_Position` (`byType=4`) send / dispatch |
| `sub_5A0090` / `sub_5A0480` / `sub_5A05A0` / `sub_5A0790` / `sub_5A0A20` / `sub_5A0BB0` / `sub_5A0D60` / `sub_5A0E80` | `365560` / `365718` / `365759` / `365827` / `365917` / `365967` / `366019` / `366063` | Position `[4,168/166/167/19/21/22/24/125]` entity fixpos & stop |
| `sub_5A1010` / `sub_5A10D0` / `sub_5A1210` / `sub_5A1290` / `sub_5A1420` / `sub_5A15A0` / `sub_5A1FD0` / `sub_5A2080` | `366114` / `366147` / `366191` / `366206` / `366269` / `366339` / `366765` / `366800` | Position `[4,26/27/28/29/30/31/42/43]` portal / goto / break-stop / move-mode |
| `sub_58C6C0` / `sub_58C6F0` | `354513` / `354522` | `CNetMsgProcessor_Guild` (`byType=27`) send / dispatch |
| `sub_58D040` / `sub_5905A0` / `sub_590990` / `sub_590FC0` / `sub_591390` / `sub_5916A0` | `354844` / `356540` / `356668` / `356878` / `357001` / `357115` | Guild `[27,40/49/52/61/64/68]` emblem / battle roster / rank / schedule / start |
| `sub_591AA0` / `sub_591AF0` / `sub_591FD0` / `sub_592010` / `sub_592230` / `sub_592500` | `357252` / `357267` / `357436` / `357449` / `357529` / `357624` | Guild `[27,50/58/71/72/74/76]` battle challenge / goal / win |
| `sub_593110` / `sub_593170` / `sub_5931F0` / `sub_593250` / `sub_593330` | `358064` / `358085` / `358112` / `358131` / `358162` | Guild Room `[27,102/103/104/105/107]` rent / enter / exit |
| `sub_5934B0` / `sub_593550` / `sub_593720` / `sub_593E60` / `sub_594050` | `358224` / `358248` / `358321` / `358600` / `358673` | Guild Election & Manage `[27,112/113/116/123/125]` |
| `sub_584140` / `sub_584170` | `349190` / `349199` | `CNetMsgProcessor_Event` (`byType=11`) send / dispatch |
| `sub_584A70` / `sub_584B50` / `sub_584BB0` / `sub_584CE0` / `sub_584D30` | `349507` / `349540` / `349557` / `349610` / `349622` | Event `[11,5/6/7/8/9]` Class Change prompt / req / res / VFX / reward |
| `sub_585A60` / `sub_585AB0` / `sub_585B00` / `sub_585B60` / `sub_585BB0` / `sub_585C00` / `sub_585D60` | `350096` / `350112` / `350127` / `350144` / `350159` / `350175` / `350234` | Event `[11,26/27/24/25/28/29/33]` Class Init / PvP Reset / Mastery |
| `sub_5855C0` / `sub_5856A0` / `sub_585720` / `sub_585790` | `349945` / `349974` / `349990` / `350012` | Event `[11,151..154]` monster status / dir / target / chat |
| `sub_5A8660` | `369867` | `CNetMsgProcessor_Security` (`byType=96`) stub (`[96,1]` returns `1`) |
