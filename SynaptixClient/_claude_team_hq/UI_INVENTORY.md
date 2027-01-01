# Native windows, HUD, dialogs, tooltips and menus

[T7-3], 2027-01-01. Reading only. Sources: `IDA_267_CGUI_MAP.md` (the 126 player windows), reference 06 of the rebuild skill, the decompiled client and our scripts.
Sprite slots are written (slot, action, frame). `(scan)` means the sheet names were found by a script in the window's functions; **they are not checked by eye**. Open the function before drawing a window from them.
Status: **exists** = in our client with real data; **sample data** = window there, content invented or kept on this PC; **missing**.

Totals of the 126 windows: exists 20, sample data 14, missing 92.

## 1. Windows

### shared (every system)

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIMessagebox` | yes/no question | common (1,*) | windows/exit_window.gd (own), GM panel (own) | missing | - |
| `CGUIMessageWin` | message with OK | not found by scan (common chrome helpers) | - | missing | - |
| `CGUITimeBarWindow` | progress bar of a task | common | - | missing | - |
| `CGUIDebuggingWin` | developer overlay | not found by scan (common chrome helpers) | developer panel (ours) | exists | - |
| `CGUIPCBangWindow` | PC room information | common, CashShop (scan) | - | missing | - |

### auction

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIVendingMachineWindow` | auction house | trade (16,*) | - | missing | `matrix/auction.md` |
| `CGUIVendingItemWindow` | offer an item | trade (16,1,0) | - | missing | `matrix/auction.md` |
| `CGUIVendingMachineTaxRateWindow` | auction tax | trade (16,0,6) | - | missing | `matrix/auction.md` |

### bank

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUITrunkWindow` | bank | trunk (25,0,*) | - | missing | `matrix/bank.md` |
| `CGUITrunkCreate` | set bank password | trunk | - | missing | `matrix/bank.md` |
| `CGUITrunkLogin` | bank password | trunk | - | missing | `matrix/bank.md` |
| `CGUITrunkForgetPasswd` | recover bank password | trunk | - | missing | `matrix/bank.md` |
| `CGUITrunkLog` | bank log | trunk | - | missing | `matrix/bank.md` |

### buddies

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIBuddyWindow` | buddy list | main (4,10,0..1) | windows/guild_roster_window.gd | sample data | `matrix/buddies.md` |

### cash_shop

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUICashAdverPop` | cash shop advert | not found by scan (common chrome helpers) | - | missing | `matrix/cash_shop.md` |
| `CGUICashEventPop` | cash event popup | not found by scan (common chrome helpers) | - | missing | `matrix/cash_shop.md` |

### character

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUILoginWindow` | login fields | not found by scan (common chrome helpers) | login_lobby_overlay.gd | exists | `matrix/character.md` |
| `CGUIServerListWindow` | world list | not found by scan (common chrome helpers) | login_lobby_overlay.gd | exists | `matrix/character.md` |
| `CGUISelectCharacter` | character slots | not found by scan (common chrome helpers) | lobby/character_screen.gd | exists | `matrix/character.md` |
| `CGUICreateCharacter` | new character | not found by scan (common chrome helpers) | lobby/character_screen.gd | exists | `matrix/character.md` |
| `CGUISelectRace` | race and sex | not found by scan (common chrome helpers) | lobby/character_screen.gd | exists | `matrix/character.md` |
| `CGUIIDCreateDlg` | create an account | not found by scan (common chrome helpers) | - | missing | `matrix/character.md` |
| `CGUIChangePasswd` | change password | trunk (scan) | - | missing | `matrix/character.md` |
| `CGUILockCreate` | set second password | (5,1,*) | - | missing | `matrix/character.md` |
| `CGUILockLogin` | enter second password | (5,1,*) | - | missing | `matrix/character.md` |
| `CGUILockChangePasswd` | change second password | (5,1,*) | - | missing | `matrix/character.md` |
| `CGUILockForgetPasswd` | recover second password | (5,1,*) | - | missing | `matrix/character.md` |
| `CGUILockWindow` | keypad | system (5,1,0) 651x534 + (5,1,1..7) | - | missing | `matrix/character.md` |
| `CGUILoadingWindow` | start loading | loading, common (scan) | login_lobby_overlay.gd | exists | `matrix/character.md` |
| `CGUICharInfoWindow` | level, stats, mastery, resists | charinfo (45,0..2,*) | windows/character_window.gd | sample data | `matrix/character.md` |
| `CGUIOptionWindow` | options | system (5,0,20) | graphics_settings_panel.gd | exists | `matrix/character.md` |
| `CGUIMacroWindow` | macros | macro (40,*) | windows/macro_window.gd | exists | `matrix/character.md` |
| `CGUIClassChangeWindow` | class change | class (20,*) | - | missing | `matrix/character.md` |
| `CGUIClassInitializeWindow` | class reset | class | - | missing | `matrix/character.md` |
| `CGUIHelpWindow` | help and tutorial | not found by scan (common chrome helpers) | - | missing | `matrix/character.md` |

### chat

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIChatWindow` | chat log and channels | not found by scan (common chrome helpers) | windows/chat_console.gd | exists | `matrix/chat.md` |
| `CGUIChatInputWindow` | chat line | not found by scan (common chrome helpers) | windows/chat_console.gd | exists | `matrix/chat.md` |

### combat

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIGaugeExpWindow` | HP FP SP DP EXP | main | hud_shell.gd | exists | `matrix/combat.md` |
| `CGUISelectedCharWin` | target block | main | windows/target_frame.gd | exists | `matrix/combat.md` |
| `CGUISelectedMobInfoWin` | monster information | main, common | windows/target_frame.gd | exists | `matrix/combat.md` |
| `CGUIAttackPartWindow` | aim at a body part | main (4,0..1) | - | missing | `matrix/combat.md` |

### crafting

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUILeonCombineWindow` | Leon weapon combine | itemupgrade | - | missing | `matrix/crafting.md` |
| `CGUIItemCombineWindow` | item combine | itemcombine (27,0,0) | - | missing | `matrix/crafting.md` |
| `CGUIItemCombineResultWindow` | combine result | itemcombine (27,0,1) | - | missing | `matrix/crafting.md` |

### dungeons

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIMissionStateWin` | mission state | not found by scan (common chrome helpers) | - | missing | `matrix/dungeons.md` |
| `CGUIDungeonGateWindow` | battle dungeon gate | dungeon (17,*) | - | missing | `matrix/dungeons.md` |

### equipment

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIEquipWindow` | worn items | inventory (6,1,0..13), (6,3,0) | windows/character_window.gd + gear_slots.gd | exists | `matrix/equipment.md` |

### events

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIGameGradeWindow` | age rating notice | loading | - | missing | `matrix/events.md` |
| `CGUIGameRateWindow` | play-time notice | system (5,2,*) | - | missing | `matrix/events.md` |
| `CGUIGameRateSimpleWindow` | short play-time notice | system (5,2,*) | - | missing | `matrix/events.md` |
| `CGUIPCRoomItemWindow` | PC room items | common | - | missing | `matrix/events.md` |
| `CGUIPopWindow` | popup | CashShop | - | missing | `matrix/events.md` |
| `CGUINoticeWindow` | server notice banner | common | - | missing | `matrix/events.md` |
| `CGUIEventWindow` | event window | maploading, inventory, system, main, login, loading, common, mouse (scan) | - | missing | `matrix/events.md` |
| `CGUIWebBoardListWindow` | web notice board | not found by scan (common chrome helpers) | - | missing | `matrix/events.md` |
| `CGUIDailyToolIndexWindow` | daily tool list | not found by scan (common chrome helpers) | - | missing | `matrix/events.md` |
| `CGUIItemToolIndexWindow` | item tool list | not found by scan (common chrome helpers) | - | missing | `matrix/events.md` |

### guild

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIGuildWindow` | guild | guild (23,*) | windows/guild_roster_window.gd | sample data | `matrix/guild.md` |
| `CGUIGuildNpcWindow` | found or manage a guild at the NPC | guild | - | missing | `matrix/guild.md` |
| `CGUIGuildRankingWindow` | guild ranking | pvp (22,1,0) | - | missing | `matrix/guild.md` |
| `CGUIGuildMasterElection` | elect a guild master | not found by scan (common chrome helpers) | - | missing | `matrix/guild.md` |
| `CGUIScrambleGaugeWindow` | guild battle gauge | not found by scan (common chrome helpers) | - | missing | `matrix/guild.md` |

### items

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIInventoryWindow` | five bags of 20, auto-loot toggles | inventory (6,0,*), (6,2,*) | windows/arsenal_window.gd | sample data | `matrix/items.md` |
| `CGUILinkWindow` | item link | not found by scan (common chrome helpers) | - | missing | `matrix/items.md` |

### loot

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIAutoTakeItemWindow` | auto-loot filter | common (1,9,16..26) | - | missing | `matrix/loot.md` |

### mail

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIPostListWindow` | mail box | post (41,*) | windows/post_window.gd | sample data | `matrix/mail.md` |
| `CGUIPostReadWindow` | read mail | post (41,0,*) | windows/post_window.gd | sample data | `matrix/mail.md` |
| `CGUIPostWriteWindow` | write mail | post (41,0,*) | windows/post_window.gd | sample data | `matrix/mail.md` |

### mau

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIUnitStoreWindow` | MAU shop | unit (18,*), unitparts | - | missing | `matrix/mau.md` |
| `CGUIUnitTuningWindow` | MAU parts | unit (18,*), unitparts | - | missing | `matrix/mau.md` |

### mining

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIMiningWindow` | mining by hand | mining (11,0,*) | - | missing | `matrix/mining.md` |
| `CGUIAutoMiningMachineWindow` | auto mining machine | mining (11,1,*), unmannedminer (29,0,0) | - | missing | `matrix/mining.md` |
| `CGUIRemainOreInformWindow` | ore left | mining | - | missing | `matrix/mining.md` |
| `CGUIOreProcWindow` | ore processing | oreproc (10,0,0) | - | missing | `matrix/mining.md` |

### movement_maps

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIMapLoadingWindow` | map change loading | not found by scan (common chrome helpers) | map_transition.gd | exists | `matrix/movement_maps.md` |
| `CGUIRadarWindow` | radar | not found by scan (common chrome helpers) | windows/radar_frame.gd | exists | `matrix/movement_maps.md` |
| `CGUIMiniMapWindow` | map block | not found by scan (common chrome helpers) | windows/radar_frame.gd | exists | `matrix/movement_maps.md` |
| `CGUIWorldMap` | large map | main | windows/map_window.gd | exists | `matrix/movement_maps.md` |
| `CGUIMapMoveWindow` | portal destinations | not found by scan (common chrome helpers) | windows/travel_window.gd | exists | `matrix/movement_maps.md` |
| `CGUIRecallWindow` | answer a recall | shop, item | - | missing | `matrix/movement_maps.md` |

### npc_shop_bank

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIShopWindow` | NPC shop, 20 slots per tab | shop (9,0,0..2) | - | missing | `matrix/npc_shop_bank.md` |
| `CGUIItemSaleWindow` | confirm a sale | not found by scan (common chrome helpers) | - | missing | `matrix/npc_shop_bank.md` |
| `CGUIBuffShopWindow` | buff shop | shop (9,2,0..5) | - | missing | `matrix/npc_shop_bank.md` |
| `CGUIBuffGoodsListWindow` | buff shop list | shop (9,2,*) | - | missing | `matrix/npc_shop_bank.md` |
| `CGUIExchangeWindow` | Dalant and gold exchange | exchange (12,0,0) | - | missing | `matrix/npc_shop_bank.md` |

### other_players

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUISelectedPlayerInfoWin` | player information, guild | main, guild | - | missing | `matrix/other_players.md` |
| `CGUISelectedCharMenu` | right-click menu on a player | not found by scan (common chrome helpers) | - | missing | `matrix/other_players.md` |

### party

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIPartyWindow` | party members and leader rights | main (4,6,0..19) | windows/party_frame.gd + guild_roster_window.gd | sample data | `matrix/party.md` |

### pvp_council

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIKillingCounter` | kill counter | dungeon | - | missing | `matrix/pvp_council.md` |
| `CGUIPvpViewWindow` | PvP points and rank | pvp (22,0,0) 228x395 | - | missing | `matrix/pvp_council.md` |
| `CGUIPvpResetWindow` | reset PvP points | pvp (22,3,0) 232x278 | - | missing | `matrix/pvp_council.md` |
| `CGUICommitteeElection` | committee election | patriarch | - | missing | `matrix/pvp_council.md` |
| `CGUIPatriarchRegWindow` | candidate registration | patriarch (28,*) | - | missing | `matrix/pvp_council.md` |
| `CGUIPatriarchVoteWindow` | vote for race leader | patriarch | - | missing | `matrix/pvp_council.md` |
| `CGUIPatriarchResultWindow` | election result | patriarch | - | missing | `matrix/pvp_council.md` |
| `CGUIPatriarchBroadcastWindow` | race leader message | patriarch | - | missing | `matrix/pvp_council.md` |
| `CGUICasteRewardWindow` | race rank reward | common (1,4,3..4) | - | missing | `matrix/pvp_council.md` |
| `CGUIVoteWindow` | race vote | not found by scan (common chrome helpers) | - | missing | `matrix/pvp_council.md` |
| `CGUIRankingWindow` | rankings | pvp | - | missing | `matrix/pvp_council.md` |
| `CGUILCBCommanderWindow` | commander window | cribattle (26,*) | - | missing | `matrix/pvp_council.md` |
| `CGUILCBRankingWindow` | commander ranking | cribattle | - | missing | `matrix/pvp_council.md` |

### quests

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIJournalWindow` | quest journal | journal (35,0,0..1) | windows/journal_window.gd | sample data | `matrix/quests.md` |
| `CGUIQuestProgressWindow` | quest progress | journal | windows/radar_frame.gd (quest list) | sample data | `matrix/quests.md` |
| `CGUIQuestRewardWindow` | quest reward | common | - | missing | `matrix/quests.md` |
| `CGUINpcQuestJournalWindow` | quests offered by an NPC | journal | - | missing | `matrix/quests.md` |
| `CGUINpcSelectWindow` | NPC menu | not found by scan (common chrome helpers) | - | missing | `matrix/quests.md` |
| `CGUIBriefingWindow` | NPC talk with portrait | npc/bel, cor, acc | - | missing | `matrix/quests.md` |
| `CGUISmallBriefingWindow` | short NPC talk | guild | - | missing | `matrix/quests.md` |

### skills_buffs

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUISkillWindow` | skills | skillwindow (43,*) | windows/skill_force_window.gd | sample data | `matrix/skills_buffs.md` |
| `CGUIForceWindow` | forces | forcewindow (44,0,*) | windows/skill_force_window.gd | sample data | `matrix/skills_buffs.md` |
| `CGUISFWindow` | base of the two above | not found by scan (common chrome helpers) | windows/skill_force_window.gd | sample data | `matrix/skills_buffs.md` |

### trade

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUITradeWindow` | player trade | trade (16,0,0..5) | - | missing | `matrix/trade.md` |

### upgrade

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIItemUpgradeWindow` | talic upgrade | itemupgrade (15,0,*) | - | missing | `matrix/upgrade.md` |
| `CGUIItemMakeWindow` | make items | itemmake (14,*) | - | missing | `matrix/upgrade.md` |
| `CGUIItemListWindow` | list of makeable items | itemmake | - | missing | `matrix/upgrade.md` |
| `CGUIItemEnchantWindow` | enchant | common + SocketState | - | missing | `matrix/upgrade.md` |
| `CGUIItemGradeupWindow` | grade up | common + SocketState | - | missing | `matrix/upgrade.md` |
| `CGUIItemLevelupWindow` | level up item | common + SocketState | - | missing | `matrix/upgrade.md` |
| `CGUIItemRankupWindow` | rank up item | common + SocketState | - | missing | `matrix/upgrade.md` |
| `CGUIItemTalikMixingCombineWindow` | mix talic crystals | itemcombine (27,3,0) | - | missing | `matrix/upgrade.md` |

### war

| Native window | Shows | Sprites | Our client | Status | Matrix rows |
|---|---|---|---|---|---|
| `CGUIBattleTime` | battle timer | common | - | missing | `matrix/war.md` |
| `CGUIBattleScene` | battle overlay | not found by scan (common chrome helpers) | - | missing | `matrix/war.md` |
| `CGUIBattleWin` | battle result | not found by scan (common chrome helpers) | - | missing | `matrix/war.md` |
| `CGUICrystalHPWindow` | chip health | main (4,0,0) | radar block, Chip War row | sample data | `matrix/war.md` |
| `CGUINuclearBomb` | nuclear warning and control | not found by scan (common chrome helpers) | - | missing | `matrix/war.md` |
| `CGUIZoneMasterView` | zone master display | common | - | missing | `matrix/war.md` |

## 2. HUD parts

| Part | Native | Our client | Status |
|---|---|---|---|
| Player gauges HP, FP, SP, DP, EXP | `CGUIGaugeExpWindow`, main.spr | hud_shell.gd | exists (DP missing) |
| Hotbar with ten links and pages | macro.spr, item.spr icons | windows/quickbar_window.gd, link_board_window.gd | exists, saved on this PC only |
| Potion quick slots and auto-potion | part of `CGUIMacroWindow` | windows/macro_window.gd | exists, potion amounts are sample |
| Buff and debuff row with time left | skill and force icons | windows/target_frame.gd | sample (server buffs show as numbers) |
| Potion and skill cooldown sweep | drawn on the slot | kit/rf_slot.gd | exists |
| Party members on the left | main.spr (4,6,*) member card 191x53 | windows/party_frame.gd | sample until the names and gauges are decoded |
| Quest tracker under the radar | journal | windows/radar_frame.gd | sample |
| Chip War row and timer | main.spr crystal 223x69 | windows/radar_frame.gd | sample |
| Notices, system and loot messages | common | chat_console.gd, toasts | partly: no server notice banner |
| Damage, critical, block and miss numbers | nine digit styles of common.spr | world_text.gd | exists (our letters) |
| Names over heads | text | scripts/world, name_style.gd | NPC and monster exist, players missing |
| Animus block | main / summon | windows/animus_frame.gd | sample |
| MAU, siege and tower HUD | unit (18,4,*), animus bar (13,1,*) | - | missing |
| Death and revival window | `Revive.spr` | windows/death_window.gd | exists |

## 3. Tooltips

| Tooltip | What the original shows | Functions | Status |
|---|---|---|---|
| Item tooltip | up to three panes: the item and the worn item(s) it compares with. Fill `0xDC0E1622`, border `0xDC7A75AD`, 64x64 icon in frame (1,7,1), grade colour, title, values, upgrade sockets as sprites | `sub_60C8B0`, `sub_625330`, `sub_60A970` | missing (plain hover text only) |
| Skill and force tooltip | name, level, cost, range, cooldown, effect text | same family | partly (hover text) |
| Buff tooltip | name, time left | same family | partly |
| HUD button hover | button name and key | - | exists (rf_tip.gd) |

## 4. Menus and dialogs

| Part | Native | Status |
|---|---|---|
| Player menu (right click) | `CGUISelectedCharMenu`: party invite, trade, whisper, buddy, guild (entries to be read from `sub_64CCC0` before it is built) | missing |
| Dragged item follows the cursor | `sub_60A970` | partly: links can be dragged to the hotbar; bag items cannot |
| Item in the bag (use, equip, drop, split) | native: click, double click, drag; no item context menu was found | missing |
| Yes/no question | `CGUIMessagebox`, common (1,*), tint `0xFF2222A8`, alpha `0xD8` | each window builds its own |
| Amount dialog | number entry for split, shop, bank, trade | missing |
| Refusal messages | text per code | partly, per window |

## 5. Item icons

The original picks an icon from two fields of `Item.edf` (model code at 72, icon number at 76) on `en-ph/item.spr` (40 pages, 64x64). All 40 pages are already converted (`assets/generated/sprites/items/en_ph_item*.webp`). Nothing in our client uses them yet.
The rule is ported in `_claude_ui_lobby_drop/wave6/items/resolve.py`: **71,286 of 72,831 server items have their original icon.** Without one: 400 default body parts and 80 faces (never in a bag), and 1,065 coupon-like Booty items whose number lies outside the page the original resolver picks (the original would show none; not checked in the original game).
Name lists differ in length for `OreItem` (server 24, client 23), `TOWNItem` (277/264) and `BattleDungeonItem` (61/60): those last rows have a server name and no client record.

## 6. Ours only (no native window)

- `collection_window.gd` (relic collection) and its bonuses: invented content, not in the original.
- `corpus_browser_panel.gd`, `gm_panel_window.gd`: GM tools.
- `gm_request_window.gd`: local support tickets.

## 7. Merge proposal for the missing windows ([T7-3], 2027-01-01, for [T7-0] to decide)

Rule: one window per job the player does; the native windows become its tabs or dialogs. Every function stays
reachable. "Dialog" means the shared yes/no or amount dialog, not a window of its own.

| New window | Native windows inside it | How |
|---|---|---|
| Bank | TrunkWindow, TrunkCreate, TrunkLogin, TrunkForgetPasswd, TrunkLog, LockCreate, LockLogin, LockChangePasswd, LockForgetPasswd, LockWindow | tabs Items, Log, Security; password steps are one dialog. Typing of passwords stays with the player |
| Account security | ChangePasswd, IDCreateDlg | page in the lobby, not in the game |
| Shop | ShopWindow, ItemSaleWindow, BuffShopWindow, BuffGoodsListWindow, ExchangeWindow | tabs Buy, Sell, Repair, Exchange; buff shop is the same window with buff goods |
| Vending | VendingMachineWindow, VendingItemWindow, VendingMachineTaxRateWindow | tabs My shop, Goods, Tax |
| Workshop | ItemUpgradeWindow, ItemCombineWindow, ItemCombineResultWindow, LeonCombineWindow, ItemTalikMixingCombineWindow, ItemEnchant, Gradeup, Levelup, Rankup, ItemMakeWindow, ItemListWindow | tabs Upgrade, Combine, Make, Improve; the result shows in the same place |
| Mining | MiningWindow, AutoMiningMachineWindow, RemainOreInformWindow, OreProcWindow | tabs Mine, Machine, Refine |
| Unit (MAU) | UnitStoreWindow, UnitTuningWindow | tabs Buy, Tune; the MAU HUD stays on the screen |
| Guild | GuildNpcWindow, GuildRankingWindow, GuildMasterElection | tabs in the guild window |
| Race and rank | RankingWindow, CommitteeElection, Patriarch Reg/Vote/Result/Broadcast, CasteRewardWindow, VoteWindow | tabs Ranking, Election, Council, Rewards |
| War | BattleTime, BattleScene, BattleWin, KillingCounter, PvpView, PvpReset, LCB Commander/Ranking, ZoneMasterView, ScrambleGauge | one war HUD block (time, score, own kills), one window with tabs Score, Commanders, History |
| Quests and NPC talk | NpcQuestJournal, QuestReward, NpcSelect, Briefing, SmallBriefing, MissionState | one NPC window (talk, choose, reward); tracking stays on the HUD |
| Notices and events | NoticeWindow, EventWindow, PopWindow, CashAdverPop, CashEventPop, WebBoardList, PCBang, PCRoomItem, DailyToolIndex, ItemToolIndex, GameGrade/Rate/RateSimple | one News window with tabs; age and rating notices once at start |
| Player card | SelectedPlayerInfoWin, SelectedCharMenu | right-click menu plus one info card |
| Trade | TradeWindow | stays its own window |
| Dialogs only | Messagebox, MessageWin, TimeBarWindow, RecallWindow, AutoTakeItemWindow | shared dialog, progress bar, settings row |
| Stay alone | HelpWindow, ClassChange, ClassInitialize, AttackPart, DungeonGate, Link, NuclearBomb | small windows |

About 92 native windows become about 24 windows. Auction, NPC buffer, emotes and item collection from our classic
client (`SynaptixGuard/src/client/ui/`) join them: Auction is its own window, NPC buffer is a tab of Shop,
emotes are a button of the chat, item collection replaces today's invented collection window.
