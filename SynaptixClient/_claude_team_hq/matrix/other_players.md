# Other players

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Other players | look at another player's body | N 202606 | `[3,30]` handle_other_shape_request lobby_and_spawn.rs:2642 | none | native CGUISelectedPlayerInfoWin CGUISelectedCharMenu; ours: world name plates | main, guild | tested | local server 1 Jan, scenario_players 14/14 | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,22]` player destroy | N 101947 | lobby_and_spawn.rs:210 | adapter.rs:1212 PlayerGone | decoded |
| `[3,31]` other shape all | N 101823 | lobby_and_spawn.rs:2704 | - | missing |
| `[3,32]` other shape part | N 101859 | lobby_and_spawn.rs:2686 | - | missing |
| `[3,33]` other shape failure | N 101924 | lobby_and_spawn.rs:2660 | - | missing |
| `[3,34]` other shape change | N 101772 | inventory.rs:485 | - | missing |
| `[3,36]` other new view | N 101374 | lobby_and_spawn.rs:2574 | - | missing |
| `[3,39]` other map out | N 102388 | site not found | - | missing |
| `[3,61]` other shape cash rename | N 101901 | rename.rs:201 | - | missing |
