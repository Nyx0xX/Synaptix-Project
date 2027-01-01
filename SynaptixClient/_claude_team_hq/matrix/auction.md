# Auction

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Auction | put an item in the auction | N 203450 | `[30,3]` pc_ATradeRegItemRequest auction.rs:325 | bridge auction_register | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | decoded | none | - |
| Auction | change auction price | N 203453 | `[30,9]` pc_ATradeAdjustPriceRequest auction.rs:451 | none; answers: [30,10] decoded | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | missing | none | - |
| Auction | take an offer back | N 203456 | `[30,11]` pc_ATradeClearItemRequest auction.rs:499 | build_atrade_clear_item_request (no bridge); answers: [30,12] decoded | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | decoded | none | - |
| Auction | ask auction tax | N 203459 | `[30,23]` pc_ATradeTaxRateRequest auction.rs:523 | build_atrade_tax_rate_request (no bridge); answers: [30,24] decoded | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | decoded | none | - |
| Auction | buy at auction | N 203462 | `[30,30]` pc_ATradeBuyItemRequest auction.rs:641 | bridge auction_buy; answers: [30,31] decoded | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | decoded | none | - |
| Auction | search the auction | N 203465 | `[30,32]` pc_ATradeRegedListRequest auction.rs:541 | bridge auction_search; answers: [30,33] decoded | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | decoded | none | - |
| Auction | re-register an offer | N 203468 | `[30,34]` pc_ATradeReRegistRequest auction.rs:828 | none; answers: [30,37] missing | native CGUIVendingMachineWindow CGUIVendingItemWindow CGUIVendingMachineTaxRateWindow; ours: none yet | item.spr icons; trade (16,*); trade (16,1,0) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[13,102]` notify unmanned trader weekly daily income | N 398472 | site not found | - | missing |
| `[30,9]` a trade sell inform | N 369182 | auction.rs:798 | - | missing |
| `[30,25]` unmannedtrader Regist item inform | N 370351 | auction.rs:989 | - | missing |
| `[30,26]` unmannedtrader Sell Wait item inform | N 369808 | auction.rs:955 | - | missing |
| `[30,27]` unmannedtrader close item inform | N 368939 | auction.rs:1026 | - | missing |
| `[30,28]` unmannedtrader regist item success result | N 369007 | auction.rs:394 | - | missing |
| `[30,29]` unmannedtrader regist item error result | N 368971 | auction.rs:343 | - | missing |
| `[30,36]` unmannedtrader re regist taxrate update inform | N 371646 | site not found | - | server does not send |
| `[30,38]` unmannedtrader continue item inform | N 370672 | auction.rs:966 | - | missing |
| `[30,39]` unmannedtrader taxrate inform | N 309382 | site not found | - | missing |
| `[30,40]` unmannedtrader waiting register item notify register success | N 369994 | site not found | - | server does not send |
