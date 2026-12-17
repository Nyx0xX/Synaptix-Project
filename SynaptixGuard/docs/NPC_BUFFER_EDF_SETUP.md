# NPC Buffer — EDF & Server DataTable Setup Guide

> **Policy Notice:** `RFO_AoP_415/Client/DataTable/*` is a protected boundary and is **never** edited automatically by SynaptixGuard agents. Apply these data-table edits manually via **SynaptixStudio** (or your EDF/DAT editor) and deploy matching client/server tables.

---

## 1. Custom NPC Button ID Assignment

`Hooks::NpcButtonHook` reserves official CCR button IDs **`1..155`** untouched and routes **`156..255`** to Synaptix mods:

| Button ID | Feature | Authority |
|---|---|---|
| `1..155` | Official CCR NPC actions | Frozen / Native `sub_4613A0` |
| **`156`** | **NPC Buffer (`NpcBuffer`)** | `Hooks::NpcButtonHook::ButtonIdNpcBuffer` |
| `157` | Auction House | `Hooks::NpcButtonHook::ButtonIdAuctionHouse` |
| `158` | Item Collection | `Hooks::NpcButtonHook::ButtonIdItemCollection` |

---

## 2. Client DataTable Edits (`RFO_AoP_415/Client/DataTable/`)

### 2.1 `Store.edf` (`StoreList` table)
For each Buffer NPC entry (for example `n_buf_bell`, `n_buf_cora`, `n_buf_accr`, or an existing HQ NPC you want to add a Buffer button to):
1. Open `Store.edf` in **SynaptixStudio**.
2. Set **`NPCClass1`** (or the next unused `NPCClass1..10` slot) to **`156`**.
   - Client reads `*(uint8_t*)(pStoreRecord + 0x71C + buttonIndex)` in `sub_4613A0`.
   - Values `156..255` fit cleanly inside the 8-bit `NPCClass` byte.
3. Add a localized button caption in `NDLanguage.edf` / `StoreList` if your Studio template maps custom button captions (or reuse an existing dialogue button slot label such as `"Buff Service"`).

### 2.2 `Character.edf` (NPC Model & Display Name)
If creating dedicated Buffer NPCs instead of adding button `156` to an existing HQ merchant:
1. Clone an existing racial town NPC record in `Character.edf` for:
   - `n_buf_bell` — Bellato HQ Buffer NPC (Race `0`)
   - `n_buf_cora` — Cora HQ Buffer NPC (Race `1`)
   - `n_buf_accr` — Accretia HQ Buffer NPC (Race `2`)
2. Ensure `m_strCode` matches `StoreList.dat`'s `m_strStore_NPCcode` verbatim.

---

## 3. Server DataTable Edits (`RFO_AoP_415/Server/Zoneserver/RF_Bin/script/`)

### 3.1 `StoreList.dat`
1. Open `StoreList.dat` in **SynaptixStudio** (or export from the same workbook as `Store.edf`).
2. For each Buffer NPC's `_StoreList_fld` record, set **`m_nNpc_Class[0]`** (or matching slot `0..9`, `int32` at record offset `+0x150`) to **`156`**.
   - **Authoritative Server Check:** When `RequireNpcClass = true` in `Mod_NpcBuffer.lua` (the default), ZoneServer verifies `g_NPC[i].m_pItemStore->m_pRec->m_nNpc_Class[0..9]` contains `156`. Players cannot spoof `[17, 115]` packets against arbitrary merchants or monsters.
3. Optionally restrict to specific NPC codes by populating `NpcCodes = { ["n_buf_bell"] = true, ... }` in `Mod_NpcBuffer.lua`.

### 3.2 `NPCharacter.dat` & Map Spawn Dummies
1. If adding new NPCs (`n_buf_bell`, `n_buf_cora`, `n_buf_accr`), add matching records in `NPCharacter.dat` and place binding dummies in each racial HQ map script (`NeutralB`, `NeutralC`, `NeutralA` / HQ maps) within safe zones.
2. Verify `StoreList.dat`'s `m_strBinding_DummyName` and `m_strStore_MAPcode` match the spawned dummy.

---

## 4. Verified 4.15 Buff Record Reference (`Force.dat` & `ClassSkill.dat`)

Default entries pre-configured in `content/server/Synaptix/Mods/Mod_NpcBuffer.lua` (all verified directly against shipped 4.15 `.dat` files):

| Race | Display Name | Table (`Code`) | `Index` | Hex Code | `wBuffKey` | Lv 6 Duration (`m_nContEffectSec[5]`) |
|---|---|---|---|---|---|---|
| Bellato (`0`) | Agility | `Force.dat` (`1`) | `18` | `7106` | `0x1012` | `720s` (12m 00s) |
| Bellato (`0`) | Velocity | `Force.dat` (`1`) | `17` | `7105` | `0x1011` | `720s` (12m 00s) |
| Bellato (`0`) | Aegis | `Force.dat` (`1`) | `19` | `7107` | `0x1013` | `720s` (12m 00s) |
| Cora (`1`) | Celerity | `Force.dat` (`1`) | `0` | `8000` | `0x1000` | `720s` (12m 00s) |
| Cora (`1`) | Velocity | `Force.dat` (`1`) | `5` | `8005` | `0x1005` | `720s` (12m 00s) |
| Cora (`1`) | Acuity | `Force.dat` (`1`) | `6` | `8006` | `0x1006` | `720s` (12m 00s) |
| Accretia (`2`) | Nimble Joint | `ClassSkill.dat` (`2`) | `471` | `4F1EF` | `0x21D7` | `1080s` (18m 00s) |

> **Important:** Do **not** use legacy spec indices (`Force 0/1/3` for Bellato, `Force 16/17/18` for Cora, or `Skill 6` for Accretia). In 4.15, `Force 1` (Sacrifice), `Force 16` (Healing), and `Skill 6` (Death Blow) are non-continuous (`m_nContEffectType == -1`) and are automatically rejected by ZoneServer validation.

---

## 5. Testing Without EDF Edits (GM / Dev Verification)

Before editing any `.edf` / `.dat` files, you can verify the complete `[17, 115]`/`[17, 116]` pipeline end-to-end:
1. In `Mod_NpcBuffer.lua`, temporarily set:
   ```lua
   AllowSlashCommand = true,
   RequireGmForSlash = true,
   MinGmGrade        = 2,
   ```
2. Reload Lua (`%luareload` or `%npcbuff reload`).
3. Log in on a GM character and type `/buffer` in normal chat (client intercepts and swallows the chat packet) or `%npcbuff` in GM chat.
4. Set `AllowSlashCommand = false` before opening to live players.
