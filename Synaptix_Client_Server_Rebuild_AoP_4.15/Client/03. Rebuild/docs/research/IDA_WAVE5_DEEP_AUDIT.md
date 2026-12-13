# Wave 5 Deep IDA Audit — Verified Gameplay Mappings, Static Library Ranges & Behavioral Edge Cases (`RF_Online_415.bin.c`)

- **Authority**: 100% directly verified against Tier-1 `Client/00. OriginalSource (IDA)/RF_Online_415.bin.c` (34,787 functions, `0x00401000..0x00BC9F35`) and cross-checked against `05. Dev_Tracks/Checklists/native_symbol_inventory.tsv` (`25,624` `TODO` / `152` `LEGACY_UNVERIFIED` before Wave 5).
- **Purpose**: Provide `@lead-qa-tsv` with verified `symbol_claims.tsv` / `apply_symbol_claims.py` entries (both implemented Wave 1–4 gameplay equivalents and `4,082` provably non-gameplay statically linked library functions), and give Wave 5 gameplay/render/audio/data/assets leads exact Tier-1 edge-case specifications.

---

## §1. Verified `0xXXXXXXXX` -> x64 `03. Rebuild/src/` Gameplay Mappings (Missing `symbol_claims.tsv` Rows)

All addresses below were directly inspected in `RF_Online_415.bin.c` and map to already-implemented x64 Wave 1–4 behaviors in `03. Rebuild/src/`. Ready for `@lead-qa-tsv` promotion to `VERIFIED` (`MODERNIZE` or `PORT`) in `symbol_claims.tsv`:

### 1.1 `CGP_MainGame` & `CGP_Tutorial` (`01_APP.md`)

| Address | Native Symbol | `.c` Line | Native Class | Verified Behavior | x64 Equivalent (`03. Rebuild/src/`) |
|---|---|---|---|---|---|
| `0x005375D0` | `sub_5375D0` | `306383` | `CGP_MainGame` | Destructor / world exit teardown | `src/app/play/PlaySession.cpp` (`PlaySession::~PlaySession`) |
| `0x0053AB20` | `sub_53AB20` | `307763` | `CGP_MainGame` | R3Engine / HUD / world frame update | `src/app/play/PlaySessionUpdate.cpp` (`PlaySession::Update`) |
| `0x0053CB40` | `sub_53CB40` | `308756` | `CGP_MainGame` | Window/options command dispatcher (`0x601..0x612`: BGM/SFX volume `sub_8A4840`/`8A4860`, gamma `wParam/10+0.8`) | `src/app/play/PlaySessionUiActions.cpp` (`PlaySession::HandleUiAction`) |
| `0x0053DA30` | `sub_53DA30` | `309238` | `CGP_MainGame` | Scene render / UI pass orchestration | `src/app/play/PlaySessionRender.cpp` (`PlaySession::Render`) |
| `0x00549700` | `sub_549700` | `315537` | `CGP_Tutorial` | Tutorial game-progress subclass ctor | `src/app/AppStateMachine.cpp` (`AppState::World`) |

### 1.2 `CAvatar`, `CPlayer`, `CCharacter`, `CNpc`, `CAnimus`, `CUnit` (`06_WORLD.md`)

| Address | Native Symbol | `.c` Line | Native Class | Verified Behavior | x64 Equivalent (`03. Rebuild/src/`) |
|---|---|---|---|---|---|
| `0x00402110` | `sub_402110` | `132352` | `CAvatar` | Local player avatar constructor & default state init | `src/world/WorldState.h` (`LocalPlayerState`) |
| `0x00402880` | `sub_402880` | `132538` | `CAvatar` | Local player avatar destructor | `src/world/WorldState.h` (`LocalPlayerState`) |
| `0x00403260` | `sub_403260` | `132842` | `CAvatar` | Avatar reset / respawn / map-change clear | `src/world/WorldSimulation.cpp` (`WorldSimulation::Reset`) |
| `0x00403B90` | `sub_403B90` | `132980` | `CPlayer` | Remote player entity constructor | `src/world/WorldState.h` (`WorldEntity`) |
| `0x00404260` | `sub_404260` | `133116` | `CCharacter` | Base actor entity constructor (shared by Player/Mob/NPC/Animus) | `src/world/WorldState.h` (`WorldEntity`) |
| `0x00406020` | `sub_406020` | `133983` | `CAvatar` | Avatar per-frame movement/action update | `src/world/WorldSimulation.cpp` (`WorldSimulation::Tick`) |
| `0x00406380` | `sub_406380` | `134098` | `CAvatar` | Avatar combat / skill / target tick | `src/world/systems/CombatSystem.cpp` (`CombatSystem::Tick`) |
| `0x00409480` | `sub_409480` | `135934` | `CAvatar` | Avatar equipment visual/stat rebuild | `src/world/systems/InventorySystem.cpp` (`InventorySystem::RecalcStats`) |
| `0x00409D10` | `sub_409D10` | `136297` | `CAvatar` | Avatar target/action state transitions | `src/world/WorldSimulation.cpp` |
| `0x00413F00` | `sub_00413F00` | `142384` | `CAvatar` | Avatar stat/mastery/class query & calculation | `src/data/tables/ClassAndQuestFormulas.cpp` |
| `0x00415930` | `sub_415930` | `143263` | `CAvatar` | Avatar buff/debuff effect sync | `src/world/systems/BuffSystem.cpp` |
| `0x00418510` | `sub_418510` | `144938` | `CAvatar` | Avatar HP/FP/SP/DP clamp & HUD sync | `src/world/sync/NetWorldSync.cpp` |
| `0x004195C0` | `sub_4195C0` | `145461` | `CAvatar` | Set EXP progress (`dwExpMicro / 1e6`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x00419840` | `sub_419840` | `145530` | `CAvatar` | Set Max HP (`[11,3]`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x00419920` | `sub_419920` | `145560` | `CAvatar` | Set Current HP (`[11,2]`, `[11,14]`) *(promotes `LEGACY_UNVERIFIED`)* | `src/world/sync/NetWorldSync.cpp` |
| `0x00419A00` | `sub_419A00` | `145590` | `CAvatar` | Set Max FP (`[11,3]`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x00419AD0` | `sub_419AD0` | `145620` | `CAvatar` | Set Current FP (`[11,2]`) | `src/world/sync/NetWorldSync.cpp` |
| `0x00419BA0` | `sub_419BA0` | `145650` | `CAvatar` | Set Max SP (`[11,3]`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x00419C80` | `sub_419C80` | `145680` | `CAvatar` | Set Current SP (`[11,2]`, `[11,12]`) *(promotes `LEGACY_UNVERIFIED`)* | `src/world/sync/NetWorldSync.cpp` |
| `0x0041A670` | `sub_41A670` | `145981` | `CAvatar` | Set Gold balance *(promotes `LEGACY_UNVERIFIED`)* | `src/world/sync/NetWorldSync.cpp` |
| `0x0041A6B0` | `sub_41A6B0` | `145994` | `CAvatar` | Set Dalant balance *(promotes `LEGACY_UNVERIFIED`)* | `src/world/sync/NetWorldSync.cpp` |
| `0x0041A7D0` | `sub_41A7D0` | `146036` | `CAvatar` | Set Contribution points (`[11,10]`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x0041A950` | `sub_41A950` | `146095` | `CAvatar` | Set PvP points (`[11,11]`, `[12,2]`) | `src/world/sync/NetWorldSyncWave4.cpp` |
| `0x0044EDF0` | `sub_44EDF0` | `174260` | `CPlayer` | Remote player frame update & equipment sync | `src/world/WorldSimulation.cpp` |
| `0x0044F2D0` | `sub_44F2D0` | `174362` | `CPlayer` | Remote player animation/action evaluation | `src/render/character/ModularCharFrame.cpp` |
| `0x004521B0` | `sub_4521B0` | `175965` | `CPlayer` | Apply 64-bit `qwStateFlag` (walk/run/dash, combat, stealth, stun, freeze, siege, aura) | `src/world/systems/WorldWave4Systems.cpp` & `WorldWave5Parity.cpp` |
| `0x00452F50` | `sub_452F50` | `176308` | `CPlayer` | Apply 64-bit `qwStateFlagEx` (weapon/armor/hero aura tiers `0..4`) | `src/world/systems/WorldWave4Systems.cpp` & `ModularCharFrame.cpp` |
| `0x0045FED0` | `sub_45FED0` | `183403` | `CNpc` | NPC actor constructor | `src/world/WorldState.h` (`EntityKind::Npc`) |
| `0x004601B0` | `sub_4601B0` | `183471` | `CNpc` | NPC actor destructor | `src/world/WorldState.h` (`EntityKind::Npc`) |
| `0x00457B40` | `sub_457B40` | `178890` | `CUnitProc` | MAU Unit runtime controller constructor | `src/world/systems/WorldWave2Systems.cpp` (`UnitSystem`) |
| `0x004680F0` | `sub_4680F0` | `187899` | `CUnitItem` | MAU Unit key/item state | `src/world/systems/WorldWave2Systems.cpp` (`UnitSystem`) |
| `0x0048A5C0` | `sub_48A5C0` | `207409` | `CAnimusBoard` | Animus summon board constructor | `src/world/systems/WorldWave2Systems.cpp` (`SummonSystem`) |
| `0x00522EE0` | `sub_522EE0` | `295913` | `CTargetMgr` | Target selection manager ctor (owns `CGUISelectedMobInfoWin` + reticle) | `src/world/systems/CombatSystem.cpp` & `src/ui/UiHud.cpp` |
| `0x007722C0` | `sub_7722C0` | `567988` | `CEffectHelper` | Entity bone/socket world-position resolver (`Bip01 R/L Hand`, `Bip01 R/L Foot`, `BBX` top, nameplate `1.3×`) | `src/assets/SkeletalPose.cpp` |

### 1.3 `CBoardManager` & Gameplay Boards (`06_WORLD.md` / `08_UI.md`)

| Address | Native Symbol | `.c` Line | Native Class | Verified Behavior | x64 Equivalent (`03. Rebuild/src/`) |
|---|---|---|---|---|---|
| `0x004F6DA0` | `sub_4F6DA0` | `270986` | `CBoardManager` | Central board manager constructor (allocates drag/hover item slots & board table) | `src/ui/UiSystem.cpp` (`UiSystem`) |
| `0x004F6F30` | `sub_4F6F30` | `271045` | `CBoardManager` | Board manager destructor | `src/ui/UiSystem.cpp` (`UiSystem`) |
| `0x004F8FA0` | `sub_4F8FA0` | `271831` | `CBoardManager` | Board lookup by index (`0`=Inv, `1`=Equip, `5`=Trunk, `6`=Link, `9`=Shop, `0xA`=P2P, `0xB`=Ore, `0xD`=Animus, `0x13`=Quest, `0x1B/1C`=UTS, `0x1D`=Guild, `0x28`=CashShop) | `src/ui/UiSystem.cpp` |
| `0x004F9D10` | `sub_4F9D10` | `272266` | `CBoardManager` | Transaction-pending input lock flag (`0`=unlock, `1`=lock) | `src/ui/UiSystem.cpp` |
| `0x00481940` | `sub_481940` | `202253` | `COreProcBoard` | Ore processing board constructor | `src/world/systems/WorldWave3Economy.cpp` |
| `0x0049D000` | `sub_49D000` | `217981` | `CNpcQuestBoard` | NPC quest-giver board constructor | `src/world/systems/WorldWave4Systems.cpp` |
| `0x004B22F0` | `sub_4B22F0` | `230197` | `CPlayerTradeBoard` | P2P Trade board constructor | `src/world/systems/WorldWave3Economy.cpp` |
| `0x004B48F0` | `sub_4B48F0` | `231399` | `CShopTradeBoard` | NPC Store board constructor | `src/world/systems/WorldWave4Systems.cpp` |
| `0x004B8630` | `sub_4B8630` | `233650` | `CUnitStorehouseBoard` | MAU Storehouse board constructor | `src/world/systems/WorldWave2Systems.cpp` |
| `0x004B92B0` | `sub_4B92B0` | `234169` | `CUnitTuningBoard` | MAU Tuning board constructor | `src/world/systems/WorldWave2Systems.cpp` |
| `0x004EC840` | `sub_4EC840` | `264821` | `CMacroBoard` | Macro (`F1..F10`) board constructor | `src/core/MacroConfig.cpp` |
| `0x004FB7A0` | `sub_4FB7A0` | `273222` | `CLinkBoard` | Hotbar 5×10 LinkBoard constructor | `src/world/systems/WorldWave4Systems.cpp` |

### 1.4 `R3Engine` (`CLevel`, Camera, Lighting, Collision, `.BBX`) (`03_ASSETS.md` / `07_RENDER.md`)

| Address | Native Symbol | `.c` Line | Native Class | Verified Behavior | x64 Equivalent (`03. Rebuild/src/`) |
|---|---|---|---|---|---|
| `0x008BC580` | `sub_8BC580` | `736408` | `R3MeshObj` | Load model + `.BBX` bounds (fallback `sub_919F60`) + Z-up -> Y-up swap | `src/assets/SkeletalPose.cpp` |
| `0x008CFC40` | `sub_8CFC40` | `748940` | `CLevel` | Map level controller constructor | `src/assets/map/BspEbpParser.cpp` & `src/render/SceneRenderer.cpp` |
| `0x008D0F10` | `sub_8D0F10` | `750364` | `CLevel` | Map BSP/R3M/R3T/Lgt.R3T/EXT.spt load | `src/assets/map/BspEbpParser.cpp` & `src/render/scene/SceneLoader.cpp` |
| `0x008D1320` | `sub_8D1320` | `750519` | `CLevel` | Map entity/collision/portal setup | `src/assets/map/BspEbpQueries.cpp` |
| `0x008D1A80` | `sub_8D1A80` | `750797` | `CLevel` | Map frame draw & sky/water/entity pass | `src/render/scene/SceneDraw.cpp` |
| `0x008FA440` | `sub_8FA440` | `779708` | `CPlanetLevel` | Planet/World map level variant | `src/render/SceneRenderer.cpp` |
| `0x00919C10` | `sub_919C10` | `802296` | `R3Mesh` | `.BBX` bounding-box loader wrapper (calls `sub_924380`) | `src/assets/SkeletalPose.cpp` |
| `0x00919F60` | `sub_919F60` | `802461` | `R3Mesh` | Mesh vertex AABB fallback computation | `src/assets/SkeletalPose.cpp` |
| `0x00924380` | `sub_924380` | `809966` | `R3Mesh` | Binary `.BBX` reader (`256B` header + `12B` max + `12B` min) | `src/assets/SkeletalPose.cpp` |

### 1.5 Core `CGUI*` Window Constructors & Dispatchers (`08_UI.md`)

| Address | Native Symbol | `.c` Line | Native Class | Verified Behavior | x64 Equivalent (`03. Rebuild/src/`) |
|---|---|---|---|---|---|
| `0x005E50B0` | `sub_5E50B0` | `390853` | `CGUIDebuggingWin` | Debug overlay console (`200×400`, bg `0x70452233`) | `src/ui/windows/UiLegacyAndUtilityWindows.cpp` |
| `0x00631470` | `sub_631470` | `429187` | `CGUIWindow` | Base UI window constructor | `src/ui/UiSystem.cpp` |
| `0x00648380` | `sub_648380` | `439843` | `CGUIEquipWindow` | Equipment window constructor | `src/ui/windows/UiInventoryWindows.cpp` |
| `0x00649F40` | `sub_649F40` | `440612` | `CGUIInventoryWindow` | 5-Bag inventory window constructor | `src/ui/windows/UiInventoryWindows.cpp` |
| `0x0064D870` | `sub_64D870` | `442129` | `CGUISelectedMobInfoWin` | Target mob nameplate/HP/grade/buffs window ctor | `src/ui/UiHud.cpp` |
| `0x0064E070` | `sub_64E070` | `442292` | `CGUISelectedMobInfoWin` | Target race/grade/boss/element/buff icons layout | `src/ui/UiHud.cpp` |
| `0x0064ECC0` | `sub_64ECC0` | `442600` | `CGUISelectedMobInfoWin` | Target difficulty stars (`0..7`) & con-color tier (`0..2`) | `src/ui/UiHud.cpp` & `src/data/tables/CombatDamageFormulas.cpp` |
| `0x00685600` | `sub_685600` | `465296` | `CGUIItemCombineWindow` | Hero combine window constructor | `src/ui/windows/UiCraftAndUpgradeWindows.cpp` |
| `0x006CD310` | `sub_6CD310` | `494587` | `CGUIMiniMapWindow` | Minimap window constructor | `src/ui/windows/UiWorldWindows.cpp` |
| `0x00709650` | `sub_709650` | `520798` | `CGUIChatWindow` | Chat window constructor | `src/ui/UiChat.cpp` |
| `0x00723AA0` | `sub_723AA0` | `532531` | `CGUIPostWriteWindow` | Mail compose window constructor | `src/ui/windows/UiSocialWindows.cpp` |

---

## §2. Verified Non-Gameplay Statically Linked Library & Boilerplate Address Ranges (`4,082` `TODO` Symbols)

All 12 ranges below were directly audited in `RF_Online_415.bin.c` with exact string, API, and RTTI proofs. None of these ranges contain RF Online gameplay logic; each capability is either obsolete (HackShield/GameGuard/IE COM/SMTP crash mailer/regional publisher bridges) or replaced natively on x64 (`WinHTTP`/DirectWrite/WIC/D3D11/XAudio2/zlib/bcrypt). Ready for deterministic `SKIPPED` (`SKIP_LEGACY` / `MODERNIZE`) rules in `apply_symbol_claims.py`:

| # | Address Range | Total Fns | Current `TODO` | Library / Subsystem | Direct Tier-1 `.c` Sampled Proofs |
|---|---|---:|---:|---|---|
| 1 | `0x00583E80..0x0058413F` | `10` | `7` | **HackShield** (`CNetMsgProcessor_HackShield` + AhnLab glue) | `0x583E80` `@L349091` `CNetMsgProcessor_HackShield::'vftable'`; replaced by SynaptixGuard |
| 2 | `0x005A36C0..0x005A38FF` | `11` | `9` | **nProtect GameGuard** (`CNetMsgProcessor_GameGuard`) | `0x5A36C0` `CNetMsgProcessor_GameGuard::'vftable'`; `0x551F40` `@L320406` `"nProtect"` |
| 3 | `0x005CC000..0x005CFFFF` | `150` | `123` | **DirectShow BaseClasses** (`CTextureRenderer`, `CBaseRenderer`) | `0x5CDC60` `@L379678` `CTextureRenderer` COM thunk; `0x5CEEF0` `@L380381` `CoCreateInstance`; `"vids"` |
| 4 | `0x005D0000..0x005D7FFF` | `263` | `205` | **Legacy Win32 IME + Embedded IE COM** (`CWebPage`, `CWebEventSink`) | `0x5D4280` `@L383490` `CWebPage::'vftable'`; `"TINTLGNT.IME"`, `"CINTLGNT.IME"`, `"about:blank"`, `"WebBrowser"` |
| 5 | `0x007B0000..0x007BFFFF` | `352` | `325` | **SMTP / DNS-MX Crash Mailer SDK** | `0x7B01D0` `@L595671` `"From: "`, `"X-Mailer: "`, `"Reply-To: "`; `0x7B2290` `@L596265` `"STARTTLS"`; `0x7B4C70` `@L597631` `"MD5ex::update"`; `0x7B6FF0` `@L598564` `"Quering MX record of domain %s"`; `0x7B9050` `@L599611` `getaddrinfo` |
| 6 | `0x007C0000..0x007CBFFF` | `54` | `54` | **Zlib 1.2.3** (static library) | `0x7C00B0` `@L603485` `compressBound` (`a1+(a1>>12)+(a1>>14)+11`); `0x7C0D50` `@L603642` `"insufficient memory"`; `0x7C41B0` `@L604561` `gz_open` `"1.2.3"`; `0x7C7100` `@L605194` `inflate` `"invalid literal/length code"` |
| 7 | `0x007CC000..0x007DDFFF` | `921` | `770` | **Regional Publisher Bridges** (`*ETCAction`, `*SupportPostMessage`, `CKorWebBrowser`, `CChiPlayTimeLimit`, Innova RU) | `0x7CF0E0` `@L608755` `CChiETCAction`; `0x7D0ED0` `@L610076` `CJapETCAction`; `0x7D57A0` `@L613208` `CKorETCAction`; `0x7CE6C0` `@L608315` `CKorWebBrowser`; `0x7DCEF0` `@L618024` `"Innova Russia Launcher Data Load"` |
| 8 | `0x007DE000..0x007EFFFF` | `386` | `349` | **Legacy HTTP Patcher / Telemetry / MD5 Uploader SDK** | `0x7DE920` `@L618915` `"get_server("`, `"http://"`; `0x7E0120` `@L619775` `"download_info::get_url()"`; `0x7E8xxx` `"md5Hash::getMD5FromFile("`; `0x7EE5D0` `@L627505` `"get_host_ip()"` |
| 9 | `0x00928000..0x009AFFFF` | `2,353` | `1,346` | **OpenSSL 0.9.8l** (full static `libeay32` + `ssleay32`) | `0x92B210` `@L814676` `"ssl2-md5"`; `0x92CE50` `@L815859` `"ssl_client"`/`"ssl_server"`; `0x938xxx` `"key expansion"`; `0x940xxx` `"OpenSSL: FATAL"`; `0x958xxx` `"X509 CRL"`/`"RSA PRIVATE KEY"`; `0x968xxx` `"RC2 part of OpenSSL 0.9.8l 5 Nov 2009"`; `0x988xxx` `"OPENSSL_ENGINES"`; `0x990xxx` `"ASN1:"` |
| 10 | `0x009B0000..0x009F7EFF` | `1,036` | `610` | **FreeType 2 + `ftgzip`** (static font rasterizer) | `0x9B0xxx` `"type1"`, `"OTTO"`, `"truetype"`; `0x9B8xxx` `"sfnt"`, `"postscript-cmaps"`; `0x9C8xxx` `"StartFontMetrics"`; `0x9D0xxx` `"/sfnts"`; `0x9D8xxx` `"eexec"`; `0x9E0xxx` `".notdef"`; `0x9F0xxx` `"unknown compression method"` (`ftgzip`) |
| 11 | `0x009F7F10..0x00A0FFFF` | `300` | `217` | **IJG `libjpeg` 6b** (static JPEG decoder/encoder) | Called directly by `sub_8EA200` (`@L768843`, `"JPEG :\nCan't open %s\n"`): `0x9F8590` `jpeg_std_error`, `0x9F7F10` `jpeg_CreateDecompress(cinfo, 62, 432)`, `0x9F8440` `jpeg_stdio_src`, `0x9F8010` `jpeg_read_header`, `0x9F7FF0` `jpeg_destroy_decompress` |
| 12 | `0x00BC0000..0x00BC9FFF` | `137` | `67` | **Static Lib / Buffer-CRT Tail (`0xBC052E..0xBC9F35`)** | `0xBC052E` `@L1003837` internal buffer/allocator helper (0 external callers from gameplay `<0x9F8000`; CRT/packer stub tail) |
| — | **TOTAL** | **6,073** | **4,082** | *(Plus `0x7F0000..0x88FFFF` `CRT_STL_THUNK` already marked = `1,985`)* | All 12 ranges verified strictly non-gameplay; adding these to `apply_symbol_claims.py` accounts for **+4,082** `TODO` functions deterministically |

> **Additional Legacy API Anchors (For Targeted Rules / Claims — DO NOT bulk-skip mixed R3Engine buckets!)**:
> - **DirectInput 8**: `0x008FE290` (`@L782704`) & `0x008FE530` (`@L782841`, `DirectInput8Create`) — localized inside R3Input; replace via Win32 RawInput/WndProc.
> - **Bink / AVI Intro Video**: `0x00548E70` (`@L315266`) & `0x00549130` (`@L315398`, `ccrinc.avi` DirectShow playback in `CGP_Title`).
> - **Apex Anti-Cheat**: `0x0055E730` (`@L326834`, `"Apex"`, `CNetMsgProcessor_Apex`).
> - **D3D8 Fixed-Function Wrapper (`R3D3dWrapper`)**: `0x008D62E0`, `0x008D6330`, `0x008D6350`, `0x008D6400` (4 `TODO` methods; already modernized via D3D11 `RenderDevice`).
> - **MSVC STL Exception Thunks (`std::bad_alloc` / `std::length_error` / `std::out_of_range`)**: ~40+ compiler-emitted `TODO` rows tagged with `native_class` in `{"std::bad_alloc", "std::length_error", "std::out_of_range", "std::ostringstream", "std::codecvt<char, char, int>"}` — safe deterministic `MODERNIZE` rule on `native_class.startswith("std::")`.

---

## §3. Critical Behavioral Edge Cases for Wave 5 Leads

### 3.1 `@lead-assets` — `.BBX` Binary Format & Z-Up -> Y-Up Axis Swap (`sub_924380` `.c:809966`, `sub_8BC580` `.c:736447..736455`)
- **Exact `.BBX` layout (`280` bytes)**:
  - `[0x000..0x0FF]` (`256B`): model name/header padding (`fread(buf, 1, 256)`).
  - `[0x100..0x10B]` (`12B`): `float max[3]` (**MAX comes FIRST** in `.BBX`!).
  - `[0x10C..0x117]` (`12B`): `float min[3]` (**MIN comes SECOND**!).
- **Axis swap**: Right after `sub_919C10` (or mesh fallback `sub_919F60` when `.BBX` is missing), `sub_8BC580` swaps **`Y` and `Z`** (`std::swap(min.y, min.z); std::swap(max.y, max.z);`) so bounds match R3Engine Y-up world coordinates! Ensure `EvaluateEntityBoundsAtTick` honors `max`-before-`min` and the Y/Z swap so 3D ray picking hits monsters, bosses, and MAUs accurately.
- **Bone sockets (`sub_7722C0` `.c:567988`)**: Right/Left Hand = `"Bip01 R Hand"` / `"Bip01 L Hand"`, Right/Left Foot = `"Bip01 R Foot"` / `"Bip01 L Foot"`, Nameplate world Y = `pos.y + scale * (maxY - minY) * 1.3f`.

### 3.2 `@lead-world` & `@lead-render` — 64-Bit CC / Stealth / Aura Status Flags (`sub_4521B0` `.c:175965`, `sub_452F50` `.c:176308`)
- **`qwStateFlag` (`[4,21]`, `[4,25]`)**:
  - `bit 0`: Run (`1`) vs Walk (`0`); `bit 26`: Dash/Boost (`mode = 2`, overrides bit 0).
  - `bit 1`: Combat (`1`) vs Peace (`0`).
  - `bit 4` + `bit 6`: **Stealth** (`0`=visible, `bit4 && !bit6` -> `1` stealthed, `bit4 && bit6` -> `2` stealthed + detected).
  - `bit 5`: **Stun** (forces action `0x50000001`, cleared via `vtable+176(1)`).
  - `bit 13`: **Siege Mode**.
  - `bit 14`: **Attack/Skill Lock** (`0x20000` flag = allowed iff bit 14 == 0).
  - `bit 15`: **Movement Lock / Stiff** (`0x40000` flag = allowed iff bit 15 == 0).
  - `bit 19`: **Freeze / Hold CC** (sets lock `2` + action `0x50000001`; releasing forces `0x10000000` idle).
  - `bit 21` & `bit 41`: **Aura Tint Override** — `bit 41` sets Green (`0xFF00FF00`) with higher priority than `bit 21` Red (`0xFFFF0000`).
  - `bit 16`/`17` + `bits 33..37`: **Patriarch / Council / Hero** badges (`10`=Patriarch, `2..6`=Council).
  - `bits 27`/`28`: **Chip Carrier**.
- **`qwStateFlagEx` (`[4,21]`, `[4,41]`)**: Three 4-bit one-hot groups (`bits 0..3`, `4..7`, `8..11`) select aura tiers `0..4` for Weapon, Armor, and Hero/Boss visual glows.

### 3.3 `@lead-world` — Potion Cooldown & Item Use Lock (`sub_47DB90` `.c:200210`)
- Native client tracks per-group potion cooldown timestamps using `timeGetTime()` (unsigned 32-bit wrap-safe subtraction `now - lastMs >= cooldownMs`), with independent cooldown buckets for `HpPotion`, `FpPotion`, `SpPotion`, `CurePotion`, and `BoosterPotion` (standard HP/FP/SP/Cure base delay `1,000 ms`, item-combine/animation lock `0xBB8` = `3,000 ms` in `sub_47DB90`). Always gate use when stunned (`bit 5`), frozen (`bit 19`), or `CBoardManager` transaction lock (`sub_4F9D10`) is active.

### 3.4 `@lead-data` & `@lead-ui` — Monster Con-Color / Difficulty Stars (`sub_64ECC0` `.c:442600`, `sub_64E070` `.c:442292`)
- `CGUISelectedMobInfoWin::sub_64ECC0` displays **`0..7` threat stars** (clamped `>7 -> 7`) and **3 subtitle color tiers** (`0xFFD9CBB4`, `0xFF6EF3F4`, `0xFF2DFF86`) alongside **`0..6` race/type icons**, **`0..10` monster grade icons**, **aggro/boss icon (`a4==1`)**, and **`0..3` elemental icons** (`Fire`, `Water`, `Terra`, `Wind`).
- For nameplate con-color (`Grey`/`Green`/`White`/`Yellow`/`Orange`/`Red`/`Purple` by `mobLevel - playerLevel`), ensure clean monotonic brackets (`<= -7` Grey, `-6..-3` Green, `-2..+1` White, `+2..+4` Yellow, `+5..+7` Orange, `+8..+11` Red, `>= +12` Purple/Skull) and clamp elemental advantage ratios (`Fire > Wind > Terra > Water > Fire`) symmetrically.

### 3.5 `@lead-ui` & `@lead-app-core` — `CGUIDebuggingWin` (`sub_5E50B0` `.c:390853`) & `CGP_MainGame` Settings (`sub_53CB40` `.c:308756`)
- Native `CGUIDebuggingWin` is a lightweight translucent dark console (`200×400` min bounds, ARGB `0x70452233` = `1883578931`), non-blocking, toggled cleanly without disturbing modal input focus.
- Native `sub_53CB40` (`0x609`/`0x610`) routes BGM & SFX gain sliders independently to `sub_8A4840` / `sub_8A4860`, and gamma (`0x611`) uses `0.8f + wParam * 0.1f`.

### 3.6 `@lead-audio` — Footsteps & `WaveList.spt` (`L561080`, `L568045`, `L720332`)
- `WaveList.spt` is loaded at boot (`sub_8A7090` / `sub_8A4C10`) under `[WaveList]` header (`@L720332`). Footstep emission anchors to `"Bip01 L Foot"` / `"Bip01 R Foot"` world positions (`sub_7722C0` cases `8`/`9`), querying underlying `.R3M`/map material surface (`Dirt`, `Stone`, `Metal`, `Water`, `Grass`).
