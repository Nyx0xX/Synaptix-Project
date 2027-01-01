# MAU

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| MAU | buy a MAU frame | N 203221 | `[23,1]` pc_UnitFrameBuyRequest mau_unit.rs:284 | bridge unit_frame_buy; answers: [23,2] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | decoded | none | - |
| MAU | sell a MAU | N 203224 | `[23,3]` pc_UnitSellRequest mau_unit.rs:360 | bridge unit_sell; answers: [23,4] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | decoded | none | - |
| MAU | tune MAU parts | N 203227 | `[23,5]` pc_UnitPartTuningRequest mau_unit.rs:420 | none; answers: [23,6] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |
| MAU | repair a MAU | N 203230 | `[23,7]` pc_UnitFrameRepairRequest mau_unit.rs:523 | bridge unit_repair; answers: [23,8] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | decoded | none | - |
| MAU | fill MAU ammunition | N 203233 | `[23,9]` pc_UnitBulletFillRequest mau_unit.rs:605 | none; answers: [23,10] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |
| MAU | fill MAU pack | N 203236 | `[23,11]` pc_UnitPackFillRequest mau_unit.rs:657 | none; answers: [23,12] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |
| MAU | have the MAU delivered | N 203239 | `[23,13]` pc_UnitDeliveryRequest mau_unit.rs:754 | bridge unit_delivery; answers: [23,14] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | decoded | none | - |
| MAU | return the MAU | N 203242 | `[23,15]` pc_UnitReturnRequest mau_unit.rs:897 | none; answers: [23,16] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |
| MAU | board the MAU | N 203245 | `[23,17]` pc_UnitTakeRequest mau_unit.rs:1043 | none; answers: [23,18] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |
| MAU | leave the MAU | N 203248 | `[23,19]` pc_UnitLeaveRequest mau_unit.rs:1111 | bridge unit_leave; answers: [23,20] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | decoded | none | - |
| MAU | change MAU ammunition | N 203251 | `[23,23]` pc_UnitBulletReplaceRequest mau_unit.rs:717 | none; answers: [23,24] missing | native CGUIUnitStoreWindow CGUIUnitTuningWindow; ours: none yet | unit (18,*), unitparts | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[3,21]` parkingunit create | N 158828 | mau_unit.rs:841 | - | missing |
| `[3,29]` parkingunit destroy | N 158851 | mau_unit.rs:1033 | - | missing |
| `[3,35]` other unit ride change | N 101798 | mau_unit.rs:1098 | - | missing |
| `[23,21]` unit alter fee inform | N 104537 | mau_unit.rs:950 | - | missing |
| `[23,22]` parkingunit change owner | N 158879 | site not found | - | server does not send |
| `[23,25]` unit booster charge inform | N 102283 | site not found | - | missing |
| `[23,26]` unit destroy inform | N 104579 | mau_unit.rs:1282 | - | missing |
| `[23,27]` unit force return inform | N 104601 | mau_unit.rs:984 | - | missing |
