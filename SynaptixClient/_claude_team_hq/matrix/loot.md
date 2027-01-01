# Loot

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Loot | pick up a loot box | N 202694 | `[7,2]` pc_TakeGroundingItem upgrade_and_loot.rs:528 | bridge pickup_item_box; used by loot_director.gd; answers: [7,3] wired, [7,4] wired | native CGUIAutoTakeItemWindow; ours: world boxes | item.spr icons; common (1,9,16..26) | live | local server 1 Jan, scenario_items | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,20]` itembox create | N 158345 | upgrade_and_loot.rs:218 | adapter.rs:1207 ItemBoxAppeared | wired |
| `[3,28]` itembox destroy | N 158371 | upgrade_and_loot.rs:357 | adapter.rs:1217 ItemBoxGone | wired |
| `[7,1]` itembox state change | N 158427 | upgrade_and_loot.rs:344 | - | missing |
