# Mail

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Mail | send mail | N 203656 | `[58,1]` pc_PostSendRequest post.rs:306 | bridge post_send; answers: [58,2] decoded | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | decoded | none | - |
| Mail | open mailbox | N 203659 | `[58,3]` pc_PostListRequest post.rs:331 | bridge post_list | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | decoded | none | - |
| Mail | read a mail | N 203662 | `[58,5]` pc_PostContentRequest post.rs:365 | none; answers: [58,6] decoded | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | missing | none | - |
| Mail | take mail item and money | N 203665 | `[58,9]` pc_PostItemGoldRequest post.rs:458 | none | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | missing | none | - |
| Mail | delete mail | N 203668 | `[58,11]` pc_PostDeleteRequest post.rs:473 | none | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | missing | none | - |
| Mail | return mail | N 203671 | `[58,14]` pc_PostReturnConfirmRequest post.rs:512 | none; answers: [58,15] decoded | native CGUIPostListWindow CGUIPostReadWindow CGUIPostWriteWindow; ours: post_window | item.spr icons; post (41,*); post (41,0,*) | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[58,4]` post recv delivery | N 110038 | economy_social_wire.rs:511 | adapter.rs:1429 PostListReceived | decoded |
| `[58,10]` SendMsg PostItemGold | N 110140 | economy_social_wire.rs:545 | adapter.rs:1424 PostCompleted | decoded |
| `[58,12]` post delete reply | N 110162 | economy_social_wire.rs:561 | adapter.rs:1424 PostCompleted | decoded |
| `[58,13]` post return | N 110079 | site not found | - | server does not send |
