# Chip War and nuclear

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Chip War and nuclear | move to own chip map | N 203295 | `[25,24]` pc_MoveToOwnStoneMapRequest chipwar.rs:1603 | bridge move_to_own_stone_map; answers: [25,25] missing | native CGUIBattleTime CGUIBattleScene CGUIBattleWin; ours: none yet | common | decoded | none | - |
| Chip War and nuclear | enable nuclear control | N 203683 | `[60,1]` Request_EnableNuclearControl nuclear.rs:109 | none | native CGUIBattleTime CGUIBattleScene CGUIBattleWin; ours: none yet | common | missing | none | - |
| Chip War and nuclear | choose nuclear target | N 203688 | `[60,2]` Request_SelectDropPosition nuclear.rs:149 | none; answers: [60,3] missing, [60,4] missing | native CGUIBattleTime CGUIBattleScene CGUIBattleWin; ours: none yet | common | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,51]` create gravity stone | N 157800 | site not found | - | missing |
| `[3,52]` destroy gravity stone | N 157821 | site not found | - | missing |
| `[3,53]` create circle zone stone | N 136513 | site not found | - | missing |
| `[3,209]` stone destroy | N 140504 | chipwar.rs:916 | - | missing |
| `[3,210]` keeper destroy | N 139562 | chipwar.rs:1047 | - | missing |
| `[3,211]` stone create | N 140478 | site not found | - | missing |
| `[3,212]` keeper create | N 139540 | chipwar.rs:1034 | - | missing |
| `[13,33]` holy stone hp inform | N 266555 | chipwar_wire.rs:456 | - | missing |
| `[13,34]` notify holy stone destroyed | N 267025 | chipwar_wire.rs:461 | - | missing |
| `[25,1]` stone enter inform | N 266984 | chipwar.rs:1507 | - | missing |
| `[25,2]` stone exit inform | N 266582 | chipwar.rs:719 | - | missing |
| `[25,3]` keeper enter inform | N 266869 | chipwar.rs:1520 | - | missing |
| `[25,10]` recv hsk quest inform | N 108053 | chipwar_wire.rs:375 | - | missing |
| `[25,11]` create holy master | N 266782 | chipwar.rs:971 | - | missing |
| `[25,12]` add holyquest actcum inform | N 106526 | chipwar_wire.rs:383 | - | missing |
| `[25,13]` holyquest succ inform | N 106548 | chipwar_wire.rs:388 | - | missing |
| `[25,14]` holystone alter oper circle inform | N 140556 | chipwar.rs:605 | - | missing |
| `[25,15]` holy keeper change chaos inform | N 267081 | chipwar_wire.rs:395 | - | missing |
| `[25,16]` notice next quest inform | N 267197 | chipwar_wire.rs:402 | - | missing |
| `[25,17]` notice is arrive master | N 266511 | chipwar_wire.rs:412 | - | missing |
| `[25,18]` notice start quest inform | N 267053 | chipwar_wire.rs:417 | - | missing |
| `[25,19]` notice end quest inform | N 266611 | chipwar.rs:720 | - | missing |
| `[25,22]` holy keeper attackable inform | N 267109 | chipwar_wire.rs:424 | - | missing |
| `[25,26]` move to own stonemap inform | N 109769 | chipwar_wire.rs:429 | - | missing |
| `[25,27]` notify holy keeper attack time be keep keeper | N 265677 | chipwar_wire.rs:434 | - | missing |
| `[25,28]` notify race battle penelty | N 110576 | chipwar_wire.rs:441 | - | missing |
| `[25,44]` kepper wait inform | N 266907 | chipwar_wire.rs:446 | - | missing |
| `[25,45]` stone wait inform | N 266939 | chipwar_wire.rs:451 | - | missing |
| `[60,0]` nuclear result code | N 141991 | nuclear.rs:105 | - | missing |
| `[60,5]` nuclear bomb drop result | N 142556 | nuclear.rs:293 | - | missing |
| `[60,6]` nuclear bomb explosion result | N 142588 | nuclear.rs:311 | - | missing |
| `[60,7]` nuclear bomb position inform | N 142529 | nuclear.rs:286 | - | missing |
| `[60,8]` nuclear explosion success | N 142634 | nuclear.rs:312 | - | missing |
| `[60,9]` nuclear bomb destruction | N 142674 | council_wire.rs:323 | - | missing |
| `[60,10]` nuclear bomb current state | N 141688 | council_wire.rs:335 | - | missing |
