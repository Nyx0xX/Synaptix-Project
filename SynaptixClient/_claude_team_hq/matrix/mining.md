# Mining

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Mining | start mining | N 202968 | `[14,1]` pc_MineStart mining.rs:176 | bridge mine_start; answers: [14,2] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | decoded | none | - |
| Mining | stop mining | N 202971 | `[14,3]` pc_MineCancle mining.rs:249 | bridge mine_cancel; answers: [14,4] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | decoded | none | - |
| Mining | process ore | N 202974 | `[14,9]` pc_OreCutting mining.rs:390 | bridge ore_cutting; answers: [14,10] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | decoded | none | - |
| Mining | take ore result | N 202977 | `[14,11]` pc_OreIntoBag mining.rs:491 | bridge ore_into_bag; answers: [14,12] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | decoded | none | - |
| Mining | finish ore processing | N 202980 | `[14,13]` pc_CuttingComplete mining.rs:565 | none; answers: [14,14] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: open | N 202984 | `[14,15]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: close | N 202988 | `[14,17]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: start | N 202992 | `[14,18]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: stop | N 202996 | `[14,19]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: choose ore | N 203000 | `[14,20]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: take ore | N 203004 | `[14,21]` automine_request automine.rs:182 | none; answers: [14,22] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: move ore | N 203008 | `[14,23]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: charge battery | N 203012 | `[14,24]` automine_request automine.rs:182 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | guild machine: merge | N 203016 | `[14,26]` automine_request automine.rs:182 | none; answers: [14,27] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: make storage | N 203020 | `[14,42]` personal_automine_request personal_automine.rs:218 | none; answers: [14,43] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: place | N 203024 | `[14,44]` personal_automine_request personal_automine.rs:218 | none; answers: [14,45] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: remove | N 203028 | `[14,46]` personal_automine_request personal_automine.rs:218 | none; answers: [14,47] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: choose ore | N 203032 | `[14,48]` personal_automine_request personal_automine.rs:218 | none; answers: [14,49] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: insert battery | N 203036 | `[14,50]` personal_automine_request personal_automine.rs:218 | none; answers: [14,51] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: remove battery | N 203040 | `[14,52]` personal_automine_request personal_automine.rs:218 | none; answers: [14,53] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: collect ore | N 203044 | `[14,56]` personal_automine_request personal_automine.rs:218 | none; answers: [14,57] missing | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: open window | N 203048 | `[14,61]` personal_automine_request personal_automine.rs:218 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |
| Mining | own machine: close window | N 203052 | `[14,63]` personal_automine_request personal_automine.rs:218 | none | native CGUIMiningWindow CGUIAutoMiningMachineWindow CGUIRemainOreInformWindow; ours: none yet | item.spr icons; mining (11,0,*); mining (11,1,*), unmannedminer (29,0,0) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[14,6]` mine complete result | N 105155 | mining.rs:280 | - | missing |
| `[14,16]` pt automine info | N 306810 | automine.rs:272 | - | missing |
| `[14,25]` pt automine state | N 306612 | automine.rs:375 | - | missing |
| `[14,28]` pt automine charge money db update fail | N 306721 | site not found | - | server does not send |
| `[14,54]` personal automine delbattery | N 310959 | personal_automine.rs:590 | - | missing |
| `[14,55]` personal amine mineore | N 281592 | personal_automine.rs:557 | - | missing |
| `[14,58]` personal automine stop | N 310985 | personal_automine.rs:191 | - | missing |
| `[14,59]` personal amine fixpos | N 311187 | personal_automine.rs:706 | - | missing |
| `[14,60]` personal automine alter dur | N 311114 | personal_automine.rs:693 | - | missing |
| `[14,62]` personal amine errmsg | N 311153 | personal_automine.rs:162 | - | missing |
| `[14,64]` personal amine infoui open | N 310970 | personal_automine.rs:152 | - | missing |
| `[14,65]` personal automine uninstall circle | N 310543 | personal_automine.rs:420 | - | missing |
| `[14,66]` personal automine attacked | N 311120 | personal_automine.rs:695 | - | missing |
| `[14,67]` personal automine current state | N 311219 | personal_automine.rs:180 | - | missing |
| `[14,68]` mine ore deposit inform | N 111019 | chipwar_wire.rs:732 | - | missing |
| `[14,69]` ore carry forword count | N 111076 | chipwar_wire.rs:737 | - | missing |
