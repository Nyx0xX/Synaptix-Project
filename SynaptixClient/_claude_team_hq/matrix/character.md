# Account and character

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Account and character | enter the world after login | N 202471 | `[1,1]` handle_enter_world_request lib.rs:1770 | bridge connect_zone_from_default_set/poll_launcher_pipe; used by login_lobby_overlay.gd; answers: [1,2] wired | no window; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | return to character screen | N 202474 | `[1,6]` handle_move_lobby_request lobby_and_spawn.rs:1849 | bridge return_to_lobby; used by exit_window.gd; answers: [1,7] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | wired | none | - |
| Account and character | see my character list | N 202477 | `[1,8]` handle_reged_char_request lobby_and_spawn.rs:1570 | built by bridge; answers: [1,9] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | create a character | N 202480 | `[1,10]` handle_add_char_request lobby_and_spawn.rs:1585 | bridge create_character; used by character_screen.gd; answers: [1,11] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | delete a character | N 202483 | `[1,12]` handle_del_char_request lobby_and_spawn.rs:1712 | bridge delete_character; used by character_screen.gd; answers: [1,13] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | choose a character | N 202486 | `[1,14]` handle_sel_char_request lobby_and_spawn.rs:1774 | bridge select_character; used by character_screen.gd; answers: [1,15] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | report tutorial progress | N 202489 | `[1,17]` (inline) lobby_and_spawn.rs:679 | none | native CGUIHelpWindow; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | recover a deleted character | N 202492 | `[1,22]` handle_alive_char_request lobby_and_spawn.rs:1677 | none; answers: [1,23] missing | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | ask the server clock | N 202495 | `[1,26]` c_time clock.rs:29 | none; answers: [1,27] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | enter the map (spawn) | N 202585 | `[3,1]` pc_NewPosStart lobby_and_spawn.rs:2392 | bridge send_map_ready; used by main_client.gd; answers: [3,2] wired | no window; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | load character base | N 202588 | `[3,3]` SendMsg_BaseDownloadResult lobby_and_spawn.rs:2029 | built by bridge; answers: [3,4] wired | native CGUISelectCharacter; ours: lobby screens; character_window | none of its own | live | none | - |
| Account and character | load bag | N 202591 | `[3,5]` SendMsg_InvenDownloadResult lobby_and_spawn.rs:2111 | built by bridge; answers: [3,6] wired | native CGUIInventoryWindow; ours: lobby screens; character_window | inventory (6,0,*), (6,2,*) | live | none | - |
| Account and character | load mastery (PT) | N 202594 | `[3,7]` SendMsg_CumDownloadResult lobby_and_spawn.rs:2136 | built by bridge; answers: [3,8] decoded | native CGUICharInfoWindow; ours: lobby screens; character_window | charinfo (45,0..2,*) | decoded | none | - |
| Account and character | load forces | N 202597 | `[3,9]` SendMsg_ForceDownloadResult lobby_and_spawn.rs:2154 | built by bridge; answers: [3,10] wired | native CGUIForceWindow; ours: lobby screens; character_window | forcewindow (44,0,*) | live | none | - |
| Account and character | load quests | N 202600 | `[3,11]` SendMsg_QuestDownloadResult quest.rs:950 | built by bridge; answers: [3,12] decoded, [3,57] missing | native CGUIJournalWindow; ours: lobby screens; character_window | journal (35,0,0..1) | decoded | none | - |
| Account and character | load MAU and animus list | N 202603 | `[3,13]` SendMsg_SpecialDownloadResult lobby_and_spawn.rs:2183 | built by bridge; answers: [3,14] decoded, [3,15] missing | native CGUIUnitStoreWindow; ours: lobby screens; character_window | unit (18,*), unitparts | decoded | none | - |
| Account and character | log out | N 202612 | `[3,41]` handle_exit_world_request lobby_and_spawn.rs:2728 | bridge logout_world; used by exit_window.gd; answers: [3,42] missing | no window; ours: lobby screens; character_window | none of its own | decoded | none | - |
| Account and character | load hotbars | N 202615 | `[3,46]` SendMsg_LinkBoardDownloadResult lobby_and_spawn.rs:2239 | built by bridge; answers: [3,45] missing | native hotbar; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | load macros | N 202618 | `[3,49]` SendMsg_MacroRequest lobby_and_spawn.rs:2268 | built by bridge; answers: [3,50] decoded | native CGUIMacroWindow; ours: lobby screens; character_window | macro (40,*) | decoded | none | - |
| Account and character | load own mining machine | N 202621 | `[3,54]` SendMsg_AMPInvenDownloadResult lobby_and_spawn.rs:2225 | built by bridge; answers: [3,56] missing, [3,55] decoded | native CGUIAutoMiningMachineWindow; ours: lobby screens; character_window | mining (11,1,*), unmannedminer (29,0,0) | decoded | none | - |
| Account and character | choose a class | N 202793 | `[11,6]` pc_SelectClassRequest growth.rs:917 | bridge select_class; answers: [11,7] decoded | native CGUIClassChangeWindow; ours: lobby screens; character_window | class (20,*) | decoded | none | - |
| Account and character | reset the class | N 202796 | `[11,24]` pc_InitClassRequest growth.rs:1139 | bridge init_class; answers: [11,25] decoded | native CGUIClassChangeWindow; ours: lobby screens; character_window | class (20,*) | decoded | none | - |
| Account and character | ask class reset price | N 202799 | `[11,26]` pc_InitClassCostRequest growth.rs:1131 | bridge request_init_class_cost; answers: [11,27] decoded | native CGUIClassChangeWindow; ours: lobby screens; character_window | class (20,*) | decoded | none | - |
| Account and character | ask if a class can be chosen | N 202802 | `[11,28]` pc_CanSelectClassRequest growth.rs:899 | none; answers: [11,29] missing | native CGUIClassChangeWindow; ours: lobby screens; character_window | class (20,*) | missing | none | - |
| Account and character | PC room reward info | N 202805 | `[11,33]` pc_room_choice pc_room.rs:133 | none | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | put an entry on the link board | N 202875 | `[13,17]` handle_alter_link_board_slot_request lobby_and_spawn.rs:2287 | none | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | change combat mode | N 202881 | `[13,21]` ModeChangeRequest movement.rs:741 | none | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | gesture | N 202884 | `[13,22]` keep_layer movement.rs:899 | bridge send_gesture; answers: [13,23] decoded | no window; ours: lobby screens; character_window | none of its own | decoded | none | - |
| Account and character | save window layout | N 202887 | `[13,25]` handle_alter_window_info_request lobby_and_spawn.rs:2355 | build_window_info_request (no bridge) | no window; ours: lobby screens; character_window | none of its own | decoded | none | - |
| Account and character | block party invites | N 202896 | `[13,30]` handle_party_req_block_report lobby_and_spawn.rs:2315 | set_block (p2f) | no window; ours: lobby screens; character_window | none of its own | tested | none | - |
| Account and character | block whispers | N 202899 | `[13,31]` handle_whisper_block_report chat_and_gm.rs:479 | set_block (p2f) | no window; ours: lobby screens; character_window | none of its own | tested | none | - |
| Account and character | block trade | N 202902 | `[13,32]` handle_trade_block_report lobby_and_spawn.rs:2325 | set_block (p2f); no server effect | no window; ours: lobby screens; character_window | none of its own | wired | none | - |
| Account and character | block guild battle | N 202905 | `[13,35]` handle_guild_battle_block_report lobby_and_spawn.rs:2335 | set_block (p2f); not provable yet | no window; ours: lobby screens; character_window | none of its own | wired | none | - |
| Account and character | save macros | N 202908 | `[13,36]` handle_player_macro_update lobby_and_spawn.rs:2345 | none | native CGUIMacroWindow; ours: lobby screens; character_window | macro (40,*) | missing | none | - |
| Account and character | set up the UI lock | N 202944 | `[13,127]` handle_uilock_init_request lobby_and_spawn.rs:1878 | none; answers: [13,128] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | unlock with the UI password | N 202947 | `[13,129]` handle_uilock_certify_request lobby_and_spawn.rs:1912 | none; answers: [13,130] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | change UI lock settings | N 202950 | `[13,131]` handle_uilock_update_request lobby_and_spawn.rs:1958 | none; answers: [13,132] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | recover the UI password | N 202953 | `[13,134]` handle_uilock_find_pw_request lobby_and_spawn.rs:1991 | none; answers: [13,135] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | ask logout time | N 202956 | `[13,145]` logout_time notices.rs:375 | none; answers: [13,146] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | GM: ask an object position | N 203191 | `[20,1]` object_server_pos minor_requests.rs:496 | none; answers: [20,2] missing | no window; ours: lobby screens; character_window | none of its own | missing | none | - |
| Account and character | ask billing info | N 203440 | `[29,4]` billing_info minor_requests.rs:525 | none | no window; ours: lobby screens; character_window | none of its own | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[1,16]` server notify inform | N 124222 | lib.rs:1948 | - | missing |
| `[1,21]` not arranged char inform | N 124770 | lobby_and_spawn.rs:364 | - | missing |
| `[3,43]` stat inform | N 102531 | chat_and_gm.rs:1752 | - | missing |
| `[3,47]` race top inform | N 106466 | site not found | adapter.rs:1222 | decoded |
| `[11,1]` level up | N 102214 | chat_and_gm.rs:1427 | adapter.rs:1440 PlayerLevelUp | decoded |
| `[11,2]` recover | N 102261 | chat_and_gm.rs:1418 | adapter.rs:1445 VitalsUpdated | wired |
| `[11,3]` max hfsp | N 102237 | stat_uncap.rs:101 | adapter.rs:1450 MaxVitalsUpdated | decoded |
| `[11,4]` exp alter | N 106032 | growth.rs:644 | adapter.rs:1460 ExpUpdated | decoded |
| `[11,5]` change class command | N 106140 | site not found | - | missing |
| `[11,9]` reward add item | N 106203 | crafting.rs:313 | items.rs:117 | wired |
| `[11,12]` alter sp inform | N 106316 | movement.rs:436 | - | missing |
| `[11,13]` alter equip sp inform | N 106337 | site not found | - | missing |
| `[11,14]` alter hp inform | N 106358 | animus.rs:1182 | adapter.rs:1465 HpAltered | decoded |
| `[11,19]` alter money inform | N 106424 | lib.rs:1380 | adapter.rs:1470 MoneyUpdated | wired |
| `[11,20]` alter tol inform | N 106445 | site not found | - | missing |
| `[11,35]` equip up item lv limit | N 111184 | site not found | - | missing |
| `[11,133]` max dp | N 106487 | growth.rs:139 | - | missing |
| `[11,151]` monster change state | N 147329 | monster.rs:1209 | adapter.rs:1493 | decoded |
| `[11,152]` monster change rotate | N 147351 | monster_think.rs:1191 | adapter.rs:1493 | decoded |
| `[11,153]` monster change target player | N 147375 | monster.rs:985 | adapter.rs:1493 | decoded |
| `[11,154]` monster present emotion | N 147405 | monster_think.rs:1141 | - | missing |
| `[13,133]` uilock inform request | N 127950 | lobby_and_spawn.rs:378 | - | missing |
| `[20,3]` adjust amount inform | N 105061 | tower_trap.rs:952 | items.rs:115 | wired |
| `[29,1]` remaintime inform | N 109040 | site not found | - | server does not send |
| `[29,1]` billing start request zobi | N 271737 | site not found | - | server does not send |
| `[29,2]` current billing type inform | N 127816 | site not found | - | missing |
| `[29,3]` change billing type inform | N 109071 | site not found | - | server does not send |
| `[29,4]` billing login request zobi | N 271713 | site not found | - | server does not send |
| `[29,5]` billing expire inform | N 109093 | site not found | - | server does not send |
| `[29,5]` billing alive request zobi | N 271474 | site not found | - | server does not send |
| `[29,6]` billing logout request zobi | N 271506 | site not found | - | server does not send |
| `[29,91]` zoneserver alive check result zobi | N 271801 | site not found | - | server does not send |
| `[55,4]` gm msg gmcall response | N 290109 | site not found | - | server does not send |
| `[55,5]` gm msg gmcall list response | N 290185 | site not found | - | server does not send |
| `[55,6]` gm msg gm accept response | N 290211 | site not found | - | server does not send |
| `[101,1]` Keepalive | N 521755 | site not found | adapter.rs:1701 | decoded |
| `[101,2]` KeepaliveAnswer | N 522048 | site not found | - | missing |
| `[102,2]` check speed hack ask | N 521674 | site not found | adapter.rs:1692 | decoded |
| `[102,3]` check speed hack ans | N 522216 | site not found | - | missing |
