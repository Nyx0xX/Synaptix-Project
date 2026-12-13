# Native RF Online 4.15 Data Table Catalog (`.EDF` / `.DAT`)

> **Milestone:** GM-2 Verified (`2026-11-22`, Track 02; foundation readers completed in GM-0 + WP2)
> **Implementation:** `src/data/` (`EdfFile`, `RecordArray`, `ItemTables`, `ItemNames`, `MapTable`, `ResourceTable`, `LocaleTexts`, `StringTable`, `TextField`, `ItemTableMap.gen.h`)
> **Native References:** `sub_5CB890` / `5CBA00` / `5CBB00` (EDF cipher), `sub_5CD7C0` (`RecordArray`), `sub_5DB090` (`Item.edf` & `NDItem.edf`), `sub_5DF1A0` (`NDLanguage.edf`), `sub_5E43C0` (`Resource.edf`)

## 1. Container & Text Rules
- **Container (`EdfFile`):** 29-byte magic header `"RF Online by OdinTeam s(^O^)z"`, `u32 payloadLength`, encrypted payload, and 256-byte trailing key block restored via per-byte alternating bit twiddle + reverse + pairwise swap (`sub_5CBB00`), decrypted via alternating `-/+ key[(i+1)%256]` (`sub_5CBA00`).
- **Character Sets:** Game text tables under `DataTable\en-ph\` are CP1252 (`core::Cp1252ToUtf8`), while client `.spt` / `WaveList.spt` comments/paths are CP949 (`core::Cp949ToUtf8`).

## 2. Live `DataTable\` Survey (`49` Shipped `.edf` Files, `0` Failures)

`EdfInstall.EveryFileHasAnExactReader` verifies every `.edf` shipped under `RFO_AoP_415\Client\DataTable\`:
- **19 typed custom/locale readers (`0` failures):**
  - `Item.edf` (`46` coded sections `0xF100..0xF12D` + `0xF12F` metadata, `14,935,190 / 14,935,190 B`, `0` unknown sections).
  - `Map.edf`, `Resource.edf` (`9` groups `Player`..`Force`, resolving `16,133` archive + `2,229` loose paths).
  - Locale twins (`en-ph/` + `ru-ru/`): `NDEventShip.edf`, `NDItem.edf` (`44` name blocks + `46` description blocks), `NDLanguage.edf` (`5,945` entries), `NDMap.edf`, `NDMsgMonster.edf`, `NDQuest.edf`, `NDStore.edf`, `UIHelp.edf`.
- **22 multi-block `RecordArray` readers (`0` failures):**
  - Root: `Character.edf` (7 blocks), `EventShip.edf` (7), `ItemCombine.edf` (2), `ItemPremium.edf` (1), `ItemSetEffect.edf` (1), `ItemTimer.edf` (1), `MsgEvent.edf` (1), `PlayerCharacter.edf` (1), `Quest.edf` (12), `SkillForce.edf` (5), `Store.edf` (1), `itemcash.edf` (1).
  - Locale pairs (`en-ph/` + `ru-ru/`): `NDCharacter.edf` (4), `NDItemCash.edf` (1), `NDMsgEvent.edf` (1), `NDSkillForce.edf` (5), `PcRoom.edf` (1).
- **8 decode-only `.edf` files (`en-ph/` + `ru-ru/` `Exp.edf`, `GameData.edf`, `Hint.edf`, `Player.edf`):** no native reader in 4.15 decompile; EDF container decrypt + length integrity verified byte-exact (`0` failures).
- **Important Locale Finding (`Item.edf` vs `NDItem.edf`):** `en-ph/NDItem.edf` matches all 44 name section counts of `Item.edf` strictly; `ru-ru/NDItem.edf` diverges on 10 tables (legacy locale file shipped in install, logged as informational).

## 3. Server-to-Client Item Table Mapping
- **Verified (`ItemTableMap.gen.h`, `ItemTables::ServerToClientTableMapIsConsistent`):** 17 of the first 37 server `byTableCode` values differ from `Item.edf` section indices (`table = code - 0xF100`); codecs in `src/net/` must always map server table codes through `ItemTableMap.gen.h` (never index `Item.edf` sections directly by raw wire `byTableCode`).
