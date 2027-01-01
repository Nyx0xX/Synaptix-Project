# Cash shop

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Cash shop | PC room coupon | N 202841 | `[12,23]` not handled by server | none | native CGUICashAdverPop CGUICashEventPop; ours: none yet | item.spr icons | missing | none | Track 8 |
| Cash shop | open cash shop list | N 203639 | `[57,1]` (inline) lobby_and_spawn.rs:1495 | none; answers: [57,2] missing | native CGUICashAdverPop CGUICashEventPop; ours: none yet | item.spr icons | missing | none | - |
| Cash shop | buy in cash shop | N 203644 | `[57,3]` prepare_cash_shop_purchase cash_shop.rs:427 | none; answers: [57,4] missing | native CGUICashAdverPop CGUICashEventPop; ours: none yet | item.spr icons | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[57,0]` result csi error | N 331846 | bank_wire.rs:462 | - | missing |
| `[57,7]` cash discount event inform | N 332003 | cash_shop.rs:221 | - | missing |
| `[57,8]` cash event inform | N 332085 | cash_shop.rs:242 | - | missing |
| `[57,9]` conditional event inform | N 332118 | cash_shop.rs:257 | - | missing |
| `[57,10]` limitedsale event inform | N 332149 | cash_shop.rs:725 | - | missing |
