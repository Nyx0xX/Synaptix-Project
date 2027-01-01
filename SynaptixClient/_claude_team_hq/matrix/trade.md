# Trade

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Trade | ask to trade | N 203160 | `[18,1]` pc_DTradeAskRequest dtrade.rs:283 | system trade ask (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | answer a trade request | N 203163 | `[18,4]` pc_DTradeAnswerRequest dtrade.rs:350 | system trade answer (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | wired | local server 1 Jan, scenario_dtrade (accept only; the server has no decline packet) | - |
| Trade | cancel the trade | N 203166 | `[18,7]` pc_DTradeCancleRequest dtrade.rs:391 | system trade cancel (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | lock my side | N 203169 | `[18,10]` pc_DTradeLockRequest dtrade.rs:411 | system trade lock (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | add an item | N 203172 | `[18,13]` pc_DTradeAddRequest dtrade.rs:468 | system trade put (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | remove an item | N 203175 | `[18,16]` pc_DTradeDelRequest dtrade.rs:513 | system trade take (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | set the money | N 203178 | `[18,19]` pc_DTradeBetRequest dtrade.rs:553 | system trade money (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |
| Trade | confirm the trade | N 203181 | `[18,22]` pc_DTradeOKRequest dtrade.rs:654 | system trade ok (p2g) | native CGUITradeWindow; ours: none yet | item.spr icons; trade (16,0,0..5) | tested | local server 1 Jan, scenario_dtrade | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[18,6]` d trade start inform | N 107406 | dtrade.rs:375 | generic event (code only) | decoded |
| `[18,25]` d trade accomplish inform | N 107693 | dtrade.rs:707 | generic event (code only) | decoded |
| `[18,26]` d trade close inform | N 107714 | site not found | generic event (code only) | decoded |
| `[18,27]` d trade unit info inform | N 107744 | site not found | generic event (code only) | server does not send |
| `[18,28]` d trade unit add inform | N 107775 | site not found | generic event (code only) | server does not send |
