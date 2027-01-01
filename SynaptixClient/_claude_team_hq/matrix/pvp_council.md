# PvP, ranks, Archon, council, votes

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| PvP, ranks, Archon, council, votes | recover PvP cash points | N 202838 | `[12,21]` pc_PvpCashRecover pvp.rs:372 | none; answers: [12,22] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | open PvP ranking | N 202878 | `[13,18]` pc_PvpRankListRequest ranking.rs:208 | none; answers: [13,19] missing, [13,20] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | race leader sets the race cry | N 202917 | `[13,103]` pc_SetRaceBossCryMsg minor_requests.rs:399 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | ask the race cry | N 202920 | `[13,104]` (inline) minor_requests.rs:129 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | council: punish a player | N 202935 | `[13,115]` pc_RequestPatriarchPunishment race_vote.rs:166 | bridge patriarch_punishment; answers: [13,116] missing, [13,117] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | decoded | none | - |
| PvP, ranks, Archon, council, votes | council: ask tax rate | N 202938 | `[13,118]` pc_RequestTaxRate patriarch.rs:895 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | council: change tax rate | N 202941 | `[13,120]` pc_RequestChangeTaxRate patriarch.rs:903 | bridge patriarch_tax_change; answers: [13,121] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | decoded | none | - |
| PvP, ranks, Archon, council, votes | propose a race vote | N 203303 | `[26,1]` pc_ProposeVoteRequest race_vote.rs:149 | bridge propose_vote; answers: [26,2] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | decoded | none | - |
| PvP, ranks, Archon, council, votes | cast a race vote | N 203307 | `[26,5]` pc_CastVoteRequest race_vote.rs:196 | bridge cast_vote; answers: [26,6] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | decoded | none | - |
| PvP, ranks, Archon, council, votes | race leader SMS | N 203581 | `[52,1]` boss_message notices.rs:387 | none; answers: [52,2] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | election: ask state | N 203592 | `[56,1]` election_request patriarch.rs:535 | none; answers: [56,2] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | apply as race leader candidate | N 203597 | `[56,3]` election_request patriarch.rs:535 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | vote for race leader | N 203602 | `[56,4]` election_request patriarch.rs:535 | bridge patriarch_vote | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | decoded | none | - |
| PvP, ranks, Archon, council, votes | query appointment | N 203607 | `[56,8]` election_request patriarch.rs:535 | none; answers: [56,9] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | appoint a council member | N 203612 | `[56,10]` election_request patriarch.rs:535 | none; answers: [56,13] missing, [56,14] missing, [56,17] missing | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | answer an appointment | N 203617 | `[56,12]` election_request patriarch.rs:535 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | dismiss a council member | N 203622 | `[56,15]` election_request patriarch.rs:535 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |
| PvP, ranks, Archon, council, votes | election info | N 203627 | `[56,16]` election_request patriarch.rs:535 | none | native CGUIKillingCounter CGUIPvpViewWindow CGUIPvpResetWindow; ours: none yet | dungeon; pvp (22,0,0) 228x395; pvp (22,3,0) 232x278 | missing | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[11,10]` alter pvp point | N 106274 | pvp.rs:156 | - | missing |
| `[11,11]` alter pvp cash | N 106295 | pvp.rs:182 | - | missing |
| `[11,15]` alter pvp temp cash | N 448163 | pvp.rs:193 | - | missing |
| `[13,24]` pvp rank list version up | N 108074 | council_wire.rs:205 | - | missing |
| `[13,101]` notify race leader s owner u taxrate | N 131211 | council_wire.rs:169 | - | missing |
| `[13,105]` notify raceboss cry msg request | N 110311 | minor_requests.rs:131 | - | missing |
| `[13,119]` pt inform tax rate | N 309361 | council_wire.rs:174 | - | missing |
| `[13,122]` pt inform commission income | N 110480 | council_wire.rs:181 | - | missing |
| `[13,123]` notify race boss winrate | N 248004 | site not found | - | missing |
| `[13,124]` pvp order view inform | N 448091 | site not found | - | missing |
| `[13,125]` pvp order view end | N 448142 | site not found | - | missing |
| `[13,126]` pvp order view point inform | N 448120 | site not found | - | missing |
| `[26,3]` starting vote inform | N 291936 | council_wire.rs:266 | - | missing |
| `[26,4]` progress vote inform | N 292246 | council_wire.rs:301 | - | missing |
| `[26,7]` complete vote inform | N 292170 | council_wire.rs:308 | - | missing |
| `[26,33]` started vote inform | N 292279 | council_wire.rs:286 | - | missing |
| `[52,3]` boss sms refuse inform | N 287212 | site not found | - | server does not send |
| `[52,4]` boss sms send inform | N 287135 | site not found | - | server does not send |
| `[52,5]` boss sms cancel result | N 287246 | site not found | - | server does not send |
| `[56,5]` pt trans votepaper | N 297941 | council_wire.rs:84 | - | missing |
| `[56,6]` pt notify vote score | N 297980 | council_wire.rs:96 | - | missing |
| `[56,7]` pt notify final decision | N 297540 | council_wire.rs:105 | - | missing |
| `[56,11]` pt propose appoint | N 295052 | council_wire.rs:117 | - | missing |
| `[56,255]` pt result code | N 296335 | council_wire.rs:38 | - | missing |
