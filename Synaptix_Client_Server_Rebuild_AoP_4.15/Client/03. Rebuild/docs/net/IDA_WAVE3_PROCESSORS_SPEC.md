# Wave 3 Native Network Processors — Byte-Exact Wire Specification (`RF_Online_415.bin.c`)

- **Authority Hierarchy**:
  - **Tier-1 (Authoritative)**: `Client/00. OriginalSource (IDA)/RF_Online_415.bin.c` (AoP 4.15 native client decompilation).
  - **Tier-2 (Cross-Check Only)**: `.aether/Specs/` — tagged `[C]` (confirmed match), `[A]` (amended/contradicted by Tier-1), or `[N]` (no Tier-2 spec; Tier-1 only).
- **Framing**: All packets below use the standard 4-byte native header (`#pragma pack(push, 1)`):
  `{ uint16_t wSize; uint8_t byType; uint8_t bySubType; }` where `wSize = 4 + bodyLen`.
  All offsets below (`@0`, `@1`, …) are **body-relative** (after the 4-byte header). Little-endian, `#pragma pack(push, 1)` throughout.
- **Currency Helpers (Verified Tier-1)**: `sub_41A6B0(avatar, dwDalant)` sets Dalant; `sub_41A670(avatar, dwGold)` sets Gold; `sub_415160(avatar, byRace)` checks local player race (`0`=Bellato, `1`=Cora, `2`=Accretia).

---

## Summary Table — 9 Wave 3 Processors

| # | Processor Class | `byType` | Dispatcher (`sub_XXXXXX`) | `.c` Line | Sender (`sub_XXXXXX`) | S2C Cases | C2S Senders | Tier-2 Tag |
|---|---|---|---|---|---|---|---|---|
| 1 | `CNetMsgProcessor_Party` | `16` | `sub_55F940` | `327499` | `sub_55F910` | 21 | 10 | `[C]` Party Size Expansion |
| 2 | `CNetMsgProcessor_Trunk` | `34` | `sub_56F7B0` | `337093` | `sub_56F780` | 12 | 13 | `[N]` |
| 3 | `CNetMsgProcessor_ItemTrade` (P2P) | `18` | `sub_5786D0` | `342520` | `sub_5786A0` | 18 | 8 | `[N]` |
| 4 | `CNetMsgProcessor_ItemTrade` (UTS/Auction) | `30` | `sub_5799A0` | `343343` | `sub_579970` | 17 | 7 | `[C]` Auction House |
| 5 | `CNetMsgProcessor_HSKQuest` | `25` | `sub_586B60` | `350813` | `sub_586B30` | 19 | 1 | `[N]` |
| 6 | `CNetMsgProcessor_Item` | `7` | `sub_5648F0` | `330434` | `sub_5648C0` | 48 | 31 | `[N]` |
| 7 | `CNetMsgProcessor_Resource` | `14` | `sub_588D90` | `352134` | `sub_588D60` | 27 | 22 | `[N]` |
| 8 | `CNetMsgProcessor_BattleDungeon` | `35` | `sub_562370` | `329100` | `sub_562340` | 21 | 2 | `[N]` |
| 9 | `CNetMsgProcessor_CashShop` | `57` | `sub_574770` | `340205` | `sub_574740` | 7 | 2 | `[N]` |

---

## 1. `CNetMsgProcessor_Party` (`byType = 16`) `[C]`

- **Dispatcher**: `sub_55F940` (`.c:327499..327615`), **Sender**: `sub_55F910` (`.c:327490`).
- **Tier-2 Cross-Check** (`Planned - Party Size Expansion/research_reverse_engineering.md`): `[C]` Confirmed — `sub_55FF80` (`[16,7]`) dynamically loops `byListNum` (`@1`) with 23-byte stride `{ u16 wIndex, u32 dwSerial, char szName[17] }`; native `CGUIPartyWindow` holds 7 remote-member slots (8 players total).

### 1.1 C2S Packets (`byType = 16`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_55FBD0` | `327622` | `2` | `@0 u16 wDstIndex` | Invite target by object index |
| `3` | `sub_55FD70` | `327700` | `6` | `@0 u16 wBossIndex; @2 u32 dwBossSerial` | Accept party invite |
| `4` | `sub_55FDC0` | `327716` | `2` | `@0 u16 wBossIndex` | Apply to join target's party |
| `6` | `sub_55FF30` | `327788` | `6` | `@0 u16 wAppIndex; @2 u32 dwAppSerial` | Leader accepts join application |
| `9` | `sub_560100` | `327889` | `0` | *(empty)* | Leave current party |
| `11` | `sub_5601B0` | `327928` | `4` | `@0 u32 dwTargetSerial` | Leader kicks member |
| `15` | `sub_5602E0` | `327993` | `4` | `@0 u32 dwNewLeaderSerial` | Transfer party leadership |
| `17` | `sub_560370` | `328027` | `1` | `@0 u8 bLock` (`0`=unlock, `1`=lock) | Toggle party lock |
| `28` | `sub_560580` | `328150` | `1` | `@0 u8 byLootShareMode` | Change loot share mode |
| `31` | `sub_560960` | `328336` | `17` | `@0 char szTargetName[17]` | Remote invite by character name |
| `34` | `sub_560D90` | `328530` | `7` | `@0 u8 byAccept; @1 u16 wBossIndex; @3 u32 dwBossSerial` | Reply to remote invite `[16,33]` |

### 1.2 S2C Packets (`byType = 16`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `2` | `sub_55FC10` | `327636` | `6` | `@0 u16 wBossIndex; @2 u32 dwBossSerial` | Incoming party invite prompt |
| `5` | `sub_55FE00` | `327730` | `6` | `@0 u16 wAppIndex; @2 u32 dwAppSerial` | Incoming join application prompt |
| `7` | `sub_55FF80` | `327804` | `2 + 23*N` | `@0 u8 byLootMode; @1 u8 byListNum; @2 PartyMemberEntry[N]` where entry = `{ u16 wIndex; u32 dwSerial; char szName[17]; }` (`23B`) | Full member list on join `[C]` |
| `8` | `sub_560040` | `327848` | `24` | `@0 u32 dwSerial; @4 char szName[17]; @21 u8 byLootMode; @22 u16 wIndex` | New member joined broadcast |
| `10` | `sub_560130` | `327900` | `5` | `@0 u32 dwSerial` (`0xFF`=err); `@4 u8 bDisconnect` | Member left / disconnected |
| `12` | `sub_5601E0` | `327942` | `4` | `@0 u32 dwSerial` (`0xFF`=err) | Member kicked |
| `14` | `sub_560270` | `327969` | `1` | `@0 u8 bSuccess` | Party disbanded |
| `16` | `sub_560310` | `328007` | `4` | `@0 u32 dwNewLeaderSerial` (`0xFF`=err) | Leadership transferred |
| `18` | `sub_5603A0` | `328041` | `1` | `@0 u8 byLock` (`0xFF`=err) | Party lock result |
| `19` | `sub_5603D0` | `328056` | `17 + 3*B` | `@0 u32 dwSerial; @4 u16 wMaxHp; @6 u16 wHp; @8 u16 wMaxFp; @10 u16 wFp; @12 u16 wMaxSp; @14 u16 wSp; @16 u8 byLv; @17 u8 byMap; @18 i16 sPos[2]; @22 u8 byBuffCnt; @23 Buff[B]` (`3B` each) | Full member status sync |
| `20` | `sub_560420` | `328076` | `8` | `@0 u32 dwSerial; @4 u16 wMaxHp; @6 u16 wHp` | Member HP update |
| `21` | `sub_560450` | `328088` | `8` | `@0 u32 dwSerial; @4 u16 wMaxFp; @6 u16 wFp` | Member FP update |
| `22` | `sub_560480` | `328100` | `8` | `@0 u32 dwSerial; @4 u16 wMaxSp; @6 u16 wSp` | Member SP update |
| `23` | `sub_5604B0` | `328112` | `5` | `@0 u32 dwSerial; @4 u8 byLv` | Member level update |
| `24` | `sub_5604E0` | `328123` | `9` | `@0 u32 dwSerial; @4 u8 byMapCode; @5 i16 sPosX; @7 i16 sPosZ` | Member map/position update |
| `25` | `sub_560510` | `328135` | `0` | *(no-op stub)* | Member max-stat reserved |
| `26` | `sub_560520` | `328139` | `8` | `@0 u32 dwSerial; @4 u8 bAdd; @5 u8 byEffectCode; @6 u16 wEffectIdx` | Member buff add/remove |
| `27` | `sub_560550` | `328144` | `4` | `@0 u32 dwExpGain` (or party exp info) | Party XP notification |
| `29` | `sub_5605B0` | `328164` | `1` | `@0 u8 byLootShareMode` | Loot share mode updated |
| `30` | `sub_5605E0` | `328179` | `8` | `@0 u32 dwLooterSerial; @4 u8 byTableCode; @5 u16 wItemIndex; @7 u8 byAmount` | Party member looted item |
| `32` | `sub_5609C0` | `328359` | `1` | `@0 u8 byErrCode` (`0`=sent, non-zero=fail reason) | Remote invite result |
| `33` | `sub_560BD0` | `328447` | `23` | `@0 u16 wBossIndex; @2 u32 dwBossSerial; @6 char szBossName[17]` | Incoming remote invite prompt |
| `66` | `sub_560DF0` | `328549` | `1` | `@0 u8 byNoticeCode` | Party system notice |

---

## 2. `CNetMsgProcessor_Trunk` (`byType = 34`) `[N]`

- **Dispatcher**: `sub_56F7B0` (`.c:337093..337165`), **Sender**: `sub_56F780` (`.c:337084`).
- **Storage IDs**: Standard Trunk = `5`, Extended Trunk = `7`, Inventory = `0`.

### 2.1 C2S Packets (`byType = 34`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_56F930` | `337170` | `31` (`0x1F`) | `@0 char szPassword[13]; @13 u8 byHintIdx; @14 char szHintAns[17]` | Create bank password |
| `3` | `sub_56FA60` | `337219` | `13` (`0x0D`) | `@0 char szPassword[13]` | Login / open trunk |
| `5` | `sub_570230` | `337574` | `44` (`0x2C`) | `@0 char szOldPw[13]; @13 char szNewPw[13]; @26 u8 byHintIdx; @27 char szHintAns[17]` | Change trunk password |
| `7` | `sub_570540` | `337722` | `1` | `@0 u8 byPad` | Buy additional trunk slot page |
| `9` | `sub_5706C0` | `337795` | `6` | `@0 u32 dwItemSerial; @4 u8 bySlotIdx; @5 u8 byStorageCode` (`5`/`7`) | Reorder item inside trunk |
| `10` | `sub_570740` | `337817` | `7` | `@0 u16 wSrcSerial; @2 u16 wDstSerial; @4 u16 wQty; @6 u8 byStorageCode` | Merge stack inside trunk |
| `12` | `sub_5708A0` | `337882` | `7` | `@0 u16 wSrcSerial; @2 u16 wDstSlotOrSerial; @4 u16 wQty; @6 u8 byStorageCode` | Split stack inside trunk |
| `14` | `sub_570980` | `337933` | `5` | `@0 u8 bySrcStore; @1 u8 byDstStore; @2 u16 wItemSerial; @4 u8 byDstSlot` | Move item inv <-> trunk |
| `15` | `sub_5709C0` | `337953` | `6` | `@0 u8 bySrcStore; @1 u16 wSrcSerial; @3 u8 byDstStore; @4 u16 wDstSerial` | Swap item inv <-> trunk |
| `16` | `sub_570E90` | `338219` | `8` | `@0 u8 bySrcStore; @1 u16 wSrcSerial; @3 u8 byDstStore; @4 u16 wDstSerial; @6 u16 wQty` | Stack-move inv <-> trunk |
| `18` | `sub_570F40` | `338248` | `9` | `@0 u8 bDeposit` (`1`=deposit, `0`=withdraw); `@1 u32 dwDalant; @5 u32 dwGold` | Money deposit / withdraw |
| `20` | `sub_571110` | `338340` | `1` | `@0 u8 byPad` | Request password hint index |
| `22` | `sub_5711D0` | `338381` | `17` | `@0 char szHintAns[17]` | Submit hint answer to recover password |
| `24` | `sub_571350` | `338451` | `1` | `@0 u8 byPad` | Close trunk / ext-trunk check |

### 2.2 S2C Packets (`byType = 34`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `2` | `sub_56F9D0` | `337195` | `5` | `@0 u8 byErr; @1 u32 dwNewDalant` | Create password result |
| `4` | `sub_56FB70` | `337265` | `3381` (`21 + 140*24`) | `@0 u8 byErr; @1 f64 dBankDalant; @9 f64 dBankGold; @17 u8 byStdItemCnt; @18 u8 byStdPages; @19 u8 byExtItemCnt; @20 u8 byExtPages; @21 TrunkItem[40] extItems; @981 TrunkItem[100] stdItems` | Full trunk contents (see 24B `TrunkItem` below) |
| `6` | `sub_5702E0` | `337608` | `1` | `@0 u8 byErr` | Change password result |
| `8` | `sub_570580` | `337735` | `6` | `@0 u8 byErr; @1 u8 byNewPages; @2 u32 dwNewDalant` | Extend standard trunk result |
| `11` | `sub_5707E0` | `337846` | `9` | `@0 u8 byErr; @1 u16 wSrcSerial; @3 u8 bySrcRem; @4 u8 pad[3]; @7 u16 wDstQty` | Merge result |
| `13` | `sub_570910` | `337907` | `9` | `@0 u8 byErr; @1 u16 wSrcSerial; @3 u16 wNewSerial; @5 u16 wSrcRem; @7 u16 wNewQty` | Split result |
| `17` | `sub_570A00` | `337974` | `6` | `@0 u8 byOpCode; @1 u8 byErr; @2 u32 dwNewDalant` | Move/swap/stack-move result |
| `19` | `sub_570FD0` | `338282` | `29` | `@0 u8 byErr; @1 f64 dBankDalant; @9 f64 dBankGold; @17 u32 dwInvDalant; @21 u32 dwInvGold; @25 u32 dwFee` | Money deposit/withdraw result |
| `21` | `sub_571150` | `338353` | `2` | `@0 u8 byErr; @1 u8 byHintIdx` | Password hint index response |
| `23` | `sub_571260` | `338406` | `14` | `@0 u8 byErr; @1 char szPassword[13]` | Recovered password response |
| `25` | `sub_571390` | `338464` | `1` | `@0 u8 byErr` | Trunk close / ext check result |
| `26` | `sub_571400` | `338491` | `3` | `@0 u8 byErr; @1 u8 byReserved; @2 u8 byAddedExtPages` | Extended trunk slot expansion result |

```cpp
#pragma pack(push, 1)
// 24-byte packed trunk slot entry used in S2C [34,4] (sub_56FB70, .c:337300..337360)
struct TrunkItemWire {
    uint16_t wSerial;       // +0  (v43[6*n+0] low16)
    uint8_t  byTableCode;   // +2  (BYTE2)
    uint16_t wItemIndex;    // +3  (unaligned u16)
    uint32_t dwDurOrQty;    // +5  (u8 qty if stackable, u32 dur/exp otherwise)
    uint32_t dwMaxDur;      // +9  (animus/unit extra param)
    uint8_t  byPad;         // +13
    uint32_t dwLvBit;       // +14 (upgrade/talic bitmask; BYTE2=slot/animus)
    uint8_t  byRace;        // +18 (sub_415160 race check)
    uint8_t  byCsMethod;    // +19 (1 or 2 = timed cash item)
    uint32_t dwCsEndTime;   // +20 (sub_473530)
}; // sizeof == 24
#pragma pack(pop)
```

---

## 3. `CNetMsgProcessor_ItemTrade` — P2P Trade (`byType = 18`) `[N]`

- **Dispatcher**: `sub_5786D0` (`.c:342520..342615`), **Sender**: `sub_5786A0` (`.c:342511`).
- **Security Seed**: S2C `[18,6]` (`sub_578E70`, `.c:342923`) caches a 16-byte `codeKey` at `this + 8` (`memcpy(v25 + 8, v24 + 14, 16)`); C2S `[18,22]` echoes those exact 16 bytes back on final confirm.

### 3.1 C2S Packets (`byType = 18`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_5788C0` | `342621` | `2` | `@0 u16 wTargetIndex` | Request P2P trade |
| `4` | `sub_578C30` | `342736` | `6` | `@0 u16 wAskerIndex; @2 u32 dwAskerSerial` | Accept incoming trade request |
| `7` | `sub_5790D0` | `342931` | `1` | `@0 u8 byPad` | Cancel active trade |
| `10` | `sub_579200` | `342990` | `1` | `@0 u8 byPad` | Lock trade offers |
| `13` | `sub_5792A0` | `343026` | `7` | `@0 u8 byStorageCode; @1 u32 dwItemSerial; @5 u8 byTradeSlot; @6 u8 byQuantity` | Add item to trade window |
| `16` | `sub_5794F0` | `343140` | `1` | `@0 u8 byTradeSlot` | Remove item from trade window |
| `19` | `sub_579610` | `343195` | `5` | `@0 u8 byCurrency` (`0`=Dalant, `1`=Gold); `@1 u32 dwAmount` | Set offered Dalant/Gold |
| `22` | `sub_579710` | `343242` | `16` (`0x10`) | `@0 u8 byCodeKey[16]` | Confirm/complete trade (echoes `[18,6]` key) |

### 3.2 S2C Packets (`byType = 18`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `2` | `sub_578910` | `342638` | `1` | `@0 u8 byErr` (`0`=sent, `1..6`=err) | Trade ask result |
| `3` | `sub_578A50` | `342694` | `6` | `@0 u16 wAskerIndex; @2 u32 dwAskerSerial` | Incoming trade request prompt |
| `5` | `sub_578CF0` | `342776` | `1` | `@0 u8 byErr` (`0`=ok, `1..6`=err) | Trade answer result |
| `6` | `sub_578E70` | `342844` | `30` | `@0 u16 wAskerIdx; @2 u32 dwAskerSerial; @6 u8 byAskerFreeSlots; @7 u16 wAnsIdx; @9 u32 dwAnsSerial; @13 u8 byAnsFreeSlots; @14 u8 byCodeKey[16]` | Trade session started + 16B key |
| `8` | `sub_579100` | `342941` | `1` | `@0 u8 byErr` (`0`=cancelled) | Local cancel result |
| `9` | `sub_5791C0` | `342976` | `0` | *(empty)* | Peer cancelled trade |
| `11` | `sub_579230` | `343000` | `1` | `@0 u8 byErr` (`0`=locked) | Local lock ack |
| `12` | `sub_579270` | `343016` | `0` | *(empty)* | Peer locked trade |
| `14` | `sub_579390` | `343069` | `1` | `@0 u8 byErr` (`0`=ok) | Local add-item ack |
| `15` | `sub_5793F0` | `343095` | `23` | `@0 u8 bySlot; @1 u8 byTableCode; @2 u16 wItemIdx; @4 u32 dwDur; @8 u32 dwMaxDur; @12 u32 dwLvBit; @16 u8 byQty; @17 u8 byPad; @18 u8 byCsMethod; @19 u32 dwCsEndTime` | Peer added item |
| `17` | `sub_579550` | `343159` | `1` | `@0 u8 byErr` (`0`=ok) | Local del-item ack |
| `18` | `sub_5795E0` | `343182` | `1` | `@0 u8 bySlot` | Peer removed item |
| `20` | `sub_579660` | `343211` | `1` | `@0 u8 byErr` (`0`=ok) | Local bet-money ack |
| `21` | `sub_5796B0` | `343227` | `5` | `@0 u8 byCurrency` (`0`=Dalant, `1`=Gold); `@1 u32 dwAmount` | Peer set money |
| `23` | `sub_579750` | `343256` | `1` | `@0 u8 byErr` (`0`=ok) | Local OK ack |
| `24` | `sub_5797A0` | `343272` | `0` | *(empty)* | Peer pressed OK |
| `25` | `sub_5797D0` | `343282` | `11` | `@0 u32 dwNewDalant; @4 u32 dwNewGold; @8 u16 wFirstSerial; @10 u8 bSuccess` | Trade completed! |
| `26` | `sub_579930` | `343326` | `0` | *(empty)* | Trade aborted / forced close |

---

## 4. `CNetMsgProcessor_ItemTrade` — UTS / Auction House (`byType = 30`) `[C]`

- **Dispatcher**: `sub_5799A0` (`.c:343343..343411`), **Sender**: `sub_579970` (`.c:343334`).
- **Tier-2 Cross-Check** (`Planned - Auction House/research_reverse_engineering.md`): `[C]` Confirmed — `[30,3]` register, `[30,9]` price update / sold notify, `[30,23/24]` tax query, `[30,28/29]` register ack/err, `[30,30/31]` buy cart (up to 10 items), `[30,32/33]` paginated search (10 items × 48B). Server enforces `dwPrice <= 2,000,000,000`, `dwRegTax = dwPrice / 1000`.

### 4.1 C2S Packets (`byType = 30`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `3` | `sub_579B90` | `343414` | `16` (`0x10`) | `@0 u8 byStorage; @1 u16 wItemSerial; @3 u8 byQty; @4 u8 byTableCode; @5 u16 wItemIdx; @7 u32 dwPrice; @11 u8 byTaxRate; @12 u32 dwNpcSerial` | Register single item `[C]` |
| `9` | `sub_579F30` | `343519` | `12` (`0x0C`) | `@0 u8 byStorage; @1 u16 wItemSerial; @3 u32 dwRegistSerial; @7 u32 dwNewPrice; @11 u8 byTaxRate` | Update listing price `[C]` |
| `11` | `sub_579E30` | `343471` | `7` | `@0 u8 byStorage; @1 u16 wItemSerial; @3 u32 dwRegistSerial` | Cancel active listing |
| `23` | `sub_57AD40` | `343943` | `0` | *(empty)* | Request current tax rate `[C]` |
| `30` | `sub_57BEF0` | `344292` | `93` (`0x5D`) | `@0 u8 byDiv; @1 u8 byClass; @2 u8 bySubClass; @3 u8 pad[5]; @8 u8 byCount` (`<=10`); `@9 BuyItem[10]` (`{ u32 dwRegistSerial; u32 dwPrice; }` = `80B`); `@89 u32 dwNpcSerial` | Buy up to 10 items `[C]` |
| `32` | `sub_57C550` | `344500` | `14` (`0x0E`) | `@0 u8 byDiv; @1 u8 byClass; @2 u8 bySubClass; @3 u8 bySortMode; @4 u16 wPage; @6 u32 dwVersion; @10 u32 dwNpcSerial` | Search/list page `[C]` |
| `34` | `sub_57BBA0` | `344200` | `152` (`0x98`) | `@0 u8 byCount` (`<=10`); `@1 u8 byTaxRate; @2 ReReg[10]` (`15B` each: `{ u8 store; u16 serial; u32 newPrice; u32 pad; u32 regSerial; }`) | Batch re-register expired listings |

### 4.2 S2C Packets (`byType = 30`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `6` | `sub_57ACF0` | `343922` | `1` | `@0 u8 byErr` | UTS state/close notice |
| `9` | `sub_57AAF0` | `343855` | `14` | `@0 u16 wItemSerial; @2 u32 dwSoldPrice; @6 u32 dwTax; @10 u32 dwNewDalant` | Seller item-sold notification `[C]` |
| `10` | `sub_579FF0` | `343554` | `20` | `@0 u8 byErr; @1 u8 pad; @2 u32 dwNewDalant; @6 u32 dwFee; @10 u16 pad2; @12 u32 dwNewPrice; @16 u32 dwRegistSerial` | Price update result |
| `12` | `sub_579EC0` | `343498` | `1` | `@0 u8 byErr` (`0`=ok) | Cancel listing result |
| `24` | `sub_57AD70` | `343955` | `26` | `@0 u8 byTaxRate; @1 u32 dwParam1; @5 u32 dwParam2; @9 char szPatriarchName[17]` | Tax rate info `[C]` |
| `25` | `sub_57AE20` | `343988` | `var` | Seller registered items list header/sync | Seller shelf sync |
| `26` | `sub_57AF60` | `344019` | `var` | Seller expired / unsold items sync | Unsold shelf sync |
| `27` | `sub_57B630` | `344108` | `var` | Re-register / batch state update | Shelf batch sync |
| `28` | `sub_57BDC0` | `344252` | `25` | `@0 u16 wItemSerial; @2 u32 dwPrice; @6 u32 dwRegistSerial; @10 u16 wSlot; @12 u8 pad[6]; @18 u32 dwNewDalant; @22 u16 wSplitSerial; @24 u8 bySplitRem` | Register success `[C]` |
| `29` | `sub_57BEA0` | `344278` | `1` | `@0 u8 byErr` | Register failure `[C]` |
| `31` | `sub_57C050` | `344354` | `10 + 22*N` (max `230`) | `@0 u8 byErr` (`0`/`0xFF`=ok, `52`=refresh); `@1 u32 dwRsv; @5 u32 dwNewDalant; @9 u8 byCount; @10 BuyRes[N]` (`22B` each, see struct below) | Buy result `[C]` |
| `33` | `sub_57C640` | `344536` | `19 + 48*N` (max `499`) | `@0 u8 byErr; @1 u16 wPage; @3 u16 wTotal; @5 u8 byDiv; @6 u8 byClass; @7 u8 bySubClass; @8 u8 pad; @9 u32 dwVersion; @13 u8 rsv[5]; @18 u8 byCount` (`<=10`); `@19 SearchEntry[N]` (`48B` each, see struct below) | Search list page `[C]` |
| `36` | `sub_57BD70` | `344236` | `1` | `@0 u8 byErr` | Re-register ack |
| `37` | `sub_57B7F0` | `344150` | `var` | Re-register per-item results | Batch re-reg results |
| `38` | `sub_57B4C0` | `344080` | `var` | Expired item return sync | Expired return |
| `39` | `sub_57B200` | `344050` | `var` | Unsold item list | Unsold list |
| `40` | `sub_57AF20` | `344006` | `1` | `@0 u8 byErr` | Shelf status notice |

```cpp
#pragma pack(push, 1)
// 48-byte entry in S2C [30,33] (sub_57C640, .c:344576..344609)
struct UtsSearchEntryWire {
    uint32_t dwRegistSerial;  // +0  (a1[48*i + 19])
    uint8_t  byPad4;          // +4  (a1[48*i + 23])
    uint16_t wItemIndex;      // +5  (a1[48*i + 24])
    uint32_t dwDurOrQty;      // +7  (a1[48*i + 26]; u8 qty if stackable)
    uint32_t dwMaxDur;        // +11 (a1[48*i + 30]; animus/unit extra)
    uint32_t dwLvBit;         // +15 (a1[48*i + 34])
    uint32_t dwPrice;         // +19 (a1[48*i + 38])
    uint8_t  byExtra[25];     // +23..47 (seller/time metadata)
}; // sizeof == 48

// 22-byte entry in S2C [30,31] (sub_57C050, .c:344388..344445)
struct UtsBuyResultEntryWire {
    uint8_t  byItemErr;       // +0  (0=ok, 8/0x1F/0x20/0x21/0x22/0x23=fail)
    uint16_t wFailParam;      // +1  (used on err 0x21)
    uint16_t wPad3;           // +3
    uint16_t wNewItemSerial;  // +5  (a2[22*i + 15])
    uint8_t  byTableCode;     // +7  (a2[22*i + 17], via byte_AA5774[])
    uint16_t wItemIndex;      // +8  (a2[22*i + 18])
    uint32_t dwDurOrQty;      // +10 (a2[22*i + 20]; u8 qty if stackable)
    uint32_t dwMaxDur;        // +14 (a2[22*i + 24])
    uint32_t dwLvBit;         // +18 (a2[22*i + 28])
}; // sizeof == 22
#pragma pack(pop)
```

---

## 5. `CNetMsgProcessor_HSKQuest` — Chip War / Holy Stone Keeper (`byType = 25`) `[N]`

- **Dispatcher**: `sub_586B60` (`.c:350813..350891`), **Sender**: `sub_586B30` (`.c:350804`).

### 5.1 C2S Packet (`byType = 25`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `24` | `sub_587AB0` | `351413` | `1` (`sub_587AE0` returns `1`) | `@0 u8 byPad` | Request mine-field warp / HSK action |

### 5.2 S2C Packets (`byType = 25`) — All 19 Cases

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_586D90` | `350892` | `9` | `@0 u8 rsv[7]; @7 u16 wChipHp` | Chip HP gauge update (`sub_6EE1F0`) |
| `2` | `sub_586DD0` | `350903` | `1` | `@0 u8 byWinnerRace` (`0xFF`=draw/abort, `0..2`=race) | Chip War race victory notice |
| `3` | `sub_5870F0` | `351026` | `10` | `@0 u8 rsv[7]; @7 u8 byWinRace; @8 u8 byEndFlag; @9 u8 byKeeperState` | Chip War end & Keeper spawn state |
| `4` | `sub_587280` | `351087` | `0` | *(empty)* | Holy Stone Keeper defeated |
| `10` | `sub_5872D0` | `351102` | `8` | `@0 u8 byMode` (`<=1` starts chip-war quest `100`); `@1 u8 rsv[6]; @7 u8 byQuestStep` | Chip War start / quest grant |
| `11` | `sub_5875F0` | `351221` | `28` | `@0 u8 byWinRace; @1 u8 byBreakerRace; @2 u8 pad; @3 char szBreakerName[17]; @20 u32 dwGuildOrChipId; @24 u32 dwBreakerSerial` | Chip broken — sets chip breaker! |
| `12` | `sub_5876E0` | `351257` | `7` | `@0 u32 dwChipStateParam; @4 u16 wChipHp; @6 u8 byQuestStep` | Chip HP + quest step sync |
| `13` | `sub_587760` | `351277` | `2` | `@0 u8 byRsv; @1 u8 bDelivered` (`0`=fail/clear `100`, `1`=complete `+103`) | Chip delivery completion |
| `14` | `sub_586EE0` | `350943` | `7` | `@0 u32 dwKeeperSerial; @4 u8 byState; @5 u16 wHpRate10k` (`hpRatio = wHpRate10k / 10000.0`) | Keeper HP & state update |
| `15` | `sub_586F60` | `350962` | `5` | `@0 u32 dwRsv; @4 u8 byControlRace` (`0xFF`=none, `0..2`=race) | Crag Mine control announcement |
| `16` | `sub_587010` | `350992` | `3` | `@0 u16 wRemainSec` (`sub_6EE110`, chat displays `/60` min); `@2 u8 bPopup` (`1`=popup `101`) | Chip War countdown timer |
| `17` | `sub_587880` | `351326` | `19` | `@0 u8 byMode` (`0`=deliver fail/drop, `1`=deliver success); `@1 u8 byRace; @2 char szHolderName[17]` | Chip holder announcement |
| `18` | `sub_587920` | `351342` | `0` | *(empty)* | Reset Chip War HUD (`mode=0, hp=0`) |
| `19` | `sub_587970` | `351358` | `2` | `@0 u8 byAttackRace; @1 u8 byDefendRace` | War HUD state (`1`=atk, `3`=def, `2`=neutral) |
| `25` | `sub_587B00` | `351430` | `8` | `@0 u8 byResult` (`50`=ok); `@1 u8 byMapCode; @2 i16 sPosX; @4 i16 sPosY; @6 i16 sPosZ` | Mine-field warp result |
| `26` | `sub_587C10` | `351465` | `1` | `@0 u8 bShowPopup` (`1`=show dialog `101`) | HSK prompt notice |
| `27` | `sub_587CB0` | `351488` | `1` | `@0 u8 bGrantQuest` (`1`=grant quest `102`) | HSK Keeper-slay quest grant |
| `28` | `sub_587E40` | `351540` | `5` | `@0 u8 byMode` (`0`=type A, `1`=type B); `@1 u32 dwValue` | Chip War reward / contribution notice |
| `44` | `sub_587A70` | `351399` | `1` | `@0 u8 bNotify` (`1`=show `0xB69`) | HSK broadcast banner |

---

## 6. `CNetMsgProcessor_Item` (`byType = 7`) `[N]`

- **Dispatcher**: `sub_5648F0` (`.c:330434..330690`), **Sender**: `sub_5648C0` (`.c:330425`).
- Covers **Craft/ItemMake (`[7,15..16]`)**, **Talic Upgrade/Downgrade (`[7,17..20]`)**, **Hero Combine (`[7,32..36]`)**, **Talic Mixing 24-slot (`[7,75..76]`)**, **Item Linker / Box / Radar / Buff Potions**.

### 6.1 Core Wave-3 C2S & S2C Packets (`byType = 7`)

| Dir | Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|---|
| C2S | `15` | `sub_5669C0` | `331801` | `7 + 4*N` | `@0 u8 byPad; @1 u16 wToolSerial; @3 u8 pad3; @4 u16 wRecipeIdx; @6 u8 byMatCnt; @7 Mat[N]` (`{ u8 byStore=0; u16 wSerial; u8 byQty; }`) | Craft / ItemMake request |
| S2C | `16` | `sub_566C30` | `331922` | `1` | `@0 u8 byErr` (`0`=ok, `100`=craft failed) | Craft / ItemMake result |
| C2S | `17` | `sub_566E50` | `332028` | `13 + 4*J` (`J<=4`) | `@0 SlotRef item; @4 SlotRef talic; @8 SlotRef tool; @12 u8 byJewelCnt; @13 SlotRef jewels[J]` where `SlotRef = { u8 byStore; u16 wSerial; u8 byPad; }` (`4B`) | Item Upgrade (Talic + up to 4 Jewels) |
| S2C | `18` | `sub_566FE0` | `332100` | `1` | `@0 u8 byErr` (`0`=success, `100`=fail/keep, `101`=talic lost, `102`=item destroyed) | Item Upgrade result |
| C2S | `19` | `sub_567270` | `332234` | `12` | `@0 SlotRef item; @4 SlotRef talic; @8 SlotRef tool` (`3×4B`) | Item Downgrade (strip Talic) |
| S2C | `20` | `sub_567310` | `332268` | `1` | `@0 u8 byErr` (`0`=ok) | Item Downgrade result |
| C2S | `21` | `sub_5673E0` | `332308` | `2` | `@0 u16 wBoxSerial` | Open random/reward box |
| S2C | `22` | `sub_567460` | `332333` | `var` | `@0 u8 byErr; @1 u8 byCnt; ...` | Open box result |
| C2S | `32` | `sub_5677A0` | `332520` | `37` (`0x25`) | `@0 u8 byStore; @1 u16 wItemSerials[...]; @... u8 byMatCnt` (Hero combine materials) | Hero Combine preview request |
| S2C | `33` | `sub_5678F0` | `332590` | `12 + 12*N` | `@0 u8 byErr; @1 u8 rsv[10]; @11 u8 byChoiceCnt; @12 Choice[N]` (`12B` each) | Hero Combine preview choices |
| C2S | `35` | `sub_567AD0` | `332702` | `30` (`0x1E`) | `@0 u8 byChoiceIdx; @1 ...` | Hero Combine confirm selection |
| S2C | `36` | `sub_567BD0` | `332761` | `1` | `@0 u8 byErr` | Hero Combine result |
| C2S | `45` | `sub_567F50` | `332968` | `2` | `@0 u16 wItemSerial` | Item Linker / Set-effect activate |
| S2C | `46` | `sub_567FB0` | `332989` | `var` | `@0 u8 byErr; ...` | Item Linker result |
| C2S | `49` | `sub_5682D0` | `333158` | `2` | `@0 u16 wRadarSerial` | Use Radar item |
| S2C | `50` | `sub_568330` | `333180` | `var` | `@0 u8 byErr; ...` | Radar result |
| C2S | `59` | `sub_568900` | `333490` | `4` | `@0 u16 wLinkerSerial; @2 u16 wTargetParam` | NPC / Item Linker request |
| S2C | `60` | `sub_568950` | `333512` | `4` | `@0 u8 byErr; @1 u8 pad; @2 u16 wResultParam` | NPC / Item Linker result |
| C2S | `63` | `sub_568B10` | `333610` | `21` | `@0 u16 wScrollSerial; @2 u8 byMap; @3 char szTarget[17]; @20 u8 byFlag` | Recall / Teleport potion |
| C2S | `75` | `sub_5695C0` | `334175` | `73` (`0x49`) | `@0 u8 byMode; @1 MixSlot[24]` where `MixSlot = { u16 wSerial; u8 byQty; }` (`3B × 24 = 72B`) | 24-slot Talic / Ore Mixing |
| S2C | `76` | `sub_569660` | `334210` | `25` | `@0 u8 byErr; @1 u8 bySlotResult[24]` | 24-slot Mixing result |
| S2C | `69`/`71` | `sub_568F30`/`sub_569100` | `333840`/`333940` | `var` | Server-driven item add / delete sync | Inventory sync |
| S2C | `108..110` | `sub_56A510`..`sub_56A6B0` | `334920`..`335010` | `var` | Cash/buff potion & timed box notifications | Item buff sync |

---

## 7. `CNetMsgProcessor_Resource` (`byType = 14`) `[N]`

- **Dispatcher**: `sub_588D90` (`.c:352134..352280`), **Sender**: `sub_588D60` (`.c:352125`).
- Covers **Manual Mining (`[14,1..8]`)**, **Ore Processing (`[14,9..14]`)**, **Legacy Auto-Mine (`[14,15..28]`)**, and **Personal Auto-Mining Machine (`[14,42..69]`)**.

### 7.1 Manual Mining & Ore Processing (`[14,1..14]`)

| Dir | Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|---|
| C2S | `1` | `sub_589230` | `352329` | `4` | `@0 u8 byOreIndex; @1 u8 byBatterySlot3` (`idx*3`); `@2 u16 wToolSerial` | Start manual mining |
| S2C | `2` | `sub_589390` | `352388` | `1` | `@0 u8 byErr` (`0`=started) | Mining start result |
| C2S | `3` | `sub_5894B0` | `352445` | `1` | `@0 u8 byPad` | Stop manual mining |
| S2C | `4` | `sub_5894E0` | `352458` | `1` | `@0 u8 byErr` | Mining stop result |
| S2C | `6` | `sub_589610` | `352520` | `var` | `@0 u8 byErr; @1 u16 wBatteryDur; @3 u8 byOreTable; @4 u16 wOreIdx; @6 u16 wNewSerial; @8 u8 byQty` | Mined ore tick result |
| S2C | `7` | `sub_589990` | `352645` | `6` | `@0 u32 dwPlayerSerial; @4 u16 wToolIdx` | Broadcast: player started mining |
| S2C | `8` | `sub_589A60` | `352678` | `6` | `@0 u32 dwPlayerSerial; @4 u16 wRsv` | Broadcast: player stopped mining |
| C2S | `9` | `sub_589D70` | `352754` | `4` | `@0 u8 byStoreOrNpc; @1 u16 wOreSerial; @3 u8 byQty` | Process ore at Ore Refiner NPC |
| S2C | `10` | `sub_589E00` | `352780` | `11 + 3*N` | `@0 u8 byErr; @1 u8 byRemainOreQty` (`0`=del); `@2 u32 dwNewDalant; @6 u32 dwRsv; @10 u8 byResultCnt; @11 OreOut[N]` (`{ u16 wBootyIdx; u8 byQty; }`, table `17`) | Ore processing results (verified `.c:352806..352876`) |
| C2S | `11` | `sub_58A1E0` | `352890` | `5` | `@0 u16 wItemIdx; @2 u16 wSlotSerial; @4 u8 byActionFlag` (`0`=keep, `1`=sell) | Take or sell single processed item |
| S2C | `12` | `sub_58A250` | `352915` | `8` | `@0 u8 byErr; @1 u16 wItemIdx; @3 u8 byQty; @4 u32 dwNewDalantOrGold` | Single processed item result |
| C2S | `13` | `sub_58A4A0` | `353020` | `1` | `@0 u8 byPad` | Sell all processed items |
| S2C | `14` | `sub_58A4E0` | `353035` | `5` | `@0 u32 dwNewGold; @4 u8 byErr` | Sell-all result |

### 7.2 Auto-Mining Machines (`[14,15..28]` Legacy & `[14,42..69]` Personal)

| Dir | Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|---|
| C2S | `15` | `sub_58A590` | `353070` | `0` | *(empty)* | Open legacy auto-mine UI |
| S2C | `16` | `sub_58A5C0` | `353082` | `var` | Machine state + `cnt × 12B` mined item entries | Legacy auto-mine state |
| C2S | `17/18/19` | `sub_58A7E0`/`820`/`860` | `353185`+ | `0` | *(empty)* | Power ON / Power OFF / Stop |
| C2S | `20` | `sub_58A8A0` | `353225` | `1` | `@0 u8 byOreType` | Select target ore |
| C2S | `21` | `sub_58A900` | `353245` | `11` | `@0 u8 byStore; @1 u16 wSerial; @3 u8 bySlot; @4 u8 byQty; @5 ...` | Move ore from machine to inv |
| C2S | `42` | `sub_58B190` | `353610` | `4` | `@0 u32 dwMachineSerial` | Open personal auto-mine machine |
| S2C | `43` | `sub_58B1D0` | `353625` | `var` | `@0 u8 byErr; @1 u32 dwSerial; @5 u32 dwBattery; @9 u8 byOreIdx; @10 u8 bRunning; ...` | Personal auto-mine state |
| C2S | `44` | `sub_58B550` | `353780` | `3` | `@0 u8 byStore; @1 u16 wMachineItemSerial` | Install personal auto-mine |
| S2C | `45` | `sub_58B5B0` | `353802` | `var` | `@0 u8 byErr; @1 u32 dwMachineSerial; ...` | Install result |
| C2S | `46` | `sub_58B690` | `353845` | `6` | `@0 u32 dwMachineSerial; @4 u16 wPad` | Uninstall / pack up machine |
| S2C | `47` | `sub_58B6F0` | `353868` | `var` | `@0 u8 byErr; ...` | Uninstall result |
| C2S | `48` | `sub_58B7B0` | `353905` | `5` | `@0 u32 dwMachineSerial; @4 u8 byOreIdx` | Select ore on personal machine |
| C2S | `50` | `sub_58B860` | `353942` | `7` | `@0 u32 dwMachineSerial; @4 u8 byStore; @5 u16 wBatterySerial` | Insert battery into personal machine |
| C2S | `52` | `sub_58B970` | `353995` | `11` | `@0 u32 dwMachineSerial; @4 u8 bySlot; @5 u16 wItemIdx; @7 u8 byQty; ...` | Take ore from personal machine |
| C2S | `61`/`63` | `sub_58BD20`/`D70` | `354180`+ | `1` | `@0 u8 byFlag` | Personal machine ON / OFF |
| S2C | `49/51/53..60/68/69` | `sub_58B810`..`sub_58BFF0` | `353925`+ | `var` | Per-op acks, battery tick, auto-mine loot & shutdown notices | Personal auto-mine responses |

---

## 8. `CNetMsgProcessor_BattleDungeon` (`byType = 35`) `[N]`

- **Dispatcher**: `sub_562370` (`.c:329100..329205`), **Sender**: `sub_562340` (`.c:329091`).

### 8.1 C2S Packets (`byType = 35`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `201` (`0xC9`) | `sub_563340` | `329788` | `4` | `@0 u32 dwKeyItemSerial` | Open Battle Dungeon gate using key item |
| `203` (`0xCB`) | `sub_563480` | `329842` | `6` | `@0 u16 wGateIndex; @2 u32 dwGateSerial` | Enter open Battle Dungeon gate |

### 8.2 S2C Packets (`byType = 35`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_562580` | `329210` | `21` | `@0 u32 dwMemberSerial; @4 char szName[17]` | Dungeon party member joined |
| `2` | `sub_562630` | `329242` | `4` | `@0 u32 dwMemberSerial` | Dungeon party member left |
| `3` | `sub_5626A0` | `329265` | `4` | `@0 u32 dwMemberSerial` | Dungeon member ready/state |
| `4` | `sub_562710` | `329290` | `41` | `@0 char szDungeonName[17]; @17 u32 dwGoalCode; @21 u32 dwLimitSec; @25 f64 dBonusOrExp; @33 u32 dwParam1; @37 u32 dwParam2` | Dungeon mission info / HUD init |
| `6` | `sub_5628D0` | `329375` | `3` | `@0 u8 byTargetSlot; @1 u16 wKillCount` | Target monster kill counter update |
| `7..19` | `sub_562930`..`sub_563010` | `329395`..`329670` | `var` | Mission clear, fail, timeout warning, stage advance, reward summary, portal countdown | Mission lifecycle events |
| `101..104` | `sub_563080`..`sub_563280` | `329695`..`329765` | `var` | World gate spawn/open/close/destroy sync | Gate object state |
| `202` (`0xCA`) | `sub_563380` | `329802` | `7` | `@0 u8 byErr` (`0`=ok); `@1 u16 wGateIndex; @3 u32 dwGateSerial` | Open gate result |
| `204` (`0xCC`) | `sub_563550` | `329875` | `12` | `@0 u8 byErr` (`0`=ok); `@1 u32 dwRsv; @5 u8 byMapCode; @6 i16 sPosX; @8 i16 sPosY; @10 i16 sPosZ` | Enter dungeon warp result |
| `208` (`0xD0`) | `sub_5636F0` | `329950` | `9` | `@0 u8 byErr; @1 u16 wMapCode; @3 i16 sPosX; @5 i16 sPosY; @7 i16 sPosZ` | Exit dungeon warp result |
| `212` (`0xD4`) | `sub_563840` | `330015` | `11` | `@0 u32 dwRsv; @4 u32 dwLooterSerial; @8 u8 byTableCode; @9 u16 wItemIndex` | Dungeon party loot notification |

---

## 9. `CNetMsgProcessor_CashShop` (`byType = 57`) `[N]`

- **Dispatcher**: `sub_574770` (`.c:340205..340248`), **Sender**: `sub_574740` (`.c:340196`).

### 9.1 C2S Packets (`byType = 57`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `1` | `sub_574870` | `340249` | `1` (`sub_5748A0` returns `1`) | `@0 u8 byPad` | Open Cash Shop / query balance |
| `3` | `sub_5749A0` | `340309` | `15 + 44*N` (`sub_574D50`: `895 - 44*(20 - N)`) | `@0 u8 byCount` (`1`=single, `3`=bundle, `<=20`); `@1 u8 byBundleIdx` (`0`=single); `@2 u8 byRsv=0; @3 u8 pad[12]; @15 CashBuyEntry[N]` (`44B` each) | Purchase cart / bundle |

### 9.2 S2C Packets (`byType = 57`)

| Sub | Function | `.c` Line | Body Size | Packed Wire Layout (`#pragma pack(push, 1)`) | Notes |
|---|---|---|---|---|---|
| `0` | `sub_5761D0` | `341215` | `1` | `@0 u8 byErrCode` | Cash Shop error code |
| `2` | `sub_5748C0` | `340267` | `7` (+ promo) | `@0 u32 dwCashBalance; @4 u8 byFlag4; @5 u8 byFlag5; @6 u8 bHasPromo; @7 u8 promoData[]` (when `bHasPromo != 0`, `sub_4A9050`) | Cash balance & shop open ack |
| `4` | `sub_574D80` | `340412` | `6 + 20*N` | `@0 u32 dwNewCashBalance; @4 u8 byItemCount; @5 u8 byPad; @6 CashBuyOut[N]` (`20B` each, see struct below) | Purchase success & granted items |
| `7` | `sub_575800` | `340845` | `var` | Event schedule / discount table sync | Event schedule |
| `8` | `sub_575B20` | `340980` | `var` | Limited-time offer sync | Limited offer |
| `9` | `sub_575E60` | `341115` | `var` | Shop banner / popup sync | Banner / popup |
| `10` | `sub_5760A0` | `341178` | `7` | `@0 u8 byTableCode; @1 u32 dwItemCode; @5 u16 wRemainStock` | Limited-stock count update |

```cpp
#pragma pack(push, 1)
// 44-byte entry in C2S [57,3] (sub_5749A0, .c:340320..340384)
struct CashShopBuyEntryWire {
    uint32_t dwPrice;          // +0  ([esp+6Bh], v16)
    uint8_t  byEventFlag;      // +4  ([esp+6Fh], v17)
    uint8_t  byTableCode;      // +5  ([esp+70h], v18 via byte_AA547C[])
    uint16_t wItemIndex;       // +6  ([esp+71h], v19)
    uint16_t wAmountOrOption;  // +8  ([esp+73h], v20)
    uint8_t  byTimeFlag;       // +10 ([esp+75h], v21)
    char     szItemCode[32];   // +11 ([esp+76h], v22)
    uint8_t  byBuyType;        // +43 ([esp+96h], v23; 2=bundle, sub_574CE0=single)
}; // sizeof == 44; packet size = 15 + 44 * byCount

// 20-byte entry in S2C [57,4] (sub_574D80, .c:340467..340508)
struct CashShopPurchasedItemWire {
    uint8_t  byTableCode;      // +0  (offset 6 + 20*i, via byte_AA544C[])
    uint16_t wItemIndex;       // +1  (offset 7 + 20*i)
    uint32_t dwDurOrQty;       // +3  (offset 9 + 20*i; u8 qty if stackable)
    uint32_t dwLvBit;          // +7  (offset 13 + 20*i)
    uint32_t dwItemSerial;     // +11 (offset 17 + 20*i)
    uint8_t  byCsMethod;       // +15 (offset 21 + 20*i; 1 or 2 = timed)
    uint32_t dwCsEndTime;      // +16 (offset 22 + 20*i)
}; // sizeof == 20; packet size = 6 + 20 * byItemCount
#pragma pack(pop)
```

---

## 10. Verified `sub_XXXXXX` Symbol Claims Matrix (For Stage 3 `symbol_claims.tsv`)

All addresses and `.c` line numbers below were directly inspected in `Client/00. OriginalSource (IDA)/RF_Online_415.bin.c`:

| Symbol | `.c` Line | Role |
|---|---|---|
| `sub_55F910` / `sub_55F940` | `327490` / `327499` | `CNetMsgProcessor_Party` (`byType=16`) send / dispatch |
| `sub_55FBD0` / `sub_55FC10` / `sub_55FD70` | `327622` / `327636` / `327700` | Party `[16,1/2/3]` invite / prompt / accept |
| `sub_55FDC0` / `sub_55FE00` / `sub_55FF30` | `327716` / `327730` / `327788` | Party `[16,4/5/6]` join apply / prompt / accept |
| `sub_55FF80` / `sub_560040` / `sub_560100` / `sub_560130` | `327804` / `327848` / `327889` / `327900` | Party `[16,7/8/9/10]` joiner list / member add / leave |
| `sub_5601B0` / `sub_5601E0` / `sub_560270` / `sub_5602E0` / `sub_560310` | `327928` / `327942` / `327969` / `327993` / `328007` | Party `[16,11/12/14/15/16]` kick / disband / leader |
| `sub_560370` / `sub_5603A0` / `sub_560580` / `sub_5605B0` / `sub_5605E0` | `328027` / `328041` / `328150` / `328164` / `328179` | Party `[16,17/18/28/29/30]` lock / loot mode / loot notify |
| `sub_560960` / `sub_5609C0` / `sub_560BD0` / `sub_560D90` | `328336` / `328359` / `328447` / `328530` | Party `[16,31/32/33/34]` remote invite by name |
| `sub_56F780` / `sub_56F7B0` | `337084` / `337093` | `CNetMsgProcessor_Trunk` (`byType=34`) send / dispatch |
| `sub_56F930` / `sub_56F9D0` / `sub_56FA60` / `sub_56FB70` | `337170` / `337195` / `337219` / `337265` | Trunk `[34,1/2/3/4]` password create / login / full sync |
| `sub_570230` / `sub_5702E0` / `sub_570580` / `sub_570A00` | `337574` / `337608` / `337735` / `337974` | Trunk `[34,5/6/8/17]` change pw / extend / item move res |
| `sub_570F40` / `sub_570FD0` / `sub_571390` / `sub_571400` | `338248` / `338282` / `338464` / `338491` | Trunk `[34,18/19/25/26]` money I/O / close / ext-extend |
| `sub_5786A0` / `sub_5786D0` | `342511` / `342520` | `CNetMsgProcessor_ItemTrade` P2P (`byType=18`) send / dispatch |
| `sub_5788C0` / `sub_578C30` / `sub_578E70` / `sub_5792A0` / `sub_5793F0` | `342621` / `342736` / `342844` / `343026` / `343095` | P2P Trade `[18,1/4/6/13/15]` ask / answer / start+key / add item |
| `sub_579610` / `sub_579710` / `sub_5797D0` | `343195` / `343242` / `343282` | P2P Trade `[18,19/22/25]` bet money / OK confirm / complete |
| `sub_579970` / `sub_5799A0` | `343334` / `343343` | `CNetMsgProcessor_ItemTrade` UTS (`byType=30`) send / dispatch |
| `sub_579B90` / `sub_579E30` / `sub_579F30` / `sub_57AAF0` / `sub_57AD70` | `343414` / `343471` / `343519` / `343855` / `343955` | UTS `[30,3/11/9/9-S2C/24]` register / cancel / price / sold / tax |
| `sub_57BDC0` / `sub_57BEF0` / `sub_57C050` / `sub_57C550` / `sub_57C640` | `344252` / `344292` / `344354` / `344500` / `344536` | UTS `[30,28/30/31/32/33]` reg ack / buy / buy res / search / list |
| `sub_586B30` / `sub_586B60` | `350804` / `350813` | `CNetMsgProcessor_HSKQuest` (`byType=25`) send / dispatch |
| `sub_586D90` / `sub_586DD0` / `sub_586EE0` / `sub_586F60` / `sub_587010` | `350892` / `350903` / `350943` / `350962` / `350992` | HSKQuest `[25,1/2/14/15/16]` chip HP / win / keeper HP / mine / timer |
| `sub_5870F0` / `sub_587280` / `sub_5872D0` / `sub_5875F0` / `sub_5876E0` | `351026` / `351087` / `351102` / `351221` / `351257` | HSKQuest `[25,3/4/10/11/12]` war end / keeper die / start / breaker / state |
| `sub_587760` / `sub_587880` / `sub_587920` / `sub_587970` / `sub_587A70` | `351277` / `351326` / `351342` / `351358` / `351399` | HSKQuest `[25,13/17/18/19/44]` deliver / holder / HUD / notice |
| `sub_587AB0` / `sub_587B00` / `sub_587C10` / `sub_587CB0` / `sub_587E40` | `351413` / `351430` / `351465` / `351488` / `351540` | HSKQuest `[25,24/25/26/27/28]` mine warp / popup / quest 102 / reward |
| `sub_5648C0` / `sub_5648F0` | `330425` / `330434` | `CNetMsgProcessor_Item` (`byType=7`) send / dispatch |
| `sub_5669C0` / `sub_566C30` / `sub_566E50` / `sub_566FE0` / `sub_567270` / `sub_567310` | `331801` / `331922` / `332028` / `332100` / `332234` / `332268` | Item `[7,15..20]` craft / talic upgrade / downgrade |
| `sub_5677A0` / `sub_5678F0` / `sub_567AD0` / `sub_5695C0` / `sub_569660` | `332520` / `332590` / `332702` / `334175` / `334210` | Item `[7,32/33/35/75/76]` hero combine / 24-slot talic mixing |
| `sub_588D60` / `sub_588D90` | `352125` / `352134` | `CNetMsgProcessor_Resource` (`byType=14`) send / dispatch |
| `sub_589230` / `sub_589D70` / `sub_589E00` / `sub_58A1E0` / `sub_58B190` | `352329` / `352754` / `352780` / `352890` / `353610` | Resource `[14,1/9/10/11/42]` mining / ore proc / personal auto-mine |
| `sub_562340` / `sub_562370` | `329091` / `329100` | `CNetMsgProcessor_BattleDungeon` (`byType=35`) send / dispatch |
| `sub_563340` / `sub_563380` / `sub_563480` / `sub_563550` / `sub_5636F0` | `329788` / `329802` / `329842` / `329875` / `329950` | BattleDungeon `[35,201/202/203/204/208]` open / enter / exit warp |
| `sub_574740` / `sub_574770` | `340196` / `340205` | `CNetMsgProcessor_CashShop` (`byType=57`) send / dispatch |
| `sub_574870` / `sub_5748C0` / `sub_5749A0` / `sub_574D50` / `sub_574D80` | `340249` / `340267` / `340309` / `340407` / `340412` | CashShop `[57,1/2/3/4]` open / balance / buy cart / purchased items |
