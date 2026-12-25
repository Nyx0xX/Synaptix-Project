# Milestone 4 (`M4`) Integration Manifest & Symbol Concordance (`SynaptixZoneServer`)

This archive contains the complete, `#![forbid(unsafe_code)]`, zero-`.unwrap()` Milestone 4 (`M4`) Rust modules engineered in parallel across 3 specialist tracks and verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`):

1. `crates/zs-protocol/src/item_wire.rs` — All 40 M4 packed LE wire structs (`[3, 20]`, `[3, 28]`, `[3, 34]`, `[7, 2..23]`, `[11, 19]`, `[12, 1..11]`, `[13, 6..16]`, `[17, 15]`, `[20, 3]`, `[34, 1..25]`, `[57, 3..4]`).
2. `crates/zs-data/src/m4_tables.rs` — MSVC x64 stride-verified binary `.dat` decoders (`GetItemTableCode` @ `0x140010D40`, `IsOverLapItem` @ `0x1400168F0`, `_DfnEquipItem_fld` `540B`, `_WeaponItem_fld` `844B`, `_PotionItem_fld` `664B`, `_BagItem_fld` `392B`, `_ItemUpgrade_fld` `216B`, `_StoreList_fld` `14,284B`, `_CashShop_fld` `240B`).
3. `crates/zs-db/src/m4_persistence.rs` — PostgreSQL 17 DDL & transactional `sqlx` persistence (`world_character_items`, `world_account_trunk`, `world_account_trunk_items`, and ACID `FOR UPDATE` `account_billing.cash_balance` + `cash_transactions`).
4. `crates/zs-sim/src/inventory.rs` — `_STORAGE_LIST` & `_STORAGE_LIST_db_con`, `dev_loot_item` (`0x140085550`), `pc_EquipPart` (`0x140077F80` + `[3, 34]` `CircleReport`), `pc_OffPart` (`0x140078AF0`), `pc_EmbellishPart` (`0x140078440`), `pc_UsePotionItem` (`0x140077A30`), `pc_AddBag`, `pc_ResSeparation`, `pc_ResDivision`, `pc_AlterItemSlotRequest`.
5. `crates/zs-sim/src/upgrade_and_loot.rs` — Exact 32-bit `dwUptInfo` Talic bitpacking (`GetBitAfterSetLimSocket`, `GetItemUpgLimSocket`, `GetItemUpgedLv`, `GetTalikFromSocket`, `GetBitAfterUpgrade`, `GetBitAfterDowngrade`), `pc_UpgradeItem` (`0x14007BA10` with exact `11 x 7` `S_DW_ITEM_UPG_SUC_RATE`, `S_DW_ITEM_MISS_RATE`, `S_DW_TALIK_MISS_RATE`), `pc_DowngradeItem` (`0x14007D100`), and 5,064-slot `CItemBox` ground loot arena (`CreateItemBox` @ `0x14010F840`, `pc_ThrowStorageItem` @ `0x14007E500`, `pc_TakeGroundingItem` @ `0x14007D7E0`).
6. `crates/zs-sim/src/store_and_trunk.rs` — `CItemStore` (`pc_StoreListRequest`, `pc_BuyItemStore` @ `0x1400AEF40`, `pc_SellItemStore` @ `0x1400B0390`), `eGetRate` (`0x14021F710`), `pc_ExchangeDalantForGold` (`0x1400B0D30`) & `pc_ExchangeGoldForDalant` (`0x1400B11D0`), `TrunkState` (`[34, 1..25]`), and `CashItemRemoteStore` (`BuyByCash` @ `0x14026B410`).

## `docs/SYMBOL_CONCORDANCE.md` M4 Additions

| Native PDB Symbol | VA / RVA | Rebuild Rust Symbol | File & Module | Reason for Deviation |
| --- | --- | --- | --- | --- |
| `_STORAGE_LIST::_db_con` | `.h:18530` | `_STORAGE_LIST_db_con` | `crates/zs-sim/src/inventory.rs` | Rust does not allow nested `struct` definitions inside another `struct` namespace. |
| `_alter_item_slot_request_clzo::__list` | `.h:38157` | `_alter_item_slot_request_clzo_list` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_buy_store_request_clzo::_list` | `.h:35065` | `_buy_store_request_clzo_list` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_buy_store_success_zocl::_list` | `.h:36645` | `_buy_store_success_zocl_list` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_sell_store_request_clzo::_list` | `.h:36051` | `_sell_store_request_clzo_list` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_store_list_result_zocl::_store_pos` | `.h:33540` | `_store_list_result_zocl_store_pos` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_trunk_download_result_zocl::_list` | `.h:41646` | `_trunk_download_result_zocl_list` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_request_csi_buy_clzo::__item` | `.h:35386` | `_request_csi_buy_clzo_item` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
| `_result_csi_buy_zocl::__item` | `.h:35409` | `_result_csi_buy_zocl_item` | `crates/zs-protocol/src/item_wire.rs` | Flattened C++ nested wire struct identifier. |
