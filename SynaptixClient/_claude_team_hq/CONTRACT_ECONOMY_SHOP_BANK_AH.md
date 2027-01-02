# Economy Contract: NPC Shop, Currency Exchange, Bank (Trunk) & Auction House

**Status:** `CONTRACT ONLY — VERIFIED AGAINST LIVE zs-sim / zs-protocol (NO CODE CHANGES YET)`  
**Date:** `2027-01-02` | **Owner:** Track 7 (`SynaptixClient/`) | **Supersedes:** High-level sketch in `CONTRACT_F1_F2.md` Addition 8  
**Architecture Pattern:** Proven `1c6f326` per-system split (`_claude_core_drop/wave6/SPLIT_GUIDE.md`):
- Rust (`synaptix-protocol/src/systems/<name>.rs`) owns `MSG_TYPE`, typed `Request`/`Event` enums, `ItemBook` mutations, and JSON round-trip tests.
- Godot Store (`godot/scripts/core/stores/<name>_store.gd`) holds reactive state (codes & values only, zero player-facing sentences).
- Godot Layer (`godot/scripts/core/layers/<name>_layer.gd`) exposes `ClientSession` methods & signals, routes `system_request("<name>", ...)` and `_apply_event(ev["System"])`.
- UI Windows (`godot/scripts/ui/windows/*.gd`) are strictly **server-authoritative**: zero optimistic success, real server money/bag sync, refusal codes mapped through `ui/text.gd` localization keys.

---

## Global Economy Invariants (Verified in `zs-sim`)

| Invariant | Verified Value / Rule | Live Source |
|---|---|---|
| Character money caps | `MAX_DALANT = 2_000_000_000`, `MAX_GOLD = 500_000` | `zs-sim/src/store_and_trunk.rs:23-24` |
| Bank money caps | `MAX_TRUNK_DALANT = 1_000_000_000.0`, `MAX_TRUNK_GOLD = 500_000.0` | `zs-sim/src/trunk.rs:32` |
| NPC proximity | Shop/Auction: `dist3 <= 100.0` (bypassed if `bUseNpcLink != 0`); Bank/Exchange: `dist3 < 100.0` from `STORE_TRADE_BANK (10)` (no link bypass) | `item_store.rs:124-137`, `trunk.rs:140-146` |
| Storage codes | `0` = Bag (`INVEN`), `1` = Equip, `2` = Embellish, `3` = Force, `4` = Animus, `5` = Main Bank (`TRUNK`), `7` = Ext Bank (`EXT_TRUNK`) | `zs-sim/src/inventory.rs:31-40` |
| Authoritative money update | `[11, 19]` `_alter_money_inform_zocl` (`9B`: `byReason:u8@0, dwGold:u32@1, dwDalant:u32@5`) + per-op `dwLeftDalant`/`dwLeftGold` | `economy_wire.rs:161-181`, `store_and_trunk.rs:437-453` |
| OpSec / Privacy | **Never** store, persist, or log bank passwords (`[34, 1/3/5/23]`); keep password in UI field memory only while modal is open | `CONTRACT_F1_F2.md` Addition 8 |

---

## System A & B: NPC Shop & Currency Exchange (`store`, `MSG_TYPE = 12`)

Shop and Dalant↔Gold Exchange share `MSG_TYPE = 12` (`zs-sim/src/item_store.rs`, `store_and_trunk.rs`, `economy.rs`), so they live in one Rust module `systems/store.rs`, one store `stores/store_store.gd`, and one layer `layers/store_layer.gd`.

### 1. Verified Wire Table (`[12, x]` + `[11, 19]`, Little-Endian)

| Opcode | Dir | Struct / Handler | Size | Field-by-Field LE Layout | Live Source |
|---|---|---|---:|---|---|
| `[12, 1]` | C2S | `_buy_store_request_clzo` → `pc_BuyItemStore` | `9 + 6N` B (`N<=100`) | `dwStoreIndex:u32@0, byOfferNum:u8@4, bUseNPCLinkIntem:i32@5`, `N×6B`: `{byStorageCode:u8, dwGoodSerial:u32, byAmount:u8}` | `economy_wire.rs:190-231`, `item_store.rs:140` |
| `[12, 2]` | S2C | `_buy_store_success_zocl` | `50 + 7N` B | `dwLeftDalant:u32@0, dwLeftGold:u32@4, dwConsumDalant:u32@8, dwConsumGold:u32@12, dwLeftPoint:u32@16, dwConsumPoint:u32@20, dwLeftActPoint:[u32;3]@24, dwConsumActPoint:[u32;3]@36, byDiscountRate:u8@48, byOfferNum:u8@49`, `N×7B`: `{wSerial:u16, byCsMethod:u8, dwT:u32}` | `economy_wire.rs:241-314`, `item_store.rs:151-164` |
| `[12, 3]` | S2C | `_buy_store_failure_zocl` | `29` B | `dwDalant:u32@0, dwGold:u32@4, dPvpCash:f64@8, dwActPoint:[u32;3]@16, byErrCode:u8@28` | `trunk_and_cash_wire.rs:11-32`, `item_store.rs:165-175` |
| `[12, 4]` | C2S | `_sell_store_request_clzo` → `pc_SellItemStore` | `9 + 4N` B (`N<=100`) | `dwStoreIndex:u32@0, byItemNum:u8@4, bUseNPCLinkIntem:i32@5`, `N×4B`: `{byStorageCode:u8, wSerial:u16, byAmount:u8}` | `trunk_and_cash_wire.rs:41-81`, `item_store.rs:451` |
| `[12, 5]` | S2C | `_sell_store_result_zocl` | `19` B | `bSucc:u8@0, dwLeftDalant:u32@1, dwLeftGold:u32@5, dwProfitDalant:u32@9, dwProfitGold:u32@13, byDiscountRate:u8@17, byRetCode:u8@18` | `trunk_and_cash_wire.rs:129-165`, `item_store.rs:461-471` |
| `[12, 6]/[12, 7]` | — | **Item Repair — ABSENT** | — | Not implemented in `zs-sim` (only MAU unit repair `[23, 7]/[23, 8]` exists in `mau_unit.rs:526-548`). UI hides/disables Repair button until Track 8 adds it. | `lobby_and_spawn.rs:1320-1345` |
| `[12, 8]` | C2S | `_store_list_request_clzo` → `pc_StoreListRequest` | `0` B | *(empty payload)* | `store_and_trunk.rs:456-473` |
| `[12, 9]` | S2C | `_store_list_result_zocl` | `1 + 16N` B (`N<=100`) | `byStoreNum:u8@0`, `N×16B`: `{dwStoreIndex:u32, fPos:[f32;3]}` | `trunk_and_cash_wire.rs:167-190` |
| `[12, 10]` | C2S | `_exchange_dalant_for_gold_request_clzo` | `4` B | `dwDalant:u32@0` | `store_and_trunk.rs:479-509` |
| `[12, 11]` | C2S | `_exchange_gold_for_dalant_request_clzo` | `4` B | `dwGold:u32@0` | `store_and_trunk.rs:514-540` |
| `[12, 13]` | S2C | `_exchange_money_result_zocl` (reply to both `10` & `11`) | `9` B | `byErrCode:u8@0, dwLeftDalant:u32@1, dwLeftGold:u32@5` | `move_wire.rs:595-617`, `store_and_trunk.rs:543-560` |
| `[12, 14]` | S2C | `_economy_history_inform_zocl` (login) | `72` B | `wEconomyGuide:[[u16;12];3]@0` (3 races × 12 days) | `trunk_and_cash_wire.rs:83-98`, `economy.rs:214-219` |
| `[12, 15]` | S2C | `_economy_rate_inform_zocl` (login + midnight) | `21` B | `bStart:u8@0, fPayExgRate:f32@1, fTexRate:f32@5, wMgrValue:u16@9, wEconomyGuide:[u16;3]@11, fOreSellRate:f32@17` | `trunk_and_cash_wire.rs:100-127`, `economy.rs:199-211` |
| `[12, 17]` | C2S | `_limit_item_num_request_clzo` | `4` B | `dwStoreIndex:u32@0` | `item_store.rs:101-121` |
| `[12, 18]` | S2C | `_limit_item_num_info_zocl` (reply to `17`, also pushed before `[12,2]` or `[12,3]` err `19`) | `5 + 6N` B (`N<=16`) | `dwStoreIndex:u32@0, byLimitItemNum:u8@4`, `N×6B`: `{dwLimitItemIndex:u32, wLimitNum:u16}` | `trunk_and_cash_wire.rs:250-299`, `item_store.rs:64-76,177-184` |

### 2. Currency, Tax & Exchange Rules
- **`money_type` (`item_store.rs:207-237`, `store_and_trunk.rs:268-277`):** `0` = Dalant, `1` = Gold, `2 | 3` = PvP Cash (`m_dPvpCash`), `4` = Processing Point (`ActionPoint[0]`), `5` = Kill/Hunting Point (`ActionPoint[1]`), `6` = Gold Point (`ActionPoint[2]`). *(Server gap: values `< 0` or `> 6` fall back to Dalant instead of fail-closed; client UI must display/guard `money_type in 0..=6` and fail-closed on unknown types.)*
- **Tax & buy/sell pricing:** `eGetTexRate(race)` clamped `100..=3000` (`1%..30%`, default `10%`, `fTexRate = tax / 10000.0`). Buy adds tax after discount; sell pays `std_price / 2` scaled by durability (`IsAbrItem`), `(10000 - tax)/10000` for own-race, and `fOreSellRate` for ores (`table == 17`).
- **Dalant ↔ Gold Exchange (`10%` fee, `store_and_trunk.rs:479-541`):**
  - `rate = fPayExgRate[race].clamp(1000.0, 3000.0) as u32` (default `2000`).
  - **Dalant → Gold (`[12, 10]`):** `price = dwDalant - (dwDalant % rate)`, `gold = price / rate`, `cost = price + floor(price * 0.10)` (**10% added on top**).
  - **Gold → Dalant (`[12, 11]`):** `gross = rate * dwGold`, `dalant = gross - floor(gross * 0.10)` (**10% deducted**).
  - Client UI must block `amount == 0` (or `dwDalant < rate`) before sending, because the server returns `byErrCode = 0` no-op.
- **Refusal Codes:**
  - **Buy `[12, 3]`:** `1` bad store/map, `2` wrong race, `3` too far (`>100`), `4` bag full, `5` invalid storage/equip slot, `6` race-boss-only trap, `7` cannot equip / duplicate force or animus, `13` Dalant shortfall/cap, `14` Gold shortfall/cap, `16` ship ticket limit, `17` bad offer/amount/event, `19` limited stock exceeded, `21` PvP cash shortfall, `23` fatigue, `25/26/27` ActionPoint `[0]/[1]/[2]` shortfall, `29/30/31` leader box rules.
  - **Sell `[12, 5]`:** `0` OK (`bSucc=1`), `1/2/3` store/race/dist, `8` not in bag/missing, `9` table 19, `10` locked, `11` duplicate serial, `12` bad stack amount, `15` unsellable, `18` exceeds `MAX_DALANT`/`MAX_GOLD`, `23` fatigue.
  - **Exchange `[12, 13]`:** `0` OK; D→G: `1` fee shortfall, `2` exceeds `MAX_GOLD`, `3` Dalant shortfall, `13` not near bank; G→D: `1` Gold shortfall, `2` exceeds `MAX_DALANT`, `13` not near bank.

### 3. Rust `systems/store.rs` & Godot `store_store.gd` / `store_layer.gd`
- **Rust `StoreRequest` (`#[serde(tag = "op", rename_all = "snake_case")]`):**
  - `ListStores` → `[12, 8]`
  - `QueryLimits { store_index: u32 }` → `[12, 17]`
  - `Buy { store_index: u32, use_npc_link: bool, items: Vec<{ storage: u8, good_serial: u32, amount: u8, table_code: u8, item_index: u16 }> }` → `[12, 1]` (caches pending cart in `Store` so `[12, 2]` updates `ItemBook` with the returned `wSerial`s!)
  - `Sell { store_index: u32, use_npc_link: bool, items: Vec<{ storage: u8, serial: u16, amount: u8 }> }` → `[12, 4]` (caches pending sell list so `[12, 5]` `bSucc==1` updates `ItemBook`)
  - `Exchange { to_gold: bool, amount: u32 }` → `[12, 10]` or `[12, 11]`
- **Rust `StoreEvent`:**
  - `Stores { stores: Vec<{ store_index: u32, pos: [f32; 3] }> }` (`[12, 9]`)
  - `Limits { store_index: u32, items: Vec<{ limit_index: u32, left: u16 }> }` (`[12, 18]`)
  - `EconomyRate { start: bool, exchange_rate: f32, tax_rate: f32, mgr_value: u16, guides: [u16; 3], ore_sell_rate: f32 }` (`[12, 15]`)
  - `EconomyHistory { guides: [[u16; 12]; 3] }` (`[12, 14]`)
  - `BuyResult { ok: bool, err: u8, dalant: u32, gold: u32, pvp_cash: f64, act_points: [u32; 3], discount_rate: u8, new_serials: Vec<u16> }` (`[12, 2]` / `[12, 3]`)
  - `SellResult { ok: bool, err: u8, dalant: u32, gold: u32, profit_dalant: u32, profit_gold: u32, discount_rate: u8 }` (`[12, 5]`)
  - `ExchangeResult { err: u8, dalant: u32, gold: u32 }` (`[12, 13]`)
- **Godot `store_store.gd` & `store_layer.gd`:**
  - State: `shop: Dictionary` (`{store_index, pos, limited: Dictionary}`), `economy: Dictionary` (`{exchange_rate, tax_rate, ore_sell_rate, guides}`), `store_list: Array`.
  - Signals: `shop_updated()`, `economy_updated()`, `shop_result(op: String, code: int)` (`op` in `"buy" | "sell" | "exchange"`).
  - Methods: `request_store_list()`, `open_shop(store_index)`, `close_shop()`, `shop_buy(items: Array, use_npc_link := false)`, `shop_sell(items: Array, use_npc_link := false)`, `exchange_currency(to_gold: bool, amount: int)`.
  - On `BuyResult`/`SellResult`/`ExchangeResult`, layer calls `_set_money(dalant, gold)` and updates PvP/ActionPoints from the server payload — never locally pre-deducting.

---

## System C: Bank / Trunk (`trunk`, `MSG_TYPE = 34`)

Account-wide bank (`zs-sim/src/trunk.rs`, `zs-protocol/src/item_wire/bank_wire.rs`), accessible at any of the 6 HQ Bank NPCs (`STORE_TRADE_BANK = 10`, `dist3 < 100.0`).

### 1. Verified Wire Table (`[34, 1..26]`, Little-Endian)

| Opcode | Dir | Handler / Struct | Size | Field-by-Field LE Layout | Live Source |
|---|---|---|---:|---|---|
| `[34, 1]` | C2S | `pc_TrunkEstRequest` | `31` B | `wszPassword:[u8;13]@0` (2..=12 chars), `byHintIndex:u8@13, wszHintAnswer:[u8;17]@14` | `bank_wire.rs:12-38`, `trunk.rs:254-308` |
| `[34, 2]` | S2C | `_trunk_est_result_zocl` | `21` B | `byRetCode:u8@0, dwLeftDalant:u32@1, szPW:[u8;16]@5` (zeros). On `0`, server also sends `[34, 4]`. | `bank_wire.rs:41-65`, `trunk.rs:289-308` |
| `[34, 3]` | C2S | `pc_TrunkDownloadRequest` | `13` B | `wszPassword:[u8;13]@0` | `bank_wire.rs:68-82`, `trunk.rs:355-378` |
| `[34, 4]` | S2C | `_trunk_download_result_zocl` | `21 + 24*(ext_n + list_n)` B | `byRetCode:u8@0, dDalant:f64@1, dGold:f64@9, list_n:u8@17 (<=100), byPackNum:u8@18 (slot_num/20), ext_n:u8@19 (<=40), byExtPackNum:u8@20 (ext_slot_num/20)`, then **`ExtList[ext_n]` FIRST**, then **`List[list_n]`**. Entry (`24B`): `wSerial:u16@+0, byTableCode:u8@+2, wItemIndex:u16@+3, dwDurPoint:u64@+5, byClientIndex:u8@+13` (`0..99` main, `100..139` ext), `dwUptInfo:u32@+14, byRace:u8@+18, byCsMethod:u8@+19, dwT:u32@+20`. | `bank_wire.rs:85-181`, `trunk.rs:311-352` |
| `[34, 5]` | C2S | `pc_TrunkChangePasswdRequest` | `44` B | `wszPrevPasswd:[u8;13]@0, wszChngPasswd:[u8;13]@13, byHintIndex:u8@26, wszHintAnswer:[u8;17]@27` | `bank_wire.rs:531-558`, `trunk.rs:380-415` |
| `[34, 6]` | S2C | `_trunk_change_passwd_result_zocl` | `1` B | `byRetCode:u8@0` | `bank_wire.rs:561-570` |
| `[34, 7]` | C2S | `pc_TrunkExtendRequest` | `1` B | `byDummy:u8@0` (adds `+20` main slots up to `100`, cost `500_000` Dalant) | `bank_wire.rs:184-192`, `trunk.rs:417-450` |
| `[34, 8]` | S2C | `_trunk_extend_result_zocl` | `10` B | `byRetCode:u8@0, byPackNum:u8@1, dwLeftDalant:u32@2, dwConsumDalant:u32@6` | `bank_wire.rs:195-212` |
| `[34, 9]` | C2S | `pc_TrunkAlterItemSlotRequest` | `6` B | `dwItemSerial:u32@0, byClientSlotIndex:u8@4, byStorageIndex:u8@5` (`0\|5\|7`). **No S2C reply.** | `bank_wire.rs:574-597`, `trunk.rs:679-695` |
| `[34, 10]/[34, 12]` | C2S | `pc_TrunkDivisionRequest` (`10`=res, `12`=potion) | `7` B | `wStartSerial:u16@0, wTarSerial:u16@2, wMoveAmount:u16@4` (`1..=98`), `byStorageIndex:u8@6` | `bank_wire.rs:602-627`, `trunk.rs:755-785` |
| `[34, 11]/[34, 13]` | S2C | `_trunk_division_result_zocl` | `9` B | `byErrCode:u8@0` (`[34,13]` negates codes `<13` as `i8`), `wParentSerial:u16@1, wParentAmount:u16@3, wChildSerial:u16@5, wChildAmount:u16@7` | `bank_wire.rs:632-650`, `trunk.rs:777-782` |
| `[34, 14]` | C2S | `pc_TrunkIoMoveRequest` | `5` B | `byStartStorage:u8@0, byTarStorage:u8@1, wItemSerial:u16@2, byClientSlotIndex:u8@4` (**0-based relative to target storage!**) | `bank_wire.rs:215-239`, `trunk.rs:495-555` |
| `[34, 15]` | C2S | `pc_TrunkIoSwapRequest` | `6` B | `byStartStorage:u8@0, byTarStorage:u8@1, wStartItemSerial:u16@2, wTarItemSerial:u16@4` | `bank_wire.rs:242-259`, `trunk.rs:557-615` |
| `[34, 16]` | C2S | `pc_TrunkIoMergeRequest` | `8` B | `byStartStorage:u8@0, byTarStorage:u8@1, wStartItemSerial:u16@2, wTarItemSerial:u16@4, wMoveAmount:u16@6` (`1..=98`) | `bank_wire.rs:261-280`, `trunk.rs:617-676` |
| `[34, 17]` | S2C | `_trunk_io_result_zocl` (reply to `14/15/16`) | `10` B | `byCase:u8@0` (`0`=move, `1`=swap, `2`=merge), `byRetCode:u8@1, dwLeftDalant:u32@2, dwConsumDalant:u32@6` | `bank_wire.rs:282-308`, `trunk.rs:472-493` |
| `[34, 18]` | C2S | `pc_TrunkIoMoneyRequest` | `9` B | `byCase:u8@0` (`0`=deposit, else=withdraw), `dwDalant:u32@1, dwGold:u32@5` | `bank_wire.rs:310-332`, `trunk.rs:787-855` |
| `[34, 19]` | S2C | `_trunk_io_money_result_zocl` | `29` B | `byRetCode:u8@0, dTrunkDalant:f64@1, dTrunkGold:f64@9, dwCharDalant:u32@17, dwCharGold:u32@21, dwFeeDalant:u32@25` (`0`) | `bank_wire.rs:334-367`, `trunk.rs:843-855` |
| `[34, 20]/[34, 21]` | C2S/S2C | Hint index query/result | `0B+` / `2B` | Reply `[34, 21]`: `byRetCode:u8@0, byHintIndex:u8@1` | `bank_wire.rs:654-670`, `trunk.rs:858-876` |
| `[34, 22]/[34, 23]` | C2S/S2C | Hint answer query/result | `17B` / `14B` | Req: `wszHintAnswer:[u8;17]@0`; Reply: `byRetCode:u8@0, wszPassword:[u8;13]@1` | `bank_wire.rs:674-713`, `trunk.rs:879-912` |
| `[34, 24]/[34, 25]` | C2S/S2C | Create cost is free | `0B+` / `1B` | Reply `[34, 25]`: `byRet:u8@0` (`0`=free, `1`=pay `100_000`, `2`=already has trunk) | `equip_and_slot.rs:68`, `trunk.rs:240-252` |
| `[34, 26]` | S2C | Potion extend result (potion `kind == 54`) | `3` B | `ret:u8@0` (`0\|2\|4`), `ext_pack_num:u8@1` (`1\|2`), `added_main_pack_num:u8@2` | `trunk.rs:454-469`, `potion.rs:635-638` |

### 2. Slot, Serial, HQ & Refusal Invariants
- **Capacities:** Main bank (`storage = 5`) = `20..100` slots (`byPackNum = 1..5`, `+20` per `[34, 7]` at `500_000` Dalant); Extended bank (`storage = 7`) = `0..40` slots (`byExtPackNum = 0..2`, `+20` per potion `kind == 54`, first potion also fills main bank to `100` free).
- **Slot indexing:** `[34, 4]` encodes `ExtList` (`byClientIndex = 100..139`) **before** `List` (`0..99`). `[34, 14]` IO Move takes **0-based target-storage-relative** `byClientSlotIndex` (`0..99` for `5`, `0..39` for `7`).
- **Serial consistency:** Move (`[34, 14]`), Swap (`[34, 15]`), Merge (`[34, 16]`), and Division (`[34, 10/12]`) **preserve item serials verbatim** (never re-allocated).
- **Withdraw HQ & fee rules:** Withdrawing (`5|7 → 0`) requires item `byRace == 0xFF || == player.race_index()` AND current map == player's HQ (`neutralb`=0, `neutralc`=1, `neutrala`=2), else `ERR_RACE (17)`. Withdraw fee = `storage_price * (stacks ? amount : 1) * (10_000 + tax) / 10_000`; deposit & money IO are free.
- **Refusal Codes:** `0` OK, `1` password, `2` no trunk, `3` password length (`2..=12`), `4` full size, `5` already exists, `6` money, `7` amount, `8` no room/invalid pair, `9` no item, `10` locked, `11` not stack, `12` other item, `13` too far (`>=100`), `14` not open, `15` hint answer, `17` race/HQ, `18` not storable, `19` char money cap, `20` bank money cap, `21` money input, `23` expired, `44` worn equip/embellish (`1|2`). Division `[34, 13]` negates codes `< 13` as `i8`.

### 3. Rust `systems/trunk.rs` & Godot `trunk_store.gd` / `trunk_layer.gd`
- **CRITICAL client fix required during implementation:** Replace legacy `decode_trunk_download` (`packets.rs:3249-3284`) which currently **skips `ExtList` completely** and drops `ext_pack_num`, `byRace`, `byCsMethod`, `dwT`.
- **Rust `TrunkRequest`:** `QueryCost`, `Establish { password, hint_index, hint_answer }`, `Open { password }`, `ChangePassword { prev, next, hint_index, hint_answer }`, `Extend`, `AlterSlot { storage, serial, slot }`, `Move { src_storage, dst_storage, serial, dst_slot }`, `Swap { src_storage, dst_storage, src_serial, dst_serial }`, `Merge { src_storage, dst_storage, src_serial, dst_serial, amount }`, `Divide { potion: bool, storage, src_serial, dst_serial, amount }`, `Money { deposit: bool, dalant, gold }`, `QueryHint`, `AnswerHint { answer }`.
  - `Trunk` caches pending `Move`/`Swap`/`Merge` so `[34, 17]` (`byRetCode == 0`) updates both `ItemBook.bag` and `Trunk.items` atomically with preserved serials.
- **Godot `trunk_store.gd` & `trunk_layer.gd`:**
  - State: `bank_state: int` (`-1` unknown, `0` free, `1` paid, `2` exists), `bank: Dictionary` (`{open, dalant, gold, main_packs, ext_packs, items: Array {storage, place, serial, table_code, item_index, amount, upgrade, race}}`).
  - Signals: `bank_updated()`, `bank_result(op: String, code: int)`, `bank_hint_index(code: int, index: int)`, `bank_password_recovered(code: int, password: String)` *(never logged)*.
  - Methods: `ask_bank_state()`, `create_bank(...)`, `open_bank(password)`, `close_bank()` *(client-side modal close; clears local view)*, `bank_move(...)`, `bank_swap(...)`, `bank_merge(...)`, `bank_divide(...)`, `bank_alter_slot(...)`, `bank_money(...)`, `extend_bank()`, `change_bank_password(...)`, `ask_bank_hint()`, `answer_bank_hint(answer)`.

---

## System D: Auction House / Unmanned Trader (`auction`, `MSG_TYPE = 30`)

Race-isolated Unmanned Trader (`zs-sim/src/auction.rs`, `zs-protocol/src/auction_wire.rs`, categories in `UnmendTrader.xml`).

### 1. Verified Wire Table (`[30, x]`, Little-Endian, `MAX_TRADER_LIST = 10`, `NAME_LEN = 17`)

| Opcode | Dir | Struct / Handler | Size | Field-by-Field LE Layout | Live Source |
|---|---|---|---:|---|---|
| `[30, 3]` | C2S | `pc_ATradeRegItemRequest` | `16` B | `byStoreIndex:u8@0, wItemSerial:u16@1, byAmount:u8@3, byItemTableCode:u8@4, wItemIndex:u16@5, dwPrice:u32@7, byTax:u8@11, bUseNpcLink:i32@12` | `auction_wire.rs:28-69`, `auction.rs:325-413` |
| `[30, 28]` | S2C | `_unmannedtrader_regist_item_success_result_zocl` | `25` B | `wItemSerial:u16@0, dwPrice:u32@2, dwRegedSerial:u32@6, dwListIndex:u32@10, dwTax:u32@14, dwLeftDalant:u32@18, wSepaSerial:u16@22` (`0xFFFF` if whole stack), `bySepaAmount:u8@24` | `auction_wire.rs:445-475`, `auction.rs:393-404` |
| `[30, 29]` | S2C | `_unmannedtrader_regist_item_error_result_zocl` | `7` B | `byRet:u8@0, wItemSerial:u16@1, dwRetParam1:u32@3` (`0` if `ERR_FULL_LIST`, else `0xFFFFFFFF`) | `auction_wire.rs:478-490`, `auction.rs:341-350` |
| `[30, 9]` | C2S | `pc_ATradeAdjustPriceRequest` | `12` B | `byStoreIndex:u8@0, wItemSerial:u16@1, dwNewPrice:u32@3, dwRegistSerial:u32@7, byTaxRate:u8@11` | `auction_wire.rs:72-104`, `auction.rs:451-495` |
| `[30, 10]` | S2C | `_a_trade_adjust_price_result_zocl` | `20` B | `byRetCode:u8@0, byTaxRate:u8@1, dwLeftDalant:u32@2, dwTax:u32@6, wItemSerial:u16@10, dwNewPrice:u32@12, dwRegistSerial:u32@16` | `auction_wire.rs:310-335`, `auction.rs:471-494` |
| `[30, 11]` | C2S | `pc_ATradeClearItemRequest` | `7` B | `byStoreIndex:u8@0, wItemSerial:u16@1, dwRegistSerial:u32@3` | `auction_wire.rs:107-128`, `auction.rs:499-520` |
| `[30, 12]` | S2C | `_a_trade_clear_item_result_zocl` | `7` B | `byRetCode:u8@0, wItemSerial:u16@1, dwRegistSerial:u32@3` | `auction_wire.rs:338-350`, `auction.rs:508-519` |
| `[30, 23]` | C2S | `pc_ATradeTaxRateRequest` | `0` B | *(empty payload)* | `auction.rs:523-537` |
| `[30, 24]` | S2C | `_atrade_taxrate_result_zocl` | `26` B | `byTaxRate:u8@0` *(no ret_code byte!)*, `dwEmblemBack:u32@1, dwEmblemMark:u32@5, wszGuildName:[u8;17]@9` | `auction_wire.rs:353-368`, `auction.rs:523-537` |
| `[30, 30]` | C2S | `pc_ATradeBuyItemRequest` | `93` B | `byDivision:u8@0, byClass:u8@1, bySubClass:u8@2, dwVer:u32@3, byStoreIndex:u8@7, byNum:u8@8, List:[(dwRegistSerial:u32, dwPrice:u32);10]@9..89, bUseNpcLink:i32@89` | `auction_wire.rs:131-180`, `auction.rs:641-692` |
| `[30, 31]` | S2C | `_unmannedtrader_buy_item_result_zocl` | `1` B or `10+22N` B | If `byRetCode ∉ {0, 0xFF}`: `1B` `[byRetCode]`. Else: `byRetCode:u8@0, dwPayDalant:u32@1, dwLeftDalant:u32@5, byNum:u8@9`, `N×22B`: `{byRet:u8@+0, dwPrice:u32@+1, wNewItemSerial:u16@+5, byItemTableCode:u8@+7, wItemIndex:u16@+8, dwDur:u64@+10, dwLv:u32@+18}` | `auction_wire.rs:493-536`, `auction.rs:667-691` |
| `[30, 32]` | C2S | `pc_ATradeRegedListRequest` | `14` B | `byStoreIndex:u8@0, byDivision:u8@1, byClass:u8@2, bySubClass:u8@3, bySortType:u8@4, dwVer:u32@5, byPage:u8@9, bUseNpcLink:i32@10` | `auction_wire.rs:183-222`, `auction.rs:541-636` |
| `[30, 33]` | S2C | `_unmannedtrader_search_list_result_zocl` | `499` B (fixed) | `byRet:u8@0, dwListIndex:u32@1, byDivision:u8@5, byClass:u8@6, bySubClass:u8@7, bySortType:u8@8, dwVer:u32@9, byPage:u8@13, dwMaxPage:u32@14, byNum:u8@18, List:[10×48B]@19..499` (`dwRegistSerial:u32@+0, byTableCode:u8@+4, wItemIndex:u16@+5, dwD:u64@+7, dwU:u32@+15, dwPrice:u32@+19, dwOwner:u32@+23, wszOwnerName:[u8;17]@+27, dwLeftSec:u32@+44`) | `auction_wire.rs:539-605`, `auction.rs:541-636` |
| `[30, 34]` | C2S | `pc_ATradeReRegistRequest` (claim/unlock expired) | `152` B | `byTaxRate:u8@0, byRegedNum:u8@1, List:[10×15B]@2..152` (`bRegist:u8@+0, wItemSerial:u16@+1, byAmount:u8@+3, byItemTableCode:u8@+4, wItemIndex:u16@+5, dwPrice:u32@+7, dwRegistSerial:u32@+11`) | `auction_wire.rs:225-285`, `auction.rs:828-882` |
| `[30, 37]` | S2C | `_unmannedtrader_re_regist_result_zocl` | `5 + 20N` B | `dwLeftDalant:u32@0, byNum:u8@4`, `N×20B`: `{byRet:u8@+0, bRegist:u8@+1, wItemSerial:u16@+2, dwPrice:u32@+4, dwRegedSerial:u32@+8, dwListIndex:u32@+12, dwTax:u32@+16}` | `auction_wire.rs:608-646`, `auction.rs:868-881` |
| `[30, 9]` | S2C | `_a_trade_sell_inform_zocl` (online seller paid) | `14` B | `wItemSerial:u16@0, dwAddDalant:u32@2, dwTaxDalant:u32@6, dwTotalDalant:u32@10` | `auction_wire.rs:288-307`, `auction.rs:796-805` |
| `[30, 25]` | S2C | Active listings inform (login + resync) | `1 + 19N` B | `byNum:u8@0`, `N×19B`: `{bWaitingRegister:u8@+0, wItemSerial:u16@+1, dwRegistSerial:u32@+3, dwPrice:u32@+7, dwLeftSec:u32@+11, dwListIndex:u32@+15}` | `auction_wire.rs:371-403`, `auction.rs:972-991` |
| `[30, 26]` | S2C | Offline sales settled inform (login, always sent) | `13 + 10N` B | `byNum:u8@0, dwTotalSold:u32@1, dwTotalTax:u32@5, dwCurInvenDalant:u32@9`, `N×10B`: `{wItemSerial:u16@+0, dwSellDalantAfterTax:u32@+2, dwTax:u32@+6}` | `auction_wire.rs:406-426`, `auction.rs:939-961` |
| `[30, 27]` | S2C | Online 72h expiry inform | `11` B | `byFlag:u8@0, wItemSerial:u16@1, dwRegistSerial:u32@3, dwPrice:u32@7` | `auction_wire.rs:429-442`, `auction.rs:1009-1035` |
| `[30, 38]` | S2C | Offline 72h expiry inform (login, if any) | `2 + 10N` B | `byFlag:u8@0, byNum:u8@1`, `N×10B`: `{wItemSerial:u16@+0, dwRegistSerial:u32@+2, dwPrice:u32@+6}` | `auction_wire.rs:649-665`, `auction.rs:962-968` |
| `[30, 39]` | S2C | Fixed registration tax notice (login) | `1` B | `[1u8]` | `auction_wire.rs:668-671`, `auction.rs:969` |

### 2. Behavioral & Refusal Rules
- **Bag lock & stack split:** Listed items remain in seller's bag with `m_bLock = true`. Partial stack splits off into a new bag slot `wSepaSerial` (`0xFFFF` if whole stack). Cancel (`[30, 11]`) or expired-claim (`[30, 34]`, `bRegist=false`) unlocks the bag item.
- **Staff restriction (`auction.rs:265, 728`):** `m_byUserDgr != 0` is **unconditionally blocked** (`ERR_STAFF_ACCOUNT = 21` on register, `ERR_ACCOUNT_KIND = 35` on buy) — **NOT** gated by `release_service_mode`. Local tests must use non-staff test accounts (`dgr == 0`).
- **Limits, fees & expiry:** 5 active listings normal / 10 Specialist (`m_nClass == 3`), 72h duration, max price `2_000_000_000`. Register & reprice fee = `price / 1000` (`0.1%`). Sale tax = Patriarch rate (`5..=20%`). **Server never re-registers on `[30, 34]`:** `bRegist == true` unlocks & removes listing and returns `ERR_NO_REREGISTER (99)`; UI should offer **Claim / Unlock** (`bRegist = false`) and then let the player re-list via `[30, 3]`.
- **Versioning (`dwVer`):** Per-`(division, class)` version starts at `1`. Search returns `ERR_LIST_UNCHANGED (10)` when `req.dwVer == current`; Buy returns `ERR_OLD_VERSION (52)` if `req.dwVer != current` — client must pass the `dwVer` received in `[30, 33]` and refresh on `52`.
- **Settlement:** Online seller gets immediate Dalant + bag item deleted + `[30, 9]`; offline seller is settled at next login via `[30, 26]`.
- **Key Refusal Codes (`auction.rs:37-73`):** `2` too far, `3` not tradeable, `6` list full, `8` not found, `9` wrong item, `10` list unchanged, `13` bag full to split, `14` cash item / not listed / bad category, `15` locked, `17` bad amount, `21` staff account, `22` bad price, `23` force item, `25` serial mismatch, `32` other race, `34` seller money cap, `35` buyer staff account, `37` seller item missing, `39` own item, `40` already sold, `41` closed, `42` bag full, `43` buyer money shortfall, `44` price changed, `51` no category, `52` stale `dwVer`, `62` empty category, `63` bad page, `70` zero serial, `99` no re-register, `201` low Dalant for 0.1% fee, `203` not closed, `204` fatigue, `255` partial batch buy (`RET_PARTLY_BOUGHT`).

### 3. Rust `systems/auction.rs` & Godot `auction_store.gd` / `auction_layer.gd`
- **CRITICAL client fix required during implementation:** Existing `decode_auction_result` / `decode_auction_search_list` (`packets.rs:3284-3328`) and `adapter.rs:1453-1474` are completely mismatched with live `auction_wire.rs` (listen for non-existent `[30,4]`/`[30,35]`, miss `[30,28]`/`[30,29]`, misread `[30,24]`, `[30,10]`, `[30,12]`, `[30,31]`, and `[30,33]`'s 48B entries at offset 19). Moving `MSG_TYPE = 30` into `systems/auction.rs` replaces all of those cleanly.
- **Rust `AuctionRequest`:** `TaxRate`, `Search { store_index, division, class, sub_class, sort_type, ver, page, use_npc_link }`, `Register { store_index, bag_serial, amount, price, use_npc_link }`, `AdjustPrice { store_index, bag_serial, regist_serial, new_price }`, `Cancel { store_index, bag_serial, regist_serial }`, `Buy { store_index, division, class, sub_class, ver, use_npc_link, items: Vec<{ regist_serial, price }> }`, `ClaimExpired { items: Vec<{ bag_serial, amount, table_code, item_index, price, regist_serial }> }`.
- **Rust `AuctionEvent`:** `TaxRate { tax_rate, emblem_back, emblem_mark, guild_name }`, `SearchPage { ret, division, class, sub_class, sort_type, ver, page, max_page, rows }`, `OwnListings { active, expired }`, `RegisterResult { ok, ret, bag_serial, regist_serial, price, tax, dalant, sepa_serial, sepa_amount }`, `AdjustPriceResult { ret, dalant, tax, bag_serial, new_price, regist_serial }`, `CancelResult { ret, bag_serial, regist_serial }`, `BuyResult { ret, pay_dalant, dalant, entries }`, `ClaimResult { dalant, entries }`, `SoldOnline { bag_serial, added_dalant, tax_dalant, total_dalant }`, `SoldOffline { total_sold, total_tax, dalant, entries }`, `ExpiredOnline { bag_serial, regist_serial, price }`.
- **Godot `auction_store.gd` & `auction_layer.gd`:** Maintains `auction: Dictionary` (`{tax_rate, guild_name, ver, page, max_page, rows, own_active, own_expired}`), emits `auction_updated()`, `auction_result(op, code)`, `auction_sold(info)`. Bag `locked` state updates strictly from `[30, 25/28/12/37/9/26]`.

---

## Local PG 17 `testworld` Verification Plan (Before Any Install)

All tests run on `127.0.0.1` against the local PG 17 test DB with **non-staff (`dgr == 0`)** test accounts (plus 1 staff account for negative auction tests):
1. **NPC Shop & Exchange (`store`):**
   - Query store list (`[12, 8]` → `[12, 9]`) & economy rate (`[12, 15]`); verify live `tax_rate` & `exchange_rate`.
   - Buy normal + stackable + limited-stock item (`[12, 1]` → `[12, 2]` + `[12, 18]`), verify bag serials, Dalant/Gold/ActionPoint deductions, and refusal codes (`3` far, `4` bag full, `13/14` insufficient funds, `19` stock exceeded).
   - Sell item (`[12, 4]` → `[12, 5]`), verify profit matches server formula and refusal on locked/unsellable item (`10`/`15`).
   - Exchange Dalant→Gold (`[12, 10]`) & Gold→Dalant (`[12, 11]`) near bank NPC (`<100` vs `>=100` → `13`), verify exact 10% fee, cap refusal (`2`), and relog persistence.
2. **Bank / Trunk (`trunk`):**
   - Query cost (`[34, 24]` → `[34, 25]`), establish bank (`[34, 1]` → `[34, 2]` + `[34, 4]`), verify `100_000` Dalant deducted; test wrong password (`1`) and bad length (`3`).
   - Deposit, withdraw (check HQ race check `17` & withdraw fee), swap (`[34, 15]`), merge (`[34, 16]`), divide (`[34, 10/12]`), and money deposit/withdraw (`[34, 18]` → `[34, 19]`); verify **serials never change** across bag↔trunk.
   - Extend main bank (`[34, 7]` → `[34, 8]`, `+20` slots, `500_000` Dalant) and extended bank (`kind == 54` potion → `[34, 26]`, `+20/+40` slots); deposit into `storage = 7` (`byClientIndex 100..139`), relog, and confirm `[34, 4]` downloads `ExtList` + `List` intact.
   - Password change (`[34, 5]`) & hint recovery (`[34, 20/22]`), verifying zero password strings appear in `user://logs/client.log`.
3. **Auction House (`auction`, 2 non-staff clients A & B + 1 staff client S):**
   - Client S (`dgr > 0`): register → refused `21`; buy → refused `35`.
   - Client A: register full item & partial stack (`[30, 3]` → `[30, 28]` with `wSepaSerial`), verify bag item locked and `0.1%` fee deducted; adjust price (`[30, 9]` → `[30, 10]`); cancel one (`[30, 11]` → `[30, 12]`), verify unlocked.
   - Client B: search (`[30, 32]` → `[30, 33]`), test `dwVer` unchanged (`10`) and stale buy (`52`), then buy (`[30, 30]` → `[30, 31]`). Verify Client A online receives `[30, 9]` + Dalant + bag item deleted; repeat with Client A offline and verify `[30, 26]` settlement on relog.
   - Verify concurrent buy by two clients (second gets `40` `ERR_ALREADY_SOLD`), full-bag buy (`42`), and insufficient funds (`43`).

---

## Server Gaps Identified for `REQUESTS_TRACK_8.md` (Log Only — No Server Edits Here)

1. **Item Repair `[12, 6]` / `[12, 7]` absent** in `zs-sim` / `zs-protocol` (only MAU repair `[23, 7]`/`[23, 8]` exists).
2. **`item_store.rs:207-222` `money_type` fallback:** `money_type < 0` or `> 6` falls back to Dalant instead of fail-closed rejection (and `store_and_trunk.rs:35` doc comment contradicts actual `2|3=PvP Cash, 4..=6=ActPoint[0..3]`).
3. **Zero-amount exchange no-op (`store_and_trunk.rs:479-540`):** `dwDalant < rate` or `dwGold == 0` returns `byErrCode = 0`.
4. **`trunk.rs:617-656` (`pc_TrunkIoMergeRequest`)** skips `check_trunk_race` when withdrawing via merge into an existing bag stack (unlike move/swap).
5. **`trunk.rs:679-695` (`pc_TrunkAlterItemSlotRequest`)** skips `trunk_user` / `check_trunk_open` checks and allows `byClientSlotIndex < 100` on `STORAGE_POS_EXT_TRUNK` (max 40).
6. **`potion.rs:635-638` + `trunk.rs:454-469` (`pc_PotionUseTrunkExtend`):** potion is consumed even when `[34, 26]` returns `ERR_NO_TRUNK (2)` or `ERR_FULL_SIZE (4)`.
7. **`auction.rs:265, 728`:** staff `m_byUserDgr != 0` block is unconditional (not gated by `release_service_mode`, unlike guild/council/chipwar) — intentional or worth confirming with Track 8.
