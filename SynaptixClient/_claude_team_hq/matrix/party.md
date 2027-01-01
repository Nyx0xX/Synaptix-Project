# Party

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Party rules, from the server code

Paths: `SynaptixZoneServer/crates/zs-sim/src/`. "Original" is the decompiled 4.15 ZoneServer in `Materials/`.

| Topic | What the server does now | Where | Client today |
|---|---|---|---|
| Size | 8 members, 12 in `stat_uncap32` | party.rs:118 | window says `x / 8` |
| Who can join | same race, GM only with GM, not already in a party, party not locked, level gap at most 10 (a charm widens it) | party.rs:164, 172 | - |
| Invite the target | both on the same map, alive; only the leader (or a player without party) | party.rs:201 | sends; the other side never sees it |
| Answer | must match the pending invitation. There is no refuse packet in `[16, 3]`: not answering is the refusal | party.rs:322 | no dialog |
| Ask to join | to a leader; leader gets `[16, 5]` and answers `[16, 6]`, same map | party.rs:367, 399 | none |
| Invite by name | same race, any map; refusal codes 1 no such name, 2 other race, 3 not able, 4 already in a party, 5 level, 6 blocks invites, 7 locked, 8 not leader, 10 refused | party.rs:28-40, 615, 642, 700 | function only |
| Leave | `[16, 10]`; a party of two dissolves | party.rs:431, 461 | empties its own list without waiting for the answer |
| Remove, hand over, disband, lock | leader only; `0xFF` or serial -1 = refused. Hand-over puts the new leader first and unlocks | party.rs:513-590 | functions, no buttons |
| Loot rule | leader only, values 0 to 2; all members get `[16, 29]` | party.rs:592 | function only |
| **Effect of the loot rule** | **none.** The value is stored and sent, no drop code reads it | only party.rs | - |
| Drop owner | the player (or party member) with the highest total damage on the monster; all boxes of that kill are that player's | monster.rs:1034, monster_ai.rs:625 | - |
| Who may pick up | the owner only, for 20 s (400 ticks); then anyone. A party member is refused with code 5 like a stranger. War chips have their own rule | upgrade_and_loot.rs:29, 211, 528 | click or X, walks to the box |
| When it becomes free | after 20 s the server sends `[7, 1]`; the box is gone after 120 s | upgrade_and_loot.rs:30, 328 | `[7, 1]` is not decoded |
| Range and pace of pick-up | 10 m, 8 ticks between two takes; codes 4 gone, 5 not yours, 6 too far, 8 not takeable, 9 too fast, 11 bag full, 16 play time | upgrade_and_loot.rs:528-690 | codes partly |
| Loot notice | members get `[16, 30]` when the taker and the owner are in the party | informs.rs:90 | dropped |
| Shared EXP | kill part (30 % of the monster's EXP) times 1.0 / 1.1 / 1.5 / 2.0 / 2.5 / 3.0 / 3.5 / 4.5 by members near (54 m east and north, 10 m height), split by level, +/- 5 % per level against the next best. The damage part (70 %) goes only to who hits. `[11, 30]` tells the share | growth.rs:43, 393, 461, 1223 | - |
| Quests | kill and item counts also go to members near | quest.rs:681 | - |
| Member health, level, place | `[16, 19]` at join; then `[16, 20..22]` when a gauge moves by more than 5 %, `[16, 23]` level, `[16, 24]` place on new sector or map, `[16, 26]` effects | party.rs:59-101, 923-968 | only `[16, 19]`; HP never updates after joining |
| Names | `[16, 7]` gives serial, index and name of the others; `[16, 8]` of a joiner | party.rs:245 | dropped: members show as `MEMBER #serial` |
| Logout or lost connection | removed, others get `[16, 10]` with "left the world"; if the leader, `[16, 16]` names the next | lobby_and_spawn.rs:225, party.rs:461 | dropped |
| Death | stays in the party. A dead player cannot invite, apply or accept | party.rs:126 | - |
| Map change | stays in the party; only the place is sent again | party.rs:938 | - |

### Differences from the original (requests for Track 8)

1. **Loot rule.** Original (`CPartyPlayer::GetLootAuthor`, line 49019; used at 145441): mode 0 = the box belongs to
   the killer **and any party member may take it** (`bPartyShare`), 1 = the leader gets every box, 2 = members in turn
   (`SetNextLootAuthor`, called at 145359). Ours: always mode-less, only the top damage dealer.
2. **Take right.** Original `CItemBox::IsTakeRight` lets a member of the same party take a shared box at once. Ours
   (upgrade_and_loot.rs:211) checks only the owner serial and the timer.
3. Check with Track 8 whether the original also gives kill EXP to members who did not hit (ours does) before
   changing anything there: **not checked here**.

Not checked: whether a refused invitation is told to the leader in the original; the item cost of an invitation by
name (off in the stock settings, party.rs:3).

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Party | set group target | N 202923 | `[13,106]` pc_SetGroupTargetObjectRequest party.rs:785 | none; answers: [13,107] decoded | native CGUISelectedCharWin; ours: party_frame | main | missing | none | - |
| Party | release group target | N 202926 | `[13,108]` pc_ReleaseGroupTargetObjectRequest party.rs:834 | none; answers: [13,109] decoded | native CGUISelectedCharWin; ours: party_frame | main | missing | none | - |
| Party | set group map mark | N 202932 | `[13,113]` pc_SetGroupMapPointRequest minor_requests.rs:412 | none; answers: [13,114] missing | native CGUIWorldMap CGUIRadarWindow; ours: party_frame | main | missing | none | - |
| Party | invite the target to the party | N 203064 | `[16,1]` pc_PartyJoinInvitation party.rs:201 | bridge send_party_invite; used by guild_roster_window.gd, party_frame.gd | native CGUIPartyWindow CGUISelectedCharMenu CGUIMessagebox; ours: party_frame | main (4,6,0..19); common (1,*) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | answer a party invite | N 203067 | `[16,3]` pc_PartyJoinInvitationAnswer party.rs:322 | bridge send_party_invite_answer | native CGUIPartyWindow CGUISelectedCharMenu CGUIMessagebox; ours: party_frame | main (4,6,0..19); common (1,*) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | ask to join a party | N 203070 | `[16,4]` pc_PartyJoinApplication party.rs:367 | none | native CGUIPartyWindow CGUIMessagebox; ours: party_frame | main (4,6,0..19); common (1,*) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader answers an applicant | N 203073 | `[16,6]` pc_PartyJoinApplicationAnswer party.rs:399 | none; answers: [16,7] missing, [16,8] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leave the party | N 203076 | `[16,9]` pc_PartyLeaveSelfRequest party.rs:461 | bridge send_party_leave; used by guild_roster_window.gd, party_frame.gd; answers: [16,10] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader removes a member | N 203079 | `[16,11]` pc_PartyLeaveCompulsionRequest party.rs:513 | bridge send_party_kick; answers: [16,12] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader disbands the party | N 203082 | `[16,13]` pc_PartyDisjointRequest party.rs:533 | bridge send_party_disjoint; answers: [16,14] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader hands over leadership | N 203085 | `[16,15]` pc_PartySuccessionRequest party.rs:546 | bridge send_party_succession; answers: [16,16] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader locks the party | N 203088 | `[16,17]` pc_PartyLockRequest party.rs:567 | bridge send_party_lock; answers: [16,18] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | leader changes the loot rule | N 203091 | `[16,28]` pc_AlterPartyLootShareRequest party.rs:592 | bridge send_party_loot_share; answers: [16,29] missing | native CGUIPartyWindow; ours: party_frame | main (4,6,0..19) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | invite by name | N 203094 | `[16,31]` pc_AwayPartyInvitation party.rs:642 | bridge send_away_party_invite; answers: [16,32] missing | native CGUIPartyWindow CGUISelectedCharMenu CGUIMessagebox; ours: party_frame | main (4,6,0..19); common (1,*) | tested | local server 1 Jan, testworld/scenario_party (3 players) | - |
| Party | answer an invite by name | N 203097 | `[16,34]` pc_AwayPartyInvitationAnswer party.rs:700 | none | native CGUIPartyWindow CGUISelectedCharMenu CGUIMessagebox; ours: party_frame | main (4,6,0..19); common (1,*) | tested | local server 1 Jan, scenario_party (refusal only) | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[11,30]` party mode monsterkillexp inform | N 159385 | site not found | - | missing |
| `[13,110]` refresh group target position | N 108210 | site not found | - | missing |
| `[13,111]` group target inform | N 108232 | notice_wire.rs:84 | - | missing |
| `[16,2]` party join invitation question | N 105344 | party.rs:240 | dropped by `(PARTY,_)` | missing |
| `[16,5]` party join application question | N 105432 | party.rs:391 | dropped by `(PARTY,_)` | missing |
| `[16,19]` party member info upd | N 105630 | social_wire.rs:387 | adapter.rs:1524 PartyMemberUpdated | wired |
| `[16,20]` party member hp upd | N 105719 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,21]` party member fp upd | N 105756 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,22]` party member sp upd | N 105793 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,23]` party member lv upd | N 105830 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,24]` party member pos upd | N 105869 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,25]` party member max hfsp upd | N 105908 | party.rs:923 | dropped by `(PARTY,_)` | server does not send |
| `[16,26]` party member effect upd | N 105951 | party.rs:923 | dropped by `(PARTY,_)` | missing |
| `[16,30]` take loot item inform | N 106010 | informs.rs:107 | dropped by `(PARTY,_)` | missing |
| `[16,33]` away party join invitation question | N 110357 | party.rs:675 | dropped by `(PARTY,_)` | missing |
| `[16,66]` party join fail level inform | N 105452 | social_wire.rs:99 | dropped by `(PARTY,_)` | missing |
