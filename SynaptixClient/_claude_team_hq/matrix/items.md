# Items

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Items | throw an item away | N 202697 | `[7,5]` pc_ThrowStorageItem upgrade_and_loot.rs:365 | bridge drop_item; answers: [7,6] wired | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | tested | local server 1 Jan, scenario_items | - |
| Items | use a potion | N 202700 | `[7,7]` pc_UsePotionItem potion.rs:110 | bridge use_potion; answers: [7,8] wired | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | tested | local server 1 Jan, scenario_fight (health potion) | - |
| Items | add a bag | N 202721 | `[7,21]` pc_AddBag inventory.rs:850 | build_add_bag_request (no bridge); answers: [7,22] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | decoded | none | - |
| Items | use a lost-EXP item | N 202724 | `[7,26]` pc_UseRecoverLossExpItemRequest growth.rs:827 | none; answers: [7,27] missing | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | use a firecracker | N 202739 | `[7,37]` pc_UseFireCrackerItem upgrade_and_loot.rs:461 | none; answers: [7,38] missing, [7,39] missing | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | check set item | N 202742 | `[7,45]` pc_SetItemCheckRequest combat.rs:404 | none; answers: [7,46] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | use the soccer ball | N 202745 | `[7,46]` soccer_ball notices.rs:321 | none; answers: [7,47] missing, [7,48] missing | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | use a detector | N 202748 | `[7,49]` pc_UseRadarItem minor_requests.rs:144 | none; answers: [7,50] missing | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | radar character list | N 202751 | `[7,51]` pc_RadarCharInfo minor_requests.rs:190 | none; answers: [7,52] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | use an NPC call item | N 202754 | `[7,59]` pc_NPCLinkCheckItemRequest minor_requests.rs:259 | none; answers: [7,60] missing, [7,61] missing | native CGUIInventoryWindow hotbar; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | rename character with cash item | N 202760 | `[7,66]` pc_CharacterRenameCash rename.rs:46 | none; answers: [7,67] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | rearrange force list | N 202854 | `[13,2]` pc_ForceInvenChangeRequest dark_hole.rs:33 | none; answers: [13,3] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | rearrange animus list | N 202857 | `[13,4]` pc_AnimusInvenChangeRequest animus.rs:736 | none; answers: [13,5] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | split a resource stack | N 202860 | `[13,6]` pc_ResSeparation inventory.rs:897 | build_res_separation_request (no bridge); answers: [13,7] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | tested | local server 1 Jan, scenario_items | - |
| Items | merge resource stacks | N 202863 | `[13,8]` pc_ResDivision inventory.rs:974 | build_res_division_request (no bridge); answers: [13,9] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | tested | local server 1 Jan, scenario_items | - |
| Items | split potion slot | N 202866 | `[13,12]` pc_PotionSocketSeparation inventory.rs:1073 | none; answers: [13,13] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | merge potion slot | N 202869 | `[13,14]` pc_PotionSocketDivision inventory.rs:1102 | none; answers: [13,15] missing | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |
| Items | move an item in the bag | N 202872 | `[13,16]` pc_AlterItemSlotRequest inventory.rs:1057 | none | native CGUIInventoryWindow; ours: arsenal_window (no live bag) | item.spr icons; inventory (6,0,*), (6,2,*) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,44]` fcitem inform | N 102553 | growth.rs:389 | - | missing |
| `[3,60]` potion delay time information | N 111053 | potion.rs:552 | - | missing |
| `[7,23]` delete storage inform | N 105034 | pc_room.rs:127 | items.rs:113 | wired |
| `[7,25]` alter item dur | N 106119 | site not found | items.rs:114 | wired |
| `[7,53]` radar delay inform | N 109871 | minor_requests.rs:251 | - | missing |
| `[7,69]` add lend item result | N 450914 | site not found | - | server does not send |
| `[7,71]` lend item time expired | N 111209 | lend_items.rs:97 | - | missing |
| `[7,108]` use potion result other | N 102930 | potion.rs:396 | - | missing |
| `[7,109]` remove potion effect inform | N 405053 | potion.rs:484 | - | missing |
| `[7,110]` remain potion buf use time inform | N 405029 | potion.rs:541 | - | missing |
