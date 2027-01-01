# NPC shop and exchange

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| NPC shop and exchange | buy from NPC | N 202817 | `[12,1]` pc_BuyItemStore item_store.rs:140 | bridge store_buy | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | decoded | none | - |
| NPC shop and exchange | sell to NPC | N 202820 | `[12,4]` pc_SellItemStore item_store.rs:459 | bridge store_sell; answers: [12,5] decoded | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | decoded | none | - |
| NPC shop and exchange | ask shop list | N 202823 | `[12,8]` pc_StoreListRequest store_and_trunk.rs:456 | build_store_list_request (no bridge); answers: [12,9] missing | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | decoded | none | - |
| NPC shop and exchange | change Dalant into gold | N 202826 | `[12,10]` pc_ExchangeDalantForGold store_and_trunk.rs:479 | bridge exchange_dalant_for_gold | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | decoded | none | - |
| NPC shop and exchange | change gold into Dalant | N 202829 | `[12,11]` pc_ExchangeGoldForDalant store_and_trunk.rs:514 | bridge exchange_gold_for_dalant; answers: [12,13] missing | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | decoded | none | - |
| NPC shop and exchange | ask limited stock | N 202832 | `[12,17]` pc_LimitItemNumRequest item_store.rs:102 | none | native CGUIShopWindow CGUIItemSaleWindow CGUIBuffShopWindow; ours: none yet | item.spr icons; shop (9,0,0..2); shop (9,2,0..5) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[12,2]` buy store success | N 102712 | item_store.rs:153 | adapter.rs:1294 StoreBuyCompleted | decoded |
| `[12,3]` buy store failure | N 102680 | item_store.rs:168 | adapter.rs:1299 StoreBuyCompleted | decoded |
| `[12,14]` economy history inform | N 102826 | economy.rs:218 | - | missing |
| `[12,15]` economy rate inform | N 102863 | economy.rs:202 | - | missing |
| `[12,16]` start trade inform | N 107795 | site not found | - | server does not send |
| `[12,18]` limit item num info | N 102774 | item_store.rs:62 | - | missing |
