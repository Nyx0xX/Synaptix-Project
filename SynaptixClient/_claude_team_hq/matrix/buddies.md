# Buddies

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Buddies | open buddy list | N 203480 | `[31,3]` pc_BuddyDownloadRequest buddy.rs:307 | system friends download (p2f) | native CGUIBuddyWindow; ours: none | main (4,10,0..1) | wired | none | - |
| Buddies | add a buddy | N 203483 | `[31,8]` pc_BuddyAddRequest buddy.rs:161 | system friends add (p2f) | native CGUIBuddyWindow; ours: none | main (4,10,0..1) | tested | none | - |
| Buddies | answer a buddy request | N 203486 | `[31,12]` pc_BuddyAddAnswer buddy.rs:225 | system friends answer (p2f) | native CGUIBuddyWindow; ours: none | main (4,10,0..1) | tested | none | - |
| Buddies | remove a buddy | N 203489 | `[31,15]` pc_BuddyDelRequest buddy.rs:278 | system friends remove (p2f) | native CGUIBuddyWindow; ours: none | main (4,10,0..1) | tested | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[31,1]` buddy in reged player inform | N 109120 | site not found | generic event (code only) | decoded |
| `[31,2]` buddy off reged player inform | N 109141 | social_wire.rs:685 | generic event (code only) | decoded |
| `[31,5]` buddy pos inform | N 109276 | buddy.rs:49 | generic event (code only) | decoded |
| `[31,10]` buddy add fail | N 109190 | buddy.rs:174 | generic event (code only) | decoded |
| `[31,11]` buddy add ask | N 109168 | buddy.rs:190 | generic event (code only) | decoded |
| `[31,17]` buddy renewal | N 110996 | buddy.rs:99 | generic event (code only) | decoded |
