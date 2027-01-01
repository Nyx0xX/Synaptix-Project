# Upgrade and talics

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Upgrade and talics | make an item | N 202712 | `[7,15]` pc_MakeItem crafting.rs:726 | none; answers: [7,16] missing | native CGUIItemUpgradeWindow CGUIItemMakeWindow CGUIItemListWindow; ours: none yet | item.spr icons; itemupgrade (15,0,*); itemmake (14,*) | missing | none | - |
| Upgrade and talics | upgrade with a talic | N 202715 | `[7,17]` pc_UpgradeItem crafting.rs:505 | bridge upgrade_item; answers: [7,18] missing | native CGUIItemUpgradeWindow CGUIItemMakeWindow CGUIItemListWindow; ours: none yet | item.spr icons; itemupgrade (15,0,*); itemmake (14,*) | tested | local server 1 Jan, scenario_fixes (bag equals server after new login; fix p2d1) | - |
| Upgrade and talics | downgrade an upgrade | N 202718 | `[7,19]` pc_DowngradeItem crafting.rs:582 | none; answers: [7,20] missing | native CGUIItemUpgradeWindow CGUIItemMakeWindow CGUIItemListWindow; ours: none yet | item.spr icons; itemupgrade (15,0,*); itemmake (14,*) | missing | none | - |
| Upgrade and talics | exchange talic crystals | N 202763 | `[7,75]` pc_TalikCrystalExchange minor_requests.rs:297 | none; answers: [7,76] missing | native CGUIItemUpgradeWindow CGUIItemMakeWindow CGUIItemListWindow; ours: none yet | item.spr icons; itemupgrade (15,0,*); itemmake (14,*) | missing | none | - |
| Upgrade and talics | talic recovery list | N 202835 | `[12,19]` pc_TalikRecoverList pvp.rs:361 | none; answers: [12,20] missing | native CGUIItemUpgradeWindow CGUIItemMakeWindow CGUIItemListWindow; ours: none yet | item.spr icons; itemupgrade (15,0,*); itemmake (14,*) | missing | none | - |
