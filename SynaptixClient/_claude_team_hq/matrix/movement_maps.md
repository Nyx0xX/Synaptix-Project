# Movement, maps, recall, ship

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Movement, maps, recall, ship | walk / run | N 202633 | `[4,1]` NextPoint movement.rs:355 | bridge send_move; used by ledge_controller.gd, player_motor.gd | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | live | none | - |
| Movement, maps, recall, ship | report real position | N 202636 | `[4,2]` RealMovPosRequest movement.rs:505 | bridge send_real_move; used by ledge_controller.gd, player_motor.gd; answers: [4,3] wired | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | live | none | - |
| Movement, maps, recall, ship | stop | N 202639 | `[4,19]` Stop movement.rs:561 | bridge send_stop; used by ledge_controller.gd, player_motor.gd; answers: [4,20] wired | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | live | none | - |
| Movement, maps, recall, ship | return to base portal | N 202642 | `[4,26]` GotoBasePortalRequest movement.rs:1050 | none; answers: [4,27] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | GM: go to player | N 202645 | `[4,28]` GotoAvatorRequest movement.rs:1080 | none; answers: [4,29] missing, [4,30] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | switch walk and run | N 202648 | `[4,31]` MoveTypeChangeRequeset movement.rs:715 | none | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | move info (no-op) | N 202651 | `[4,32]` (inline) lobby_and_spawn.rs:741 | none | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | player info (GM) | N 202654 | `[4,33]` (inline) lobby_and_spawn.rs:1214 | none | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | use a recall / teleport item | N 202757 | `[7,63]` pc_UseRecallTeleportItem recall.rs:361 | none; answers: [7,65] server does not send | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | Track 8 for an unsent answer |
| Movement, maps, recall, ship | use a portal | N 202775 | `[8,1]` MovePortalRequest movement.rs:911 | bridge send_portal_move; used by portal_manager.gd; answers: [8,2] wired | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | live | none | - |
| Movement, maps, recall, ship | bind the return point | N 202778 | `[8,3]` (inline) lobby_and_spawn.rs:1229 | none; answers: [8,4] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | enter a return gate | N 202781 | `[8,9]` pc_EnterReturnGateRequest return_gate.rs:153 | bridge enter_return_gate; answers: [8,10] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | decoded | none | - |
| Movement, maps, recall, ship | answer a recall | N 203127 | `[17,34]` pc_DecideRecallRequest recall.rs:204 | bridge decide_recall; answers: [17,35] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | decoded | none | - |
| Movement, maps, recall, ship | recall by force | N 203133 | `[17,40]` pc_RecallTeleportRequest recall.rs:324 | none | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | recall by skill | N 203136 | `[17,41]` pc_RecallTeleportRequest recall.rs:324 | none | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | recall by class skill | N 203139 | `[17,42]` pc_RecallTeleportRequest recall.rs:324 | none; answers: [17,43] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |
| Movement, maps, recall, ship | renew ship ticket | N 203499 | `[33,5]` pc_TransShipRenewTicketRequest transport_ship.rs:377 | none; answers: [33,6] missing | native CGUIMapLoadingWindow CGUIRadarWindow CGUIMiniMapWindow; ours: portal, map_transition, map_window | none of its own | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[4,4]` player move | N 102068 | combat.rs:309 | adapter.rs:1233 RemoteActorMoved | wired |
| `[4,5]` monster move | N 147456 | monster_think.rs:672 | adapter.rs:1233 RemoteActorMoved | wired |
| `[4,6]` npc move | N 141164 | site not found | - | server does not send |
| `[4,7]` animus move | N 135123 | animus.rs:1261 | - | missing |
| `[4,9]` player fixpositon | N 101999 | lobby_and_spawn.rs:2612 | adapter.rs:1233 RemoteActorMoved | wired |
| `[4,10]` object real fixpositon | N 165325 | site not found | - | server does not send |
| `[4,11]` monster fixpositon | N 147279 | monster.rs:284 | actors.rs:55 | wired |
| `[4,12]` npc fixpositon | N 141281 | store_and_trunk.rs:91 | actors.rs:56 | wired |
| `[4,13]` animus fixpositon | N 135153 | animus.rs:1381 | - | missing |
| `[4,14]` tower fixpositon | N 137920 | tower_trap.rs:1242 | - | missing |
| `[4,15]` itembox fixpositon | N 158401 | site not found | - | server does not send |
| `[4,16]` parkingunit fixpositon | N 158906 | mau_unit.rs:1306 | - | missing |
| `[4,21]` player real move | N 102035 | movement.rs:275 | adapter.rs:1233 RemoteActorMoved | wired |
| `[4,22]` monster real move | N 147307 | monster.rs:297 | actors.rs:57 | wired |
| `[4,23]` npc real move | N 141309 | site not found | - | server does not send |
| `[4,24]` animus real move | N 135186 | site not found | - | server does not send |
| `[4,25]` state inform | N 91983 | guild.rs:1506 | - | missing |
| `[4,34]` town or field inform | N 102609 | growth.rs:193 | - | missing |
| `[4,35]` trap alter transpar inform | N 143700 | tower_trap.rs:1210 | - | missing |
| `[4,40]` move limit map zone result | N 407317 | site not found | - | server does not send |
| `[4,41]` state inform ex | N 102432 | notices.rs:279 | - | missing |
| `[4,125]` keeper real move | N 139672 | site not found | - | server does not send |
| `[4,166]` stone fixpositon | N 140533 | chipwar.rs:1664 | - | missing |
| `[4,167]` keeper fixpositon | N 139646 | chipwar.rs:1678 | - | missing |
| `[4,168]` trap fixpositon | N 143657 | tower_trap.rs:1260 | - | missing |
| `[4,170]` return gate fix position | N 159225 | return_gate.rs:144 | - | missing |
| `[4,171]` gravity stone fix position | N 157734 | site not found | - | missing |
| `[4,172]` gravity stone regener fix position | N 137194 | site not found | - | missing |
| `[4,173]` gravity stone regener inform | N 137218 | site not found | - | missing |
| `[4,174]` circle zone goal inform | N 136555 | site not found | - | missing |
| `[4,175]` circle zone fix position | N 136534 | site not found | - | missing |
| `[4,177]` keeper move | N 139622 | site not found | - | server does not send |
| `[8,5]` map env code inform | N 109308 | lobby_and_spawn.rs:526 | - | missing |
| `[8,6]` alter region inform | N 102630 | notices.rs:236 | - | missing |
| `[8,7]` open return gate inform | N 159268 | return_gate.rs:105 | - | missing |
| `[8,8]` close return gate inform | N 159288 | return_gate.rs:119 | - | missing |
| `[17,32]` recall request result | N 249342 | site not found | - | missing |
| `[17,33]` notify recall request | N 249370 | world_special_wire.rs:250 | - | missing |
| `[33,1]` trans ship state inform | N 257657 | transport_ship.rs:221 | - | missing |
| `[33,2]` trans ship kick inform | N 257625 | transport_ship.rs:272 | - | missing |
| `[33,3]` trans ship ticket pass inform | N 257605 | transport_ship.rs:304 | - | missing |
| `[33,4]` trans ship ticket inform | N 141245 | transport_ship.rs:442 | - | missing |
