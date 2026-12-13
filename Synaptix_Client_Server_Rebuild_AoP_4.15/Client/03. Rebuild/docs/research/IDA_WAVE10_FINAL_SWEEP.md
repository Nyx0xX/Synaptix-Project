# IDA_WAVE10_FINAL_SWEEP.md — 10-Way Parallel Final Sweep Results (All 1,500 TODOs)

- **Validated New `VERIFIED` Claims:** 303
- **Validated New `SKIPPED` Claims:** 297
- **Validated New `NON_GAMEPLAY_RANGES`:** 23
- **Total Newly Accounted (Direct):** 600
- **Validator Drops (Zero-FP Gate):** {'not_todo': 0, 'dup': 27, 'bad_sym': 0, 'bad_domain': 31, 'fp_skip': 12}
- **Unported Gameplay Gaps Identified:** 586

## Concrete Unported Gameplay Gaps for Wave 10

| Address | Native Class | `.c` Line | Lines | Module | Summary |
|---|---|---:|---:|---|---|
| `0x0054B510` | `CKeyMapMgr` | `316464` | 360 | `ui` | LARGE_GT120: Default keymap table & KeyMap INI loader/validator across 7 UI categories |
| `0x005044F0` | `Board::UnmannedMiner::OreInventory` | `278342` | 187 | `ui` | Main UnmannedMiner OreInventory UI message handler (0x8311..0x831F ore selection, paging, install/uninstall, battery, and 1282/1283 ore-stack split). |
| `0x0065B630` | `GUI::CashShop::CGUICashShopBasketWindow` | `448027` | 142 | `ui` | LARGE_GT120 Cash Shop Basket/Cart Window (multi-item cart slots, buy/gift/remove, total price; plus 0x0065C070..0x0065C770) |
| `0x0054FA60` | `CGP_MainGame` | `319037` | 133 | `app` | LARGE_GT120: Main in-game Win32 WndProc input/message router (0x1200, 0x1340, 0x1341, 0x617, 0x206, 0x504) |
| `0x005C37E0` | `` | `374242` | 133 | `data` | LARGE_GT120: GetRaceClassName / GetAvatarClassName localized race & class-tier string resolver |
| `0x0065D0F0` | `GUI::CashShop::CGUICashLimitedEditionWindow` | `448676` | 133 | `ui` | LARGE_GT120 Cash Shop Limited Edition Window (limited-quantity sale item display, timer/stock, buy; plus 0x0065DA40) |
| `0x00475510` | `` | `195412` | 128 | `ui` | Ammo/consumable activation from belt/bag (boards 0xC/0xD): validates combat/lock/level gates, consumes item, and posts chat feedback |
| `0x005714C0` | `CNetworkMgr` | `338129` | 127 | `net` | LARGE_GT120: Guild/economy/item server error code to localized string (0x71B..) dispatcher |
| `0x00460FA0` | `` | `183914` | 126 | `world` | NPC click interaction gatekeeper: validates race/UI locks, filters up to 10 NPC menu options (shop/guild/quest/storage), and opens NPC dialog |
| `0x00598CC0` | `CNetworkMgr` | `361514` | 126 | `net` | LARGE_GT120: Server error code to localized string (0x938..) dispatcher |
| `0x0063CC60` | `CGUILinkWindow` | `434902` | 126 | `ui` | LARGE_GT120 5-tab x 10-slot Link Hotbar Window layout & resolution scaling (with helpers 0x0063C980, 0x0063D830..0x0063EB20) |
| `0x006362A0` | `CGUICharInfoBoard` | `432176` | 125 | `ui` | LARGE_GT120 Character Info Board constructor/layout (stats, race/class/guild, PvP/CPT, elemental resistances) not yet ported in x64 src/ui/ |
| `0x00426990` | `CQBI_Processor<struct QBI_CURSOR_DATA>` | `151630` | 124 | `ui` | Processes QBI tutorial cursor/pointer guidance, SetCursorPos/overlay positioning, and 3D NPC projection (types 0x1B..0x21). |
| `0x00470E30` | `` | `192758` | 124 | `world` | Set-item effect tracker: scans set-item table against equipped gear, updates up to 6 active set counts, and pushes bonus status to UI |
| `0x0072DFB0` | `GUI::GuildFindDialogBox` | `537227` | 124 | `ui` | Guild search/find dialog box UI initialization and search controls; not yet present in UiSocialWindows.cpp. |
| `0x004260C0` | `CQBI_Processor<struct QBI_UI_DATA>` | `151295` | 122 | `ui` | Processes QBI tutorial UI window open/close/highlight/focus steps (type 19/21) across UI window IDs. |
| `0x00705380` | `CGUIQuestWindow` | `519170` | 121 | `ui` | Quest reward tooltip builder: formats reward currency, EXP %, CPT, PvP points, contribution, and up to 6 reward item slots from QuestTable. |
| `0x00764790` | `CUnitProc` | `562428` | 119 | `world` | MAU model-156 thruster audio (101508), footstep dust VFX (0x2F2109CF) + screen quake, and siege/attack VFX (0x201F09C2/0x202F09C2). |
| `0x004097A0` | `CAvatar` | `136038` | 118 | `world` | Computes shortest 360-degree yaw delta toward target position and smoothly turns CAvatar via sub_75F8C0. |
| `0x0054C1C0` | `CGP_MainGame` | `316956` | 118 | `app` | Main in-game per-frame keyboard/input update loop |
| `0x0050CE30` | `CGUIItemWindow` | `283201` | 117 | `ui` | Item stack split and tier-value calculation action (reads 14-tier table at +732, validates sub_4B70A0 < 0 or emits msg 0xD5E, splits stack if needed, sends sub_5784E0 via net channel 13) |
| `0x0047B5C0` | `CItemBoard (+1)` | `199077` | 116 | `ui` | CItemBoard (+1) inventory/board slot/trade/shop/trunk operation (0x0047B5C0) |
| `0x0041E540` | `CAvatar` | `148010` | 114 | `world` | Checks item/equipment monster/special requirements (sub_5D78F0), updates range/scale, emits msgs 0x563/0xA7. |
| `0x0047B010` | `` | `198939` | 114 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x0047B010) |
| `0x0041F6E0` | `CBoardObject` | `148668` | 110 | `ui` | Populates 175-dword player character inspection/tooltip info struct from CBoardObject/CPlayer data. |
| `0x004A56A0` | `Board::CashShopBoard::CCashShopBoard` | `223005` | 109 | `ui` | Validate and register CashItem entry ("-- Not CashItem -- %s %d") |
| `0x00411710` | `CAvatar` | `140884` | 104 | `world` | Validates attack/skill/animus/unit initiation state (flags 0x200000/0x8000, weapon slot 6) and updates target. |
| `0x004A9940` | `Board::CashShopBoard::CCashShopBoard` | `225148` | 104 | `ui` | CashShopBoard catalog/cart/discount/gift/UI logic (0x004A9940) |
| `0x0046B010` | `` | `189532` | 103 | `world` | Board/macro item container factory, lookup, and erase (0x0046B010) |
| `0x004230E0` | `CBoardObject` | `150113` | 100 | `ui` | Populates shop/NPC preview armor tooltip info struct from store table. |
| `0x0046BF80` | `` | `190052` | 99 | `world` | Board/macro item container factory, lookup, and erase (0x0046BF80) |
| `0x004B9740` | `CItemUpgradeBoard` | `234318` | 99 | `ui` | Item upgrade/socket board validation, slot (37..42) and recipe logic (0x004B9740) |
| `0x00547B90` | `CGP_MainGame` | `314586` | 99 | `world` | In-world actor/object interaction and Ctrl-click attack/follow dispatch |
| `0x0047BF90` | `` | `199378` | 98 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x0047BF90) |
| `0x00482730` | `CItemBoardHelper` | `202748` | 98 | `ui` | Validate item kind 0x10 and item-lock state before staging |
| `0x004838B0` | `CPostBoard` | `203411` | 98 | `ui` | Initialize mail/post board state, tabs, and localized labels |
| `0x004B2F80` | `CTradeBoard` | `230644` | 97 | `ui` | Validate item lock (0x79D) and eligibility before staging to P2P trade |
| `0x00448B50` | `CSF_Manager` | `170792` | 96 | `world` | Per-frame buff/debuff timer tick-down via timeGetTime(), triggering expiry and low-time blink UI. |
| `0x0040F180` | `CAvatar` | `139464` | 95 | `world` | 1000ms periodic CAvatar combat/auto-attack tick: validates target, turns to face, and dispatches action. |
| `0x0054C6E0` | `CGP_Tutorial` | `317094` | 95 | `app` | Tutorial per-frame keyboard/input update loop |
| `0x0049B3E0` | `CJournalBoard` | `216999` | 93 | `ui` | Select quest by ID across 3 journal tabs and refresh details |
| `0x004BE440` | `CVendingMachineBoard` | `236778` | 93 | `ui` | UTS/Auction House (4x100 category & 10-slot cart) browse/search/cart logic (0x004BE440) |
| `0x0054A260` | `CGP_Tutorial` | `315889` | 93 | `app` | Tutorial camera cutscene playback and entity step |
| `0x00413880` | `CAvatar` | `142133` | 91 | `world` | Checks SF/skill target distance against weapon/skill range and emits range error message. |
| `0x004388D0` | `CChatSystem` | `162130` | 91 | `ui` | Loads ChatCommand.ini (ACTION_TYPE, MAX_ACTION_TYPE, MAX_COMMAND, MAX_COMMAND_PART) for localized slash commands. |
| `0x00447260` | `CSF_Manager` | `170195` | 91 | `world` | Constructs and initializes active buff/debuff/continuance slot manager (2x 92-byte slots). |
| `0x0041D210` | `CAvatar` | `147346` | 90 | `world` | Dispatches item stat/requirement checks across 38 item table types (0..0x25). |
| `0x00422C90` | `CBoardObject` | `150023` | 90 | `ui` | Populates shop/NPC preview weapon tooltip info struct from store table. |
| `0x00412ED0` | `CAvatar` | `141753` | 89 | `world` | Validates SF buff/debuff target race, alliance, and friendly/hostile eligibility. |
| `0x008FA720` | `CPlanetWar` | `779822` | 89 | `world` | PlanetWar zone lightmap, vertex preset, and ext script loader (Lgt.R3T, .rvp, EXT.spt). |
| `0x004796A0` | `CItemBoard (+10)` | `197937` | 88 | `ui` | CItemBoard (+10) inventory/board slot/trade/shop/trunk operation (0x004796A0) |
| `0x00548380` | `CGP_MainGame` | `314850` | 88 | `ui` | In-world UI board/HUD cursor hit-test and interaction |
| `0x00476ED0` | `` | `196492` | 85 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x00476ED0) |
| `0x00468C80` | `` | `188275` | 84 | `world` | Item/skill/unit-item attribute and slot helper (0x00468C80) |
| `0x005478F0` | `CGP_MainGame` | `314502` | 84 | `world` | In-world target selection and NPC/avatar/item-box click handler |
| `0x00402D30` | `CAvatar` | `132669` | 82 | `ui` | Allocates and binds avatar-owned UI window/board sub-objects (this+... -> sub_64F050..sub_64FED0). |
| `0x0041FB80` | `CBoardObject` | `148796` | 81 | `ui` | Populates skill/force detail tooltip struct (cooldown, FP/SP, mastery, description). |
| `0x0054EF40` | `CGP_MainGame` | `318639` | 81 | `ui` | GM/debug camera and HUD visibility toggle handler |
| `0x004BFB80` | `CVendingMachineBoard` | `237525` | 80 | `ui` | Searches dword_27BB9D4 entity list for matching personal vending shop/item entries. |
| `0x0040F8D0` | `CAvatar` | `139688` | 79 | `world` | Handles target interaction within 15.0 range (NPC/item/player) and dispatches sub_4101C0/sub_410440. |
| `0x00455540` | `` | `177667` | 79 | `world` | Player/Unit proc mesh/effect ID packer and slot resolver (0x00455540) |
| `0x0048EDB0` | `CBeltSkillBoard` | `209934` | 79 | `ui` | Populate initial class/race skills into board tab 3 on login |
| `0x00548770` | `CGP_MainGame` | `315007` | 79 | `world` | Hotbar/skill/force slot execution against selected target |
| `0x004BF910` | `CVendingMachineBoard` | `237441` | 78 | `ui` | Scans dword_27BB9D4 entity list for nearby players/vending shops (up to 5 or filtered) and copies names for personal vending browser. |
| `0x0046FFB0` | `CEquipObject` | `192297` | 77 | `world` | CEquipObject equipped visual object update (0x0046FFB0) |
| `0x0040B370` | `CAvatar` | `137112` | 76 | `world` | Resolves avatar action/hotbar slot mapping against equipped/active state table (+1820). |
| `0x004131B0` | `CAvatar` | `141866` | 76 | `world` | Checks cast/attack restrictions (stun/unit/siege/stealth) and emits localized failure messages. |
| `0x00414550` | `CAvatar` | `142597` | 76 | `world` | Computes weapon/action attack delay in ms by weapon type and attack-speed modifiers. |
| `0x004379F0` | `CChatSystem` | `161697` | 76 | `ui` | Parses multi-target comma-delimited whisper syntax ('target1,target2) and dispatches whisper packets. |
| `0x00448040` | `CSF_Manager` | `170524` | 75 | `world` | Inserts or refreshes timed SF buff/debuff slot in 2-category buff table. |
| `0x004B9B90` | `CItemUpgradeBoard` | `234465` | 75 | `ui` | Item upgrade/socket board validation, slot (37..42) and recipe logic (0x004B9B90) |
| `0x0047A490` | `CItemBoard (+12)` | `198481` | 74 | `ui` | CItemBoard (+12) inventory/board slot/trade/shop/trunk operation (0x0047A490) |
| `0x00581F20` | `CCombat` | `347880` | 73 | `world` | Combat 'Damaged' hit/damage feedback & floating/UI state |
| `0x004BE760` | `CVendingMachineBoard` | `236878` | 72 | `ui` | UTS/Auction House (4x100 category & 10-slot cart) browse/search/cart logic (0x004BE760) |
| `0x005CCD20` | `CGUIHelp` | `379274` | 72 | `ui` | Help banner multi-line text wrapper and draw layout |
| `0x006DD1C0` | `CGUIPCRoomItemWindow` | `501823` | 72 | `ui` | PC Room (NetCafe) reward claim status message formatting and item text binding (CGUIPCRoomItemWindow not yet implemented in src/ui/). |
| `0x004126E0` | `CAvatar` | `141455` | 71 | `world` | Executes validated skill/force/item action on target actor and triggers cast/effect. |
| `0x004141D0` | `CAvatar` | `142496` | 71 | `world` | Evaluates attack/action cooldown elapsed time via timeGetTime() against weapon delay. |
| `0x0044F810` | `` | `174531` | 71 | `world` | Entity action/race-guard/effect state update (0x0044F810) |
| `0x00472090` | `` | `193496` | 71 | `world` | Equipment/set-item slot validation helper (0x00472090) |
| `0x00477AA0` | `` | `196894` | 71 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x00477AA0) |
| `0x00477D00` | `` | `196965` | 71 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x00477D00) |
| `0x00762CE0` | `CLevel` | `561510` | 71 | `world` | Portal/action 500ms debounce and quest-lock gate (sub_4F8FA0) before triggering transition. |
| `0x00415320` | `CAvatar` | `143016` | 70 | `world` | Validates item/shop class requirement against avatar base and promoted classes. |
| `0x00482130` | `CItemBoardHelper` | `202538` | 70 | `ui` | Find eligible bag item excluding blocked recipes and stage slot |
| `0x0049C520` | `CJournalBoard` | `217584` | 70 | `ui` | Populate journal quest list entries for selected tab |
| `0x00764C90` | `CEffectManager` | `562589` | 70 | `render` | Maps character/monster/unit mesh dummy bone names ('effect1'..'effect5', 'damage2', 'fire1'..'fire5') to attachment slot indices 0..12. |
| `0x00412A70` | `CAvatar` | `141588` | 69 | `world` | Dispatches skill/force cast by SF target mode (self/target/ground/AOE) via sub_412CD0..sub_412ED0. |
| `0x00460DB0` | `` | `183831` | 69 | `world` | Entity interaction/animation/race state helper (0x00460DB0) |
| `0x00490DA0` | `COreProcBoard` | `210987` | 69 | `ui` | Populate up to 10 ore-processing output items across 5 result pages |
| `0x005DA480` | `` | `386075` | 69 | `world` | World/radar entity-by-position and race target finder |
| `0x004AFEC0` | `Board::CashShopBoard::CCashShopBoard` | `228679` | 68 | `ui` | CashShop catalog sort comparator functor (by price/discount/category) |
| `0x0054E0F0` | `CGP_MainGame` | `318028` | 68 | `world` | WASD / arrow movement & strafe key handler |
| `0x0057E8F0` | `CNetworkMgr` | `345805` | 68 | `world` | Actor facing & cast animation trigger |
| `0x00456FE0` | `` | `178575` | 67 | `world` | Player/Unit proc mesh/effect ID packer and slot resolver (0x00456FE0) |
| `0x0046F690` | `` | `191973` | 67 | `world` | Ground/equipped item object helper (0x0046F690) |
| `0x00481F40` | `CItemBoardHelper` | `202461` | 67 | `ui` | Validate level >= 40, currency balance, and submit board action packet |
| `0x0049D7D0` | `CNpcQuestBoard` | `218254` | 67 | `ui` | Populate NPC offered quests and prerequisite states in CNpcQuestBoard |
| `0x004A6CF0` | `Board::CashShopBoard::CCashShopBoard` | `223707` | 67 | `ui` | CashShopBoard catalog/cart/discount/gift/UI logic (0x004A6CF0) |
| `0x0041D040` | `CAvatar` | `147262` | 66 | `world` | Validates equipment slot availability and item equip preconditions in inventory/equip UI. |
| `0x00479200` | `CItemBoard (+11)` | `197754` | 66 | `ui` | CItemBoard (+11) inventory/board slot/trade/shop/trunk operation (0x00479200) |
| `0x0047BBB0` | `` | `199251` | 66 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x0047BBB0) |
| `0x0044BAB0` | `` | `172464` | 65 | `world` | Character/entity target, effect-list iterator, and cooldown timer check (0x0044BAB0) |
| `0x00456490` | `` | `178211` | 65 | `world` | Player/Unit proc mesh/effect ID packer and slot resolver (0x00456490) |
| `0x00479F60` | `CItemBoard (+6)` | `198274` | 65 | `ui` | CItemBoard (+6) inventory/board slot/trade/shop/trunk operation (0x00479F60) |
| `0x00440550` | `CCharacter` | `166513` | 64 | `world` | Updates character/NPC movement interpolation and animation frame step. |
| `0x00443D10` | `CSF_Manager` | `168369` | 64 | `world` | Validates skill/force/item buff applicability against target actor and item/SF type (9/10). |
| `0x00497D60` | `CQuestBoardHelper` | `215156` | 64 | `ui` | Build array of quest/event entries for selected category tab |
| `0x005481E0` | `CGP_MainGame` | `314786` | 64 | `world` | In-world right-click target clear and combat stance toggle |
| `0x004052C0` | `CBoardObject` | `133578` | 63 | `world` | Copies CBoardObject/CItem base fields and state flags during item/object assignment. |
| `0x004123D0` | `CAvatar` | `141349` | 63 | `world` | Validates skill/force cast prerequisites (target alive, weapon/shield/class gates, localized error msg). |
| `0x004771C0` | `` | `196609` | 63 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x004771C0) |
| `0x00555D10` | `CNetworkMgr` | `322274` | 63 | `net` | Category 7 ground item/loot packet sender |
| `0x0058AD70` | `CNetworkMgr` | `353377` | 63 | `net` | Guild/party/animus packet sender (msg 44, 3B) |
| `0x00409A50` | `CAvatar` | `136168` | 62 | `world` | Steers and moves CAvatar toward target coordinates with yaw/distance interpolation and pathing hooks. |
| `0x0046B7B0` | `CMacroItem` | `189818` | 62 | `ui` | CMacroItem constructor/initializer for macro slot entries |
| `0x004BA2A0` | `CItemUpgradeBoard` | `234692` | 62 | `ui` | Item upgrade/socket board validation, slot (37..42) and recipe logic (0x004BA2A0) |
| `0x00513DE0` | `CCharacterMgr` | `287113` | 62 | `world` | Actor-to-actor collision/overlap gate checking actor flags (4096, 0x200000), same-race/type, and bounding radius distance |
| `0x0054EA10` | `CGP_MainGame` | `318402` | 62 | `ui` | Inventory/equip/board toggle key handler |
| `0x004422E0` | `CCharacter` | `167565` | 61 | `assets` | Allocates and copies character part/bone transform matrices (up to 30 parts) from model data. |
| `0x0047BDC0` | `` | `199317` | 61 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x0047BDC0) |
| `0x006DCDF0` | `CGUIPCRoomItemWindow` | `501752` | 61 | `ui` | PC Room (NetCafe) reward item slot layout and selection state (CGUIPCRoomItemWindow not yet implemented in src/ui/). |
| `0x0040F580` | `CAvatar` | `139583` | 60 | `world` | Validates target interaction/attack eligibility (state flags 1879048196) and distance check. |
| `0x0041C5A0` | `CAvatar` | `146857` | 60 | `ui` | Dispatches localized equip-failure chat/toast messages by failure reason code. |
| `0x0049C730` | `CJournalBoard` | `217660` | 60 | `ui` | Populate race quest summary entries in journal |
| `0x0054D270` | `CKeyMapMgr` | `317507` | 60 | `ui` | Keyboard action queue processor dispatching target/UI actions |
| `0x0058F5A0` | `CNetworkMgr` | `356003` | 60 | `net` | UI/guild/party state packet sender (msg 19) |
| `0x008FC4F0` | `CPlanetWar` | `781352` | 60 | `world` | PlanetWar zone .bsp, .ebp, and .mst asset loader (%splanetwar\\%s\\%s\\%s\\%s.bsp). |
| `0x0041F150` | `CBoardObject` | `148501` | 59 | `ui` | Builds base tooltip header/title/subtitle struct (' : ') for board objects. |
| `0x004637E0` | `` | `185290` | 59 | `world` | Item/skill/unit-item attribute and slot helper (0x004637E0) |
| `0x00469100` | `` | `188435` | 59 | `world` | Item/skill/unit-item attribute and slot helper (0x00469100) |
| `0x0046A460` | `` | `189159` | 59 | `world` | Item/skill/unit-item attribute and slot helper (0x0046A460) |
| `0x004A6110` | `Board::CashShopBoard::CCashShopBoard` | `223354` | 59 | `ui` | CashShopBoard catalog/cart/discount/gift/UI logic (0x004A6110) |
| `0x004B7410` | `CShopTradeBoard` | `232941` | 59 | `ui` | Compute NPC shop transaction cost/balance delta by currency type |
| `0x004C5730` | `CBuddyBoard` | `240688` | 59 | `world` | Adds a player to the local CBuddyBoard block-list (BlockData) with validation and UI refresh. |
| `0x005477A0` | `CGP_MainGame` | `314437` | 59 | `ui` | In-world mouse/cursor target hover & click-action dispatch |
| `0x0044B160` | `CSF_EffectList` | `172076` | 58 | `render` | Renders/updates all active SF visual effect nodes on actor in category a3. |
| `0x0044B8D0` | `` | `172388` | 58 | `world` | Character/entity target, effect-list iterator, and cooldown timer check (0x0044B8D0) |
| `0x0044FAC0` | `` | `174656` | 58 | `world` | Entity action/race-guard/effect state update (0x0044FAC0) |
| `0x004799E0` | `` | `198045` | 58 | `ui` | CItemBoard inventory/board slot/trade/shop/trunk operation (0x004799E0) |
| `0x004A53B0` | `Board::CashShopBoard::CCashShopBoard` | `222909` | 58 | `ui` | CashShopBoard catalog/cart/discount/gift/UI logic (0x004A53B0) |
| `0x004BBAF0` | `CTrunkOrExchangeBoard` | `235464` | 58 | `ui` | 10-slot trunk/exchange/box board item validation and slot lookup (0x004BBAF0) |
| `0x005E1290` | `` | `389019` | 58 | `ui` | Quest/NPC minimap marker placement calling sub_6CECC0 on minimap (plus filter helper 0x005E1440) |
| `0x0045D4A0` | `CEventChar (+4)` | `181936` | 57 | `world` | CEventChar state/timer/audio update (0x0045D4A0) |
| `0x00479550` | `CItemBoard (+7)` | `197880` | 57 | `ui` | CItemBoard (+7) inventory/board slot/trade/shop/trunk operation (0x00479550) |
| `0x0049AEE0` | `CJournalBoard` | `216828` | 57 | `ui` | Populate quest reward items and dalant/gold/exp in journal UI |
| `0x004A8C00` | `Board::CashShopBoard::CCashShopBoard` | `224682` | 57 | `ui` | CashShopBoard catalog/cart/discount/gift/UI logic (0x004A8C00) |
| `0x004B7100` | `CShopTradeBoard` | `232842` | 57 | `ui` | Resolve NPC shop item currency type (dalant/gold/special) |
| `0x00549880` | `CGP_Tutorial` | `315578` | 57 | `app` | Tutorial state entry, HUD board init, and camera setup |
| `0x0075B350` | `CGUITransportWindow` | `558037` | 57 | `ui` | Populates transport/portal destination list with schedule timer (60000 * min) and fare from dword_27BCE18. |
| `0x00489CB0` | `CForceSkillBoard` | `207088` | 56 | `ui` | Validate target avatar race/state/distance before initiating interaction |
| `0x00503F10` | `Board::UnmannedMiner::OreInventory` | `278159` | 56 | `ui` | Switches UnmannedMiner OreInventory UI tab/page and updates displayed ore slots. |
| `0x0046F1D0` | `` | `191842` | 55 | `world` | Ground/equipped item object helper (0x0046F1D0) |
| `0x004B8EE0` | `CItemUpgradeBoard` | `233962` | 55 | `ui` | Item upgrade/socket board validation, slot (37..42) and recipe logic (0x004B8EE0) |
| `0x0075F490` | `CResObject` | `559905` | 55 | `world` | Camera-to-object ray occlusion & <=50.0 distance visibility test (every 150ms) toggling render flag 4096. |
| `0x00774DA0` | `CEnvironmentSchedule` | `569305` | 55 | `render` | Time-of-day environment/sky schedule weather-filtered keyframe lookup and parameter interpolation. |
| `0x00481320` | `CItemMakeBoard` | `202043` | 54 | `ui` | Scan inventory for up to 5 recipe materials and auto-fill craft slots |
| `0x00514030` | `CCharacterMgr` | `287175` | 54 | `world` | Actor-to-actor collision push-apart/slide resolution between local player and nearby actors |
| `0x004101C0` | `CAvatar` | `140067` | 53 | `ui` | Dispatches NPC/service window open (store/warehouse/exchange) when avatar state permits. |
| `0x0049BAB0` | `CJournalBoard` | `217189` | 53 | `ui` | Format quest objective/reward text (including quest 100 special) |
