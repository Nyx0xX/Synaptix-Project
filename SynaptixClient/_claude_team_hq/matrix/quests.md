# Quests

Generated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.

## Player actions (one row per client request)

| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |
|---|---|---|---|---|---|---|---|---|---|
| Quests | choose a waiting quest | N 203264 | `[24,3]` pc_SelectQuestAfterHappenEvent quest.rs:482 | bridge quest_select_waited | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | decoded | none | - |
| Quests | take quest reward | N 203267 | `[24,9]` pc_QuestSelectRewardReport quest.rs:697 | bridge quest_select_reward; answers: [24,8] decoded | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | decoded | none | - |
| Quests | talk to a quest NPC | N 203270 | `[24,10]` pc_RequestDialogWithNPC quest.rs:851 | bridge quest_npc_dialog | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | decoded | none | - |
| Quests | quest NPC watching | N 203273 | `[24,11]` pc_RequestWatchingWithNPC quest.rs:864 | none | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | missing | none | - |
| Quests | quest pass briefing | N 203276 | `[24,14]` pc_BriefPass quest.rs:876 | none | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | missing | none | - |
| Quests | accept an NPC quest | N 203279 | `[24,17]` pc_NPCQuestRequest quest.rs:379 | bridge quest_npc_accept; answers: [24,18] decoded | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | decoded | none | - |
| Quests | ask an NPC's quest list | N 203282 | `[24,20]` pc_RequestQuestListFromNPC quest.rs:342 | none; answers: [24,21] decoded | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | missing | none | - |
| Quests | give up a quest | N 203285 | `[24,49]` pc_QuestGiveupRequest quest.rs:831 | bridge quest_give_up; answers: [24,50] decoded | native CGUIJournalWindow CGUIQuestProgressWindow CGUIQuestRewardWindow; ours: journal_window | journal (35,0,0..1); journal; common | decoded | none | - |

## Server messages that are not the direct answer of one request

| Message | Native source | Server site | Client | State |
|---|---|---|---|---|
| `[24,1]` insert new quest inform | N 107821 | quest.rs:552 | generic event (code only) | decoded |
| `[24,2]` select waited quest command | N 107874 | site not found | generic event (code only) | decoded |
| `[24,4]` insert quest failure | N 107901 | site not found | generic event (code only) | decoded |
| `[24,5]` quest complete inform | N 107922 | quest.rs:739 | generic event (code only) | decoded |
| `[24,6]` quest process inform | N 107949 | quest.rs:664 | generic event (code only) | decoded |
| `[24,7]` quest fail inform | N 107971 | quest_wire.rs:151 | generic event (code only) | decoded |
| `[24,15]` insert quest item inform | N 106986 | site not found | generic event (code only) | server does not send |
| `[24,19]` npc quest history inform | N 106593 | quest_wire.rs:173 | generic event (code only) | decoded |
| `[24,44]` quest no complete from npc | N 271247 | site not found | generic event (code only) | server does not send |
| `[24,46]` quest return item after quest | N 271226 | site not found | generic event (code only) | server does not send |
| `[24,47]` quest no have return item | N 271268 | site not found | generic event (code only) | server does not send |
| `[24,48]` quest no have give item | N 271289 | site not found | generic event (code only) | server does not send |
| `[24,111]` insert next quest inform | N 107847 | quest_wire.rs:163 | generic event (code only) | decoded |
