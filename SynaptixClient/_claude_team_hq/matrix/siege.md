# Siege mode

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Siege mode | enter siege mode | N 203426 | `[28,1]` pc_TransformSiegeModeRequest dark_hole.rs:112 | bridge siege_transform; answers: [28,2] missing | no window; ours: none yet | none of its own | decoded | none | - |
| Siege mode | leave siege mode | N 203430 | `[28,4]` pc_ReleaseSiegeModeRequest dark_hole.rs:223 | bridge siege_release; answers: [28,5] missing | no window; ours: none yet | none of its own | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[28,3]` transform siege mode other inform | N 108979 | site not found | - | missing |
| `[28,6]` release siege mode other inform | N 109011 | site not found | - | missing |
