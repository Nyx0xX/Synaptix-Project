# IDA_WAVE9_LARGE_SWEEP.md — 10-Way Parallel Large & Top-Class Sweep Results

- **Validated New `VERIFIED` Claims:** 69
- **Validated New `SKIPPED` Claims:** 132
- **Validated New `NON_GAMEPLAY_RANGES`:** 11
- **Total Newly Accounted (Direct):** 201
- **Validator Drops (Zero-FP Gate):** {'not_todo': 0, 'dup': 6, 'bad_sym': 0, 'bad_domain': 7, 'fp_skip': 6}
- **Unported Gameplay Gaps Identified:** 601

## Concrete Unported Gameplay Gaps for Wave 9

| Address | Native Class | `.c` Line | Lines | Module | Summary |
|---|---|---:|---:|---|---|
| `0x00530F60` | `CGP_LogIn` | `303197` | 728 | `app` | Main CGP_LogIn network/data-load/character-list/enter-world state machine (Client Ver Auth Faile, ClientData Loding Start/End, 3-slot avatar sync). |
| `0x0077A9E0` | `` | `571104` | 575 | `render` | Large magic/effect dispatch and attachment handler for actor action/skill states |
| `0x005391F0` | `CGP_MainGame` | `306987` | 469 | `ui` | Initializes and lays out all in-game HUD boards and windows via CGUIScreen (dword_28A0128) |
| `0x004F7160` | `CBoardManager` | `271103` | 453 | `ui` | Constructs CBoardManager and allocates all in-game UI boards (inventory, equip, skill, force, link, trunk, trade, shop, quest, macro, etc.). |
| `0x004613A0` | `CNpc` | `184050` | 445 | `ui` | CNpc service button dispatcher handling 150+ NPC menu action codes (shops, ore processing, bank/trunk, guild, class change, unit garage, UTS, dungeon, patriarch). |
| `0x0077C060` | `` | `571679` | 438 | `render` | Large skill/force effect dispatch and attachment handler |
| `0x008CAA40` | `R3Engine` | `745708` | 423 | `app` | R3Engine in-engine camera-ani screen-capture & BSP debug console command processor (sub_008CAA40). |
| `0x00407A90` | `CAvatar` | `134964` | 372 | `world` | Large CAvatar interaction and UI window distance-gating loop that auto-closes NPC/shop/trade windows when target distance >= 30.0. |
| `0x00545D60` | `CGP_MainGame` | `313605` | 362 | `world` | Main in-world mouse/keyboard targeting, click-to-move, auto-attack, and actor interaction controller |
| `0x0054B510` | `CGP_MainGame` | `316464` | 360 | `ui` | Main in-game keyboard shortcut, UI window toggle, and action key dispatcher |
| `0x005A4A30` | `CMacroSystem` | `368240` | 357 | `ui` | Chat/macro/hotkey command parser (B0, F1, F2, S1..S3, '[%s] %s') |
| `0x008AA720` | `CBezierCurve3` | `724775` | 354 | `world` | CBezierCurve3 cubic Bezier spline builder and arc-length table generator |
| `0x00427D90` | `CQBI_Manager` | `152374` | 326 | `data` | Parses binary tutorial/QBI script file stream (fread) and constructs QBI_*_DATA processor nodes. |
| `0x00780EE0` | `` | `573978` | 326 | `render` | Large force/skill/item effect spawner and state dispatcher |
| `0x0078D160` | `` | `578830` | 325 | `assets` | UTF-16/ASCII script token lexer (BOM check, // comments, quoted strings, numbers, identifiers) |
| `0x008972F0` | `` | `711017` | 325 | `net` | Legacy CNetwork initialization, socket pool setup, and Send/Recv/System/Hack log file rotation |
| `0x0089E2E0` | `` | `715602` | 325 | `render` | 3D billboard/quad/shadow vertex buffer builder |
| `0x008A9CA0` | `` | `724212` | 324 | `world` | 3D curve/arc-length parameterization and tangent evaluation |
| `0x008A3EA0` | `` | `719563` | 293 | `world` | BSP/octree multi-face collision clipping and sliding step |
| `0x00782070` | `` | `574481` | 288 | `render` | Large magic/effect instance constructor and actor binding |
| `0x008C6270` | `CSwordTrace` | `742783` | 285 | `render` | Sword-trace / ribbon trail dynamic time-step & vertex emission (sub_8C6270). |
| `0x00786EC0` | `` | `576438` | 266 | `render` | Per-frame update loop over all active dynamic effect emitters |
| `0x008A90B0` | `` | `723575` | 253 | `render` | 3D spline/quaternion or matrix keyframe interpolation math |
| `0x00474630` | `CItemBoard` | `194875` | 245 | `ui` | CItemBoard interactive drag-and-drop / right-click routing across inventory, trade, shop, and equip boards |
| `0x00774080` | `` | `568939` | 243 | `render` | Magic/effect projectile and beam target-tracking step |
| `0x008DF2E0` | `R3Engine` | `761542` | 239 | `render` | MakeEdgeNormal: shadow-volume / mesh edge-normal precomputation (sub_8DF2E0). |
| `0x007532B0` | `` | `554266` | 236 | `render` | LARGE_GT120: Actor equipped-part multi-layer talic/effect shader and material animator over 5803-byte part slots |
| `0x005382B0` | `CGUIInGameInit / CBoardManager` | `306708` | 235 | `ui` | Initializes in-game HUD boards, target windows, and avatar status bindings on world entry. |
| `0x00462320` | `CNpc` | `184662` | 230 | `data` | Multi-group (3x5) prerequisite rule evaluator checking player level, race/sex, PvP/guild/grade, and comparison opcodes against table dword_27BDBE0. |
| `0x00785370` | `` | `575776` | 227 | `render` | Dynamic effect/ribbon/trail emitter update and keyframe evaluation |
| `0x004728F0` | `CItemBoard` | `193818` | 219 | `ui` | CItemBoard item-use/box-open/coupon dispatch checking event/box table 0x2D and localized prompts |
| `0x008A2DC0` | `` | `718800` | 217 | `world` | BSP/mesh inverse-transform ray collision test |
| `0x008AA3C0` | `` | `724536` | 210 | `world` | Numerical arc-length / Gaussian quadrature curve integration helper |
| `0x0076B0E0` | `` | `564902` | 207 | `render` | Per-frame step/update of active magic/effect instances |
| `0x00438CE0` | `CChatSystem` | `162233` | 206 | `world` | Parses GM/cheat chat prefixes (%, !, #) and GM commands (town, move, remove, removesfdelay, networkmonitor, moncall). |
| `0x005665C0` | `CNetworkMgr` | `331541` | 205 | `net` | Inventory/equipment item use, equip, and state update packet handler |
| `0x008A2160` | `` | `718396` | 204 | `world` | BSP/triangle sphere-sweep collision math |
| `0x00544980` | `CGP_MainGame` | `313201` | 188 | `ui` | Debug HUD overlay: Network Delay (ms) and Send/Recv packet size telemetry |
| `0x005044F0` | `CGUIShopOrCraftWindow` | `278342` | 187 | `ui` | Handles UI window messages >= 0x8312 for shop/craft/board interactions. |
| `0x0052D230` | `CAvatarDebugDump` | `301507` | 187 | `world` | Formats debug character bone and equipped part IDs/DT indices (Name, Bone ID, Helmet/Upper/Lower/Gloves/Shoes/Face). |
| `0x007893A0` | `` | `577376` | 186 | `render` | Character/actor per-frame VFX and footprint/trail update |
| `0x008A1E00` | `` | `718211` | 185 | `world` | BSP/triangle/AABB ray-intersection and sliding collision math |
| `0x00446280` | `CAppliedSF/StatMod` | `169703` | 183 | `world` | Accumulate or revert SF/buff stat modifiers (defense, elemental resists, attack, speed, etc.) on actor float stat array a1. |
| `0x004F87A0` | `CBoardManager` | `271595` | 181 | `ui` | Main CBoardManager message router handling UI commands 0x400..0x520 and 0x1200 across active boards. |
| `0x0052E2C0` | `CGP_LogIn` | `301886` | 178 | `app` | Initializes login/character-select camera, lighting, and lobby actor preview state. |
| `0x0077F0E0` | `` | `573096` | 175 | `render` | Actor combat/skill/force VFX state machine switch |
| `0x00474040` | `CItemBoard` | `194621` | 171 | `ui` | CItemBoard inventory/hotbar/trade board cross-sync and UI refresh |
| `0x0047AAE0` | `CItemBoard` | `198739` | 170 | `ui` | CItemBoard drag-and-drop move/swap/split handler across inventory and equip/skill boards |
| `0x00747400` | `` | `547594` | 170 | `ui` | LARGE_GT120: Packed item/skill ID (a2 >> 28) to .spr icon sheet page and (col, row) cell resolver |
| `0x007836C0` | `` | `575115` | 167 | `ui` | Debug profiler and memory/VFX overlay (Dmalloc, R3Tex, magic stack/code, effect code, realtime frame) |
| `0x008CB510` | `R3Engine` | `746131` | 167 | `render` | R3Engine debug overlay & camera-ani HUD draw (sub_008CB510). |
| `0x008A2570` | `` | `718600` | 161 | `world` | BSP/triangle capsule/box collision math |
| `0x0054AA70` | `CGP_Tutorial` | `316149` | 160 | `app` | CGP_Tutorial scripted intro sequence state machine and camera/actor choreography |
| `0x005EF3B0` | `CGUIItemUpgradeWindow` | `396274` | 160 | `ui` | Item upgrade/combine bag scan and eligible material matching |
| `0x00424D20` | `CQBI_Manager` | `150575` | 157 | `ui` | Resolves screen center coordinates of specific UI window/slot targets (0, 3, 63, etc.) for QBI tutorial pointer. |
| `0x0046E730` | `CGroundItem` | `191509` | 157 | `render` | CGroundItem 3D world drop visual update, bobbing timer, and loot highlight/effect rendering |
| `0x00478720` | `CItemBoard` | `197310` | 157 | `ui` | CItemBoard inventory/equip/trunk slot synchronization and packet-backed state update |
| `0x004A70E0` | `CCashShopBoard` | `223819` | 157 | `ui` | Board::CashShopBoard::CCashShopBoard purchase cart/gift/currency validation and confirmation |
| `0x005EE8D0` | `CGUIItemUpgradeWindow` | `396068` | 157 | `ui` | Item upgrade/combine recipe and material slot validation logic |
| `0x004B6CB0` | `CShopTradeBoard` | `232668` | 156 | `ui` | CShopTradeBoard item tooltip/price/tax/currency display and buy/sell cart preview |
| `0x007731E0` | `` | `568469` | 156 | `render` | Updates global effect/magic environment and lighting tint state |
| `0x008F8A50` | `CPlanetLevel` | `778039` | 156 | `assets` | Parses PlanetWar .ASE (*GEOMOBJECT) mesh/geometry text files for streamed planet sectors. |
| `0x008A32E0` | `` | `719017` | 155 | `world` | BSP/octree line-of-sight collision test |
| `0x00511C80` | `CCharacterMgr` | `285984` | 153 | `world` | Factory/lookup creating CPlayer, CMonster, CNpc, CAnimus, CGuardTower, CItemBox, etc. by actor type (0..11) and serial. |
| `0x004BF040` | `CVendingMachineBoard` | `237187` | 151 | `ui` | CVendingMachineBoard vending item detail/tax/seller tooltip formatting |
| `0x00471250` | `CEventItemCombineBoard` | `192882` | 150 | `ui` | CEventItemCombineBoard multi-slot combine eligibility and output preview calculation |
| `0x0052DA60` | `CGP_LogIn / LobbyInput` | `301712` | 150 | `ui` | Handles lobby keyboard input (WM_KEYDOWN Enter=13, WM_CHAR) for login/character select. |
| `0x0040A300` | `CAvatar` | `136509` | 149 | `world` | Large CAvatar action/command dispatcher (cases 4864..4883+) handling combat mode, rest/sit, skill, and UI window triggers. |
| `0x004B75D0` | `CShopTradeBoard` | `233006` | 149 | `ui` | CShopTradeBoard multi-currency/PVP-point/special-store item tooltip formatting |
| `0x00568700` | `CNetworkMgr` | `332936` | 148 | `net` | Actor-targeted world effect spawn packet handler (looks up serial in dword_27BB998, spawns effect) |
| `0x008C5E50` | `CSwordTrace` | `742637` | 146 | `render` | Sword-trace / ribbon mesh normal & UV segment builder (sub_8C5E50). |
| `0x0047A0C0` | `CItemBoard` | `198339` | 142 | `ui` | CItemBoard stack merge / split / upgrade prompt and UI slot update |
| `0x00523B10` | `CTargetBoard / CGUITargetWindow` | `296273` | 142 | `ui` | Populates target nameplate, HP bar ratio, race/grade icon, and buff/debuff icons for selected actor. |
| `0x0065B630` | `GUI::CashShop::CGUICashShopBasketWindow` | `448027` | 142 | `ui` | Cash Shop shopping basket window initialization and slot setup |
| `0x006711F0` | `CGUITrunkForgetPasswd` | `457393` | 142 | `ui` | Warehouse (Trunk) password recovery/hint dialog validation and submit |
| `0x0076BAF0` | `` | `565119` | 142 | `render` | Per-frame step/update of active particle/emitter instances |
| `0x00895B00` | `` | `709770` | 142 | `net` | Legacy CNetwork socket send/recv tick with CriticalSection |
| `0x004602E0` | `CNpc` | `183500` | 141 | `world` | CNpc initialization from NPC table: sets name ('Unknown NPC'), scale, and populates NPC store/shop item lists with race/event item filtering. |
| `0x00475900` | `CItemBoard` | `195560` | 140 | `ui` | CItemBoard inventory-to-trunk/storage transfer validation and error prompts |
| `0x0044CB40` | `CChatBubble/CCharacter` | `173032` | 139 | `ui` | Render overhead chat bubble above actor with channel-specific colors (cases 1..0x22), vertical offset by actor state, and 6000ms (0x1770) expiration. |
| `0x0077A640` | `` | `570959` | 139 | `render` | Resolves magic/effect ID and attachment mode from actor state |
| `0x0042AB20` | `CGP_MainGame` | `154081` | 137 | `world` | Validates player state and sends MoveToPortal_Request for map portal transition (EnterMap/ExitMap). |
| `0x00894E20` | `` | `709236` | 137 | `net` | Legacy CNetwork socket/connection cleanup and disconnect |
| `0x004761A0` | `CItemBoard` | `195973` | 136 | `ui` | CItemBoard bag tab/slot initialization and UI window layout binding |
| `0x0042B1E0` | `CGP_MainGame` | `154332` | 135 | `world` | Handles Scene:ArrivedMap transition: clears active effects/entities, loads CLevel map, and initializes post-arrival state. |
| `0x00896FE0` | `` | `710815` | 135 | `net` | SpeedHack/security key handshake check (SH: %s (T:%d) O/X/XX) |
| `0x008FEEE0` | `CPathFinder` | `783326` | 135 | `world` | Navmesh/path graph segment-to-sector raycast (+9.0 Y offset, closest hit). |
| `0x00734280` | `CGUILCBRankingWindow` | `539623` | 134 | `ui` | LARGE_GT120: Level/Class/Race ranking window (LVLRanking Window) layout and initialization |
| `0x0054FA60` | `CGP_MainGame` | `319037` | 133 | `app` | CGP_MainGame Win32 message / mouse / wheel / IME / hotkey input router |
| `0x005C37E0` | `CMessageSystem` | `374242` | 133 | `net` | Server result/error code to localized string resolver |
| `0x0065D0F0` | `GUI::CashShop::CGUICashLimitedEditionWindow` | `448676` | 133 | `ui` | Cash Shop limited-edition item stock count and countdown display update |
| `0x008C89C0` | `CParticle` | `744277` | 132 | `render` | Particle/mesh vertex position buffer copy & transform helper (sub_8C89C0). |
| `0x005433B0` | `CGP_MainGame` | `312754` | 131 | `ui` | Debug HUD overlay: Avatar Position, Target Position (Client/Server), Animation ID/Frame, HP/DP |
| `0x008A8370` | `` | `723049` | 131 | `render` | 3D matrix multiplication and transform helper |
| `0x00907270` | `R3Engine` | `788825` | 131 | `assets` | Mesh/entity 6-float pair deduplication and index remapping. |
| `0x00896880` | `` | `710418` | 130 | `net` | Legacy CNetwork recv worker thread loop |
| `0x00475510` | `CItemBoard` | `195412` | 128 | `ui` | CItemBoard equip/unequip board state transition and warning message dispatch |
| `0x005714C0` | `CNetMsgProcessor` | `338129` | 127 | `net` | Server error message resolver (string IDs 0x71B..0x721+) |
| `0x00460FA0` | `CNpc` | `183914` | 126 | `ui` | CNpc interaction menu builder: checks player race eligibility (0x13C error on mismatch), evaluates up to 10 NPC service button codes, and opens NPC dialogue window. |
| `0x00598CC0` | `CNetMsgProcessor` | `361514` | 126 | `net` | Server error message resolver (string IDs 0x938..0x93D+) |
| `0x0063CC60` | `CGUILinkWindow` | `434902` | 126 | `ui` | CGUILinkWindow skill/force/item link bar layout and slot positioning |
| `0x0077ECE0` | `` | `572970` | 126 | `render` | Actor magic/effect state and flag initializer |
| `0x006362A0` | `CGUICharInfoBoard` | `432176` | 125 | `ui` | CGUICharInfoBoard constructor: initializes 23 character equipment/stat UI slots |
| `0x00426990` | `CQBI_Processor<struct QBI_CURSOR_DATA>` | `151630` | 124 | `ui` | Processes QBI tutorial cursor/pointer guidance and highlight overlay steps (types 0x1B, 0x1D, 0x1E, 0x1F). |
| `0x00470E30` | `CEventItemCombineBoard` | `192758` | 124 | `ui` | CEventItemCombineBoard ingredient slot matching against event combine recipe table |
| `0x00543BF0` | `CGP_MainGame` | `312885` | 124 | `ui` | Debug HUD overlay: Total Player count and current player order/index info |
| `0x0072DFB0` | `GUI::GuildFindDialogBox` | `537227` | 124 | `ui` | LARGE_GT120: Guild Find/Search dialog box layout and initialization |
| `0x00785F60` | `` | `576059` | 124 | `render` | Dynamic effect/ribbon emitter secondary keyframe and alpha evaluation |
| `0x004260C0` | `CQBI_Processor<struct QBI_UI_DATA>` | `151295` | 122 | `ui` | Processes QBI tutorial UI window open/highlight/focus step (type 19) across UI window IDs. |
| `0x0053A280` | `CGP_MainGame` | `307463` | 122 | `world` | Synchronizes local CAvatar (dword_27BB9A0) attributes, race, stats, and equipment from downloaded character data (dword_27BB994) |
| `0x00705380` | `` | `519170` | 121 | `ui` | LARGE_GT120: NPC quest detail, objective, and reward text formatter |
| `0x00764790` | `` | `562428` | 119 | `world` | MAU footstep contact audio (101508/101504/101505), dust VFX (0x2F2109CF), and camera shake |
| `0x004097A0` | `CAvatar` | `136038` | 118 | `world` | Computes shortest 360-degree yaw delta toward target position and smoothly turns CAvatar via sub_75F8C0. |
| `0x0054C1C0` | `CGP_MainGame` | `316956` | 118 | `ui` | Secondary hotkey and HUD panel toggle chain dispatcher |
| `0x00769FE0` | `` | `564498` | 118 | `render` | Spawns/instantiates magic/effect instance by effect ID with transform, target, and filter flags |
| `0x007867F0` | `` | `576294` | 118 | `render` | Dynamic effect emitter actor-bone binding and spawn |
| `0x0050CE30` | `CUnitBoard / CRepairBoard` | `283201` | 117 | `world` | Computes unit/item repair or board fee multipliers from race tax/grade tables and avatar Dalant/Gold. |
| `0x008FC6D0` | `CPlanetLevel` | `781446` | 117 | `assets` | Loads PlanetWar sector .bsp and Tex/MainMaterial.mst from disk. |
| `0x0046EC00` | `CGroundItem` | `191672` | 116 | `render` | CGroundItem spawn/hover visual initialization with R3Engine mesh/particle animation |
| `0x0047B5C0` | `CItemBoard` | `199077` | 116 | `ui` | CItemBoard UI button/slot command dispatcher (IDs 0x501..0x3326) |
| `0x007644A0` | `` | `562290` | 116 | `render` | Procedural Bip01 Spine1 upper-body pitch/recoil bone transform and MAU posture check |
| `0x0053DFC0` | `CGP_MainGame` | `309470` | 115 | `ui` | Renders queued world/chat floating messages (sub_8AE8F0) with 500ms / max-5 expiry |
| `0x0053E680` | `CGP_MainGame` | `309717` | 115 | `ui` | Renders secondary queued system/notice floating messages (sub_8AE8F0) with 500ms / max-5 expiry |
| `0x0053ED40` | `CGP_MainGame` | `309964` | 115 | `ui` | Renders tertiary queued combat/event floating messages (sub_8AE8F0) with 500ms / max-5 expiry |
| `0x0055EC70` | `CNetworkMgr` | `327032` | 115 | `net` | 7-byte stride bag/inventory item durability and quantity sync packet handler |
| `0x006B4270` | `CGUIGDMainMenuBoard` | `483735` | 115 | `ui` | Guild main menu board tab/button action dispatch (0x1513) |
| `0x0041E540` | `CAvatar` | `148010` | 114 | `world` | Checks item/equipment monster/special requirements (sub_5D78F0), updates range/scale (sub_40AFF0), and emits msgs 0x563/0xA7. |
| `0x0047B010` | `CItemBoard` | `198939` | 114 | `ui` | CItemBoard server inventory-delta reconciliation across equip, trunk, and bag slots |
| `0x008A3900` | `` | `719326` | 114 | `world` | Triangle/plane intersection and normal projection helper |
| `0x008F5D10` | `CParticleList` | `776067` | 114 | `render` | Registers secondary particle/effect entity slot (up to 2000 slots) with name and parameters. |
| `0x0076C450` | `` | `565277` | 113 | `render` | Computes effect billboard/transform matrix with camera/world basis |
| `0x008DAAE0` | `R3Engine` | `758286` | 113 | `assets` | R3Engine dynamic resource/texture table allocator & realloc (sub_8DAAE0). |
| `0x008DC570` | `R3Engine` | `759531` | 113 | `assets` | R3Engine R3E/R3M animation track lookup & insertion (sub_8DC570). |
| `0x004730B0` | `CItemBoard` | `194049` | 112 | `ui` | CItemBoard item quantity split/stack formatting and slot prompt preparation |
| `0x004D0640` | `CGUISkillForceBoard / CGUIBoard` | `248657` | 112 | `ui` | Handles skill/force/action board slot selection and pagination state updates against local avatar (dword_27BB9A0). |
| `0x006E17E0` | `` | `503700` | 112 | `ui` | 24-step clock/gauge display updater (%d / 0%d) |
| `0x007750A0` | `` | `569391` | 112 | `assets` | Parses effect/camera script commands (%fov, %change_rgb, %max_cam_dist, %time, %real_time, %floor_dist) |
| `0x00426490` | `CQBI_Processor<struct QBI_UI_DATA>` | `151423` | 111 | `ui` | Evaluates QBI tutorial UI window completion condition (type 20) checking whether target UI windows are open. |
| `0x004C3B70` | `CBuddyBoard` | `239772` | 111 | `ui` | CBuddyBoard buddy/mail status and Armory/location label formatting |
| `0x008A0940` | `` | `717303` | 111 | `world` | BSP/octree collision and raycast query |
| `0x008FB370` | `CPlanetLevel` | `780365` | 111 | `world` | PlanetWar 3x3x3 block window shift and async load/unload scheduler. |
| `0x0041F6E0` | `CBoardObject` | `148668` | 110 | `ui` | Populates 175-dword player character inspection/tooltip info struct from CBoardObject/CPlayer data. |
| `0x004BDB70` | `CVendingMachineBoard` | `236536` | 110 | `ui` | CVendingMachineBoard UTS/vending listing sync and slot population |
| `0x00580980` | `CNetMsgProcessor` | `347053` | 110 | `net` | Server error message resolver (string IDs 0x4F1..0x4F7+) |
| `0x0059D070` | `CNetMsgProcessor_Post` | `364033` | 110 | `net` | Post/mail server error message resolver ('ShowServerErrorMessage : error_post_continuity', 0xB76..0xB7B+) |
| `0x0077D3C0` | `` | `572172` | 110 | `render` | Per-frame effect/particle/sound manager tick and hot-reload (.\chef\, .\snd\WaveList.spt) |
| `0x007848C0` | `` | `575533` | 110 | `render` | Enqueues dynamic effect/particle emitter entry into global pool |
| `0x008AB4B0` | `R3Engine` | `725552` | 110 | `assets` | R3Engine resource/texture path concatenation & lookup builder (sub_8AB4B0). |
| `0x004A56A0` | `CCashShopBoard` | `223005` | 109 | `ui` | Board::CashShopBoard::CCashShopBoard item catalog entry validation and logging |
| `0x008E1E50` | `CEntity` | `763549` | 109 | `render` | Level/particle/entity resource destructor (sub_8E1E50). |
| `0x0058F810` | `CNetMsgProcessor_Guild` | `356087` | 108 | `net` | Guild/social state synchronization packet handler (dword_BEB170) |
| `0x008953C0` | `` | `709534` | 108 | `net` | Legacy CNetwork packet send/encode on connection slot |
| `0x00505C10` | `CGUIQuestOrBoardWindow` | `279168` | 107 | `ui` | Initializes and updates quest/board list display entries. |
| `0x00754F00` | `` | `554724` | 107 | `assets` | 3072-slot (0xC00) secondary entity/effect resource registry inserter (280-byte entries) |
| `0x0045BE60` | `CTrap (+11)` | `181162` | 106 | `world` | CTrap stealth/detector state evaluation, stealth VFX attachment (0xF0A31000/0xF0A31001), and minimap/radar icon & state sync (dword_27BBA94). |
| `0x00476900` | `CItemBoard` | `196279` | 106 | `ui` | CItemBoard equip-slot swap/unequip validation with bag space checks |
| `0x00926670` | `R3Engine` | `811474` | 106 | `assets` | Delimiter-aware script/config string tokenizer. |
| `0x00896440` | `` | `710292` | 105 | `net` | Legacy CNetwork/CNetProcess constructor |
| `0x00411710` | `CAvatar` | `140884` | 104 | `world` | Validates attack/skill/animus/unit initiation state (flags 0x200000/0x8000, weapon slot 6, animus/unit checks) and updates target. |
| `0x0048CCE0` | `CAnimusBoard` | `208815` | 104 | `ui` | CAnimusBoard animus target/hotkey/action dispatch |
