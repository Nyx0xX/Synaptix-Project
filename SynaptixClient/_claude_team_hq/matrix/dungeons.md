# Dungeons

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Dungeons | open a dark hole | N 203559 | `[35,201]` pc_DarkHoleOpenRequest dungeon.rs:294 | bridge darkhole_open; answers: [35,202] missing | native CGUIMissionStateWin CGUIDungeonGateWindow; ours: none yet | dungeon (17,*) | decoded | none | - |
| Dungeons | enter a dark hole | N 203562 | `[35,203]` pc_DarkHoleEnterRequest dungeon.rs:432 | bridge darkhole_enter; answers: [35,204] missing | native CGUIMissionStateWin CGUIDungeonGateWindow; ours: none yet | dungeon (17,*) | decoded | none | - |
| Dungeons | give up the dungeon | N 203565 | `[35,205]` pc_DarkHoleExitRequest dungeon.rs:563 | bridge darkhole_exit; answers: [35,206] missing | native CGUIMissionStateWin CGUIDungeonGateWindow; ours: none yet | dungeon (17,*) | decoded | none | - |
| Dungeons | leave after clearing | N 203568 | `[35,207]` pc_DarkHoleExitRequest dungeon.rs:563 | none; answers: [35,208] missing | native CGUIMissionStateWin CGUIDungeonGateWindow; ours: none yet | dungeon (17,*) | missing | none | - |
| Dungeons | answer re-entry | N 203571 | `[35,210]` pc_DarkHoleAnswerReenterRequest dungeon.rs:589 | bridge darkhole_reenter_answer; answers: [35,211] missing | native CGUIMissionStateWin CGUIDungeonGateWindow; ours: none yet | dungeon (17,*) | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[35,1]` darkhole new member inform | N 260041 | world_special_wire.rs:828 | - | missing |
| `[35,2]` darkhole outof member inform | N 260079 | world_special_wire.rs:835 | - | missing |
| `[35,3]` darkhole leader change inform | N 260116 | world_special_wire.rs:840 | - | missing |
| `[35,4]` darkhole quest info inform | N 260159 | dungeon.rs:544 | - | missing |
| `[35,5]` darkhole member info inform | N 260257 | world_special_wire.rs:875 | - | missing |
| `[35,6]` darkhole job count inform | N 260291 | world_special_wire.rs:881 | - | missing |
| `[35,7]` darkhole open portal by react inform | N 260328 | world_special_wire.rs:886 | - | missing |
| `[35,8]` darkhole open all portal by result inform | N 260386 | world_special_wire.rs:893 | - | missing |
| `[35,9]` darkhole job pass inform | N 260423 | dungeon.rs:1036 | - | missing |
| `[35,10]` darkhole mission pass inform | N 260465 | site not found | - | missing |
| `[35,11]` darkhole mission quest inform | N 260501 | site not found | - | missing |
| `[35,12]` darkhole channel close inform | N 260537 | site not found | - | missing |
| `[35,13]` darkhole new mission inform | N 260602 | site not found | - | missing |
| `[35,16]` darkhole timeout inform | N 260638 | site not found | - | missing |
| `[35,17]` darkhole mission info inform | N 260214 | dungeon.rs:223 | - | missing |
| `[35,18]` darkhole real msg inform | N 260699 | site not found | - | missing |
| `[35,19]` darkhole real add time inform | N 260744 | world_special_wire.rs:950 | - | missing |
| `[35,101]` darkhole create | N 157297 | dungeon.rs:98 | - | missing |
| `[35,102]` darkhole destroy | N 157340 | dungeon.rs:110 | - | missing |
| `[35,103]` darkhole state change | N 157384 | world_special_wire.rs:811 | - | missing |
| `[35,104]` darkhole fixpositon | N 157412 | world_special_wire.rs:788 | - | missing |
| `[35,209]` darkhole ask reenter inform | N 104216 | site not found | - | server does not send |
| `[35,212]` darkhole reward message inform | N 110417 | world_special_wire.rs:959 | - | missing |
