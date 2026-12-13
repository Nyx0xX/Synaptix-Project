# IDA_WAVE11_FINAL_SWEEP.md — 10-Way Parallel Final Sweep Results (All 830 TODOs)

- **Validated New `VERIFIED` Claims:** 145
- **Validated New `SKIPPED` Claims:** 201
- **Validated New `NON_GAMEPLAY_RANGES`:** 7
- **Total Newly Accounted (Direct):** 346
- **Validator Drops (Zero-FP Gate):** {'not_todo': 0, 'dup': 27, 'bad_sym': 0, 'bad_domain': 158, 'fp_skip': 7}
- **Unported Gameplay Gaps Identified:** 299
- **Residual Unclassified TODOs:** 158

## Concrete Unported Gameplay Gaps for Wave 11

| Address | Native Class | `.c` Line | Lines | Module | Summary |
|---|---|---:|---:|---|---|
| `0x0046B010` | `CBoardObject` | `189532` | 103 | `world` | Copies/links a CItemData, CSFItem, CAnimusItem, or CUnitItem into a target CBoardObject slot (belt/hotbar link). |
| `0x0046BF80` | `CBoardObject` | `190052` | 99 | `world` | Factory allocating and initializing CItemData/CSFItem/CAnimusItem/CUnitItem/CEquipItem/CMacroItem by type tag a1. |
| `0x004796A0` | `CItemBoard (+10)` | `197937` | 88 | `CItemBoard (+10)` | Handles picking up or swapping an item from a board slot onto cursor with lock/animus/trade checks (error 0x728). |
| `0x00476ED0` | `CItemBoard` | `196492` | 85 | `world` | Handles right-click/quick-use of an inventory item (consumable, equip, trade/shop/unit-key routing, error 0x16C). |
| `0x00468C80` | `CUnitItem` | `188275` | 84 | `ui` | Updates MAU tuning/store UI slot display (0x6F4xxx) for equipped part/weapon/ammo item a2 (icon, name, durability, ammo count). |
| `0x00455540` | `CPlayerProc` | `177667` | 79 | `world` | Build CPlayerProc descriptor for 0x90000000..0x9000000E special actions via sub_455830/sub_455880 |
| `0x0047A490` | `CItemBoard (+12)` | `198481` | 74 | `CItemBoard (+12)` | Swaps hovered item with target board slot item, updates board slots, and plays equip/move SFX (0x42A6B/0x42A70). |
| `0x004141D0` | `CAvatar` | `142496` | 71 | `world` | Checks per-skill cooldown and global cast/attack GCD (dword_BE6344) against timeGetTime() and UI icon cooldowns (sub_48E5B0) |
| `0x0044F810` | `CPlayer` | `174531` | 71 | `world` | Step CPlayer directional movement yaw offset (180/90/-90 deg) and equip slot 10 state |
| `0x00472090` | `CEquipBoard` | `193496` | 71 | `world` | Validates whether item a2 can be equipped in slot a3 (slot type, level/stat/race requirements, two-handed/shield conflicts, trade lock). |
| `0x00477AA0` | `CEquipBoard` | `196894` | 71 | `world` | Computes clamped per-group accessory/set bonus sum for equipped items (type 0x11) matching item a2's group. |
| `0x00477D00` | `CEquipBoard` | `196965` | 71 | `world` | Aggregates total equipped accessory/set bonus (type 0x11) for stat effect code a2 across all equip packs. |
| `0x00415320` | `CAvatar` | `143016` | 70 | `world` | Validates equipped ranged weapon (slot 3) compatibility with ammo slots 12..13 and updates active ammo slot (errors 0xC00/0x97) |
| `0x00412A70` | `CAvatar` | `141588` | 69 | `world` | Skill/force target-type filter (a2[461..465] self/ground/party/enemy/corpse flags) dispatching to sub_412CD0..sub_412ED0 |
| `0x00460DB0` | `CNpc` | `183831` | 69 | `audio` | CNpc action-to-sound-slot dispatcher mapping movement/combat/idle/die action IDs (with sub_425630 variant) to voice cues. |
| `0x005DA480` | `` | `386075` | 69 | `world` | Area/region-based tutorial/guide prompt and sound cue step not yet ported |
| `0x00456FE0` | `CPlayerProc` | `178575` | 67 | `world` | Equip and attach player mesh part slot (0..11, 27->10) onto CPlayerProc skeleton |
| `0x004A6CF0` | `CCashShopBoard` | `223707` | 67 | `ui` | Computes cash shop discount coupon / gift card deduction (fixed or %) across 3 coupon slots. |
| `0x0041D040` | `CAvatar` | `147262` | 66 | `world` | Validates consumable cooldown (sub_41D1A0 -> 0x9F) and sub_41D210 requirements, emitting 0xE96/0xE97/0xA0 errors |
| `0x00479200` | `CItemBoard (+11)` | `197754` | 66 | `world` | Places hovered/dragged item a4 into board slot (a2, a3) and syncs belt/macro link board and trade-lock flags. |
| `0x0044BAB0` | `CActionQueue` | `172464` | 65 | `world` | Validate and equip weapon/ammo/item for queued action and trigger cast/attack action state |
| `0x00456490` | `CPlayerProc` | `178211` | 65 | `world` | Resolve weapon-specific attack animation ID for CPlayerProc from equipped weapon and race/sex |
| `0x00479F60` | `CItemBoard (+6)` | `198274` | 65 | `CItemBoard (+6)` | Splits quantity a2 from hovered/selected stackable item into cursor/board slot and updates link board. |
| `0x00440550` | `CCharacter` | `166513` | 64 | `world` | Per-frame character movement step, terrain Y height snap (dword_27BB990+128), and wall slide/stop (sub_4440A0/sub_4441B0) |
| `0x00443D10` | `CCharacter` | `168369` | 64 | `world` | Validates item visual equip slot/bone/race-gender compatibility (including weapon/shield slots 7..10) |
| `0x00497D60` | `CEventBoard` | `215156` | 64 | `ui` | Populates 16-byte (id, flag, ptr) UI list entries into sub_6C3DD0 for recall/teleport/event selection. |
| `0x004123D0` | `CAvatar` | `141349` | 63 | `world` | Skill/force target and state pre-checks (equip/shield/chaos/corpse/race) emitting localized error strings 0x81/0x82/0x803/0x7EB/0x5F7/0xBFF |
| `0x004771C0` | `CItemBoard` | `196609` | 63 | `world` | Handles item equip/unequip swap result from server and updates inventory/equip board slots and UI. |
| `0x00409A50` | `CAvatar` | `136168` | 62 | `world` | Spatial query over dword_27BB998 actors checking bounding/ray intersection (sub_75F6A0/sub_514230) and 170..190 deg rear-facing angle check |
| `0x0046B7B0` | `CMacroItem` | `189818` | 62 | `world` | Initializes CMacroItem preset 0..4 (localized name 0x8EC..0x8F0, category 1/2, serial | 0xF0000000). |
| `0x00513DE0` | `CCharacterMgr` | `287113` | 62 | `world` | Actor-to-actor collision/separation eligibility check between local player and nearby actors (BspCollision only checks static BSP) |
| `0x004422E0` | `CCharacter` | `167565` | 61 | `render` | Saves (a4=1) or restores (a4=0) character mesh/material 0x40-byte state blocks across up to 30 sub-meshes |
| `0x0041C5A0` | `CAvatar` | `146857` | 60 | `world` | Formats and displays class-requirement failure message (0x96C/0x998/0x997 or class name + 0xA39) |
| `0x0058F5A0` | `CNetMsgProcessor_Guild` | `356003` | 60 | `net` | Guild manage command [27,19] packet sender (distinct from [27,123]) not yet ported in src/net |
| `0x008FC4F0` | `CPlanetZone` | `781352` | 60 | `assets` | Loads PlanetWar zone sector .bsp, .ebp, tex directory, and .mst (%splanetwar\\%s\\%s\\%s\\%s.bsp/.ebp/.mst). |
| `0x0041F150` | `` | `148501` | 59 | `ui` | Formats item/entity tooltip header and localized prefix (0xA9E/0xA9F + ' : ') |
| `0x004637E0` | `CItemData` | `185290` | 59 | `world` | Resolves weapon/shield attack-hand or equip-group classification (1..4) from weapon subtype (sub_4154E0>>8). |
| `0x00469100` | `CUnitItem` | `188435` | 59 | `ui` | Updates MAU primary/secondary weapon UI slot (40/41) in tuning/store window (0x6F4xxx) with icon, ammo count, and price. |
| `0x0046A460` | `CUnitItem` | `189159` | 59 | `world` | Equips or updates MAU slot by board category (a2=1 backpack 2..9, a2=0 part 0..5) from item descriptor Src. |
| `0x004C5730` | `CChatBlockList` | `240688` | 59 | `ui` | Add/check/remove player name in chat/whisper block list and emit localized block notice (currently unported in src/) |
| `0x0044B160` | `CActionQueue` | `172076` | 58 | `world` | Sync/transfer queued action nodes between primary and secondary action lists for actor *a1 |
| `0x0044B8D0` | `CActionQueue` | `172388` | 58 | `world` | Execute queued attack/skill/force action: range check, animation trigger, and item/ammo validation |
| `0x0044FAC0` | `CPlayer` | `174656` | 58 | `world` | Complete CPlayer special/emote/warp actions (-1879048189..-1879048178) and clear movement flags |
| `0x004799E0` | `CItemBoard` | `198045` | 58 | `CItemBoard` | Routes board slot click to ore-processing, shop, or guild/storage action depending on active board mode (39 = trade/storage). |
| `0x005E1290` | `` | `389019` | 58 | `ui` | Quest objective minimap marker placement (sub_6CECC0(dword_27BBA98, 15, ...)) not yet ported |
| `0x0045D4A0` | `CEventChar (+4)` | `181936` | 57 | `world` | CEventChar::FrameMove per-frame update: corpse alpha fade on 0x50000001, 2s idle transition to 0x80000000, periodic 0.02s effect trigger, and dynamic light tracking. |
| `0x00479550` | `CItemBoard (+7)` | `197880` | 57 | `CItemBoard (+7)` | Handles dropping/returning hovered item to inventory or equip board when drag-drop finishes. |
| `0x0075B350` | `CGUITransportShipWindow` | `558037` | 57 | `ui` | Transport ship timetable UI population (race-filtered EventShip routes with departure interval ms and route name) not yet in UI windows |
| `0x0046F1D0` | `CGroundItem` | `191842` | 55 | `render` | Renders CGroundItem 3D mesh with dynamic light/env tint, alpha fade, and talic upgrade shader pass. |
| `0x00774DA0` | `CWeatherTimetable` | `569305` | 55 | `world` | Time-of-day weather/sky Timetable transition window resolver outputting prev/next transition timestamps for target state a2. |
| `0x00514030` | `CCharacterMgr` | `287175` | 54 | `world` | Actor-to-actor collision/separation push-apart response using actor radii (0.75/0.95) |
| `0x004101C0` | `CAvatar` | `140067` | 53 | `world` | Toggles avatar combat/peace mode with 10s/15s cooldown gates (this+22844/22848), UI window 0x11 sync, and mode-change packet send (sub_56B880) |
| `0x006D4060` | `CGUIRadarMap` | `497511` | 53 | `ui` | Projects nuclear bomb drop world (X,Z) coordinates onto minimap/radar coordinates and formats "%2d %2d" coordinate label (UiHudMinimap.cpp renders entities/local player but lacks nuclear bomb marker). |
| `0x00411EA0` | `CAvatar` | `141173` | 52 | `world` | Normal attack range & siege-kit min/max range check (sub_450B40(27), sub_463B00), attack delay gate (sub_4141D0), and approach move (sub_4157F0) |
| `0x00424800` | `` | `150413` | 52 | `ui` | Builds MAU/unit-part tooltip descriptor (v6[49]) with durability/stats/price and submits via sub_62B250 |
| `0x00449560` | `CCharacter` | `171099` | 52 | `render` | Attach 3D target/aura effect mesh (sub_7738A0) to character with bounding-box scale clamped to [1.7, 5.0] |
| `0x0044E560` | `Character::Fixture` | `173950` | 52 | `world` | Map Fixture action ID (0x10000000..0x90000006) to animation slot 0..10 |
| `0x0045C790` | `CTrap (+1)` | `181493` | 52 | `assets` | Maps CTrap action IDs (0x80000000..0x60000001) to secondary animation/effect table indices 0..10. |
| `0x004A38F0` | `CTutorialBoard` | `222069` | 51 | `ui` | CTutorialBoard message handler (a4==38, 5120..5123, 4609) with 60s keepalive (sub_55B930) and skip/start. |
| `0x0041CD90` | `CAvatar` | `147176` | 50 | `world` | Checks MAU/unit key equip/use eligibility: specialist class check, PT >= req, level diff <= 1 above Lv50, errors 0x507/0xA4/0xDF0 |
| `0x004468B0` | `CAppliedSF` | `169916` | 50 | `world` | Apply/revert 7-element attack/defense/elemental stat arrays (this[19..39]) from unit/item attribute record sub_420630 |
| `0x00494070` | `CResurrectionEvent` | `212839` | 50 | `ui` | Formats resurrection prompt text with remaining timer (min/15s) and binds to event popup UI. |
| `0x005C4270` | `` | `374412` | 50 | `ui` | Duration formatter (seconds to localized hours/minutes string table 0xA35/0xA6E/0x7FD/0xA34) not yet ported |
| `0x00730690` | `GUI::PatriarchTaxDistributionContainer` | `538110` | 50 | `ui` | Patriarch tax distribution list bubble-sort by share descending and packet dispatch (sub_50C250) not yet in UiEndgameWindows |
| `0x00438790` | `` | `162081` | 49 | `ui` | Dispatches chat input string through whisper check (sub_438CE0), command lookup (sub_4385D0), or default chat send (sub_437190) |
| `0x00463890` | `CItemData` | `185349` | 49 | `world` | Determines whether a weapon subtype is ranged (1) or melee (0) or invalid (-1) from weapon subtype (sub_4154E0>>8). |
| `0x0046E260` | `CGroundItem (+2)` | `191343` | 49 | `world` | Initializes CGroundItem mesh/model ID from item table a2/a3, packing talic/upgrade glow nibble into bits 20..23. |
| `0x006CA9B0` | `CGUITransShipRoute` | `493424` | 49 | `ui` | Computes linear route slope/intercept and allocates spaced waypoint dot positions (distance/12 + 1) between transport ship stops for the transport ship route map UI (not yet in UiMapAndPvpWindows.cpp). |
| `0x00421860` | `` | `149471` | 48 | `ui` | Builds weapon/talic-upgraded item tooltip descriptor (v9[142]) with socket/talic info and submits via sub_629AD0 |
| `0x00428900` | `` | `152719` | 48 | `data` | Binary file parser (fopen rb) reading count, 4-byte ID, 0x40-byte name, and sub-records via sub_427D90 |
| `0x00465F70` | `CSFItem` | `186656` | 48 | `world` | Computes Skill/Force mastery level (1..7) and fractional progress % (capped at 99.989998) from SF point totals. |
| `0x0040ABB0` | `CAvatar` | `136841` | 47 | `ui` | Syncs avatar quickslot/board/party entries (this[48*i+18440], count this[18676]) to UI windows dword_BEB170, dword_28A0128[0x2D], and dword_27BBAAC |
| `0x00479C40` | `CItemBoard` | `198152` | 47 | `CItemBoard` | Merges hovered stackable item into target board slot capped at 99 per stack and returns remainder to cursor. |
| `0x004A3A70` | `CTutorialBoard` | `222136` | 47 | `data` | Resolves race/class tutorial .scp script path ('%s\\%s%s.scp') and loads into CQBI_Manager. |
| `0x004E9700` | `CObserverModeBoard` | `263146` | 47 | `ui` | Select observed player from Observer Mode Board list and switch camera target (currently unported in src/) |
| `0x0041EB80` | `CAvatar` | `148237` | 46 | `world` | Sets avatar stealth/hide state (this+22929), toggles 0x2000/0x200000 flags, UI indicator, and chat notice |
| `0x004498F0` | `CCharacter` | `171207` | 46 | `render` | Update attached target/aura effect world matrix (scale, yaw, bounding-box Y offset) via sub_76A9D0 |
| `0x004687B0` | `CUnitItem` | `188113` | 46 | `ui` | Populates MAU tuning/status UI window (0x6F4xxx) with frame name, attack speed label, defense, speed, and repair cost. |
| `0x0046C640` | `CBoardObject` | `190280` | 46 | `world` | Factory allocating and initializing type 6/7 board objects (sub_46B370/sub_46B650) with cleanup on init failure. |
| `0x0047A9D0` | `CItemBoard (+14)` | `198693` | 46 | `CItemBoard (+14)` | Executes item drop/discard or shop-sell from board and updates trunk/storage/board state. |
| `0x00415510` | `CAvatar` | `143095` | 45 | `world` | Validates MAU mount eligibility: key check (sub_41CD90), gold/dalant >= cost, durability >= 30%, errors 0x98/0x99 |
| `0x0041D550` | `CAvatar` | `147472` | 45 | `world` | Checks if avatar race/specialist class (sub_4110B0 == 3) permits equipping/using item a2 (error 0x507) |
| `0x00422240` | `` | `149740` | 45 | `ui` | Builds radar/battery/unit-weapon tooltip descriptor (v8[59]) and submits via sub_62A300 |
| `0x004510A0` | `CPlayer` | `175344` | 45 | `world` | Evaluate CPlayer target interaction eligibility across actor types 0, 1, 4, 5, 6, 10 |
| `0x00478300` | `CEquipBoard` | `197167` | 45 | `world` | Checks whether an equipped item (type 0x1C) matches the local character's race or target race/class tag. |
| `0x004A6F90` | `CCashShopBoard` | `223774` | 45 | `ui` | Attaches bag coupon item into cash shop coupon slot a2 and marks bag slot locked. |
| `0x004192B0` | `CAvatar` | `145366` | 44 | `ui` | Pushes computed avatar stats (atk, def, evasion, block, speed, crit, 9 elemental resists) to character status UI dword_27BBA58 |
| `0x0041A480` | `CAvatar` | `145913` | 44 | `world` | Computes weighted armor absorb/defense rating across 5 armor slots (100.0 / sum, rounded) |
| `0x004201E0` | `` | `148963` | 44 | `ui` | Computes item buy/sell/repair/cash price and currency tag for item tooltip modes 0..3 |
| `0x004382A0` | `` | `161933` | 44 | `ui` | Cycles whisper MRU history ('/%s ') into active chat input boxes dword_27BBA3C/27BBA38 |
| `0x00441B80` | `CCharacter` | `167335` | 44 | `world` | Builds attack/skill/force VFX spawn descriptor for action 0x60000003/0x60000004 from weapon/SF state |
| `0x0044AA30` | `CActionQueue` | `171845` | 44 | `world` | Allocate 0x14/0xE8 queued action node, initialize via sub_44A5E0, and push to action list this[3*a2+8] |
| `0x0044AC80` | `CActionQueue` | `171915` | 44 | `world` | Remove queued action node from list, notify sub_44ADC0, clear active pointer if matched, and free node |
| `0x004A3810` | `CTutorialBoard` | `222025` | 44 | `ui` | Steps tutorial state check (sub_4A43A0) and prompts tutorial start dialog (0x1B9) when armed. |
| `0x004A6310` | `CCashShopBoard` | `223425` | 44 | `ui` | Selects random featured/recommended cash shop item using srand/rand. |
| `0x005E1440` | `` | `389077` | 44 | `ui` | Quest objective map/spawn list filter for minimap markers not yet ported |
| `0x0041FF00` | `` | `148877` | 43 | `ui` | Builds Animus tooltip descriptor (v5[46]) with level/HP/FP/exp/skills and submits via sub_62CAB0 |
| `0x004552D0` | `CPlayerProc` | `177562` | 43 | `world` | Build CPlayerProc animation/effect descriptor for idle/combat/move/die (0x60000000..0x60000006) |
| `0x00455740` | `CPlayerProc` | `177746` | 43 | `world` | Build CPlayerProc descriptor for 0xA00000F0+ gesture/emote actions via sub_455830 |
| `0x00479B70` | `CItemBoard` | `198109` | 43 | `CItemBoard` | Dispatches board slot merge vs swap depending on whether hovered and target items share the same serial/ID. |
| `0x005A7180` | `CNetMsgProcessor_Chat` | `369332` | 43 | `net` | Chat channel [2,17] sender with profanity filter not yet ported in src/net |
| `0x005A7360` | `CNetMsgProcessor_Chat` | `369388` | 43 | `net` | Chat channel [2,18] sender with profanity filter not yet ported in src/net |
| `0x005A7540` | `CNetMsgProcessor_Chat` | `369444` | 43 | `net` | Chat channel [2,19] sender with profanity filter not yet ported in src/net |
| `0x005C09C0` | `` | `372711` | 43 | `world` | Queued world/entity command processor (dword_27BBB40 frame step) not yet ported |
| `0x00410D80` | `CAvatar` | `140510` | 42 | `world` | Sets avatar class slot this[5669+a2] (a2<4), syncs UI window 7 (sub_48EDB0), and applies class bonuses via sub_4112B0/sub_411370 |
| `0x004128E0` | `CAvatar` | `141526` | 42 | `world` | Post-cast range/target commit: sets cast target lock, updates cast UI/animus/siege state, and clears pending action flag |
| `0x00413D50` | `CAvatar` | `142317` | 42 | `world` | Starts skill/force cooldown timer (timeGetTime), updates hotbar/SF UI cooldown icons (sub_48E550/sub_4FD200) |
| `0x0041C990` | `CAvatar` | `146997` | 42 | `world` | Checks item use/equip gates for table types 0x16/0x17 (combat/transform/siege/level >= req, errors 0x8C7/0x99F/0x8EB/0x9B) |
| `0x0044FD10` | `CPlayer` | `174729` | 42 | `world` | Step CPlayer idle/auto-attack/portal/equip-timer checks (sub_450E60, sub_453AC0, sub_46E4A0) |
| `0x00464760` | `CSFItem` | `185798` | 42 | `world` | Validates Skill/Force target eligibility against 4-byte target mask (self, same-race player, enemy-race player, monster) with self-target error 0xC19. |
| `0x00469BB0` | `CUnitItem` | `188828` | 42 | `ui` | Maps MAU attack delay (vtable+100 / 15.0) to localized speed tier string (0..4) via sub_5DEFB0. |
| `0x0046FE20` | `CEquipObject` | `192249` | 42 | `render` | CEquipObject::FrameMove: steps base equip visual and transitions MAU/character weapon animation states via vtable+160. |
| `0x004A77C0` | `CCashShopBoard` | `224059` | 42 | `ui` | Returns coupon item from cash shop coupon slot a2 back to original bag coordinates. |
| `0x00565090` | `CNetworkMgr` | `330719` | 42 | `net` | [7,11] kSubEquipEmbellishReq (6-byte ring/amulet embellish equip request) sender; constant kSubEquipEmbellishReq=11 exists in WireEconomy.h but no EncodeEquipEmbellishRequest / ZoneSession::SendEquipEmbellish is wired yet |
| `0x0057F260` | `CNetMsgProcessor_Assist` | `346191` | 42 | `net` | Assist bullet skill request [17,99] (kSubAssistBulletSkillReq) encoder/sender missing (only wire constant and Res/Zocl decoders exist) |
| `0x006CBEA0` | `CGUITransShipRoute` | `493930` | 42 | `ui` | Computes signed bearing angle in degrees (-180..180) from current stop to next stop relative to north (0,-1) for rotating the transport ship icon on the route map UI (not yet in UiMapAndPvpWindows.cpp). |
| `0x008FA610` | `CPlanetLevel` | `779780` | 42 | `assets` | Loads PlanetWar sky2.r3e and sky.r3e (%sPlanetWar\\%s\\sky2\\%ssky2.r3e, %sPlanetWar\\%s\\sky\\%ssky.r3e) during planet level load. |
| `0x00421E40` | `` | `149629` | 41 | `ui` | Builds box/set/bundle item tooltip descriptor (v5[78]) listing up to 5 contained items and submits via sub_62AC10 |
| `0x00458950` | `CUnitProc` | `179389` | 41 | `world` | Resolve CUnitProc MAU attack animation key from weapon/frame components |
| `0x00469620` | `CUnitItem` | `188637` | 41 | `ui` | Refreshes MAU weapon/backpack UI slots (40, 41, or all 42) in tuning/store window. |
| `0x005CC900` | `` | `379160` | 41 | `ui` | Level/map-filtered scrolling notice/tip ticker timer rotation (dword_27BB988) not yet ported |
| `0x004121B0` | `CAvatar` | `141285` | 40 | `world` | Skill/force cast orchestrator: validates target/buff/weapon/durability/cooldown/range and commits cast via sub_4128E0 and sub_4126E0 |
| `0x00413C30` | `CAvatar` | `142271` | 40 | `world` | Skill/force FP/SP resource cost gate (sub_466780/10 vs sub_447FD0/sub_4491E0) with GM bypass and error 0x95 |
| `0x0041BEC0` | `CAvatar` | `146594` | 40 | `world` | Computes max PT/mastery cap across up to 4 class slots with 1.1x class bonus (sub_4111B0), clamped to 99 |
| `0x00422420` | `` | `149792` | 40 | `ui` | Builds Animus/Unit-Key/Battle-Dungeon tooltip descriptor (v6[38]) with HP% and submits via sub_62AA90 |
| `0x004418C0` | `CCharacter` | `167238` | 40 | `world` | Handles character death (0x50000000) and revive (0x50000001) state transitions, clearing buffs and detaching UI/target refs |
| `0x0044C640` | `CActionQueue` | `172870` | 40 | `world` | Step combat stance timer and speed/flag decay (0x8000 / 512 flags) via timeGetTime() |
| `0x0045E810` | `CNoticeBoard` | `182613` | 40 | `ui` | Pushes a centered floating notice banner (max 3 entries, 60-byte text, timestamp, font extent centering via sub_8AE8F0). |
| `0x0041D660` | `CAvatar` | `147517` | 39 | `world` | Checks weapon (slot 6) vs shield (slot 7) two-handed/dual-equip conflict (errors 0xA5/0xA6) |
| `0x004385D0` | `` | `162042` | 39 | `ui` | Splits chat command prefix (sub_74D240 or 1-char) and looks up command in CChatCmdMgr (sub_439D90/sub_437230) |
| `0x0058A8B0` | `CNetMsgProcessor_Resource` | `353188` | 39 | `net` | Auto-mine take ore [14,21] (kSubAutoMineTakeOreReq) encoder/sender missing (only wire constant exists) |
| `0x00730470` | `GUI::PatriarchTaxDistributionContainer` | `538060` | 39 | `ui` | Patriarch tax distribution guild-slot adder (5 slots, 5% share, duplicate guild check, remaining tax pool check) not yet in UiEndgameWindows |
| `0x00422010` | `` | `149677` | 38 | `ui` | Builds tower/trap/siege-kit tooltip descriptor (v7[40]) with timer/race info and submits via sub_62AE50 |
| `0x0044B640` | `CActionQueue` | `172303` | 38 | `world` | Dispatch queued combat/movement action in list 0 or fallback to idle 0x50000000 via vtable+184 |
| `0x0044C1C0` | `CActionQueue` | `172707` | 38 | `world` | Trigger combat/skill/force animation action (0x60000000..0x60000004) based on sub_44BE10(a2) |
| `0x00477930` | `CEquipBoard` | `196850` | 38 | `world` | Computes maximum effect cap across equipped items (type 0x11) sharing the same effect group as a2. |
| `0x004E9360` | `CObserverModeBoard` | `262994` | 38 | `ui` | Add player entry to Observer Mode Board list (currently unported in src/) |
| `0x005DA630` | `` | `386144` | 38 | `world` | Area/region-based tutorial/guide boundary matcher not yet ported |
| `0x00774940` | `CWeatherTimetable` | `569188` | 38 | `world` | Time-of-day weather/sky Timetable lookup returning active schedule entry <= currentTimeSec (hour*3600 + min*60 % 86400) from dword_27BCE18. |
| `0x00774AC0` | `CWeatherTimetable` | `569232` | 38 | `world` | Time-of-day weather/sky Timetable lookup returning next upcoming schedule entry >= currentTimeSec from dword_27BCE18. |
| `0x0041A360` | `CAvatar` | `145870` | 37 | `world` | Computes weighted armor evasion rating across 5 armor slots (weights 0.23/0.22/0.18/0.17/0.20 * 10.0) |
| `0x0044BFA0` | `CActionQueue` | `172617` | 37 | `world` | Compute scaled cast/attack range from skill/force range via vtable+236/232 |
| `0x0045B1C0` | `CTrap` | `180739` | 37 | `world` | Dispatch CTrap action category (a2 >> 28) to sub_45B360/45B3D0/45B310/45B570/45B2C0/45B600 handlers |
| `0x0047A7D0` | `CItemBoard (+14)` | `198603` | 37 | `CItemBoard (+14)` | Validates item deletion/destruction from board (checks lock/trade/shop/storage state, emits error 0x175). |
| `0x0041CF30` | `CAvatar` | `147226` | 36 | `world` | Checks potion/consumable (0x0D) use eligibility against active animus/debuff blocks (errors 0x75B/0x9E) and delegates to sub_41D040 |
| `0x0041F5B0` | `` | `148632` | 36 | `ui` | Builds Skill/Force tooltip descriptor (v4[175]) and submits to tooltip UI via sub_62BC30 |
| `0x00421AE0` | `` | `149538` | 36 | `ui` | Builds potion/consumable tooltip descriptor (v4[40]) with effect/price and submits via sub_62A120 |
| `0x00421C90` | `` | `149581` | 36 | `ui` | Builds resource/ore/talic/misc item tooltip descriptor (v7[40]) and submits via sub_62A650 |
| `0x00447A30` | `CSF_Manager` | `170390` | 36 | `world` | Insert or refresh 2-slot active SF buff/debuff entry (this+176, stride 92), updating duration and calling sub_4449F0(..., 1) |
| `0x0044B4E0` | `CActionQueue` | `172235` | 36 | `world` | Step and prune pending queued action nodes in list 0 via sub_44B5D0/sub_44B620 |
| `0x00456BE0` | `CPlayerProc` | `178465` | 36 | `render` | Update CPlayerProc weapon/shield/cloak slot (6, 7, 27->10) attachment and equip fade |
| `0x004C5410` | `CChatBlockList` | `240586` | 36 | `ui` | Save ./DataTable/BlockData.dat chat/whisper block list to disk (currently unported in src/) |
| `0x004E8E30` | `CObserverModeBoard` | `262825` | 36 | `ui` | Initialize Observer Mode Board UI (None / Normal / Observer Mode selector) (currently unported in src/) |
| `0x00421570` | `` | `149399` | 35 | `ui` | Builds equipment/armor/weapon tooltip descriptor (v7[1760]) with class/stat/price fields and submits via sub_6289F0 |
| `0x00440D40` | `CCharacter` | `166798` | 35 | `world` | Updates a single CAppliedSF buff/debuff entry (sub_44AFD0/sub_44A800) and dispatches apply/tick/expire via sub_440EB0 |
| `0x00445C10` | `CAppliedSF` | `169451` | 35 | `world` | Apply/revert 7 item/class effect slots from table dword_27BB9D0 via sub_444BC0/sub_444C60 and recompute armor defense via sub_446A00 |
| `0x00448A70` | `CSF_Manager` | `170757` | 35 | `world` | Clear all categorized and 2-slot SF buffs/debuffs and notify UI buff bar (sub_68FA20/sub_6919A0) |
| `0x0044B430` | `CActionQueue` | `172200` | 35 | `world` | Prune timed-out queued action nodes using timeGetTime() and sub_44A6B0 across both lists |
| `0x004504F0` | `CPlayer` | `174961` | 35 | `world` | Dispatch CPlayer action category (a2 >> 28 in {1..5,7,9,10}) to sub_4505E0..sub_450880 handlers |
| `0x0045DCA0` | `CEventChar (+4)` | `182201` | 35 | `world` | CEventChar server-state setter: updates active flag at +4565, triggers 0x80000001 or 0x50000001 action, and clears mesh alpha on deactivation. |
| `0x005CCA50` | `` | `379201` | 35 | `ui` | Clickable scrolling notice/tip ticker hit-test and link jump (dword_27BB988) not yet ported |
| `0x00774C20` | `CWeatherTimetable` | `569270` | 35 | `world` | Time-of-day weather/sky Timetable active-transition predicate checking byte[7] on latest entry < currentTimeSec. |
| `0x0040EF30` | `CAvatar` | `139397` | 34 | `world` | Computes 20.0u step-back/knockback position from target, checks collision via sub_50DF10, and issues move via sub_59E580 |
| `0x0041A210` | `CAvatar` | `145836` | 34 | `world` | Computes total avatar defense from MAU def or armor rating + class 49 x2 bonus + buff flat mod + 1.5x posture bonus |
| `0x00437DD0` | `` | `161824` | 34 | `ui` | Appends formatted chat input line to 10-slot deduplicated MRU history buffer (a1+897) |
| `0x00444BC0` | `CAppliedSF` | `168861` | 34 | `world` | Revert/clear applied SF buff state codes 26, 33, 34 (check state 15 and invoke sub_48B790/sub_48B870 or vtable+272) |
| `0x0044B270` | `CActionQueue` | `172134` | 34 | `world` | Prune queued action nodes matching owner *v8 across both action lists |
| `0x00456710` | `CPlayerProc` | `178305` | 34 | `world` | Pack race, weapon type, and slot bits into CPlayerProc animation lookup key |
| `0x004584F0` | `CUnitProc` | `179188` | 34 | `world` | Build CUnitProc effect/sound descriptor (*a2=9) for 0x60000000/0x60000001+ actions via sub_4586C0 |
| `0x00462F20` | `CItemData` | `185053` | 34 | `data` | Returns item table field +148 (durability/charges/parameter) for eligible equipment/consumable item types (weapons, armor, ammo, potions, etc.). |
| `0x00479120` | `CItemBoard (+11)` | `197720` | 34 | `world` | Merges stackable hovered item a4 into inventory slot (a2, a3) if item IDs and upgrade bits match. |
| `0x0048A670` | `CUnitTuningBoard` | `207427` | 34 | `ui` | Populates Accretia special unit/siege board slots (0xF0000000|id) from item table 24 (sub_5DC830). |
| `0x00494840` | `CEventBoard` | `213142` | 34 | `ui` | Executes accept callback (vtable+28) on queued notification event and removes it. |
| `0x00494E80` | `CEventBoard` | `213409` | 34 | `ui` | Executes decline callback (vtable+32) on queued notification event and removes it. |
| `0x004E9450` | `CObserverModeBoard` | `263032` | 34 | `ui` | Add player entry by name string to Observer Mode Board list (currently unported in src/) |
| `0x004E9640` | `CObserverModeBoard` | `263112` | 34 | `ui` | Remove player entry by name string from Observer Mode Board list (currently unported in src/) |
| `0x005C0D40` | `` | `372840` | 34 | `world` | Character equipped effect entity attachment/enable loop (sub_44AFD0/sub_44A800) not yet ported |
| `0x004245A0` | `` | `150347` | 33 | `ui` | Builds ground-item/loot tooltip descriptor using global scratch structs dword_BE6F10/BE7358 via sub_4241E0 |
| `0x004483C0` | `CSF_Manager` | `170616` | 33 | `world` | Find categorized SF buff/debuff entry (category = sub_4664B0(a2) - 2) and remove via sub_4484C0 |
| `0x0044EA60` | `Character::UnmannedMiner` | `174142` | 33 | `world` | Step UnmannedMiner deploy/mine/pack state transitions and ore check via sub_4F6650 |
| `0x00455EC0` | `CPlayerProc` | `178016` | 33 | `world` | Dispatch CPlayerProc attack/skill/force animation key resolution (category 3 vs 4) |
| `0x00457250` | `CPlayerProc` | `178652` | 33 | `world` | Equip item object a2 onto CPlayerProc slot and update visual attachments |
| `0x00457380` | `CPlayerProc` | `178685` | 33 | `world` | Equip item object a2 onto CPlayerProc slot with sub_4187A0 valid-visual guard |
| `0x0045AB30` | `CTrap` | `180535` | 33 | `world` | Step CTrap visibility, stealth/detectable flags, and ground/effect state (0x50000001) |
| `0x0048B790` | `CItemBoard` | `208085` | 33 | `ui` | Refreshes board item prices/states across all pages via sub_4676C0 excluding items in sub_48A1A0. |
| `0x00411B60` | `CAvatar` | `141058` | 32 | `world` | Normal attack initiation pipeline: validates target/state (sub_411C30..sub_411DD0), range/approach (sub_411EA0), and executes attack (sub_412050/sub_4120A0) |
| `0x00412D30` | `CAvatar` | `141669` | 32 | `world` | Resolves ground/target AoE cast coordinates via sub_4069B0 or terrain raycast (dword_27BB990+112) |
| `0x00412DC0` | `CAvatar` | `141701` | 32 | `world` | Validates ground-target coordinates via terrain raycast and triggers fallback move if no target actor |
| `0x00437930` | `` | `161665` | 32 | `ui` | Formats chat/screenshot log string '%s %s %s' with _strdate and _strtime into this+353 |
| `0x00450310` | `CPlayer` | `174908` | 32 | `render` | Trigger equip visual fade (sub_470280) on weapon/shield slots 6 and 7 when combat draw mode changes |
| `0x0045BA30` | `CTrap (+4)` | `181018` | 32 | `audio` | Dispatches CTrap action-state SFX triggers (0x20000001, 0x30000002, 0x40000002) via sub_450660/sub_450680. |
| `0x00462220` | `CAvatar` | `184615` | 32 | `render` | Spawns race-specific aura VFX (301400419 Bellato, 301531491 Cora, 301203811 Accretia) on actor via sub_7738A0. |
| `0x00467480` | `CAnimusItem` | `187456` | 32 | `world` | Updates Animus item EXP/level/HP/FP from animus table (dword_27BB9D0) and syncs Animus UI gauges (sub_6807F0..sub_680A30). |
| `0x0046A370` | `CUnitItem` | `189127` | 32 | `world` | Equips MAU part/ammo/backpack item a3 into slot a2 (>=8 backpack, 6..7 ammo, <6 part) and sets quantity/durability a4. |
| `0x0046C5A0` | `CObjectBoard` | `190248` | 32 | `world` | Searches board object list by item type tag a2 (vtable+44) and serial a3 (sub_45FD40). |
| `0x0046F4C0` | `CGroundItem (+2)` | `191910` | 32 | `render` | CGroundItem::FrameMove: steps ground drop animation/fade (sub_46FC20, sub_75F110) and updates attached drop VFX/light. |
| `0x00493BC0` | `CEventBoard` | `212659` | 32 | `ui` | Finds queued notification event by ID and opens its confirmation dialog. |
| `0x00497FD0` | `CEventBoard` | `215230` | 32 | `ui` | Selects matching entry from event/teleport list and dispatches sub_4980C0. |
| `0x004A3C30` | `CTutorialBoard` | `222183` | 32 | `ui` | Ends or skips active tutorial with confirmation dialog (0x1BC) and resets QBI state. |
| `0x004C52B0` | `CChatBlockList` | `240538` | 32 | `ui` | Load ./DataTable/BlockData.dat chat/whisper block list from disk (currently unported in src/) |
| `0x004E9570` | `CObserverModeBoard` | `263080` | 32 | `ui` | Remove player entry by type/serial from Observer Mode Board list (currently unported in src/) |
| `0x00413B40` | `CAvatar` | `142240` | 31 | `world` | Skill/force cooldown gate via sub_4141D0 with GM bypass (sub_78A8D0) and localized cooldown error 0x93/0x94 |
| `0x00441D60` | `CCharacter` | `167406` | 31 | `world` | Builds hit/impact VFX spawn descriptor for action 0xB0000000/0xB0000001 with race and SF flags |
| `0x00479450` | `CItemBoard (+12)` | `197849` | 31 | `CItemBoard (+12)` | Validates whether hovered item can be placed/swapped onto target board slot (trade/shop/merge compatibility). |
| `0x00415680` | `CAvatar` | `143161` | 30 | `world` | Weighted random animation/attack variant selector ([23,45,63,80,100]) with override via sub_415740/sub_415760 |
| `0x0041D490` | `CAvatar` | `147442` | 30 | `world` | Checks if avatar class grade (this[22928]) is below max class grade of class history (error 0x4D3) |
| `0x00446820` | `CAppliedSF` | `169886` | 30 | `world` | Iterate item/SF attribute array from sub_404B70 and apply/revert each stat modifier via sub_446280 |
| `0x004562B0` | `CPlayerProc` | `178148` | 30 | `world` | Compute elevation/facing bin 0..2 between attacker and target for attack animation selection |
| `0x004115C0` | `CAvatar` | `140839` | 29 | `world` | Maps race/action index 0..4 to sub_411650(dword_27BB9A0, 5/1/2/3/4) |
| `0x0044AF20` | `CActionQueue` | `172008` | 29 | `world` | Indexed lookup of a3-th queued action node in list this[3*a2+8] |
| `0x00456660` | `CPlayerProc` | `178276` | 29 | `world` | Resolve CPlayerProc skill/weapon animation ID with offhand/shield fallback via sub_456710 |
| `0x0046A160` | `CUnitItem` | `189034` | 29 | `world` | Marks all 6 MAU part slots, 2 weapon/ammo slots, and 8 backpack slots as dirty/initialized via sub_468380. |
| `0x00477820` | `CEquipBoard` | `196815` | 29 | `world` | Counts how many equipped items in active equip packs match item a2's item ID. |
| `0x00478600` | `CInvenBoard` | `197281` | 29 | `world` | Finds the first inventory item of type 15 (ammo/consumable) with subtype outside 5..10 when local state flag 6 is active. |
| `0x00440AD0` | `CCharacter` | `166705` | 28 | `world` | Iterates active SF/buff entries in CSF_Manager (this[434]) and updates each via sub_440D40 |
| `0x004484C0` | `CSF_Manager` | `170649` | 27 | `world` | Remove categorized SF buff/debuff slot, revert stat delta via sub_4449F0(..., 0), and compact slot arrays |
| `0x00455400` | `CPlayerProc` | `177605` | 27 | `world` | Build CPlayerProc descriptor for 0x70000002/0x70000004/0x70000007 actions via sub_455880 |
| `0x0044AB50` | `CActionQueue` | `171889` | 26 | `world` | Find and erase queued action node matching (a3, a4) in list this[3*a2+8] via sub_44AC80 |
| `0x004561F0` | `CPlayerProc` | `178122` | 26 | `world` | Iterate 2 directional nibbles (byte_A9BF0C) for hit/attack animation key |
| `0x0046E160` | `CGroundItem` | `191304` | 26 | `world` | CGroundItem constructor/reset: sets actor kind 2, action 41218, randomized spin phase, and clears 10-byte effect flags. |
| `0x0057F4C0` | `CNetMsgProcessor_Assist` | `346285` | 26 | `net` | Assist rune skill request [17,102] (kSubAssistRuneSkillReq) encoder/sender missing (only wire constant and Res/Zocl decoders exist) |
| `0x004696D0` | `CUnitItem` | `188678` | 25 | `world` | Finds matching MAU spare ammo/backpack slot (0..7) for weapon slot a2 and caches active pair (+97/+98). |
| `0x0041F000` | `` | `148442` | 24 | `ui` | Formats 4 elemental resist tooltip strings via sub_622D00 for item a1 |
| `0x00440F80` | `CCharacter` | `166885` | 24 | `world` | Dispatches SF/buff lifecycle mode 1..4 (apply/tick/expire/remove) via sub_441000..sub_441240 |
| `0x00444B30` | `CCharacter` | `168837` | 24 | `render` | Applies equipped item talic/upgrade visual effects across 7 upgrade sockets via sub_444BC0 and sub_446A00 |
| `0x00446040` | `CAppliedSF` | `169625` | 24 | `world` | Scan 6 active set-item slots (dword_27BB9E0) for matching item via sub_443D10 |
| `0x00448970` | `CSF_Manager` | `170733` | 24 | `world` | Find categorized SF buff/debuff entry matching sub_406E20 and vtable+32 == a3 |
| `0x0044AE10` | `CActionQueue` | `171984` | 24 | `world` | Clear all queued action nodes in list this[3*a2+8] via sub_44AC80 and reset active pointer |
| `0x0044AFD0` | `CActionQueue` | `172037` | 24 | `world` | Find queued action node matching (a3, a4) in list this[3*a2+8] |
| `0x004738C0` | `CInvenBoard` | `194344` | 24 | `world` | Caches all 5x20 inventory bag slot item IDs into this+526..625 and resets dirty flag at this+626. |
| `0x0051AEA0` | `CActiveContentsList` | `291052` | 24 | `app` | Lookup feature flag in ActiveContentsList by name (e.g. SupplyBox, DailyReward) (currently unported in src/) |
| `0x00447CA0` | `CSF_Manager` | `170439` | 23 | `world` | Find matching 2-slot SF entry via sub_465D90 and remove via sub_447D30 |
| `0x00447D30` | `CSF_Manager` | `170462` | 23 | `world` | Remove 2-slot SF entry at index a2, revert stat delta via sub_4449F0(..., 0), and compact array |
| `0x0044E490` | `Character::Fixture` | `173927` | 23 | `world` | Handle Fixture action state (0x80000000->2, 0x90000005->1, 0x90000006->4) and update vtable+56/140 |
| `0x00567600` | `CNetMsgProcessor_Item` | `332272` | 23 | `net` | Item combine/mix [7,28] packet sender (sub_5648C0(28)) not yet ported in src/net |
| `0x004546F0` | `CPlayerProc` | `177085` | 22 | `world` | Detach and unbind all 11 CPlayerProc equipment part slots and refresh player via sub_7893A0 |
| `0x00469CE0` | `CUnitItem` | `188870` | 22 | `world` | Computes total MAU repair cost across 6 equipped part slots by summing each part's vtable+96 repair cost. |
| `0x00433C80` | `` | `159289` | 21 | `world` | Removes a 32-byte name entry matching Str2 from list this[32*i+5] (swap-with-last) |
| `0x00444800` | `CCharacter` | `168687` | 21 | `world` | Initializes 0xA8-byte character color/scale/alpha multiplier block to 1.0f defaults |
| `0x004491E0` | `CSF_Manager` | `170937` | 21 | `world` | Find categorized SF buff/debuff entry matching a2 and trigger blink/expire via sub_4490E0 |
| `0x00456030` | `CPlayerProc` | `178066` | 21 | `world` | Iterate 5 race/gender animation prefixes (byte_A9BEEC) via sub_4560C0 |
| `0x00463D00` | `CItemData` | `185502` | 21 | `world` | Checks whether a potion/consumable item's target effect list matches any active effect/state on character a2. |
| `0x00469B10` | `CUnitItem` | `188807` | 21 | `world` | Computes MAU attack delay ((baseDelay - sum(partDelayMod)) * 15.0) across 6 equipped part slots. |
| `0x0045AA20` | `CBaseNpc` | `180507` | 20 | `world` | CBaseNpc constructor initializing base character state, NPC fields, and sub_45BD20(this, 2) |
| `0x0045C6F0` | `CTrap (+1)` | `181473` | 20 | `world` | CTrap action-state transition handler for 0x80000000, 0x90000005, and 0x90000006 setting render flag 256 and invoking vtable+140. |
| `0x004667D0` | `CSFItem` | `186944` | 20 | `data` | Checks if any SF effect slot with effectKind == a2 has per-level parameter at current SF level equal to a3. |
| `0x004682E0` | `CUnitItem` | `187957` | 20 | `world` | Initializes a CUnitItem frame by index a2 and populates its 6 default MAU part slots (+176). |
| `0x00468620` | `CUnitItem` | `188056` | 20 | `world` | Clears all 8 MAU backpack slots, 2 ammo slots, 6 part slots, and resets unit frame state. |
| `0x00469910` | `CUnitItem` | `188753` | 20 | `world` | Computes weighted total MAU defense across 6 equipped part slots using flt_BAAF70 weights. |
| `0x00444760` | `CCharacter` | `168668` | 19 | `world` | Initializes character visual/effect state block (sub_444800..sub_4449C0) |
| `0x00457E30` | `CUnitProc` | `178961` | 19 | `world` | Detach and unbind all 7 MAU part slots and refresh unit via sub_7888F0 |
| `0x0045E960` | `CNoticeBoard` | `182653` | 19 | `ui` | Splits long notice/chat text into 59-byte chunks and enqueues them with color/channel tag a3. |
| `0x00469A50` | `CUnitItem` | `188788` | 19 | `world` | Computes MAU movement speed bonus across 6 equipped part slots (types 0x25/0x26), clamped at 99. |
| `0x0058EA50` | `CNetMsgProcessor_Guild` | `355663` | 19 | `net` | Guild applier batch accept/reject [27,13] packet sender not yet ported in src/net |
| `0x00455940` | `CPlayerProc` | `177816` | 18 | `world` | Pack CPlayerProc skill cast effect ID from action (0x40000001..0x60000003) and skill level |
| `0x00455A00` | `CPlayerProc` | `177834` | 18 | `world` | Pack CPlayerProc force cast effect ID from action (0x30000001..0x60000004) and force level |
| `0x004560C0` | `CPlayerProc` | `178087` | 18 | `world` | Iterate 2 combat-mode nibbles (byte_A9BF08) via sub_456160 |
| `0x0045B710` | `CSFItem` | `180933` | 18 | `world` | Computes packed skill/attack animation key from action ID (0x40000001/0x40000002/0x60000003), SF class/index, and mastery tier ((lv-1)/3). |
| `0x0045B7D0` | `CSFItem` | `180951` | 18 | `world` | Computes packed force/cast animation key from action ID (0x30000001/0x30000002/0x60000004), SF class/index<<8, and mastery level. |
| `0x0045D770` | `CCrystal (+6)` | `182033` | 18 | `world` | CCrystal action-flag handler toggling render/visibility flags (256/4) on 0x20000001, 0x50000001, and 0x80000001. |
| `0x00493B50` | `CEventBoard` | `212641` | 18 | `ui` | Event notification queue UI message router (1024=open, 1026=accept, 1027=decline). |
| `0x00410FF0` | `CAvatar` | `140618` | 17 | `world` | Counts active promoted class slots in this[5670..5672] (!= -1) |
| `0x004488A0` | `CSF_Manager` | `170707` | 17 | `world` | Find categorized SF buff/debuff entry by sub_448940 effect ID across both categories |
| `0x00456160` | `CPlayerProc` | `178105` | 17 | `world` | Iterate 2 weapon-hand nibbles (byte_BAAAB0) via sub_4561F0 |
| `0x00457C70` | `CUnitProc` | `178919` | 17 | `render` | Bind/render all 7 active MAU part slots via sub_454330, sub_4422E0, and vtable[37] |
| `0x00468480` | `CUnitItem` | `188008` | 16 | `world` | Syncs the 6 equipped MAU part slots (indices 37..42) from unit storage struct a2[8..13]. |
| `0x00468510` | `CUnitItem` | `188024` | 16 | `world` | Syncs the 2 MAU weapon/ammo slots (indices 40..41) from unit storage struct a2[14..15]. |
| `0x004685A0` | `CUnitItem` | `188040` | 16 | `world` | Syncs the 8 MAU spare/backpack slots (indices 0..7) from unit storage struct a2[16..23]. |
| `0x00470DB0` | `CItemBoard` | `192742` | 16 | `world` | Caches equipped slot item IDs for the 7 equip slots in byte_A9D298 into this+5283..5289. |
| `0x00567BA0` | `CNetMsgProcessor_Item` | `332493` | 16 | `net` | Item combine/mix [7,28] 24-slot request struct initializer not yet ported in src/net |
| `0x00585E40` | `CNetMsgProcessor_Effect` | `350267` | 16 | `net` | Effect [11,33] request payload struct initializer not yet ported in src/net |
| `0x00416580` | `CAvatar` | `143736` | 15 | `world` | Checks whether byte code a2 is in list this+529.. (count this[528]) or wildcard flag this+524 is set |
| `0x0041C6D0` | `CAvatar` | `146917` | 15 | `world` | Checks item weapon/equip sub-type against race compatibility table byte_A9A8C0[5*race + i] |
| `0x004427A0` | `CNpc` | `167726` | 15 | `world` | Returns character/NPC movement speed for mode 0 (walk), 1 (run), or 2 (swim/fly) |
| `0x00442800` | `CNpc` | `167741` | 15 | `world` | Returns character/NPC current movement speed based on active move mode byte *(this+614) |
| `0x004460F0` | `CAppliedSF` | `169649` | 15 | `world` | Find slot index 0..5 matching set-item ID in this[2*i+59] |
| `0x0045FCD0` | `CObjectBoard` | `183382` | 15 | `world` | Linearly searches a 120-byte-stride CBoardObject array by serial/index via sub_45FD40. |
| `0x004621C0` | `CAvatar` | `184600` | 15 | `world` | Checks if any of the 10 active buff/state slots at +1138+1820 equals 2. |
| `0x00466440` | `CSFItem` | `186837` | 15 | `data` | Checks if any of the 7 SF effect slots (@144 + 40*i) has effectKind == a2. |
| `0x004664B0` | `CSFItem` | `186852` | 15 | `data` | Checks if any of the 7 SF effect slots has effectKind 2 or 3 and returns that kind, else -1. |
| `0x00411260` | `CAvatar` | `140706` | 13 | `world` | Checks whether class ID a2 is present in avatar class slots this[5669..5672] |
| `0x00433DC0` | `` | `159325` | 13 | `world` | Checks if 32-byte name entry Str2 exists in list this[32*i+5] via sub_433B40 |
| `0x00447C20` | `CSF_Manager` | `170426` | 13 | `world` | Lookup active 2-slot SF buff/debuff entry by effect ID via vtable+32 |
| `0x00447FD0` | `CSF_Manager` | `170511` | 13 | `world` | Find 2-slot SF entry matching a2 and trigger fade/expire via sub_447F30 |
| `0x0044E430` | `Character::Fixture` | `173914` | 13 | `world` | Return first active fixture state slot index 0..4 from this[1140]+80 |
| `0x0045CB20` | `CTrap` | `181619` | 13 | `world` | Scans actor race/slot byte table (+1144+80) for indices 0..4 and returns the first active slot index. |
| `0x00463D90` | `CItemData` | `185523` | 13 | `data` | Linearly searches item data's effect/class array (+165, count at +164) for matching byte a2. |
| `0x005E18A0` | `` | `389223` | 13 | `world` | Quest objective type-15 checker (this[32*i + 16] == 15) not yet ported |
| `0x00457680` | `CPlayerProc` | `178773` | 12 | `render` | Broadcast vtable+92(a2, a3) across all 11 active CPlayerProc part slots |
| `0x00457700` | `CPlayerProc` | `178785` | 12 | `render` | Broadcast sub_457770 tint/lighting sync across all 11 active CPlayerProc part slots |
| `0x004577A0` | `CPlayerProc` | `178803` | 12 | `render` | Broadcast vtable+100(a2) alpha/fade across all 11 active CPlayerProc part slots |
| `0x00457820` | `CPlayerProc` | `178815` | 12 | `render` | Broadcast vtable+52(a2) set-render-flag across all 11 active CPlayerProc part slots |
| `0x004578A0` | `CPlayerProc` | `178827` | 12 | `render` | Broadcast vtable+56(a2) clear-render-flag across all 11 active CPlayerProc part slots |
| `0x00459640` | `CUnitProc` | `179831` | 12 | `render` | Broadcast vtable+92(a2, a3) across all 7 active CUnitProc MAU part slots |
| `0x004596C0` | `CUnitProc` | `179843` | 12 | `render` | Broadcast sub_457770 tint/lighting sync across all 7 active CUnitProc MAU part slots |
| `0x00459730` | `CUnitProc` | `179855` | 12 | `render` | Broadcast vtable+100(a2) alpha/fade across all 7 active CUnitProc MAU part slots |
| `0x004597B0` | `CUnitProc` | `179867` | 12 | `render` | Broadcast vtable+52(a2) set-render-flag across all 7 active CUnitProc MAU part slots |
| `0x00459830` | `CUnitProc` | `179879` | 12 | `render` | Broadcast vtable+56(a2) clear-render-flag across all 7 active CUnitProc MAU part slots |
| `0x005CC060` | `` | `378963` | 12 | `ui` | Scrolling notice/tip ticker segment width accumulator (dword_27BB988) not yet ported |

## Residual Unclassified TODOs

- `0x0044E750` (50L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:174028`, disp=``)
- `0x00465080` (32L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:186116`, disp=``)
- `0x00465220` (17L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:186191`, disp=``)
- `0x004A9780` (45L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:225103`, disp=``)
- `0x004A9940` (104L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:225148`, disp=``)
- `0x004A9E20` (36L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:225293`, disp=``)
- `0x004B2DF0` (40L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:230582`, disp=``)
- `0x004B31E0` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:230741`, disp=``)
- `0x004B3360` (39L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:230791`, disp=``)
- `0x004B4010` (13L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:231140`, disp=``)
- `0x004B5B30` (10L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:232048`, disp=``)
- `0x004B5ED0` (33L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232201`, disp=``)
- `0x004B5FD0` (37L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232234`, disp=``)
- `0x004B67A0` (53L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232483`, disp=``)
- `0x004B68A0` (39L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232536`, disp=``)
- `0x004B6B90` (44L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232624`, disp=``)
- `0x004B7100` (57L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232842`, disp=``)
- `0x004B7410` (59L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:232941`, disp=``)
- `0x004B8EE0` (55L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:233962`, disp=``)
- `0x004B9050` (42L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234040`, disp=``)
- `0x004B9740` (99L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234318`, disp=``)
- `0x004B9A30` (38L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234417`, disp=``)
- `0x004B9B90` (75L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234465`, disp=``)
- `0x004B9E50` (40L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234566`, disp=``)
- `0x004BA2A0` (62L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234692`, disp=``)
- `0x004BA8D0` (19L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:234944`, disp=``)
- `0x004BA960` (48L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:234970`, disp=``)
- `0x004BABF0` (52L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:235025`, disp=``)
- `0x004BADC0` (46L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:235077`, disp=``)
- `0x004BBAF0` (58L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:235464`, disp=``)
- `0x004BBC60` (52L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:235522`, disp=``)
- `0x004BC480` (31L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:235790`, disp=``)
- `0x004BC980` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:235982`, disp=``)
- `0x004BCA10` (13L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:235997`, disp=``)
- `0x004BD0B0` (16L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:236223`, disp=``)
- `0x004BD9D0` (22L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:236490`, disp=``)
- `0x004BE0E0` (17L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:236679`, disp=``)
- `0x004BE280` (34L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:236708`, disp=``)
- `0x004BE370` (36L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:236742`, disp=``)
- `0x004BE440` (93L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:236778`, disp=``)
- `0x004BE760` (72L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:236878`, disp=``)
- `0x004BF910` (78L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:237441`, disp=``)
- `0x004BFB80` (80L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:237525`, disp=``)
- `0x004FFAA0` (46L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:275720`, disp=``)
- `0x00503F10` (56L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:278159`, disp=``)
- `0x00505630` (48L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:278947`, disp=``)
- `0x0050EA40` (40L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:284124`, disp=``)
- `0x0050EB40` (53L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:284164`, disp=``)
- `0x0050ECA0` (34L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:284217`, disp=``)
- `0x0050ED80` (30L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:284251`, disp=``)
- `0x0050EEC0` (36L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:284304`, disp=``)
- `0x0051F940` (35L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:293849`, disp=``)
- `0x0051FB70` (27L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:293920`, disp=``)
- `0x0051FEC0` (33L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:294032`, disp=``)
- `0x0051FF90` (27L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:294065`, disp=``)
- `0x0052AB70` (49L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300074`, disp=``)
- `0x0052AD40` (78L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300123`, disp=``)
- `0x0052AF50` (31L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300201`, disp=``)
- `0x0052AFD0` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300232`, disp=``)
- `0x0052B1A0` (33L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300286`, disp=``)
- `0x0052B4A0` (38L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300342`, disp=``)
- `0x0052B990` (24L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300547`, disp=``)
- `0x0052BA20` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300571`, disp=``)
- `0x0052BBA0` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300634`, disp=``)
- `0x0052BDE0` (29L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300718`, disp=``)
- `0x0052BF30` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:300776`, disp=``)
- `0x0052BFD0` (31L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:300808`, disp=``)
- `0x005481E0` (64L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:314786`, disp=``)
- `0x00548610` (44L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:314953`, disp=``)
- `0x00548770` (79L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:315007`, disp=``)
- `0x00548950` (50L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:315086`, disp=``)
- `0x0054CAC0` (27L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:317189`, disp=``)
- `0x0054CF30` (33L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:317371`, disp=``)
- `0x0054DF20` (42L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:317976`, disp=``)
- `0x0054EA10` (62L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:318402`, disp=``)
- `0x0054EB60` (34L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:318464`, disp=``)
- `0x0057D590` (45L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:345100`, disp=``)
- `0x0057DB30` (40L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:345318`, disp=``)
- `0x0057E8F0` (68L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:345805`, disp=``)
- `0x005818D0` (20L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:347637`, disp=``)
- `0x00581A40` (43L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:347693`, disp=``)
- `0x00581CA0` (42L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:347779`, disp=``)
- `0x00581E00` (43L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:347837`, disp=``)
- `0x00582570` (34L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:348134`, disp=``)
- `0x00582A30` (50L, `MEDIUM_31_120`, `GAME_CORE_NET_UI`, `.c:348282`, disp=``)
- `0x005D6F30` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384762`, disp=``)
- `0x005D7120` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384818`, disp=``)
- `0x005D7310` (20L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384883`, disp=``)
- `0x005D73D0` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384903`, disp=``)
- `0x005D7540` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384942`, disp=``)
- `0x005D75C0` (26L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:384968`, disp=``)
- `0x005D7670` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385000`, disp=``)
- `0x005D7710` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385021`, disp=``)
- `0x005D77B0` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385042`, disp=``)
- `0x005D7850` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385063`, disp=``)
- `0x005D78F0` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385084`, disp=``)
- `0x005D7A10` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:385120`, disp=``)
- `0x005DAD10` (28L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:386366`, disp=``)
- `0x005DC470` (15L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:386960`, disp=``)
- `0x005DC7A0` (17L, `SMALL_9_30`, `GAME_CORE_NET_UI`, `.c:387005`, disp=``)
