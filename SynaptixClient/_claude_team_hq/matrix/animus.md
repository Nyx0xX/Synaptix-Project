# Animus

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Animus | summon animus | N 203200 | `[22,1]` pc_AnimusRecallRequest animus.rs:490 | bridge animus_recall; answers: [22,2] missing | no window; ours: animus_window, animus_frame | none of its own | decoded | none | - |
| Animus | dismiss animus | N 203203 | `[22,3]` pc_AnimusReturnRequest animus.rs:587 | bridge animus_return; answers: [22,4] missing | no window; ours: animus_window, animus_frame | none of its own | decoded | none | - |
| Animus | animus command | N 203206 | `[22,5]` pc_AnimusCommandRequest animus.rs:669 | bridge animus_command; answers: [22,6] missing | no window; ours: animus_window, animus_frame | none of its own | decoded | none | - |
| Animus | animus target | N 203209 | `[22,7]` pc_AnimusTargetRequest animus.rs:682 | bridge animus_target; answers: [22,8] missing | no window; ours: animus_window, animus_frame | none of its own | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,18]` animus create | N 135075 | animus.rs:553 | - | missing |
| `[3,26]` animus destroy | N 135098 | animus.rs:631 | - | missing |
| `[22,9]` animus hp inform | N 94298 | animus.rs:337 | - | missing |
| `[22,10]` animus fp inform | N 94303 | animus.rs:339 | - | missing |
| `[22,11]` animus exp inform | N 92798 | animus.rs:326 | - | missing |
| `[22,12]` animus lvup inform | N 135248 | animus.rs:880 | - | missing |
| `[22,13]` animus recall wait time free inform | N 92759 | chat_and_gm.rs:1359 | - | missing |
| `[22,14]` animus act heal inform | N 135271 | animus.rs:1178 | - | missing |
