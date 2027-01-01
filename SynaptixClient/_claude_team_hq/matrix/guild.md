# Guild and guild battle

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Guild and guild battle | guild ranking (all time) | N 202911 | `[13,37]` [13,37] guild rank guild.rs:1638 | none; answers: [13,38] missing | native CGUIGuildRankingWindow; ours: guild_roster_window | pvp (22,1,0) | missing | none | - |
| Guild and guild battle | guild ranking (week) | N 202914 | `[13,39]` pc_GuildRankListRequest guild.rs:1640 | none; answers: [13,40] missing, [13,41] missing | native CGUIGuildRankingWindow; ours: guild_roster_window | pvp (22,1,0) | missing | none | - |
| Guild and guild battle | found a guild | N 203319 | `[27,1]` pc_GuildEstablishRequest guild.rs:376 | bridge guild_establish | native CGUIGuildNpcWindow; ours: guild_roster_window | guild | decoded | none | - |
| Guild and guild battle | open guild data | N 203322 | `[27,5]` pc_GuildDownloadRequest guild.rs:519 | bridge guild_download | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | apply to a guild | N 203325 | `[27,6]` pc_GuildJoinApplyRequest guild.rs:582 | bridge guild_join_apply; answers: [27,7] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | cancel my application | N 203328 | `[27,10]` pc_GuildJoinApplyCancelRequest guild.rs:630 | none; answers: [27,11] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | accept or refuse an applicant | N 203331 | `[27,13]` pc_GuildJoinAcceptRequest guild.rs:655 | bridge guild_join_accept; answers: [27,15] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | leave the guild | N 203334 | `[27,16]` pc_GuildSelfLeaveRequest guild.rs:743 | bridge guild_leave; answers: [27,17] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | start a guild vote | N 203337 | `[27,19]` pc_GuildOfferSuggestRequest guild.rs:860 | none; answers: [27,20] decoded | native CGUIGuildWindow CGUIGuildMasterElection; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | cancel a guild vote | N 203340 | `[27,21]` pc_GuildCancelSuggestRequest guild.rs:908 | none; answers: [27,22] decoded, [27,23] decoded | native CGUIGuildWindow CGUIGuildMasterElection; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | vote in the guild | N 203343 | `[27,25]` pc_GuildVoteRequest guild.rs:935 | none; answers: [27,26] decoded | native CGUIGuildWindow CGUIGuildMasterElection; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | ask another guild's info | N 203346 | `[27,33]` pc_GuildQueryInfoRequest guild.rs:960 | none; answers: [27,34] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | deposit guild money | N 203349 | `[27,35]` pc_GuildPushMoneyRequest guild.rs:984 | bridge guild_push_money; answers: [27,36] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | list possible battle guilds | N 203352 | `[27,47]` pc_GuildBattlePossibleListRequest guild_battle.rs:483 | none; answers: [27,48] decoded, [27,49] decoded | native CGUIGuildWindow CGUIScrambleGaugeWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | guild battle ranking | N 203358 | `[27,50]` pc_GuildBattleRankListRequest guild_battle.rs:547 | none; answers: [27,52] decoded | native CGUIGuildRankingWindow; ours: guild_roster_window | pvp (22,1,0) | missing | none | - |
| Guild and guild battle | join the guild battle | N 203361 | `[27,56]` pc_GuildBattleJoinRequest guild_battle.rs:697 | bridge guild_battle_join; answers: [27,57] decoded | native CGUIGuildWindow CGUIScrambleGaugeWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | guild battle schedule | N 203364 | `[27,58]` pc_GuildBattleScheduleRequest guild_battle.rs:600 | none; answers: [27,59] decoded, [27,60] decoded, [27,61] decoded | native CGUIGuildWindow CGUIScrambleGaugeWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | current battle info | N 203370 | `[27,62]` pc_GuildBattleCurrentInfoRequest guild_battle.rs:662 | none; answers: [27,63] decoded, [27,64] decoded | native CGUIGuildWindow CGUIScrambleGaugeWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | take the gravity stone | N 203376 | `[27,70]` pc_TakeGravityStone guild_battle.rs:949 | none | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | pick up the gravity stone | N 203382 | `[27,71]` pc_GetGravityStone guild_battle.rs:979 | none; answers: [27,72] decoded, [27,72] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | score at the goal | N 203388 | `[27,73]` pc_GuildBattleGoal guild_battle.rs:1123 | bridge guild_battle_goal; answers: [27,74] decoded, [27,74] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | rent the guild room | N 203391 | `[27,102]` pc_GuildRoomRentRequest guild_room.rs:79 | none; answers: [27,103] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | enter the guild room | N 203394 | `[27,104]` pc_GuildRoomEnterRequest guild_room.rs:143 | none; answers: [27,105] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | leave the guild room | N 203397 | `[27,106]` pc_GuildRoomOutRequest guild_room.rs:226 | none; answers: [27,107] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | ask remaining rent | N 203400 | `[27,108]` (inline) guild.rs:1626 | none | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | guild honour list | N 203403 | `[27,111]` pc_GuildHonorListRequest guild.rs:1198 | none; answers: [27,112] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | set guild honour | N 203406 | `[27,113]` pc_GuildSetHonorRequest guild.rs:1218 | none; answers: [27,114] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | guild list | N 203409 | `[27,115]` pc_GuildListRequest guild.rs:1167 | bridge guild_list; answers: [27,116] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |
| Guild and guild battle | next honour list | N 203412 | `[27,118]` pc_GuildNextHonorListRequest guild.rs:1207 | none; answers: [27,119] decoded | native CGUIGuildWindow; ours: guild_roster_window | guild (23,*) | missing | none | - |
| Guild and guild battle | guild master manages (propose battle) | N 203415 | `[27,123]` pc_GuildManageRequest guild.rs:1025 | bridge guild_battle_suggest; answers: [27,124] decoded | native CGUIGuildWindow CGUIScrambleGaugeWindow; ours: guild_roster_window | guild (23,*) | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[27,2]` guild establish fail | N 108675 | site not found | generic event (code only) | decoded |
| `[27,3]` guild member download | N 251876 | guild.rs:535 | generic event (code only) | decoded |
| `[27,4]` guild applier download | N 251887 | site not found | generic event (code only) | decoded |
| `[27,8]` guild add join applier inform | N 252354 | guild.rs:613 | generic event (code only) | decoded |
| `[27,9]` guild del join applier inform | N 252390 | guild.rs:270 | generic event (code only) | decoded |
| `[27,12]` guild join apply reject inform | N 108869 | site not found | generic event (code only) | decoded |
| `[27,14]` guild join accept fail | N 108849 | guild.rs:666 | generic event (code only) | decoded |
| `[27,18]` guild leave inform | N 252033 | guild.rs:782 | generic event (code only) | decoded |
| `[27,24]` guild vote process inform | N 252107 | guild.rs:197 | generic event (code only) | decoded |
| `[27,27]` guild vote state | N 252222 | guild.rs:1566 | generic event (code only) | decoded |
| `[27,28]` guild vote stop | N 252284 | guild.rs:792 | generic event (code only) | decoded |
| `[27,29]` guild vote complete | N 252318 | guild.rs:1417 | generic event (code only) | decoded |
| `[27,31]` guild alter member state inform | N 252714 | guild.rs:1506 | generic event (code only) | decoded |
| `[27,32]` guild alter member grade inform | N 250899 | guild.rs:1160 | generic event (code only) | decoded |
| `[27,37]` guild io money inform | N 252479 | guild.rs:254 | generic event (code only) | decoded |
| `[27,38]` guild pop money fail | N 252513 | site not found | generic event (code only) | server does not send |
| `[27,39]` guild join other inform | N 108918 | guild.rs:500 | generic event (code only) | decoded |
| `[27,40]` guild info update inform | N 250735 | guild.rs:221 | generic event (code only) | decoded |
| `[27,41]` guild money io download | N 251899 | site not found | generic event (code only) | decoded |
| `[27,42]` guild disjoint inform | N 252552 | guild.rs:850 | generic event (code only) | decoded |
| `[27,43]` guild member buddy download | N 251909 | site not found | generic event (code only) | decoded |
| `[27,44]` guild member login inform | N 252591 | guild.rs:512 | generic event (code only) | decoded |
| `[27,45]` guild member logoff inform | N 252625 | guild.rs:1337 | generic event (code only) | decoded |
| `[27,46]` guild member pos inform | N 252665 | guild.rs:1344 | generic event (code only) | decoded |
| `[27,53]` guild battle suggest request result | N 253196 | site not found | generic event (code only) | decoded |
| `[27,54]` guild battle apply build battle result | N 253229 | site not found | generic event (code only) | decoded |
| `[27,55]` ask join guild battle request | N 438572 | site not found | generic event (code only) | decoded |
| `[27,65]` guild battle left minute before start | N 438614 | site not found | generic event (code only) | decoded |
| `[27,66]` guild battle notify start | N 438084 | site not found | generic event (code only) | decoded |
| `[27,68]` guild battle start | N 439944 | site not found | generic event (code only) | decoded |
| `[27,69]` guild battle notify regen ball | N 433162 | site not found | generic event (code only) | decoded |
| `[27,75]` guild battle pvp inform | N 441344 | site not found | generic event (code only) | decoded |
| `[27,76]` guild battle fin draw result | N 441450 | site not found | generic event (code only) | decoded |
| `[27,77]` guild battle fin win result | N 441484 | site not found | generic event (code only) | decoded |
| `[27,78]` guild battle fin win result | N 441490 | site not found | generic event (code only) | decoded |
| `[27,79]` guild battle fin pvppoint result | N 438324 | site not found | generic event (code only) | decoded |
| `[27,80]` guild battle notify ball position | N 440292 | site not found | generic event (code only) | decoded |
| `[27,81]` guild battle notify destroy ball | N 443404 | site not found | generic event (code only) | decoded |
| `[27,82]` guild battle notify committee member position | N 438738 | guild_battle.rs:809 | generic event (code only) | decoded |
| `[27,83]` guild battle notify position member delete | N 439048 | guild_battle.rs:876 | generic event (code only) | decoded |
| `[27,84]` guild battle restart | N 439842 | site not found | generic event (code only) | decoded |
| `[27,85]` NotifyPassGravityStoneLimitTime | N 440388 | site not found | generic event (code only) | decoded |
| `[27,86]` guild battle notify gravity stone owner die | N 108940 | guild_battle.rs:1203 | generic event (code only) | decoded |
| `[27,87]` NotifyAllProcessEnd | N 440408 | guild_battle.rs:1591 | generic event (code only) | decoded |
| `[27,88]` guild battle notify before start | N 440257 | site not found | generic event (code only) | decoded |
| `[27,89]` guild battle notify battle result | N 441033 | site not found | generic event (code only) | decoded |
| `[27,90]` guild battle rank list result no data | N 426359 | site not found | generic event (code only) | decoded |
| `[27,91]` GuildBattleMember | N 438217 | guild_battle.rs:886 | generic event (code only) | decoded |
| `[27,92]` guild battle propose notify | N 254061 | site not found | generic event (code only) | decoded |
| `[27,93]` guild battle refuse notify | N 254088 | site not found | generic event (code only) | decoded |
| `[27,100]` guild atrade tax | N 251943 | site not found | generic event (code only) | server does not send |
| `[27,110]` guildroom rented inform | N 253259 | site not found | generic event (code only) | decoded |
| `[27,117]` guild patriarch honor set inform | N 255570 | site not found | generic event (code only) | decoded |
| `[27,120]` guild master info | N 110534 | guild.rs:833 | generic event (code only) | decoded |
| `[27,121]` guild force leave boradori | N 110554 | site not found | generic event (code only) | server does not send |
| `[27,122]` guild honorguild mark | N 110598 | guild.rs:1294 | generic event (code only) | decoded |
| `[27,125]` guild manage committee inform | N 253841 | guild.rs:1156 | generic event (code only) | decoded |
| `[27,126]` guild master election possible | N 253922 | site not found | generic event (code only) | decoded |
