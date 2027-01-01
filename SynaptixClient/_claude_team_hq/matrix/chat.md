# Chat

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Chat | GM: operator chat | N 202507 | `[2,1]` (inline) chat_and_gm.rs:306 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | decoded, WRONG | none | send_chat with sub 1 would lack byRaceCode (no UI path) |
| Chat | say (near) | N 202510 | `[2,2]` dispatch_chat_packet chat_and_gm.rs:328 | bridge send_chat; used by chat_console.gd | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | tested | local server 1 Jan, scenario_chat | - |
| Chat | whisper | N 202513 | `[2,3]` pc_ChatFarRequest chat_and_gm.rs:579 | bridge send_whisper | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | decoded | none | - |
| Chat | party chat | N 202516 | `[2,5]` pc_ChatFarRequest chat_and_gm.rs:579 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | tested | local server 1 Jan, scenario_chat | client sends party chat as [2,3] (whisper) |
| Chat | race chat | N 202519 | `[2,6]` pc_ChatRaceRequest chat_and_gm.rs:773 | bridge send_chat; used by chat_console.gd | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | wired | none | - |
| Chat | GM command line | N 202522 | `[2,7]` (inline) chat_and_gm.rs:353 | bridge send_chat; used by chat_console.gd | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | tested | local server 1 Jan, GM commands in every scenario | - |
| Chat | race chat (our variant) | N 202525 | `[2,8]` pc_ChatRaceRequest chat_and_gm.rs:773 | bridge send_chat; used by chat_console.gd | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | wired | none | - |
| Chat | GM: staff whisper | N 202528 | `[2,9]` SendData_ChatTrans chat_and_gm.rs:239 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | map chat on/off | N 202531 | `[2,10]` (inline) chat_and_gm.rs:384 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | map chat | N 202534 | `[2,11]` pc_ChatMapRequest chat_and_gm.rs:693 | bridge send_chat; used by chat_console.gd | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | tested | local server 1 Jan, scenario_chat | - |
| Chat | race leader chat | N 202537 | `[2,12]` boss_type patriarch.rs:182 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | guild recruit shout | N 202540 | `[2,13]` pc_ChatGuildEstSenRequest chat_and_gm.rs:849 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | council (representation) chat | N 202543 | `[2,14]` boss_type patriarch.rs:182 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | all-chat on/off | N 202546 | `[2,15]` (inline) chat_and_gm.rs:418 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | all chat | N 202549 | `[2,16]` announce chat_and_gm.rs:730 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | GM greeting | N 202552 | `[2,17]` set_greeting notices.rs:124 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | race greeting | N 202555 | `[2,18]` set_greeting notices.rs:124 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | guild greeting | N 202558 | `[2,19]` set_greeting notices.rs:124 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | trade chat | N 202561 | `[2,20]` pc_ChatTradeRequestMsg chat_and_gm.rs:785 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | tested | local server 1 Jan, scenario_trade | client sends trade chat as [2,13] (guild recruit shout) |
| Chat | guild chat | N 202564 | `[2,99]` pc_ChatGuildRequest chat_and_gm.rs:811 | bridge send_guild_chat | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | decoded, WRONG | none | client sends guild chat as [2,4] (a server message) |
| Chat | whisper to several | N 202567 | `[2,101]` pc_ChatMultiFarRequest chat_and_gm.rs:873 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | race leader cry | N 202570 | `[2,104]` is_race_boss patriarch.rs:322 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |
| Chat | GM notice | N 202573 | `[2,105]` pc_AllUserGMNoticeInform chat_and_gm.rs:268 | none | native CGUIChatWindow CGUIChatInputWindow; ours: chat_console | none of its own | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[2,4]` chat far failure | N 105323 | chat_and_gm.rs:599 | - | missing |
| `[2,10]` chat message receipt | N 76817 | chat_and_gm.rs:253 | adapter.rs:1518 ChatReceived | wired |
| `[2,11]` announ message receipt | N 77190 | chat_and_gm.rs:759 | - | missing |
| `[2,12]` chat lock inform | N 124253 | chat_and_gm.rs:1340 | - | missing |
| `[2,13]` trans gm msg inform | N 106091 | chat_and_gm.rs:281 | - | server does not send |
| `[2,14]` trans gm msg inform | N 213968 | chat_and_gm.rs:281 | adapter.rs:1518 ChatReceived | wired |
| `[2,15]` chat steal message gm | N 448537 | notice_wire.rs:106 | - | missing |
| `[2,100]` pc ChatGuildRequest | N 77170 | chat_and_gm.rs:829 | - | missing |
| `[2,102]` chat multi far trans | N 77952 | chat_wire.rs:391 | - | missing |
| `[2,103]` chat multi far failure | N 77911 | chat_wire.rs:398 | - | missing |
