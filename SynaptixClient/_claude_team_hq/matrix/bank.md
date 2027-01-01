# Bank

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Bank | open a bank (set password) | N 203508 | `[34,1]` pc_TrunkEstRequest trunk.rs:289 | bridge trunk_establish; answers: [34,2] decoded | native CGUITrunkCreate CGUITrunkLogin CGUITrunkForgetPasswd; ours: none yet | item.spr icons; trunk | decoded | none | - |
| Bank | open the bank | N 203511 | `[34,3]` pc_TrunkDownloadRequest trunk.rs:355 | bridge trunk_download; answers: [34,4] decoded | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | decoded | none | - |
| Bank | change bank password | N 203514 | `[34,5]` pc_TrunkChangePasswdRequest trunk.rs:402 | none; answers: [34,6] missing | native CGUITrunkCreate CGUITrunkLogin CGUITrunkForgetPasswd; ours: none yet | item.spr icons; trunk | missing | none | - |
| Bank | extend the bank | N 203517 | `[34,7]` pc_TrunkExtendRequest trunk.rs:434 | none; answers: [34,8] missing | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | move an item inside the bank | N 203520 | `[34,9]` pc_TrunkAlterItemSlotRequest trunk.rs:679 | none | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | split a stack in the bank | N 203523 | `[34,10]` pc_TrunkDivisionRequest trunk.rs:755 | none; answers: [34,11] missing | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | split potions in the bank | N 203526 | `[34,12]` pc_TrunkDivisionRequest trunk.rs:755 | none; answers: [34,13] missing | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | deposit / withdraw an item | N 203529 | `[34,14]` pc_TrunkIoMoveRequest trunk.rs:542 | bridge trunk_move_item | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | decoded | none | - |
| Bank | swap bank and bag item | N 203532 | `[34,15]` pc_TrunkIoSwapRequest trunk.rs:603 | none | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | merge bank stacks | N 203535 | `[34,16]` pc_TrunkIoMergeRequest trunk.rs:660 | none; answers: [34,17] decoded | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
| Bank | deposit / withdraw money | N 203538 | `[34,18]` pc_TrunkIoMoneyRequest trunk.rs:829 | bridge trunk_money; answers: [34,19] decoded | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | decoded | none | - |
| Bank | ask password hint | N 203541 | `[34,20]` pc_TrunkPwHintIndexRequest trunk.rs:858 | none; answers: [34,21] missing | native CGUITrunkCreate CGUITrunkLogin CGUITrunkForgetPasswd; ours: none yet | item.spr icons; trunk | missing | none | - |
| Bank | answer password hint | N 203544 | `[34,22]` pc_TrunkHintAnswerRequest trunk.rs:879 | none; answers: [34,23] missing | native CGUITrunkCreate CGUITrunkLogin CGUITrunkForgetPasswd; ours: none yet | item.spr icons; trunk | missing | none | - |
| Bank | ask if bank opening is free | N 203547 | `[34,24]` pc_TrunkCreateCostIsFreeRequest trunk.rs:240 | none; answers: [34,25] missing, [34,26] missing | native CGUITrunkWindow; ours: none yet | item.spr icons; trunk (25,0,*) | missing | none | - |
