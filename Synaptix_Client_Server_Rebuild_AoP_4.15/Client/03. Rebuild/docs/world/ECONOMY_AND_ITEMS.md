# Economy, 5-Bag Inventory, Equipment, Crafting & Trade Spec (GM-7)

## 1. Wire Protocol (`src/net/`)
Verified against `RF_Online_415.bin.c` (`sub_55C9B0`, `sub_55D8B0`, `sub_5648C0`..`sub_56AA00`, `sub_5788C0`..`sub_5796D0`):
- **Download Packets (`kTypeInit = 3`)**:
  - `[3, 6]` `DecodeInvenDownloadResult`: `3 B` header (`byRet`, `byBagNum`, `byListNum`) + `21 B` `InvenItemEntryZocl` entries (`tableCode`, `itemIndex`, `dur`, `dur2`, `clientIndex` `0..99`, `lv` talic bitfield, `csMethod`, `itemTime`). Verified live on `ZoneServer_Regular_1_0_x64.exe` (`39` items decoded).
  - `[3, 12]` `DecodeQuestDownloadResult`: `2 B` header + `14 B` `QuestEntryZocl` entries.
- **Item / Storage / Trade Codecs (`kTypeItem = 7`, `kTypeInventory = 13`, `kTypeTrade = 18`)**:
  - `[7, 2]` Loot (`4 B`), `[7, 5]` Drop (`4 B`), `[7, 7]` Use Potion (`11 B`), `[7, 9]`/`[7, 13]` Equip/Off (`4 B`), `[7, 15]` Shop Buy (`6 + 4*n B`), `[7, 17]` Shop Sell (`12 + 4*n B`), `[7, 30]` Ore Cutting (`4 B`).
  - `[13, 2]` Storage Move (`6 B`), `[13, 6]` Storage Split (`3 B`), `[13, 18]` Combine (`3 B`).
  - `[18, 22]` Trade OK (`16 B`) computed via `CalcCodeKey` (`sub_896220`).

## 2. World RPG State Machine (`src/world/RpgSystems.{h,cpp}`)
- **5-Bag Inventory (`100` slots = `5 x 20`)**, **8 Equipment slots**, **100-slot Trunk/Bank**, **Dalant/Gold** balances.
- **Talic Upgrade Bitfield (`dwLv`)**: `PackUpgradeBits`, `UnpackSocketCount`, `UnpackTalicAt`, `UnpackUpgradeLevel` (`(dwLv >> 28) & 0xF` sockets, 7 x 4-bit nibbles `0..13` talic or `0xF` empty).
- **Atomic Economy Rules**: `MoveItem`, `SplitStack`, `DropItem` (respects `locked` flag), `EquipItem`/`UnequipItem`, `UseConsumable`, `ShopBuy`/`ShopSell`/`ShopRepair`, `TrunkDepositItem`/`TrunkWithdrawItem`/`TrunkDepositDalant`/`TrunkWithdrawDalant`, `UpgradeItem`, `CombineItems`, `ProcessOre`, `UpdateQuestProgress`/`CompleteQuest`, atomic P2P `ConfirmTrade` (validates both locked & capacity before mutating), `Vending`, and `UTS` listings.

## 3. UI Integration (`src/ui/UiSystem.{h,cpp}`)
- `UI-09..11`: Toggleable 5-bag Inventory/Equipment grid & Quest Tracker rendered in the single-pass `UiQuadInstance` buffer (`81.38 FPS`, `0.079 ms` CPU UI build at 509 live entities).
