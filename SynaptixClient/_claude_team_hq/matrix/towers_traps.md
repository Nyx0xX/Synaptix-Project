# Towers and traps

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Towers and traps | build a guard tower | N 203118 | `[17,18]` pc_MakeTowerRequest tower_trap.rs:318 | bridge make_tower; answers: [17,19] missing | no window; ours: none yet | item.spr icons | decoded | none | - |
| Towers and traps | take back a tower | N 203121 | `[17,20]` pc_BackTowerRequest tower_trap.rs:486 | bridge back_tower; answers: [17,21] missing | no window; ours: none yet | item.spr icons | decoded | none | - |
| Towers and traps | lay a trap | N 203124 | `[17,27]` pc_MakeTrapRequest tower_trap.rs:823 | bridge make_trap; answers: [17,28] missing | no window; ours: none yet | item.spr icons | decoded | none | - |
| Towers and traps | take back a trap | N 203130 | `[17,38]` pc_BackTrapRequest tower_trap.rs:964 | bridge back_trap; answers: [17,39] missing | no window; ours: none yet | item.spr icons | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,19]` tower create | N 137835 | tower_trap.rs:396 | - | missing |
| `[3,27]` tower destroy | N 137859 | tower_trap.rs:665 | - | missing |
| `[3,208]` trap destroy | N 143580 | tower_trap.rs:1110 | - | missing |
| `[3,213]` trap create | N 143558 | tower_trap.rs:928 | - | missing |
| `[17,18]` alter ranking inform | N 106401 | council_wire.rs:200 | - | missing |
| `[17,29]` made trap num inform | N 107267 | tower_trap.rs:959 | - | missing |
| `[17,30]` continue tower inform | N 107291 | tower_trap.rs:583 | - | missing |
