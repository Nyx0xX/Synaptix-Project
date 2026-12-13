# IDA_WAVE8_FULL_SWEEP.md — 10-Way Parallel Full Sweep Results

- **Validated New `VERIFIED` Claims:** 534
- **Validated New `SKIPPED` Claims:** 242
- **Validated New `NON_GAMEPLAY_RANGES`:** 35
- **Total Newly Accounted (Direct):** 776
- **Validator Drops (Zero-FP Gate):** {'not_todo': 0, 'dup': 23, 'bad_sym': 0, 'bad_domain': 69, 'fp_skip': 8}
- **Unported Gameplay Gaps Identified:** 188

## Concrete Unported Gameplay Gaps for Wave 8

| Address | Native Class | `.c` Line | Lines | Module | Summary |
|---|---|---:|---:|---|---|
| `0x008DE7F0` | `BSPWallPathfinder` | `761085` | 125 | `world/BspCollision.cpp` | Multi-waypoint .ebp wall pathfinder entry + string-pulling shortcut simplification: computes up to 8 intermediate corners (clamped by 200u walk-around probe) around collision walls; BspCollision only has single-step CanGoThere/SlideMove (pair with sub_8DD690 L760237, sub_8DDC20 L760542, sub_8DE080 L760757, sub_8DE5D0 L760930). |
| `0x008DE080` | `BSPWallPathfinder` | `760757` | 173 | `world/BspCollision.cpp` | Recursive wall-corner graph search (capped with 'pathfinder stack overflow') finding valid detour paths around intersecting .ebp wall quads for sub_8DE7F0. |
| `0x008A0EF0` | `CR3Bsp` | `717592` | 178 | `assets/map/BspEbpQueries.cpp` | Exact per-point BSP face lightmap & vertex-color sampler: projects world (x,y,z) onto the floor triangle underneath, computes barycentric lightmap UVs and blends <map>Lgt.r3t texels + vertex colors (x64 QueryBspLightingAtPoint currently only averages leaf vertices). |
| `0x0089F770` | `CR3Bsp` | `716540` | 308 | `assets/map/BspEbpQueries.cpp` | Barycentric lightmap UV (lgt_uv) & normal interpolator over BSP triangle vertices under a world point (paired with sub_89FEB0 L716848 340L vertex-color & alpha interpolator and sub_8E1DB0 L763507 0.65*rgb+25.5 entity ground light bake). |
| `0x008E2470` | `CAniObject` | `763888` | 87 | `render/scene/SceneMapLoader.cpp` | Event-triggered BSP animated object state machine (0x2000 event flag doors/gates/bridges): sub_8E22C0 (L763812) & sub_8E2370 (L763849) drive states 0/2/4/5 forward/reverse playback and freeze at end frames, while sub_8E2470 samples interpolated bone transform; SceneMapLoader currently evaluates objMatrices once statically. |
| `0x0089AC00` | `CR3Sky` | `713345` | 322 | `render/scene/SceneCameraAndZones.cpp` | Rayleigh/Mie atmospheric scattering solver and 17x17 hemisphere ambient sky integrator producing dynamic day/night directional sun color, hemisphere ambient, and fog color driven by time-of-day flt_29109FC (paired with sub_8B3270 L730375 & sub_8B3620 L730539 sky entity update/draw). |
| `0x008BEF40` | `RTMovie` | `738154` | 1037 | `assets/map/R3eCamRpkParser.cpp` | Full RTMovie .cam cutscene script player: binds named character actors ('BODY'/'Bip01'), triggers sub-tracks, effect1/effect2 spawns, sound cues, and camera splines across multi-cut sequences (x64 ParseCam parses .cam keyframes, missing cutscene entity/effect orchestration sub_8BDA70 L737233 & sub_8BE550 L737799). |
| `0x008B61E0` | `CR3Render` | `732089` | 47 | `app/play/PlaySessionEvents.cpp` | 1D Perlin/value noise camera/screen quake offset generator decayed over active shake duration and strength (not yet hooked into PlayCamera::ComputeEye/ComputeViewProj). |
| `0x008D5730` | `CLevel` | `754212` | 109 | `render/scene/SceneMapLoader.cpp` | Seamless 3x3x3 world block (.wld) neighbor streaming loader (sub_8D5730) managing CInstanceNode cell transitions when player crosses zone chunk boundaries. |
| `0x008CE170` | `CEntity` | `747835` | 414 | `render/scene/SceneEffectMeshes.cpp` | Entity self-shadow / dynamic light projection / multi-pass alpha-sorted mesh & effect-entity renderer (handles flags 0x8000, gradient tint, bone attachments, and additive passes beyond basic SceneEffectMeshes). |
| `0x00900A10` | `R3Engine::CPathFinder` | `784677` | 124 | `world/BspCollision` | Multi-hop collision-wall pathfinder (sub_900A10 + recursive edge search sub_900310 c:784325 L197 + line-of-sight waypoint smoother sub_900800 c:784522 L155 + wall hit sub_8FF4A0 c:783574 L252); handles click-to-move navigation around BSP collision walls up to depth 10 / 200 units, whereas x64 only has single-step SlideMove. |
| `0x008F6890` | `CParticle` | `776551` | 198 | `render/BatchedVfxRenderer` | Full CParticle emission-rate accumulator, per-particle lifetime/physics update, jitter/attractor interpolation, and bone-attached multi-emitter update (sub_8F5070 c:775542 L308, sub_008F5910 c:775850 L130, sub_8F7480 c:777059 L91) for up to 3 particle emitters + 1 mesh effect per character bone. |
| `0x008F5EE0` | `R3Engine::CParticleList` | `776181` | 149 | `assets/misc/EffRegistryParser` | INI-based PARTICLE_INFO/MAXPARTICLE/PARTICLE%d loader (with SCALEX/Y/Z, ABSAXIS) and paired ENTITY_INFO/MAXENTITY/ENTITY%d loader (sub_8F6240 c:776330 L155, with ROTX/Y/Z) registering indexed particle and entity-effect templates. |
| `0x00913AC0` | `MeshEffect` | `797978` | 821 | `assets/misc/EffRegistryParser` | MeshEffect script parser (EFFECT/SETOBJECT/SETTEXTUREPATH/SETTEXTURE1/SETTEXTUREWAVEFF1/SETBLENDFACTOR) and binary EFFECTEXPORTDATA1 loader (sub_9137B0 c:797875 L103, sub_915180 c:798969 L45) for animated mesh VFX descriptors. |
| `0x00923AD0` | `R3Engine::CCharacterMgr` | `809535` | 95 | `assets/ModelFiles` | Per-triangle UV-space Tangent/Bitangent/Normal (TBN) basis computation for normal-mapped / bump-mapped character and armor meshes. |
| `0x00924030` | `R3Engine::CCharacterMgr` | `809758` | 140 | `assets/SkeletalPose` | Cross-skeleton blend parent bone resolution (FindBlendParent, plus multi-mesh sub_924EF0 c:810497 L148) and 0.2s animation cross-fade/blend-reset state handler (sub_91A3B0 c:802598 L74). |
| `0x008F98C0` | `CPlanetLevel` | `779195` | 157 | `world/PlanetWar` | Seamless PlanetWar zone streaming engine (CPlanetLevel/CPlanetZoneNode: .wld/.ins/.Pla/.spt/.ASE parsers, -SeamlessMapIndex helper objects, and multi-zone BSP/EBP/sky streaming in sub_8FCD50 c:781762 L118, sub_903AB0 c:786667 L229, sub_904250 c:786903 L108). |
| `0x00922AA0` | `R3Engine::CShaderMgr` | `808825` | 90 | `render/ShaderCompile` | Encrypted .sho shader file loader (XOR key table &unk_B1A260 period 0x89) splitting [vertex shader], [pixel shader], and //fx shader// blocks. |
| `0x00640C30` | `CGUIHotKeyBoard` | `436557` | 252 | `ui` | Full multi-belt (4-belt x 10-slot + function keys) drag-and-drop hotbar & keybind board; UiSystem currently only supports a single 10-slot F1-F10 bar. |
| `0x00735290` | `CGUIAutoTakeItemWindow` | `540030` | 178 | `ui` | Auto-Loot per-category item grade/type filter checkbox window; UiSecurityAndShopWindows currently exposes only a single boolean toggle. |
| `0x0065AA40` | `GUI::CashShop::CGUICashSetPlusEventWindow` | `447678` | 177 | `ui` | Cash Shop Set-Plus bundle bonus event window selection & claim handler; unported in UiSecurityAndShopWindows.cpp. |
| `0x006901E0` | `CGUISkillForceQueue` | `469835` | 168 | `ui` | Skill/Force queue duration countdown, expiry blink & active buff icon refresh loop. |
| `0x00717DC0` | `CGUIPatriarchRegWindow` | `527798` | 151 | `ui` | Patriarch/Archon candidacy registration window with class-group tabs & Dalant fee validation. |
| `0x00714140` | `CGUIMacroBehavior::GroupBox` | `526143` | 147 | `ui` | Interactive Behavior Macro editor slot drag-drop & skill/action chain binding; UiSocialWindows only has static RUN buttons. |
| `0x0065B630` | `GUI::CashShop::CGUICashShopBasketWindow` | `448027` | 142 | `ui` | Cash Shop multi-item shopping basket layout & total cash price computation; unported in UiSecurityAndShopWindows.cpp. |
| `0x006711F0` | `CGUITrunkForgetPasswd` | `457393` | 142 | `ui` | Bank/Trunk password reset dialog with security hint prompt & password confirmation inputs. |
| `0x006777B0` | `CGUIVendingItemWindow` | `459856` | 140 | `ui` | Personal Vending Machine / UTS multi-slot item rack layout & slot management. |
| `0x006C1080` | `CGUIEventWindow` | `489131` | 139 | `ui` | In-game Event schedule & reward claim window handler; only a generic button exists in UiPoliticsAndEventWindows.cpp. |
| `0x006EBB20` | `CGUIMissionStateWin` | `508290` | 139 | `ui` | Battle Dungeon / Mission objective & kill-count state tracker HUD. |
| `0x0068E0D0` | `CGUISkillForceQueue` | `469004` | 138 | `ui` | Skill/Force active buff & cast queue slot allocation/initialization. |
| `0x006EC9D0` | `CGUIBattleScene` | `508658` | 134 | `ui` | Chip War / Battle Dungeon timed fade-in/hold/fade-out announcement scene banner. |
| `0x00734280` | `CGUILCBRankingWindow` | `539623` | 134 | `ui` | LCB level-bracket PvP/guild ranking window layout & row formatting. |
| `0x0065D0F0` | `GUI::CashShop::CGUICashLimitedEditionWindow` | `448676` | 133 | `ui` | Cash Shop Limited Edition timed stock window layout & availability display. |
| `0x00683300` | `CGUIItemCombineResultWindow` | `464333` | 132 | `ui` | Item Combine / Hero Combine result preview window layout with candidate outcome slots. |
| `0x006C4450` | `CGUILockCreate` | `491006` | 129 | `ui` | 2nd-password creation dialog with PIN keypad, confirm box & security hint selector. |
| `0x0063CC60` | `CGUILinkWindow` | `434902` | 126 | `ui` | Item/Skill Link quick-bar layout & responsive width scaling (>=1024px). |
| `0x00684160` | `CGUIItemCombineResultWindow` | `464647` | 126 | `ui` | Item Combine result selection & confirm/cancel action handler. |
| `0x00719BE0` | `CGUIPatriarchVoteWindow` | `528579` | 120 | `ui` | Patriarch election voting window with candidate list, vote tally & ballot cast. |
| `0x00659980` | `GUI::CashShop::CGUICashSetPlusEventWindow` | `447262` | 112 | `ui` | Cash Shop Set-Plus bundle bonus event window layout & reward tier display. |
| `0x00656100` | `GUI::CashShop::CGUICashItemBaseBoard` | `445677` | 98 | `ui` | Cash Shop <br> HTML-tagged item description & buff summary parser. |
| `0x006C5FC0` | `CGUILockForgetPasswd` | `491619` | 98 | `ui` | 2nd-password recovery/forget dialog with security hint question verification. |
| `0x0072F360` | `GUI::PatriarchTaxDistributionContainer` | `537724` | 98 | `ui` | Patriarch race tax pool distribution breakdown across 5 council tiers. |
| `0x0068FDB0` | `CGUISkillForceQueue` | `469698` | 95 | `ui` | Skill/Force queue right-click buff cancel & slot interaction handler. |
| `0x0065CA30` | `GUI::CashShop::CGUICashShopBasketWindow` | `448493` | 92 | `ui` | Cash Shop basket checkout / remove / gift event handler. |
| `0x00715D20` | `CGUIMacroPotion::GroupBox` | `526953` | 86 | `ui` | Interactive Potion Macro editor HP/FP/SP slider threshold & slot binding. |
| `0x006F3F40` | `CGUIUnitTuningWindow` | `511736` | 84 | `ui` | Bellato MAU 6-slot tuning layout/cost & part slot binding (Head/Upper/Lower/Arms/Shoulder/Back, weapon/ammo); completely unported in UiEndgameWindows.cpp. |
| `0x00714FA0` | `CGUIMacroChatting::GroupBox` | `526584` | 84 | `ui` | Interactive Chat Macro editor 5-line auto-chat text/channel configuration. |
| `0x00727740` | `GUI::VicePatriarchNominationDialogBox` | `534069` | 84 | `ui` | Vice-Patriarch / council officer nomination dialog box. |
| `0x0066FA60` | `CGUITrunkCreate` | `456811` | 80 | `ui` | Bank/Trunk password creation field focus & input handler. |
| `0x00722EE0` | `CGUIPostReadWindow` | `532212` | 77 | `ui` | Mail/Post read dialog showing full body, Dalant & item attachment claim/delete. |
| `0x00721300` | `CGUIPostListWindow` | `531582` | 75 | `ui` | Mail/Post inbox list selection, unread/attachment badge & open-read dispatch. |
| `0x006C54A0` | `CGUILockLogin` | `491365` | 74 | `ui` | 2nd-password login unlock dialog with masked PIN input & attempt limit. |
| `0x00679960` | `CGUIVendingItemWindow` | `460538` | 67 | `ui` | Personal Vending Machine item registration & Dalant price confirmation handler. |
| `0x006F1D80` | `CGUIUnitTuningWindow` | `511173` | 66 | `ui` | Bellato MAU 6-slot part/weapon tuning window teardown & state reset. |
| `0x00676EF0` | `CGUIVendingMachineRegDialogBox` | `459637` | 63 | `ui` | UTS/Vending item price input dialog formatting & numeric validation. |
| `0x0066FD40` | `CGUITrunkCreate` | `456897` | 61 | `ui` | Bank/Trunk password creation validation & mismatch check. |
| `0x007270A0` | `GUI::PatriarchShoutWindow` | `533886` | 61 | `ui` | Archon race-wide shout broadcast input & cooldown/cost handler. |
| `0x007291A0` | `GUI::PatriarchMemberManagementContainer` | `534826` | 60 | `ui` | Patriarch council member roster & online/slot count container. |
| `0x006F0DC0` | `CGUIUnitStoreWindow` | `510682` | 59 | `ui` | Bellato MAU Unit Store frame catalog & key purchase layout; unported in UiEndgameWindows.cpp. |
| `0x006569A0` | `GUI::CashShop::CGUICashItemBuyBoard` | `445882` | 56 | `ui` | Cash Shop item purchase confirmation dialog layout & price/quantity breakdown. |
| `0x00725AB0` | `GUI::PatriarchWindow` | `533321` | 56 | `ui` | Archon/Patriarch management console main window & council status header. |
| `0x006F1660` | `CGUIUnitStoreWindow` | `510925` | 53 | `ui` | Bellato MAU Unit Store buy/sell frame action handler. |
| `0x00750E10` | `CGUIDailyToolIndexWindow` | `553117` | 49 | `ui` | Daily Reward & Supply Box claim click dispatch. |
| `0x00724D40` | `CGUIPostWriteWindow` | `532937` | 48 | `ui` | Mail/Post compose dialog with recipient, subject, body, Dalant & item attachment send. |
| `0x007311B0` | `GUI::PatriarchTaxRateAdjustmentContainer` | `538329` | 48 | `ui` | Patriarch race tax rate adjustment slider & confirmation container. |
| `0x006C6DC0` | `CGUILockChangePasswd` | `491921` | 45 | `ui` | 2nd-password change validation & packet trigger handler. |
| `0x00659130` | `GUI::CashShop::CGUICashShopWindow` | `446989` | 44 | `ui` | Cash Shop mouse/tab/category filter event handler. |
| `0x006F6E40` | `CGUIUnitTuningWindow` | `513040` | 43 | `ui` | Bellato MAU tuning preview & stat/durability render update. |
| `0x00674E80` | `CGUIChangePasswd` | `458794` | 42 | `ui` | Bank/Trunk password change validation & mismatch check. |
| `0x00750B60` | `CGUIDailyToolIndexWindow` | `553002` | 38 | `ui` | Daily Reward & Supply Box animated tool icon binding. |
| `0x00622D00` | `TooltipFormatter` | `422563` | 250 | `ui` | Item special option / talic / upgrade effect modifier formatter (20+ stat effects: HP%/FP%/SP%, Attack%/Def%, Crit, Dodge, Vampire, MoveSpeed, Range, CastSpeed) not yet expanded in UiSystem::FormatItemTooltip. |
| `0x006237A0` | `TooltipFormatter` | `422813` | 193 | `ui` | Skill/Force effect modifier string formatter for active ability tooltips beyond basic weapon/armor stats. |
| `0x00624590` | `TooltipFormatter` | `423253` | 231 | `ui` | Equipment upgrade/talic/elemental bonus stat line formatter for multi-slot gear comparison tooltips. |
| `0x00629AD0` | `TooltipFormatter` | `425487` | 146 | `ui` | MAU / Unit Frame & Part tooltip formatter (HP gauge, part defense/attack, ammo capacity, booster, pulling/repair fee) missing from UiSystem::FormatItemTooltip. |
| `0x0062B5C0` | `TooltipFormatter` | `426331` | 218 | `ui` | Full SkillForce.edf ability tooltip formatter (mastery tier, FP/SP cost, cast time, cooldown, range, effect lines); CombatSystem::FormatAbilityTooltip currently only has hardcoded F1..F10 placeholders. |
| `0x0062C4D0` | `TooltipFormatter` | `426854` | 130 | `ui` | Animus / Guard Tower / Trap tooltip formatter (level, HP/FP, attack, summon/deploy requirements). |
| `0x0062F560` | `TooltipFormatter` | `428261` | 174 | `ui` | Rich-text <font color=...> and </font> markup parser for colored UI tooltip lines and localized item/quest descriptions. |
| `0x0063A140` | `CGUIAuxiliaryEquipmentBoard` | `433840` | 177 | `ui` | Active auxiliary consumable/charm/amulet HUD icon slot strip (inserts/updates active charm items and durations on HUD). |
| `0x0064B9D0` | `CGUIInventoryWindow` | `441315` | 127 | `ui` | RestoreBagWindowPositions unpacking dwInven + dwInvenWindow[5] bitfields from [3,45] _linkboard_download_result_zocl to restore 5 bag sub-window positions and open states. |
| `0x0067C9B0` | `CGUIVendingMachineWindow` | `461485` | 205 | `ui` | UTS/Auction House category & level-bracket (1-20, 21-30, 31-40, 41-50, 51-60, 61-80) dynamic filter combo builder in BuildEconomyWindowsQuads. |
| `0x0068EB00` | `CGUISkillForceQueue` | `469279` | 72 | `ui` | Active Skill/Force buff queue icon insertion, race/type slot routing, and buff timer binding on HUD. |
| `0x0068F660` | `CGUISkillForceQueue` | `469529` | 84 | `ui` | Active Skill/Force buff queue compact/reflow and buff expiration cleanup synced with CombatSystem::ActiveBuffs. |
| `0x007499E0` | `GlobalNameValidator` | `548933` | 114 | `ui/windows/UiLobby.cpp` | Character & guild name validation and reserved-word filter checking [], GM, X2, GAMEMASTER, ODIN, RISINGFORCE and localized banned prefix IDs 1225..1233 (not yet enforced in CharCreateForm::IsValid). |
| `0x00789FC0` | `CPurifier` | `577654` | 78 | `core/Text.cpp` | Chat and character-name profanity filter parser (#Dictionary, #IgnoringLetter, #PurifiedLetter, #PurifyLevel, #InvalidName) currently unported in x64. |
| `0x00728330` | `PatriarchSanctionManagementContainer / VicePatriarchNominationDialogBox` | `534378` | 162 | `ui/windows/UiPoliticsAndEventWindows.cpp` | Dedicated Patriarch/Archon sanction (chat/wanted), vice-archon nomination, and GuildFindDialogBox candidate/guild search UI row population and validation. |
| `0x00755570` | `CEntityPartIniLoader` | `554977` | 130 | `assets/misc/EffRegistryParser.cpp` | Multi-part entity INI parser ([ENTITY_INFO] MAXENTITY, [ENTITY%d] INDEX/ENTITY/SCALEX/Y/Z/ABSAXIS/ROTX/Y/Z), distinct from Chef/Particle.INI [PARTICLEn]. |
| `0x0075A130` | `CLevel` | `557591` | 83 | `assets/map/BspEbpParser.cpp` | BSP vs MapTable node/leaf/entity/sound-entity parity validation and zone load time-of-day clock sync (sub_75A510 .c:557674). |
| `0x00778F50` | `CEffectEntityMaterial` | `570481` | 220 | `assets/misc/MstMaterialParser.cpp` | Effect entity material-layer animation script parser (layer, map_name, uv_scroll_u, uv_scroll_v, uv_scale, uv_scale_speed, uv_scale_start/end) loaded by sub_778E10 (.c:570458). |
| `0x006FD7C0` | `CGUIQuestPanel / CGUINpcQuestPanel` | `515861` | 121 | `ui/windows/UiRpgWindows.cpp` | Quest reward preview builder formatting Dalant/Gold, EXP percentage (%.2f%%), contribution/PvP/race-currency rewards, and up to 6 item reward slots (also mirrored at sub_705380 .c:519170). |
| `0x0071DC70` | `CGUIAutoMiningMachineWindow` | `530243` | 71 | `ui/windows/UiEndgameWindows.cpp` | Auto-mining machine battery gauge (86400s max duration) and Dalant recharge fee formula ((1.0 - ratio) * 5000.0) plus ore inventory slot layout (sub_71C500 .c:529684). |
| `0x006F38E0` | `CGUIUnitTuningWindow` | `511635` | 101 | `ui/windows/UiEndgameWindows.cpp` | MAU hangar tuning 2-main-weapon + 8-spare/ammo slot grid layout, capacity/stat diff formatting, and repair/tuning Dalant fee rollup (sub_6F6080 .c:512640, sub_6F6400 .c:512715). |
| `0x006ECE40` | `CGUIBattleScene / CGUIMissionStateWin` | `508792` | 108 | `ui/windows/UiMapAndPvpWindows.cpp` | Battle Dungeon / Arena mission state layout, objective/kill-count progress tracking, and wave result board (sub_6EB240 .c:508033, sub_6EB850 .c:508207). |
| `0x0076F3C0` | `CMagicTrackRuntime` | `566557` | 470 | `world/CombatSystem.cpp` | Actor-attached weapon glow and skill/force magic-effect runtime playback manager syncing character/monster aura states and attached effect slots. |
| `0x0075C010` | `CLevelPortalDebugOverlay` | `558426` | 84 | `ui/windows/UiLegacyAndUtilityWindows.cpp` | Developer/GM '< Ctrl + %d > : %s ( %s )' map-portal quick-warp debug overlay listing active zone portals. |
| `0x005CC380` | `BattleDungeon` | `379047` | 113 | `data` | Loads BattleDungeon.edf dungeon gate/mission definitions (no typed BattleDungeon parser in src/data/) |
| `0x005D5920` | `CasteGrade` | `384322` | 94 | `data` | Loads CasteGrade.edf + NDCasteGradeW.edf/NDCasteGrade.edf caste/rank definitions (missing in src/data/) |
| `0x005D93B0` | `EventDrop` | `385676` | 31 | `data` | Loads EventDrop.edf event drop schedule table (missing in src/data/) |
| `0x005DA900` | `EventSound` | `386239` | 31 | `data` | Loads EventSound.edf event sound mapping table (missing in src/data/ and src/audio/) |
| `0x005DD930` | `ItemGradeUp` | `387613` | 29 | `data` | Loads ItemGradeUp.edf item grade upgrade table (missing in src/data/) |
| `0x005DDCD0` | `ItemRankUp` | `387688` | 29 | `data` | Loads ItemRankUp.edf item rank upgrade table (missing in src/data/) |
| `0x005DF4A0` | `ItemMagicEnchant` | `388330` | 18 | `data` | Loads ./DataTable/ItemMagicEnchant.edf magic enchant table (missing in src/data/) |
| `0x005DF760` | `MinerGradeUp` | `388367` | 29 | `data` | Loads MinerGradeUp.edf unmanned miner grade upgrade table (missing in src/data/) |
| `0x005DFE30` | `PatriarchEnchant` | `388532` | 67 | `data` | Loads PatriarchEnchant.edf + NDPatriarchEnchant.edf Archon/Patriarch buff table (missing in src/data/) |
| `0x005E0790` | `PeriodMission` | `388725` | 89 | `data` | Loads PERIOD_MISSION.edf + NDPERIOD_MISSION.edf periodic mission definitions (missing in src/data/) |
| `0x005E4A40` | `SpecialStore` | `390710` | 17 | `data` | Loads SpecialStore.edf special store definitions (missing in src/data/) |
| `0x00555610` | `TutorialCombat` | `322018` | 235 | `world` | Tutorial simulated attack/skill/force trigger handler (GP2_TUTORIAL) |
| `0x00558910` | `CNetworkMgr` | `323918` | 18 | `net` | InitMsg_PlayerRevivalRequest_clzo [3,37] C2S player revival request on death |
| `0x0055A640` | `CNetworkMgr` | `324816` | 29 | `net` | AccountMsg_PushCloseRequest_cllo [21,9] C2S force-disconnect duplicate login session |
| `0x0055E850` | `CNetworkMgr` | `326853` | 21 | `net` | InitMsg_ExitWorldRequest_clzo [3,41] C2S return-to-lobby/char-select request |
| `0x0055F160` | `CNetworkMgr` | `327223` | 68 | `net` | InitMsg_MacroRequest_clzo [13,36] C2S macro hotbar/chat/potion update save |
| `0x0055F3B0` | `CNetworkMgr` | `327291` | 18 | `net` | UIMsg_PatriarchShoutMsgLoadRequest_clzo [13,103] C2S patriarch notice load request |
| `0x0055F4E0` | `CNetworkMgr` | `327333` | 44 | `net` | [13,115] Patriarch candidate pledge submission with profanity filter (sub_5C4520) |
| `0x005639A0` | `CNetMsgProcessor_TransportShip` | `329885` | 122 | `net` | ShowServerErrorMessage switch mapping transport ship error codes to NDLanguage IDs |
| `0x00565370` | `CNetMsgProcessor_Dungeon` | `330849` | 128 | `net` | ShowServerErrorMessage switch mapping item/recall/dungeon error codes to NDLanguage IDs |
| `0x00568FE0` | `CNetMsgProcessor_Dungeon` | `333296` | 98 | `net` | Recall stone / guild hall warp state transition and error feedback handler |
| `0x00574080` | `CNetMsgProcessor_Unit` | `339976` | 197 | `net` | ShowServerErrorMessage switch mapping Unit/MAU error codes to NDLanguage IDs |
| `0x0057CA60` | `CNetMsgProcessor_ItemTrade` | `344687` | 303 | `net` | ShowServerErrorMessage switch mapping P2P trade/UTS error codes to NDLanguage IDs |
| `0x0057DBF0` | `CNetMsgProcessor_ItemTrade` | `345358` | 279 | `net` | Formatted 4-prefix item/trade error reason table mapped to NDLanguage IDs |
| `0x005899B0` | `CNetMsgProcessor_HSKQuest` | `352579` | 141 | `net` | ShowServerErrorMessage switch mapping Chip War / HSK error codes to NDLanguage IDs |
| `0x00594420` | `CNetMsgProcessor_Guild` | `358797` | 494 | `net` | ShowServerErrorMessage 494-line switch mapping Guild/Alliance/Battle error codes to NDLanguage IDs |
