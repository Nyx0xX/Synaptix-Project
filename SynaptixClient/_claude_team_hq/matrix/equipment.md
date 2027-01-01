# Equipment

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Equipment | equip | N 202703 | `[7,9]` pc_EquipPart inventory.rs:650 | bridge equip_item; answers: [7,10] wired | native CGUIEquipWindow CGUIInventoryWindow; ours: character_window, gear_slots | item.spr icons; inventory (6,0,*), (6,2,*); inventory (6,1,0..13), (6,3,0) | tested | local server 1 Jan, testworld/scenario_items | - |
| Equipment | wear ring, amulet or ammunition | N 202706 | `[7,11]` pc_EmbellishPart inventory.rs:811 | bridge embellish_item; answers: [7,12] wired | native CGUIEquipWindow CGUIInventoryWindow; ours: character_window, gear_slots | item.spr icons; inventory (6,0,*), (6,2,*); inventory (6,1,0..13), (6,3,0) | decoded | none | - |
| Equipment | take off | N 202709 | `[7,13]` pc_OffPart inventory.rs:735 | bridge unequip_item; used by character_window.gd; answers: [7,14] wired | native CGUIEquipWindow CGUIInventoryWindow; ours: character_window, gear_slots | item.spr icons; inventory (6,0,*), (6,2,*); inventory (6,1,0..13), (6,3,0) | tested | local server 1 Jan, testworld/scenario_items | - |
