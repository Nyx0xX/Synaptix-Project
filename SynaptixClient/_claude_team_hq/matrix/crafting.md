# Crafting

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Crafting | combine items | N 202727 | `[7,28]` pc_CombineItem crafting.rs:849 | build_combine_item_request (no bridge); answers: [7,29] decoded | native CGUILeonCombineWindow CGUIItemCombineWindow CGUIItemCombineResultWindow; ours: none yet | item.spr icons; itemupgrade; itemcombine (27,0,0) | decoded | none | - |
| Crafting | exchange an item | N 202730 | `[7,30]` pc_ExchangeItem crafting.rs:948 | none; answers: [7,31] missing | native CGUILeonCombineWindow CGUIItemCombineWindow CGUIItemCombineResultWindow; ours: none yet | item.spr icons; itemupgrade; itemcombine (27,0,0) | missing | none | - |
| Crafting | combine (special) | N 202733 | `[7,32]` pc_CombineItemEx crafting.rs:1054 | none; answers: [7,33] missing | native CGUILeonCombineWindow CGUIItemCombineWindow CGUIItemCombineResultWindow; ours: none yet | item.spr icons; itemupgrade; itemcombine (27,0,0) | missing | none | - |
| Crafting | accept a Hero NPC result | N 202736 | `[7,35]` pc_CombineItemExAccept crafting.rs:1319 | none; answers: [7,36] missing | native CGUILeonCombineWindow CGUIItemCombineWindow CGUIItemCombineResultWindow; ours: none yet | item.spr icons; itemupgrade; itemcombine (27,0,0) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[7,34]` make item cheatcode setui | N 103016 | chat_and_gm.rs:1351 | - | missing |
| `[7,58]` item fanfare | N 110275 | crafting.rs:359 | - | missing |
| `[7,62]` exchange lend item result | N 103215 | site not found | - | missing |
