# Wave 6 IDA Symbol Burn-Down Audit (`RF_Online_415.bin.c` -> x64 Rebuild)

> **Source of Truth**: `00. OriginalSource (IDA)/RF_Online_415.bin.c` (34,787 functions, `0x00401000..0x00BC9F35`), cross-checked programmatically against `05. Dev_Tracks/Checklists/native_symbol_inventory.tsv`, `05. Dev_Tracks/Checklists/symbol_claims.tsv` (683 existing claims), `05. Dev_Tracks/Checklists/apply_symbol_claims.py`, and `03. Rebuild/src/`.
> **Note on source filename**: Board `#379` referenced `RFO_AoP_415/Client/RF_Online.bin_decompiled.c`, which does not exist on disk; all `.c:<line>` proofs below cite the canonical IDA decompilation `00. OriginalSource (IDA)/RF_Online_415.bin.c` (27.7 MB) matching `native_symbol_inventory.tsv::ida_line` with **0** line-number mismatches.

---

## Executive Summary & Projected Burn-Down Impact

| Metric | Wave 5 Baseline | Wave 6 Delta | Projected Post-Wave-6 |
|---|---:|---:|---:|
| Total native functions (`RF_Online_415.bin.c`) | 34,787 | — | 34,787 |
| **`VERIFIED`** | 639 | **+151** (+77 from §1, +74 from §2) | **790** |
| **`SKIPPED`** (`SKIP_LEGACY` + `MODERNIZE`) | 12,594 | **+5,703** (+45 from §1, +871 from §3.1, +4,787 from §3.2) | **18,297** |
| **`LEGACY_UNVERIFIED`** | 145 | **-145** (77 `VERIFIED`, 45 `SKIPPED`, 23 truthful `TODO`) | **0** |
| **`TODO`** | 21,409 | **-5,709** (+23 §1, -74 §2, -871 §3.1, -4,787 §3.2) | **15,700** |

### Independent Verification Gates (100% Passed)
- **§1 (`LEGACY_UNVERIFIED` -> 0)**: `145/145` addresses accounted for (`0` missing, `0` extra, `0` duplicates); `0` invalid statuses/dispositions; `77/77` `VERIFIED` file paths + symbol tokens verified verbatim on disk in `03. Rebuild/src/`; `145/145` `.c:<line>` citations verified against `native_symbol_inventory.tsv`.
- **§2 (Top RTTI Gameplay Classes)**: `74/74` unclaimed substantive `TODO` methods (`11 LARGE_GT120`, `43 MEDIUM_31_120`, `20 SMALL_9_30`, `0 TINY_LE8`, min `line_count = 9`); `0` overlap with `symbol_claims.tsv`, §1, or §3; `74/74` x64 symbols verified verbatim in `03. Rebuild/src/`; `74/74` `.c:<line>` citations verified.
- **§3 (Static Libraries & Compiler/STL Boilerplate)**: `9` new non-gameplay ranges (`871` `TODO`: `335 T / 413 S / 107 M / 16 L`) + `10` new AST/pattern rules (`4,787` non-overlapping `TODO`: `2,002 T / 2,730 S / 24 M / 31 L`) = **`5,658`** `TODO` burned down with **0** gameplay/network/asset/`.edf` false positives and **0** overlap with §1/§2.

---

## §1. Complete Classification of All 145 `LEGACY_UNVERIFIED` Rows (`LEGACY_UNVERIFIED -> 0`)

- **Total audited**: `145 / 145`
- **Breakdown**:
  - **`VERIFIED`**: **77** (`PORT`: 46, `MODERNIZE`: 31)
  - **`SKIPPED`**: **45** (`MODERNIZE`: 33, `SKIP_LEGACY`: 12)
  - **`TODO`**: **23** (`PORT`: 23 — genuinely unported gameplay/protocol/UI logic kept strictly truthful: `CNotArrangedAvatorManager` + `[1,21]`/`[1,23]`, `[1,7]` MoveoutRes, `[1,16]` ServerNotify, `[3,10]`/`[3,14]`/`[3,15]`/`[3,26]`/`[3,27]`/`[3,39]`/`[3,45]`/`[3,50]`/`[3,55]`, `[4,7]` AnimusMove, `CGUIRotateCharacter`, `CGUILoadingWindow`, Lobby Credits `staff.txt`, `DrawFadeScreen`)
- **By `domain_file`**: `01_APP.md`=45, `02_CORE.md`=3, `03_ASSETS.md`=1, `04_DATA.md`=8, `05_NET.md`=61, `06_WORLD.md`=1, `07_RENDER.md`=5, `08_UI.md`=21

### Ready-to-Apply 145-Row `symbol_claims.tsv` Table

```tsv
address	status	disposition	domain_file	x64_symbol	notes
0x00477F80	SKIPPED	MODERNIZE	05_NET.md	src/net/DefaultSet.h (DefaultSetData)	SKIP_TINY_GETTER: CNetworkMgr premium flag getter (this[109007]); modernized as DefaultSetData::premium (.c:197036)
0x00513170	VERIFIED	PORT	06_WORLD.md	src/world/EntityStore.cpp (EntityStore::FindBySerial)	CCharacterMgr monster lookup wrapper calling sub_512FC0(this, 1, serial) (.c:286662)
0x00526F70	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	SKIP_DSHOW: Legacy DirectShow AVI intro playlist INI parser (MAX_VIDEO_NEMBER); modernized to timed PlayPhase::Title splash (.c:297985)
0x00527980	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	SKIP_TINY_GETTER: Pure single-field getter (this[7] title video state/skip flag); modernized (.c:298319)
0x0052CDE0	VERIFIED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	CGameProgress base constructor; modernized to AppStateMachine (.c:301349)
0x0052CE10	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	SKIP_CRT: MSVC compiler-generated scalar deleting destructor for CGameProgress; modernized via C++20 RAII (.c:301358)
0x0052CE80	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	SKIP_LEGACY: CGameProgress::InitData zero-initializer (this[1..4]=0); modernized via C++20 default member init (.c:301375)
0x0052CEC0	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	SKIP_TINY_STUB: CGameProgress::Init base stub returning 1 (.c:301388)
0x0052CEE0	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	SKIP_TINY_STUB: CGameProgress::Destroy base stub returning 1 (.c:301394)
0x0052CF00	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGameProgress::MainLoop per-frame Input/FrameMove/Render dispatch; modernized in RunInteractivePlaySession (.c:301400)
0x0052F750	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionInternal.h (PlaySessionState)	SKIP_CRT: MSVC compiler-generated scalar deleting destructor for CGP_LogIn; modernized via C++20 RAII (.c:302499)
0x0052F820	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionInternal.h (PlaySessionState)	CGP_LogIn::InitData login/lobby state zero-init; modernized in PlaySessionState (.c:302521)
0x0052F990	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (BeginLogin)	CGP_LogIn::Init login progress initialization; modernized in BeginLogin & StepLobbyPhase (.c:302572)
0x0052FA60	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_LogIn::Destroy login progress teardown; modernized via PlaySessionState transition (.c:302582)
0x005309B0	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_LogIn::Render login/lobby render pass; modernized in RunInteractivePlaySession & UiSystem::BuildLobbyQuads (.c:303007)
0x00530E80	SKIPPED	MODERNIZE	01_APP.md	src/app/InteractivePlaySession.h (PlayCamera)	SKIP_TINY_GETTER: Pure 3-float position copy getter (this[59..61]); modernized as Vec3 member (.c:303159)
0x00533560	VERIFIED	MODERNIZE	01_APP.md	src/app/Window.cpp (Window::Impl)	CGP_LogIn::MsgProc Win32 input dispatch & Alt+F10 filter; modernized in Window::Impl::Handle & StepLobbyPhase (.c:304357)
0x00533610	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_LogIn::LoadData lobby/UI/BGM/asset boot loader; modernized in RunInteractivePlaySession (.c:304378)
0x00534010	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	SKIP_D3D8: CGP_LogIn::UnloadData releases D3D8 titlelogo COM surface & legacy lobby resources; modernized via D3D11 RAII (.c:304654)
0x005340B0	SKIPPED	MODERNIZE	01_APP.md	src/render/RenderDevice.cpp (RenderDevice::Recreate)	SKIP_D3D8: CGP_LogIn::RestoreData D3D8 lost-device reload of lobby.BSP & sprites; modernized to D3D11 RenderDevice::Recreate (.c:304676)
0x00534140	VERIFIED	MODERNIZE	08_UI.md	src/render/ui/UiQuadDraw.cpp (UiQuadRenderer::LoadUiSkinFromInstall)	CGP_LogIn lobby sprite batch loader (indices 0..5); modernized to UiQuadRenderer::LoadUiSkinFromInstall (.c:304699)
0x00534A50	TODO	PORT	01_APP.md		CNotArrangedAvatorManager constructor (server-merge unarranged avatar container); no x64 equivalent yet (.c:304987)
0x00534A80	SKIPPED	MODERNIZE	01_APP.md		SKIP_CRT: MSVC compiler-generated scalar deleting destructor for CNotArrangedAvatorManager (.c:304996)
0x00534AC0	TODO	PORT	01_APP.md		CNotArrangedAvatorManager destructor (frees owned unarranged avatar entries); no x64 equivalent yet (.c:305005)
0x00534B80	SKIPPED	MODERNIZE	01_APP.md		SKIP_CRT: Meyers singleton accessor with CRT atexit registration for CNotArrangedAvatorManager (.c:305025)
0x00534C00	TODO	PORT	01_APP.md		CNotArrangedAvatorManager::AddAvator populates unarranged char race/class strings for char-select UI; no x64 equivalent yet (.c:305039)
0x00537440	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionInternal.h (PlaySessionState)	SKIP_CRT: MSVC compiler-generated scalar deleting destructor for CGP_MainGame; modernized via C++20 RAII (.c:306347)
0x00537870	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionInternal.h (PlaySessionState)	CGP_MainGame::InitData main-game subsystem allocation & zero-init; modernized in PlaySessionState (.c:306423)
0x00537FD0	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_MainGame::Init world-entry initialization (camera, UI, map, NewPosStart); modernized in RunInteractivePlaySession (.c:306590)
0x0053B8D0	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_MainGame::FrameMove per-frame world/camera/UI update; modernized in RunInteractivePlaySession (.c:308155)
0x0053C1E0	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_MainGame::Render per-frame world/shadow/entity/UI render pass; modernized in RunInteractivePlaySession (.c:308485)
0x0053D670	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (EnsureMapLoaded)	CGP_MainGame::LoadData map & world asset loader; modernized in EnsureMapLoaded & RunInteractivePlaySession (.c:309123)
0x0053D700	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CGP_MainGame::UnloadData world/entity/map teardown; modernized via PlaySessionState & EntityStore::Clear (.c:309143)
0x0053D780	VERIFIED	MODERNIZE	08_UI.md	src/render/ui/UiQuadDraw.cpp (UiQuadRenderer::LoadUiSkinFromInstall)	CGP_MainGame UI sprite batch loader (indices 0..0x2D); modernized to UiQuadRenderer::LoadUiSkinFromInstall & LoadIconAtlasFromSpr (.c:309165)
0x0053D9C0	SKIPPED	MODERNIZE	01_APP.md	src/render/RenderDevice.cpp (RenderDevice::Recreate)	SKIP_D3D8: CGP_MainGame::RestoreData D3D8 lost-device map/sprite restore; modernized to D3D11 RenderDevice::Recreate (.c:309218)
0x0053DA00	SKIPPED	MODERNIZE	01_APP.md	src/render/RenderDevice.cpp (RenderDevice::MarkLost)	SKIP_D3D8: CGP_MainGame::InvalidateData D3D8 lost-device resource release; modernized to D3D11 RenderDevice::MarkLost (.c:309229)
0x00548DA0	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppState)	SKIP_CRT: MSVC compiler-generated scalar deleting destructor for CGP_Title; modernized via C++20 RAII (.c:315213)
0x00548E50	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppState)	SKIP_TINY_STUB: CGP_Title::InitData empty no-op stub (.c:315231)
0x00549030	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	SKIP_DSHOW: CGP_Title::Destroy releases DirectShow AVI player & legacy publisher hook; modernized to PlayPhase::Title transition (.c:315291)
0x00549510	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	CGP_Title::InputProcess Escape key skip; modernized in StepLobbyPhase PlayPhase::Title (.c:315468)
0x00549620	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppState)	SKIP_TINY_STUB: CGP_Title::LoadData pure return 0 stub (.c:315507)
0x0054A9C0	SKIPPED	MODERNIZE	01_APP.md	src/render/RenderDevice.cpp (RenderDevice::Recreate)	SKIP_D3D8: CGP_Tutorial::RestoreData D3D8 lost-device restore; modernized to D3D11 RenderDevice::Recreate (.c:316115)
0x00553C40	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::SendEncrypted)	CNetworkMgr::SendNetMessage packet framing & AES encryption wrapper (.c:321151)
0x00554000	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionDispatch.cpp (ZoneSession::HandleMessage)	CNetworkMgr::AnalysisZoneServerPacket top-level zone server packet dispatcher (.c:321262)
0x00556230	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeMonsterCreate)	[3,16] Monster create packet handler (kSubMonsterCreate) (.c:322452)
0x005564F0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeAnimusCreate)	[3,18] Animus create packet handler (kSubAnimusCreate) (.c:322549)
0x00556610	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeTowerCreate)	[3,19] Guard tower create packet handler (kSubTowerCreate) (.c:322600)
0x005568B0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeItemBoxCreate)	[3,20] Ground item box create packet handler (kSubItemboxCreate) (.c:322713)
0x00556A20	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeParkingUnitCreate)	[3,21] Parked MAU unit create packet handler (kSubParkingUnitCreate) (.c:322774)
0x00556EE0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodePlayerDestroy)	[3,22] Remote player destroy/despawn packet handler (kSubPlayerDestroy) (.c:322947)
0x00556FE0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsCombat.cpp (DecodePlayerDie)	[3,23] Player death packet handler (kSubPlayerDie) (.c:322988)
0x005572B0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeMonsterDestroy)	[3,24] Monster destroy/death packet handler (kSubMonsterDestroy) (.c:323086)
0x00557330	TODO	PORT	05_NET.md		[3,26] Animus destroy/death packet handler (subType 0x1A); not yet wired in ZoneSessionDispatch (.c:323109)
0x005574B0	TODO	PORT	05_NET.md		[3,27] Guard tower destroy/death packet handler (subType 0x1B); not yet wired in ZoneSessionDispatch (.c:323178)
0x00557610	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeItemBoxDestroy)	[3,28] Ground item box destroy packet handler (kSubItemboxDestroy) (.c:323236)
0x00557650	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeParkingUnitDestroy)	[3,29] Parked MAU unit destroy packet handler (kSubParkingUnitDestroy) (.c:323248)
0x00557940	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::SendFieldDownloadBurst)	[3,49] Macro download request sender (kSubMacroReq) (.c:323369)
0x005579B0	TODO	PORT	05_NET.md		[3,50] Server macro download result handler (subType 0x32); local MacroConfig exists but [3,50] decoder not yet wired (.c:323386)
0x00558720	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeOtherNewView)	[3,36] Remote player enter-view packet handler (kSubOtherNewView) (.c:323857)
0x00558B10	TODO	PORT	05_NET.md		[3,39] Remote player map-out/despawn packet handler (subType 0x27); not yet wired in ZoneSessionDispatch (.c:323985)
0x00559AA0	TODO	PORT	05_NET.md		[3,55] AMP inventory download result handler (subType 0x37); request sent in burst but [3,55] decoder not yet wired (.c:324465)
0x00559F20	VERIFIED	PORT	05_NET.md	src/net/LoginClient.cpp (LoginClient::HandleMessage)	[21,3] Login account request builder/sender (kSubLoginAccountReq, 342B) (.c:324611)
0x0055A180	SKIPPED	MODERNIZE	05_NET.md	src/net/LoginClient.h (LoginClient)	SKIP_TINY_GETTER: Pure single-field getter (CNetworkMgr auth mode byte this[436024]); modernized (.c:324680)
0x0055A7B0	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::BeginConnect)	[98,1] Secure/HSS init handshake sender (kTypeAntiTamper/kSubSecureInit) (.c:324862)
0x0055A800	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::SendEnterWorldRequest)	[1,1] Enter world request sender (kSubEnterWorldReq, 58B) (.c:324877)
0x0055A920	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[1,2] Enter world result handler (kSubEnterWorldRes) (.c:324909)
0x0055A9C0	SKIPPED	MODERNIZE	05_NET.md	src/net/DefaultSet.h (DefaultSetData)	SKIP_TINY_SETTER: Pure single-field setter (CNetworkMgr user-grade/adult byte this[436025]); modernized as DefaultSetData::adult (.c:324923)
0x0055AB50	TODO	PORT	05_NET.md		[1,7] Moveout user / cross-zone server transfer result handler (kSubMoveoutRes); constant exists but handler not yet wired (.c:324983)
0x0055ACC0	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[1,8] Registered character list request sender (kSubRegedCharReq) (.c:325040)
0x0055AD30	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[1,9] Registered character list result handler (kSubRegedCharRes, 221B) (.c:325058)
0x0055B5A0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeAddCharResult)	[1,11] Character creation result handler (kSubAddCharRes) (.c:325270)
0x0055B670	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::SendDeleteCharacter)	[1,12] Character deletion request sender (kSubDelCharReq) (.c:325294)
0x0055B710	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeDelCharResult)	[1,13] Character deletion result handler (kSubDelCharRes) (.c:325316)
0x0055B830	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[1,15] Character selection result handler (kSubSelCharRes) (.c:325360)
0x0055BA70	TODO	PORT	05_NET.md		[1,21] Unarranged server-merge character list inform handler (kSubNotArrangedChar); not yet wired in ZoneSession (.c:325440)
0x0055BBD0	TODO	PORT	05_NET.md		[1,23] Alive/restore unarranged character result handler (subType 0x17); not yet wired in ZoneSession (.c:325496)
0x0055BCF0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeBaseDownloadResult)	[3,4] Base avatar stats/equip/map download result handler (kSubBaseDownloadRes) (.c:325535)
0x0055C9B0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsEconomy.cpp (DecodeInvenDownloadResult)	[3,6] Inventory bags & items download result handler (kSubInvenDownloadRes) (.c:325860)
0x0055D700	TODO	PORT	05_NET.md		[3,10] Force/spell inventory download result handler (subType 0xA); request sent in burst but [3,10] decoder not yet wired (.c:326284)
0x0055D8B0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsSocial.cpp (DecodeQuestDownloadResult)	[3,12] Active quests download result handler (kSubQuestDownloadRes) (.c:326343)
0x0055DC10	TODO	PORT	05_NET.md		[3,14] Bellato MAU unit keys/parts download result handler (subType 0xE); not yet wired in ZoneSessionDispatch (.c:326450)
0x0055E010	TODO	PORT	05_NET.md		[3,15] Cora Animus download result handler (subType 0xF); not yet wired in ZoneSessionDispatch (.c:326568)
0x0055E270	TODO	PORT	05_NET.md		[3,45] Hotbar 5x10 LinkBoard download result handler (subType 0x2D); not yet wired in ZoneSessionDispatch (.c:326643)
0x0055E690	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::SendNewPosStartRequest)	[3,1] New position start request sender (kSubNewPosStartReq) (.c:326795)
0x0055E910	TODO	PORT	05_NET.md		[1,16] Zone server shutdown/disconnect notify handler (subType 0x10); not yet wired in ZoneSession (.c:326881)
0x00583FC0	VERIFIED	MODERNIZE	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[98,3] Secure handshake 402B response sender (kSubSecureResponse); modernized without HackShield SDK sub_804738 (.c:349139)
0x00584060	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionCore.cpp (ZoneSession::HandleHandshake)	[98,4] Secure handshake result handler (byte==102 -> SendEnterWorldRequest) (.c:349155)
0x00585530	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsCombat.cpp (DecodeAlterSp)	[11,12] Avatar SP update packet handler (kSubAlterSp) (.c:349927)
0x00585590	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsCombat.cpp (DecodeAlterHp)	[11,14] Avatar HP update packet handler (kSubAlterHp) (.c:349939)
0x0059E580	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionSenders.cpp (ZoneSession::SendMoveRequest)	[4,1] Player move request encoder/sender (EncodeMoveRequest / SendMoveRequest) (.c:364745)
0x0059F820	VERIFIED	PORT	05_NET.md	src/net/session/ZoneSessionSenders.cpp (ZoneSession::SendRealMoveRequest)	[4,2] Player real-move position heartbeat sender (EncodeRealMoveRequest / SendRealMoveRequest) (.c:365271)
0x0059F940	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeMoveErrorResult)	[4,3] Move error rubber-band snap-back handler (kSubMoveErrorRes) (.c:365300)
0x0059F9F0	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodePlayerMove)	[4,4] Remote player move packet handler (kSubPlayerMove) (.c:365327)
0x0059FA20	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeMonsterMove)	[4,5] Monster move packet handler (kSubMonsterMove) (.c:365333)
0x0059FA50	TODO	PORT	05_NET.md		[4,7] Animus move packet handler (subType 7); not yet wired in ZoneSessionDispatch (.c:365339)
0x0059FB00	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodePlayerFixPosition)	[4,9] Remote player fix-position snapshot handler (kSubPlayerFixPos) (.c:365360)
0x0059FC70	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodeMonsterFixPosition)	[4,11] Monster fix-position snapshot handler (kSubMonsterFixPos) (.c:365410)
0x005A0940	VERIFIED	PORT	05_NET.md	src/net/codecs/PacketCodecsAuthWorld.cpp (DecodePlayerStop)	[4,20] Player stop inform packet handler (kSubPlayerStopInform) (.c:365876)
0x005C2880	SKIPPED	MODERNIZE	02_CORE.md	src/net/codecs/CodecHelpers.h (CopyFixedField)	SKIP_CRT: Zero-padded bounded C-string copy helper; modernized via std::string & CopyFixedField (.c:373804)
0x005C2AB0	SKIPPED	MODERNIZE	04_DATA.md	src/core/EngineConfig.h (LanguagePackInfo)	SKIP_TINY_GETTER: Global wrapper returning locale folder path string; modernized to LanguagePackInfo::folderTag (.c:373882)
0x005C3030	VERIFIED	MODERNIZE	02_CORE.md	src/core/Log.cpp (Log::Write)	Global printf-style client file logger; modernized to synaptix::core::Log::Write & Log::Format (.c:374058)
0x005CB500	VERIFIED	MODERNIZE	04_DATA.md	src/core/ByteReader.h (ByteReader::Read)	In-memory EDF stream read with bounds check; modernized to synaptix::core::ByteReader::Read (.c:378626)
0x005CB5B0	VERIFIED	MODERNIZE	04_DATA.md	src/core/ByteReader.h (ByteReader::Seek)	In-memory EDF stream seek (SET/CUR/END); modernized to synaptix::core::ByteReader::Seek & Skip (.c:378647)
0x005CD8C0	VERIFIED	PORT	04_DATA.md	src/data/RecordArray.h (RecordArrayView)	Fixed-stride EDF record row lookup (base + stride * idx -> RecordArrayView::Row) (.c:379603)
0x005CE5E0	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	SKIP_DSHOW: DirectShow COM filter-graph video loader (VideoRender Load 1..7); modernized (.c:380015)
0x005CEA60	SKIPPED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (StepLobbyPhase)	SKIP_DSHOW: DirectShow IMediaControl playback trigger; modernized (.c:380187)
0x005CEB50	SKIPPED	MODERNIZE	01_APP.md	src/audio/AudioEngine.h (AudioEngine)	SKIP_DSHOW: DirectShow IBasicAudio volume control wrapper; modernized (.c:380221)
0x005DE430	VERIFIED	PORT	04_DATA.md	src/data/StringTable.cpp (StringTable::Find)	Localized string table lookup by numeric ID (.c:387874)
0x005E1D30	VERIFIED	PORT	04_DATA.md	src/data/GameTables.h (LoadQuestTables)	Quest.edf + NDQuest.edf table loader wrapper calling sub_5E1D60 (.c:389325)
0x00631A20	VERIFIED	MODERNIZE	08_UI.md	src/ui/windows/UiInputRouter.cpp (UiSystem::CloseTopmostWindow)	CGUIWindow::Close window hide/close dispatch; modernized in UiSystem::CloseTopmostWindow (.c:429358)
0x00631FA0	VERIFIED	MODERNIZE	08_UI.md	src/ui/windows/UiInputRouter.cpp (UiSystem::HandleMouseMove)	CGUIWindow::SetPos window drag/reposition with child offsets; modernized via UiWindowOffset in UiSystem::HandleMouseMove (.c:429605)
0x00739F90	TODO	PORT	08_UI.md		CGUIRotateCharacter::Init lobby character rotation button controls; not yet in UiLobby (.c:541792)
0x0073A490	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional Korean GRAC age-rating splash window (CGUIGameGradeWindow::Init); publisher-specific, not ported (.c:541944)
0x0073A540	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional Korean GRAC age-rating sprite assignment (CGUIGameGradeWindow::SetSprite); not ported (.c:541965)
0x0073A590	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional Korean GRAC age-rating window open (CGUIGameGradeWindow::Open); not ported (.c:541979)
0x0073A5D0	TODO	PORT	08_UI.md		CGUILoadingWindow constructor (loading splash + badge sprites); no x64 loading screen UI yet (.c:541992)
0x0073A8D0	TODO	PORT	08_UI.md		CGUILoadingWindow::SetSprite binds loading background & badge sprites; no x64 loading screen UI yet (.c:542074)
0x0073AA80	TODO	PORT	08_UI.md		CGUILoadingWindow::Open displays loading overlay; no x64 loading screen UI yet (.c:542131)
0x0073AAC0	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional publisher/GRAC badge layout on loading screen (gated by ETCAction +344); not ported (.c:542144)
0x0073AC00	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional publisher/GRAC badge adder called only by ETCAction sub_7DB880; not ported (.c:542179)
0x0073CA00	VERIFIED	MODERNIZE	08_UI.md	src/ui/windows/UiLobby.cpp (UiSystem::BuildLobbyQuads)	CGUILobbyMenu::Init lobby menu layout; modernized in UiSystem::BuildLobbyQuads (legacy PH expiry check dropped) (.c:542923)
0x0073CFE0	VERIFIED	MODERNIZE	08_UI.md	src/ui/windows/UiLobby.cpp (UiSystem::BuildLobbyQuads)	CGUILobbyMenu::SetSprite lobby panel/button visuals; modernized to nine-slice skin in UiSystem::BuildLobbyQuads (.c:543028)
0x0073D060	VERIFIED	MODERNIZE	08_UI.md	src/app/play/PlaySessionUiSync.cpp (DispatchLobbyUiMouse)	CGUILobbyMenu::MouseEvent lobby button click dispatch; modernized in DispatchLobbyUiMouse (.c:543050)
0x0073F4C0	VERIFIED	MODERNIZE	08_UI.md	src/ui/windows/UiLobby.cpp (UiSystem::BuildLobbyQuads)	CGUISelectCharacter::Init character-select screen layout; modernized in UiSystem::BuildLobbyQuads (.c:543904)
0x00746EF0	VERIFIED	PORT	03_ASSETS.md	src/assets/misc/SprDecoder.cpp (ResolveSpriteImagePath)	CSpriteMgr::LoadSprite locale-with-Common fallback sprite resolver (.c:547453)
0x007473C0	SKIPPED	MODERNIZE	07_RENDER.md	src/render/ui/UiQuadAtlases.cpp (UiQuadRenderer::Impl::UploadSprAtlas)	SKIP_TINY_STUB: 2-line packed u16 sprite-ID splitter callback; modernized in UiQuadRenderer (.c:547586)
0x00751890	VERIFIED	MODERNIZE	08_UI.md	src/app/play/PlaySessionUiSync.cpp (DispatchLobbyUiMouse)	Lobby Login/Connect button handler; modernized in DispatchLobbyUiMouse & BeginLogin (.c:553460)
0x00751970	TODO	PORT	08_UI.md		Lobby Credits button handler (plays lobby camera c_ex01/c_ex02 & loads system/staff.txt); no x64 credits screen yet (.c:553507)
0x00751AA0	VERIFIED	MODERNIZE	08_UI.md	src/app/play/PlaySessionUiSync.cpp (DispatchLobbyUiMouse)	Lobby Exit button handler; modernized via UiHitKind::LoginQuit in DispatchLobbyUiMouse (.c:553553)
0x00759FB0	VERIFIED	PORT	07_RENDER.md	src/render/scene/SceneMapLoader.cpp (AssetPreviewScene::LoadMap)	CMapMgr::LoadMap BSP/level loader; ported via AssetPreviewScene::LoadMap & EnsureMapLoaded (.c:557549)
0x00762A00	VERIFIED	MODERNIZE	01_APP.md	src/app/play/PlaySessionLoop.cpp (RunInteractivePlaySession)	CMainApp::FrameMove main loop tick & progress state transitions; modernized in RunInteractivePlaySession & AppStateMachine (.c:561412)
0x00762B40	SKIPPED	MODERNIZE	01_APP.md	src/app/AppStateMachine.h (AppStateMachine)	SKIP_TINY_GETTER: Pure single-field getter (CGameProgress next-state ID this[5]); modernized in AppStateMachine (.c:561456)
0x00763960	VERIFIED	MODERNIZE	01_APP.md	src/app/Window.cpp (Window::Impl)	CMainApp::MsgProc top-level Win32 WndProc; modernized in Window::Impl::Handle (.c:561906)
0x007D0810	SKIPPED	SKIP_LEGACY	02_CORE.md	src/core/Text.cpp (Cp1252ToUtf8)	SKIP_LEGACY: Regional publisher ETCAction constant returning CP1252 (0x7CC000..0x7DDFFF); modernized via Text/EngineConfig (.c:609789)
0x007D0890	SKIPPED	SKIP_LEGACY	04_DATA.md		SKIP_LEGACY: Regional PH publisher ETCAction path stub returning DataTable/en-ph/Cepa.env (0x7CC000..0x7DDFFF) (.c:609813)
0x007D08B0	SKIPPED	SKIP_LEGACY	04_DATA.md		SKIP_LEGACY: Regional PH publisher ETCAction path stub returning DataTable/en-ph/Cspa.txt (0x7CC000..0x7DDFFF) (.c:609819)
0x007D5060	SKIPPED	SKIP_LEGACY	01_APP.md	src/core/EngineConfig.h (ResolveLanguagePack)	SKIP_LEGACY: Regional publisher factory switching nation codes 0..10 (0x7CC000..0x7DDFFF); replaced by ResolveLanguagePack (.c:612876)
0x007D5F20	SKIPPED	SKIP_LEGACY	05_NET.md		SKIP_LEGACY: Regional CKorHackShieldAction thunk calling EnterWorld (0x7CC000..0x7DDFFF); replaced in x64 ZoneSession (.c:613530)
0x007D9BE0	SKIPPED	SKIP_LEGACY	05_NET.md		SKIP_LEGACY: Regional CPhiHackShieldAction thunk calling EnterWorld (0x7CC000..0x7DDFFF); replaced in x64 ZoneSession (.c:615897)
0x007DB880	SKIPPED	SKIP_LEGACY	08_UI.md		SKIP_LEGACY: Regional publisher ETCAction loading-screen Premium/Adult/Young badge logic (0x7CC000..0x7DDFFF) (.c:617092)
0x007DBAD0	VERIFIED	PORT	05_NET.md	src/net/DefaultSet.cpp (DecodeDefaultSet)	93-byte XOR-encrypted System/DefaultSet.tmp launcher handoff loader (ported 1:1 in DecodeDefaultSet & LoadDefaultSetFile) (.c:617179)
0x007DBE20	SKIPPED	MODERNIZE	05_NET.md	src/net/DefaultSet.h (DefaultSetData)	SKIP_TINY_SETTER: Pure single-field setter (CNetworkMgr premium flag this[109007]); modernized as DefaultSetData::premium (.c:617282)
0x0089CF40	TODO	PORT	07_RENDER.md		Fullscreen 2D alpha fade overlay (DrawFadeScreen via sub_8B9700/8B9760); no x64 screen-fade pass yet (.c:714789)
0x008ADFF0	SKIPPED	MODERNIZE	07_RENDER.md	src/core/EngineConfig.h (LanguagePackInfo)	SKIP_D3D8: Legacy R3Engine GDI/D3D8 font global setter (byte_BD4600); modernized to LanguagePackInfo::defaultFont & UiQuadRenderer font atlas (.c:727504)
0x008B6080	SKIPPED	MODERNIZE	07_RENDER.md	src/render/RenderDevice.cpp (RenderDevice::BeginFrame)	SKIP_D3D8: Legacy R3Engine IDirect3DDevice8::Clear (vtable +172); modernized to D3D11 RenderDevice::BeginFrame (.c:732000)
```

---

## §2. Top RTTI Gameplay Class Audit (`03. Rebuild/src/` Claims + Wave 7 Gaps)

Audited remaining `status == 'TODO'` methods across the top RTTI gameplay classes in `native_symbol_inventory.tsv` (`3,640` RTTI-classed `TODO` rows out of `21,409` total `TODO`).

### (A) Remaining `TODO` Counts per Top RTTI Gameplay Class & Family
| RTTI Class / Family | Total | VERIFIED | SKIPPED | TODO | TODO (>=15L) |
|---|---:|---:|---:|---:|---:|
| `CLevel` | 51 | 5 | 12 | 34 | 21 |
| `CAvatar` | 47 | 10 | 3 | 34 | 12 |
| `CAvatar (+1)` (shared `CAvatar`/`CPlayer`) | 31 | 0 | 2 | 29 | 7 |
| `CPlanetLevel` | 50 | 1 | 20 | 29 | 21 |
| `CPlayerProc` | 34 | 1 | 4 | 29 | 14 |
| `CUnitProc` | 34 | 1 | 7 | 26 | 7 |
| `CPlayer` | 25 | 3 | 1 | 21 | 10 |
| `CCrystal (+6)` + `CCrystal` | 26 | 2 | 1 | 23 | 4 |
| `CNpc (+14)` + `CNpc` | 38 | 2 | 5 | 31 | 12 |
| `CCharacter` | 11 | 1 | 0 | 10 | 7 |
| `CBoardManager` / `CBoardObject` | 3 / 15 | 2 / 0 | 0 / 1 | 1 / 14 | 0 / 4 |
| **Board family** (`*Board*`, 158 classes) | 868 | 15 | 60 | 793 | 355 |
| — Top boards: `CAnimusBoard` (18/11), `CMacroBoard` (17/13), `CShopTradeBoard` (17/9), `CLinkBoard` (16/14), `CGestureBoard` (15/5), `CCashShopBoard` (13/8), `COreProcBoard` (12/7), `CUnitStorehouseBoard` (12/4), `CUnitTuningBoard` (11/5), `Board::ItemCombine` (11/6), `CItemCombineBoard` (10), `CPlayerTradeBoard` (10), `TalikMixingCombineBoard` (10), `CPvpResetBoard` (10), `CLevelCriBattleCommanderBoard` (10) | | | | | |
| **Chat family** (`Chat*`/`CGUIChat*`/`CMacroChat*`, 36 classes) | 179 | 2 | 8 | 169 | 54 |
| — Top chat: `CGUIChatWindow` (12/10), `CGUIChatInputWindow` (8), `CGUIMacroChatting::Page` (8), `CGUIMacroChatting::GroupBox` (7), `ChatSystem::*ChatAction` (25 classes, 4–6 each), `CMacroChattingProcessor` (4) | | | | | |
| **UI Window family** (`CGUI*`/`GUI::*`, 364 classes) | 2014 | 31 | 54 | 1915 | 1178 |
| — Top windows: `CGUIEquipWindow` (15/10), `CGUIInventoryWindow` (15/7), `CGUIPostWriteWindow` (13/9), `CGUIChatWindow` (12/10), `CGUISelectedMobInfoWin` (11/7), `CGUICashShopWindow` (11/10), `CGUIItemCombineWindow` (11/6), `CGUIItemTalikMixingCombineWindow` (11/6), `CGUIMiniMapWindow` (11/8), `CGUIPrev3DRenderWindow` (11/8), `CGUITradeWindow` (11/8), `CGUIBriefingWindow` (11/6), `CGUIPostReadWindow` (11/7), `CGUILinkWindow` (10), `CGUIOreProcWindow` (10), `CGUITrunkWindow` (10), `CGUIVendingMachineRegDialogBox` (10), `PatriarchShoutWindow` (10), `CGUIPvpResetWindow` (10), `CGUILCBCommanderWindow` (10) | | | | | |

### (B) Verified `symbol_claims.tsv`-Ready Rows (74 Unclaimed Substantive Methods)

Every row below is verified `status == TODO` in `native_symbol_inventory.tsv`, absent from `symbol_claims.tsv`, non-overlapping with §1 and §3, substantive (`11 LARGE_GT120`, `43 MEDIUM_31_120`, `20 SMALL_9_30`, `0 TINY_LE8`), and matches a verbatim x64 symbol in `03. Rebuild/src/`.

```tsv
address	status	disposition	domain_file	x64_symbol	notes
0x008D05F0	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::GetFirstYpos	CLevel::GetFirstYpos BSP +-23 leaf probe + +-30000 vertical floor raycast (RF_Online_415.bin.c:749964); WorldCollision (BspCollisionTests)
0x008D0780	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::GetYposInLeaves	CLevel::GetYposInLeafUseCollision +-9999 vertical floor query with 23.0 step offset (RF_Online_415.bin.c:750040); WorldCollision (BspCollisionTests)
0x008D0910	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::TryStepFloorY	CLevel::GetNextYposForServerFar step-height constrained BSP floor query (RF_Online_415.bin.c:750116); WorldCollision (BspCollisionTests)
0x008D0A90	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::CanGoThere	CLevel::CanGoThere multi-leaf floor-step path traversal validation (RF_Online_415.bin.c:750187); WorldCollision (BspCollisionTests)
0x008D1940	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::SlideMove	CLevel BSP horizontal movement segment-vs-wall collision query (RF_Online_415.bin.c:750751); WorldCollision (BspCollisionTests)
0x008D19E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::BspCollision::SlideMove	CLevel BSP horizontal movement segment-vs-wall collision overload (RF_Online_415.bin.c:750774); WorldCollision (BspCollisionTests)
0x008D1EF0	VERIFIED	PORT	07_RENDER.md	synaptix::render::AssetPreviewScene::UpdateMapHelperZone	CLevel MapHelper type-2 fog/env zone containment query & smooth fog color/near/far blend (RF_Online_415.bin.c:750988); AssetPreviewScene (ProxyPipelineTests)
0x008D1680	VERIFIED	PORT	06_WORLD.md	synaptix::world::CombatSystem::PickTargetByRay	CLevel screen-point unproject to 3D pick ray & target intersection (RF_Online_415.bin.c:750649); CombatSystem (CombatAndVfxTests) & PlayableClientTests
0x008D0300	VERIFIED	PORT	01_APP.md	synaptix::app::PlayCamera::ScreenPointToRay	CLevel screen-space viewport to BSP terrain click-to-move ray pick (RF_Online_415.bin.c:749269); PlayableClient (PlayableClientTests)
0x008CFE20	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::DrawWithViewProjection	CLevel::DrawMap world/view setup & BSP leaf-culled static geometry pass (RF_Online_415.bin.c:749036); modernized to D3D11 (ProxyPipelineTests)
0x008CFF20	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::DrawWithViewProjection	CLevel::DrawSkyBox skybox near-plane pass & projection restore (RF_Online_415.bin.c:749085); modernized to D3D11 (ProxyPipelineTests)
0x008D0150	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::DrawWithViewProjection	CLevel::DrawMapEntities EBP prop/alpha entity draw pass (RF_Online_415.bin.c:749190); modernized to D3D11 (ProxyPipelineTests)
0x008D01D0	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::WritePng	CLevel numbered screenshot capture %s%s%04d.jpg (RF_Online_415.bin.c:749220); modernized to PNG writer (PngWriterTests)
0x008D2450	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::LoadMap	CLevel constructor allocating BSP & SkyBox controllers (RF_Online_415.bin.c:751193); modernized to D3D11 AssetPreviewScene (ProxyPipelineTests)
0x008FAC90	VERIFIED	PORT	07_RENDER.md	synaptix::render::AssetPreviewScene::UpdateMapHelperZone	CPlanetLevel MapHelper fog/env zone lookup & smooth fog color/far blend (RF_Online_415.bin.c:780116); AssetPreviewScene (ProxyPipelineTests)
0x008FB230	VERIFIED	PORT	01_APP.md	synaptix::app::PlayCamera::ScreenPointToRay	CPlanetLevel screen-space NDC ray unprojection for entity picking (RF_Online_415.bin.c:780332); PlayableClient (PlayableClientTests)
0x008FD6D0	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::LoadMap	CPlanetLevel map load & 3x3x3 sector grid init (RF_Online_415.bin.c:782211); modernized to AssetPreviewScene (ProxyPipelineTests)
0x008FD840	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AssetPreviewScene::DrawWithViewProjection	CPlanetLevel frame render pass (RF_Online_415.bin.c:782282); modernized to D3D11 (ProxyPipelineTests)
0x004189D0	VERIFIED	PORT	04_DATA.md	synaptix::data::AggregateActiveSetBonuses	CAvatar 12-slot equipped set-item bonus scan & threshold activation (RF_Online_415.bin.c:145079); GameplayFormulasTests
0x00418930	VERIFIED	PORT	04_DATA.md	synaptix::data::ComputeEffectiveEquipmentStats	CAvatar equipment + accessory slots 8..11 stat aggregation (RF_Online_415.bin.c:145046); GameplayFormulasTests
0x00443A00	VERIFIED	PORT	04_DATA.md	synaptix::data::ComputeEffectiveEquipmentStats	CNpc (+14) base CCharacter 10-slot equipment stat accumulator reset & sum (RF_Online_415.bin.c:168283); GameplayFormulasTests
0x004194D0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::SetMoveAndCombatMode	CAvatar walk/run move-mode toggle & server position resync trigger (RF_Online_415.bin.c:145425); WorldWave4Systems (Wave4SystemsTests)
0x004106A0	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave5Parity::SetActorCrowdControl	CAvatar actor CC/restriction bitmask enable 0x10000/0x20000/0x40000 & UI feedback (RF_Online_415.bin.c:140245); WorldWave5Parity (Wave5ParityTests)
0x00410710	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave5Parity::SetActorCrowdControl	CAvatar actor CC/restriction bitmask clear & UI feedback (RF_Online_415.bin.c:140264); WorldWave5Parity (Wave5ParityTests)
0x00441570	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave6Systems::StepRemoteEntityInterpolation	CNpc (+14) base CCharacter per-frame XZ movement interpolation toward target point (RF_Online_415.bin.c:167120); WorldWave6Systems (Wave6SystemsTests)
0x00454110	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::ModularCharacterRenderer::PrepareFrame	CPlayerProc 11-slot modular player equipment mesh transform & render loop (RF_Online_415.bin.c:176905); ModularCharacterRenderer (ProxyPipelineTests)
0x00454350	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::ModularCharacterRenderer::Draw	CPlayerProc 11-slot modular equipment draw pass (RF_Online_415.bin.c:176981); ModularCharacterRenderer (ProxyPipelineTests)
0x004569C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::EquipItem	CPlayerProc equip item by slot & table index + stat recalc & mesh attach (RF_Online_415.bin.c:178392); RpgSystemsTests & ModularCharacterRenderer
0x00456A80	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::EquipItem	CPlayerProc equip item object into armor/weapon/cloak slot + stat recalc (RF_Online_415.bin.c:178418); RpgSystemsTests
0x00456E00	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::UnequipItem	CPlayerProc unequip equipment slot incl. cloak slot 27->10 & stat recalc (RF_Online_415.bin.c:178529); RpgSystemsTests
0x004574C0	VERIFIED	PORT	06_WORLD.md	synaptix::world::CombatSystem::ComputeApproachMove	CPlayerProc effective weapon/skill attack range computation (RF_Online_415.bin.c:178718); CombatSystem (CombatAndVfxTests)
0x00457D50	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AppendContactShadow	CUnitProc 7-part MAU unit ground shadow draw loop (RF_Online_415.bin.c:178942); BatchedVfxRenderer (ProxyPipelineTests)
0x00460AC0	VERIFIED	MODERNIZE	07_RENDER.md	synaptix::render::AppendContactShadow	CNpc entity ground contact shadow draw (RF_Online_415.bin.c:183722); BatchedVfxRenderer (ProxyPipelineTests)
0x00462140	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CNpc minimap radar blip registration icon type 8 (RF_Online_415.bin.c:184584); UiSystem (UiAndAudioTests)
0x0048B110	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SummonAnimus	CAnimusBoard Animus summon/recall dispatch with combat/cooldown checks (RF_Online_415.bin.c:207813); EndgameSystemsTests
0x004B5440	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopBuy	CShopTradeBoard NPC merchant buy/sell transaction validation & cart commit (RF_Online_415.bin.c:231802); RpgSystemsTests
0x004B7B40	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ShopSell	CShopTradeBoard shop board UI event proc buy/sell/repair/cart actions (RF_Online_415.bin.c:233207); RpgSystemsTests
0x004ECDE0	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::SetConfig	CMacroBoard macro slot assignment & UI event dispatcher (RF_Online_415.bin.c:265018); WorldWave6Systems (Wave6SystemsTests)
0x004EE660	VERIFIED	PORT	06_WORLD.md	synaptix::world::MacroRunner::Step	CMacroBoard macro slot execution dispatcher by action type (RF_Online_415.bin.c:265994); WorldWave6Systems (Wave6SystemsTests)
0x004FC570	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::OnHotkey	CLinkBoard 5x10 hotbar slot activation dispatcher skill/force/item/animus/macro (RF_Online_415.bin.c:273771); UiSystem (UiAndAudioTests)
0x004FCD40	VERIFIED	PORT	06_WORLD.md	synaptix::world::CombatSystem::Step	CLinkBoard 50-slot hotbar cooldown tick loop (RF_Online_415.bin.c:274078); CombatSystem & UiSystem
0x004FD010	VERIFIED	PORT	08_UI.md	synaptix::ui::UiSystem::ConfigureHotbarSlot	CLinkBoard hotbar drag/drop/assign UI event proc (RF_Online_415.bin.c:274175); UiSystem (UiAndAudioTests)
0x00482C10	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ProcessOreWithTable	COreProcBoard ore refining board UI event proc (RF_Online_415.bin.c:202911); RpgSystemsTests
0x0047CE20	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CombineItems	CItemCombineBoard Hero item combine board UI event proc (RF_Online_415.bin.c:199756); RpgSystemsTests & GameplayFormulasTests
0x00509EC0	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::CombineItems	Board::ItemCombine recipe combine board UI event proc (RF_Online_415.bin.c:281639); RpgSystemsTests & GameplayFormulasTests
0x0050B710	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::MixTalicOrCombine	TalikMixingCombineBoard talic mixing combine board UI event proc (RF_Online_415.bin.c:282414); RpgSystemsTests
0x0047E940	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::UpgradeItem	CItemEnchantBoard talic item upgrade board UI event proc (RF_Online_415.bin.c:200594); RpgSystemsTests
0x004B4350	VERIFIED	PORT	06_WORLD.md	synaptix::world::RpgSystems::ConfirmTradeExtended	CPlayerTradeBoard P2P player trade board UI event proc (RF_Online_415.bin.c:231223); RpgSystemsTests
0x004EBD90	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave4Systems::ApplyUiLockCreateAck	CUILockBoard UI second-password / bag-lock board event proc (RF_Online_415.bin.c:264407); WorldWave4Systems (Wave4SystemsTests)
0x004A4470	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyCashShopEvent	Board::CashShopBoard::CCashShopBoard cash shop board ctor & catalog init (RF_Online_415.bin.c:222432); EndgameSystemsTests
0x004A7BA0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::ApplyCashShopEvent	Board::CashShopBoard::CCashShopBoard cash shop board event proc (RF_Online_415.bin.c:224182); EndgameSystemsTests
0x004BA560	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SetMauPart	CUnitTuningBoard MAU unit tuning/repair/ammo board event proc (RF_Online_415.bin.c:234809); EndgameSystemsTests
0x004B89E0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RegisterMauSlot	CUnitStorehouseBoard MAU unit storehouse key registration (RF_Online_415.bin.c:233780); EndgameSystemsTests
0x004F1EA0	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::SpawnDungeonGate	CDungeonGateBoard battle dungeon gate open/enter handler (RF_Online_415.bin.c:268139); EndgameSystemsTests
0x00500100	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::StartAutoMining	Board::UnmannedMiner::Management unmanned miner start/stop with 1.6s/3.5s rate limit (RF_Online_415.bin.c:275938); EndgameSystemsTests
0x00503600	VERIFIED	PORT	06_WORLD.md	synaptix::world::EndgameSystems::RecordAutoMinedOre	Board::UnmannedMiner::OreInventory ore stack merge up to 99 cap (RF_Online_415.bin.c:277875); EndgameSystemsTests
0x0050D560	VERIFIED	PORT	06_WORLD.md	synaptix::world::WorldWave5Parity::SetRaceCommanderActive	CLevelCriBattleCommanderBoard LCB commander bonus board ctor (RF_Online_415.bin.c:283445); WorldWave5Parity (Wave5ParityTests)
0x00657020	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	GUI::CashShop::CGUICashShopWindow ctor CASH/BUFF SHOP window (RF_Online_415.bin.c:446061); UiAndAudioTests
0x006867D0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIItemTalikMixingCombineWindow ctor CRAFT/COMBINE/TALIC window (RF_Online_415.bin.c:465757); UiAndAudioTests
0x006E73C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITradeWindow ctor P2P TRADE window (RF_Online_415.bin.c:506382); UiAndAudioTests
0x0063C150	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUILinkWindow ctor 5x10 hotbar link window (RF_Online_415.bin.c:434620); UiAndAudioTests
0x00666EE0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIOreProcWindow ctor ORE PROCESSING window (RF_Online_415.bin.c:452893); UiAndAudioTests
0x00674FC0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUITrunkWindow ctor BANK/TRUNK window (RF_Online_415.bin.c:458836); UiAndAudioTests
0x00676150	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEconomyWindowsQuads	CGUIVendingMachineRegDialogBox ctor UTS/AUCTION HOUSE listing registration (RF_Online_415.bin.c:459331); UiAndAudioTests
0x00726570	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildPoliticsAndEventWindowsQuads	GUI::PatriarchShoutWindow ctor PATRIARCH & POLITICS shout window (RF_Online_415.bin.c:533616); UiAndAudioTests
0x00731970	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIPvpResetWindow ctor PVP & RANKING reset window (RF_Online_415.bin.c:538528); UiAndAudioTests
0x007334C0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildLegacyAndUtilityWindowsQuads	CGUILCBCommanderWindow ctor UTILITY/PCBANG/LCB commander window (RF_Online_415.bin.c:539288); UiAndAudioTests
0x006F90E0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildMapAndPvpWindowsQuads	CGUIBriefingWindow ctor BATTLE/MISSION BRIEFING window (RF_Online_415.bin.c:514091); UiAndAudioTests
0x00669F10	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIShopWindow ctor NPC MERCHANT shop window (RF_Online_415.bin.c:454076); UiAndAudioTests
0x006F1810	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildEndgameWindowsQuads	CGUIUnitTuningWindow ctor MAU/ANIMUS CONTROL & RACE SPECIALS tuning (RF_Online_415.bin.c:510993); UiAndAudioTests
0x006B70B0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildSocialWindowsQuads	CGUIPartyWindow ctor PARTY HUD & invitation window (RF_Online_415.bin.c:485044); UiAndAudioTests
0x0070D0F0	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIChatInputWindow ctor SimpleChat input overlay (RF_Online_415.bin.c:522211); UiAndAudioTests
0x00640120	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildHudAndMinimapQuads	CGUIHotKeyBoard ctor 10-slot F1..F10 hotbar board (RF_Online_415.bin.c:436297); UiAndAudioTests
0x00646C00	VERIFIED	PORT	08_UI.md	synaptix::ui::detail::BuildRpgWindowsQuads	CGUIInventoryBoard ctor 20-slot inventory bag board (RF_Online_415.bin.c:439234); UiAndAudioTests
```

### (C) Concrete Remaining 1:1 Gameplay Gaps for Wave 7 (Grouped by Subsystem)

1. **Chat Slash-Command Router, Whisper Reply, Auto-Chat Macro & Multi-Tab Chat UI (`ChatSystem::*`, `CMacroChattingProcessor`, `CGUIChatWindow`)**
   - `PlaySessionEvents.cpp:600-615` currently ONLY routes cheat prefix (`SendChatCheat`) or `SendChatMap(text)` — NONE of the 25 native `ChatSystem::*ChatAction` command parsers are wired!
   - Key gaps:
     - `0x00434090` (`ChatSystem::ChatAction (+20)`, `.c:159429`, 24L) — Base chat prefix/body formatter (`%s `, `%s %s`).
     - `0x004341A0` (`PartyChatAction`, `.c:159486`, 16L), `0x00434250` (`GuildChatAction`, `.c:159514`, 16L), `0x00434300` (`RaceChatAction`, `.c:159542`, 16L), `0x00434840` (`AllChatAction`, `.c:159798`, 16L), `0x004348F0` (`TradeChatAction`, `.c:159827`, 30L — trade channel sub-mode), `0x00434560` (`MapChatAction`, `.c:159664`, 23L — map chat cooldown/eligibility gate).
     - `0x00434F50` (`WhisperChatAction (+1)`, `.c:160097`, 48L), `0x00435150` (`WhisperChatAction`, `.c:160185`, 33L), `0x00435250` (`LastWhisperChatAction`, `.c:160229`, 33L) — `/w <name> <msg>` target parsing, whisper history, and quick-reply to last whisperer.
     - `0x00434490` (`RaceOrderChatAction`, `.c:159616`, 32L — Patriarch/council <=48-char race order), `0x004345F0` (`RaceBossChatAction`, `.c:159693`, 16L), `0x00434700` (`GuildEstSenClassChatAction`, `.c:159744`, 25L — guild senate rank 3/4 check), `0x00434790` (`RepresentativeChatAction`, `.c:159769`, 16L), `0x00434B10` (`GmNoticeChatAction`, `.c:159914`, 16L).
     - `0x004343A0` (`VoteChatAction`, `.c:159571`, 16L), `0x00434CB0` (`PartyRemoteInviteChatAction`, `.c:159996`, 19L — self-invite guard), `0x00434D10` (`PatriarchReprimandPowerChatAction`, `.c:160015`, 63L — sanction type 1..3 + target name), `0x00435310` (`CheckTimeChatAction`, `.c:160262`, 21L — server uptime HH:MM display).
     - `0x004F1080`/`0x004F1180`/`0x004F1280` (`CMacroChattingProcessor`, `.c:267602`/`267634`/`267669`, 23L/35L/32L) — Auto-chat macro runner cycling 5 chat lines at 10s interval with 30s cooldown on stop.
     - `0x007098F0`/`0x00709C80`/`0x0070ABF0`/`0x0070BDF0`/`0x0070C850` (`CGUIChatWindow`, `.c:520872`/`520945`/`521242`/`521748`/`522070`, 34L–216L) — 4 chat tabs + 14 channel filter toggles persisted to `./DataTable/GameSetting.ini`, resizable chat box snapped to line height, Enter/whisper focus routing.

2. **Nameplate / Radar / World-Map Identity & Guild Emblem Parity (`CAvatar (+1)`, `CAvatar`, `CPlayer`)**
   - `UiHudMinimap.cpp:37-94` only renders `"A<serial>"` and selected/unselected red/gold HP bars; minimap lacks stealth filtering, enemy-race/guild blip colors, and world-map party/guild markers.
   - Key gaps:
     - `0x00451F10` (`CAvatar (+1)`, `.c:175861`, 84L) — Native player nameplate ARGB color priority (PvP chaos/wanted states `0..3`, same-race vs enemy-race, guildmate, party member, race archon/council).
     - `0x00453760` (`CAvatar (+1)`, `.c:176550`, 89L) — Full minimap radar icon taxonomy (16 icon states: party leader/member, guild, same-race, enemy-race, stealth-hidden suppression `v6=16`).
     - `0x00453990` (`CAvatar (+1)`, `.c:176650`, 46L) — World-map (`CGUIMiniMapWindow` / large map) party & guild member blip updates across map coords.
     - `0x00451AC0` (`CPlayer`, `.c:175694`, 34L) & `0x0040A960` (`CAvatar`, `.c:136738`, 21L) — Guild name + 2-layer emblem lookup/caching (`dword_BEB170`) & clear on guild leave (`a2 == -1`).
     - `0x004520F0` (`CPlayer`, `.c:175945`, 20L) — Party leader/member nameplate tint (`-6701825` / `-8541481`) & map blip refresh.

3. **Actor Movement Speed, Action State Machine & Animation-Key Mapping (`CCharacter`, `CPlayer`, `CAvatar (+1)`, `CPlayerProc`, `CUnitProc`, `CCrystal (+6)`)**
   - Key gaps:
     - `0x00451230` (`CAvatar (+1)`, `.c:175404`, 32L) & `0x004531B0` (`CPlayer`, `.c:176362`, 30L) — Exact frame movement step formula: MAU mount speed vs combat-mode run (`base * 0.55 + speedBuff * 15.0`), hard clamp at `150.0 * dt` unless teleport/blink state.
     - `0x004401F0` (`CCharacter`, `.c:166405`, 54L), `0x00441660` (`CCharacter`, `.c:167144`, 34L), `0x0044F760` (`CPlayer`, `.c:174502`, 29L), `0x004500A0` (`CPlayer`, `.c:174852`, 36L) — Full action-ID state machine (top nibble `1..10`: idle/move/attack/skill/force/die/damage/knockback/sit/gesture/corpse fade, auto-transition from `0x50000000` -> `0x50000001` -> idle).
     - `0x00455B90` (`CPlayerProc`, `.c:177887`, 117L), `0x004587E0` (`CUnitProc`, `.c:179325`, 64L), `0x0045D850`/`0x0045D6B0`/`0x0045DA00` (`CCrystal (+6)`, `.c:182064`/`181993`/`182127`, 50L/40L/20L) — Complete action-code -> animation-slot & combat-stance mapping tables for Players, MAUs, and Monsters/World Objects.
     - `0x00453CE0` (`CAvatar (+1)`, `.c:176763`, 41L) — 0.7s fade-in/out actor aura/teleport VFX timer (`sub_76AD70`/`sub_76A7E0`).

4. **Combat/Equipment/Buff/NPC/MAU Runtime Polish (`CAvatar`, `CPlayer`, `CPlayerProc`, `CUnitProc`, `CNpc`)**
   - Key gaps:
     - `0x00415AE0` (`CAvatar`, `.c:143331`, 29L) — Skill/force/potion buff expiry removal & live buff-icon HUD bar synchronization.
     - `0x00419760` (`CAvatar`, `.c:145489`, 25L) & `0x00451A10` (`CPlayer`, `.c:175662`, 22L) — PvP rank/grade icon derivation from PvP points (`grade / 16`) and HUD character-sheet badge sync.
     - `0x00451490` (`CPlayer`, `.c:175477`, 19L) — Safe-zone / chaos-mode PvP targetability guard (localized error `0x13B` when attacking protected player).
     - `0x004533C0` (`CPlayer`, `.c:176443`, 46L) — Forward projectile/cast muzzle spawn point calculation using actor bounding height & facing yaw.
     - `0x00454800` (`CPlayerProc`, `.c:177107`, 250L) & `0x00457F10` (`CUnitProc`, `.c:178980`, 154L) — Weapon-enchant talic glow/effect attachment & MAU chassis booster/thruster VFX (`301400432`/`301531504`/`301203824`) anchored to weapon/chassis dummy bones.
     - `0x00460820` (`CNpc`, `.c:183668`, 48L) & `0x00460BD0` (`CNpc`, `.c:183761`, 42L) — NPC corpse alpha fade (`-0.01/frame` in death state `0x50000001`), NPC quest-available overhead beacon toggle (`sub_462220`/`sub_4622D0`), and proximity leash/follow (`>50.0` units).

5. **Emotes/Gestures, EXP Recovery, PvP Reset & 3D Item/Paperdoll Preview (`CGestureBoard`, `CExpRecoveryItemBoard`, `Board::CPvpResetBoard`, `CGUIPrev3DRenderWindow`, `CGUIOptionWindow`)**
   - Key gaps:
     - `0x004E89D0` & `0x004E8BC0` (`CGestureBoard`, `.c:262674`/`262742`, 44L/47L) — Emote/gesture board execution (sit/dance/bow/wave animations + MAU-mounted lockout).
     - `0x00483090` & `0x00483650` (`CExpRecoveryItemBoard`, `.c:203101`/`203298`, 35L/32L) — EXP recovery capsule item consumption & confirmation flow.
     - `0x0050D220` & `0x0050CCB0` (`Board::CPvpResetBoard`, `.c:283331`/`283129`, 92L/37L) — PvP point/class-reset board item validation & commit.
     - `0x006DD9A0` & `0x006DDD50` (`CGUIPrev3DRenderWindow`, `.c:502040`/`502199`, 72L/41L) — Render-to-texture 3D character/MAU/cash-shop item preview viewport inside UI windows (equip/cash-shop/unit-tuning).
     - `0x006D9440` & `0x006DB900` (`CGUIOptionWindow`, `.c:500426`/`501124`, 475L/202L) — Full options panel (gamma, shadow detail, weather/fog/effect LOD, UI scale, Whisper/Trade/Party/Guild block flags persisted to `GameSetting.ini`).

6. **World / Map Picking & Minimap Rich Tooltips (`CLevel`, `CGUIMiniMapWindow`, `CGUISelectedMobInfoWin`)**
   - `0x008D0410` (`CLevel`, `.c:749332`, 63L) — Secondary terrain/portal click-pick raycast (`sub_8A4780`) with ortho/perspective support.
   - `0x006D10C0` (`CGUIMiniMapWindow`, `.c:496202`, 209L) — Interactive minimap hover tooltips (portal destination names, NPC names, area names, party member names).
   - `0x0064E580` (`CGUISelectedMobInfoWin`, `.c:442409`, 111L) — Target window hover tooltips for mob race, grade, elemental weakness, and active debuff icons (`0x6FF..0x701`, `0xA51..0xA53`).

---

## §3. Non-Gameplay Static Libraries & Compiler/STL Boilerplate (`5,658` Non-Overlapping `TODO`)

Evaluated strictly against the `21,409` remaining `TODO` functions (`6,659 TINY_LE8`, `10,653 SMALL_9_30`, `3,628 MEDIUM_31_120`, `469 LARGE_GT120`) AFTER all existing rules in `apply_symbol_claims.py`.

### Summary (Exact Non-Overlapping Counts)

| Category | `TINY_LE8` | `SMALL_9_30` | `MEDIUM_31_120` | `LARGE_GT120` | Total `TODO` |
|---|---:|---:|---:|---:|---:|
| **§3.1 — 9 New `NON_GAMEPLAY_RANGES` (R1..R9)** | 335 | 413 | 107 | 16 | **871** |
| **§3.2 — 10 New AST / Pattern Rules (A1..A10, post-R1..R9)** | 2,002 | 2,730 | 24 | 31 | **4,787** |
| **Combined §3 Burn-Down** | **2,337** | **3,143** | **131** | **47** | **5,658** |

### Zero-False-Positive Audit & Explicitly Rejected Near-Miss Traps
- `0` `.edf`/`.bsp`/`.msh`/`.ani`/`.spt`/packet/network/gameplay functions fall inside any proposed range `R1..R9` or pattern `A1..A10`.
- Explicitly **rejected** near-miss traps:
  - `0x005CB310..0x005CB4FF` (called by `CCharacter`/`CGP_MainGame` -> HackShield `R1` stops strictly at `0x005CB30F`).
  - `0x008924A0+` (`CNetWorking` `EnterCriticalSection`/`WSAStartup` -> Expat `R9` stops strictly at `0x0089249F`).
  - `0x00760xxx` (`MiniDumpWriteDump` interleaved with `CTrap` & `RF_ONLINE.BIN` process checks -> rejected).
  - `285` remaining `` `eh vector `` functions `> 20` lines (gameplay constructors such as `CGUIQuestPanel`/`CCashShopBoard`/`CCharacterMgr` -> NOT matched by `A2`).

### Part 1: 9 New Verified `NON_GAMEPLAY_RANGES` (`871` `TODO`)

1. **R1 HackShield SDK / HSMS client glue** `0x005CA0D0..0x005CB30F` (`SKIP_LEGACY`, **9** TODO: 3T/2S/1M/3L, `0` game classes)
   - Boundary: BEFORE `0x5CA0A0` (`.c:377912`), START `0x5CA0D0` (`.c:377918`, `HSMS Error = %s`), END `0x5CAF20` (`.c:378417`, `HackShield Update Err %x`), AFTER `0x5CB310` (`.c:378542`, `CCharacter` helper).
   - Proofs: `0x5CA0D0` (`.c:377918`), `0x5CA420` (`.c:378071`, HS license keys), `0x5CA570`/`0x5CA5A0`/`0x5CA5C0` (`.c:378092..378104`, calls `0x804xxx` HS static lib), `0x5CA640` (`.c:378110`, `HackShield`), `0x5CA930` (`.c:378221`, `HackShield Err %x`), `0x5CAF20` (`.c:378417`).
2. **R2 DirectShow BaseClasses pre-extension** `0x005CDB50..0x005CDC5F` (`MODERNIZE`, **3** TODO: 2T/1S; lowers existing `0x5CDC60` start to `0x5CDB50`)
   - Boundary: BEFORE `0x5CDB10` (`.c:379631`, game `memcpy`), START `0x5CDB50` (`.c:379637`, `CTextureRenderer` ctor), END `0x5CDC40` (`.c:379672`, `CBaseRenderer (+2)`), AFTER `0x5CDC60` (`.c:379678`, already `SKIPPED`).
   - Proofs: `0x5CDB50` (`.c:379637`), `0x5CDC20` (`.c:379666`), `0x5CDC40` (`.c:379672`).
3. **R3 TinyXML 2.x static XML parser** `0x0078E980..0x007960BF` (`MODERNIZE`, **165** TODO: 40T/99S/25M/1L; classes: `TiXml*` only)
   - Boundary: BEFORE `0x78E8D0` (`.c:579523`, logger buffer), START `0x78E980` (`.c:579533`, `TiXmlString::reserve`), END `0x796060` (`.c:582967`, `TiXmlText::Blank`), AFTER `0x7960C0` (`.c:582982`, `CIniFile`).
   - Proofs: `0x78E980` (`.c:579533`), `0x78F080` (`.c:579804`, `&#x%02X;`), `0x78F310` (`.c:579894`, `TiXmlNode`), `0x790890` (`.c:580391`, `TiXmlElement`), `0x792530` (`.c:581245`, `TiXmlDeclaration`), `0x7946A0` (`.c:582150`, `TiXmlDocument`), `0x795D80` (`.c:582878`), `0x796060` (`.c:582967`).
4. **R4 Generic Win32 `CIniFile` utility + `std::vector` instantiations** `0x007960C0..0x007997FF` (`MODERNIZE`, **139** TODO: 73T/61S/5M; classes: `CIniFile` only; pure `GetPrivateProfile*`/`WritePrivateProfile*` + its STL vectors, only external caller `0x5BC6D0`)
   - Boundary: BEFORE `0x796060` (`.c:582967`), START `0x7960C0` (`.c:582982`), END `0x7997B0` (`.c:584729`, `memmove_s`), AFTER `0x799800` (`.c:584737`, GameAnalytics).
   - Proofs: `0x7960C0` (`.c:582982`), `0x796190`/`0x7961D0` (`.c:583005..583014`, `CIniFile`), `0x796300` (`.c:583043`, `GetPrivateProfileSectionNamesA`), `0x7966D0` (`.c:583172`, `GetPrivateProfileSectionA`), `0x796960` (`.c:583237`, `GetPrivateProfileStringA`), `0x7983E0` (`.c:584051`, `vector<T> too long`), `0x7997B0` (`.c:584729`).
5. **R5 GameAnalytics HTTP Telemetry SDK** `0x00799800..0x007A253F` (`SKIP_LEGACY`, **215** TODO: 101T/81S/25M/8L, `0` game classes; only called from 3 telemetry hooks `0x42B1E0`, `0x574D80`, `0x584D30` + RapidJSON)
   - Boundary: BEFORE `0x7997B0` (`.c:584729`), START `0x799800` (`.c:584737`), END `0x7A2510` (`.c:589607`), AFTER `0x7A2540` (`.c:589614`, RapidJSON).
   - Proofs: `0x799800` (`.c:584737`), `0x79A230` (`.c:585000`, `GameAnalytics`), `0x79A7F0` (`.c:585186`, `GetAdaptersInfo`), `0x79A970` (`.c:585240`, `CoCreateGuid`), `0x79AC80` (`.c:585401`, `Curl didn't not even work.`), `0x79B040` (`.c:585528`, `http://data-api.gameanalytics.com/heatmap`), `0x7A2510` (`.c:589607`).
6. **R6 RapidJSON static parser** `0x007A2540..0x007A515F` (`MODERNIZE`, **71** TODO: 18T/39S/13M/1L, `0` game classes; only called by GameAnalytics & already-SKIPPED `0x7Exxxx` HTTP patcher)
   - Boundary: BEFORE `0x7A2510` (`.c:589607`), START `0x7A2540` (`.c:589614`), END `0x7A5110` (`.c:591196`), AFTER `0x7A5160` (`.c:591204`, MD5).
   - Proofs: `0x7A2540` (`.c:589614`, `Expect either an object or array at root`), `0x7A2B60` (`.c:589963`, `Name of an object member must be a string`), `0x7A2CF0` (`.c:590015`), `0x7A33C0` (`.c:590344`, `Unknown escape character`), `0x7A4220` (`.c:590796`, `Number too big to store in double`), `0x7A5110` (`.c:591196`).
7. **R7 Static MD5 hash library** `0x007A5160..0x007A6B4F` (`MODERNIZE`, **25** TODO: 7T/15S/3M, `0` game classes; only called by `0x5348B0` login MD5 + GameAnalytics)
   - Boundary: BEFORE `0x7A5110` (`.c:591196`), START `0x7A5160` (`.c:591204`), END `0x7A6AF0` (`.c:591715`), AFTER `0x7A6B50` (`.c:591731`, AES/CSmtp).
   - Proofs: `0x7A5160` (`.c:591204`), `0x7A5340` (`.c:591272`), `0x7A60C0` (`.c:591496`, `%02x`), `0x7A61F0` (`.c:591536`), `0x7A6680` (`.c:591647`, `_byteswap_ulong`), `0x7A6940` (`.c:591700`, `0123456789abcdef`), `0x7A6AF0` (`.c:591715`).
8. **R8 SMTP/Crash-Mailer AES/MIME Crypto + `CSmtp`** `0x007A6B50..0x007AFFFF` (`SKIP_LEGACY`, **174** TODO: 81T/72S/19M/2L; classes: `CSmtp` only; **0** external callers outside `0x799800..0x7FFFFF` — contiguous with existing `0x7B0000..0x7BFFFF` SMTP SDK!)
   - Boundary: BEFORE `0x7A6AF0` (`.c:591715`), START `0x7A6B50` (`.c:591731`, AES key expansion), END `0x7ADE00` (`.c:594907`, `AUTH`/`LOGIN`/`CRAM-MD5ex`), AFTER `0x7B00A0` (`.c:595635`, already `SKIPPED`).
   - Proofs: `0x7A6B50` (`.c:591731`), `0x7A7CE0` (`.c:592020`), `0x7AA760` (`.c:593342`), `0x7AC5C0` (`.c:594315`, `CSmtp` `US-ASCII`), `0x7AC9B0` (`.c:594418`, `CSmtp`), `0x7ADE00` (`.c:594907`).
9. **R9 Expat XML Parser `xmltok`/`xmlrole` tail** `0x00890000..0x0089249F` (`SKIP_LEGACY`, **70** TODO: 10T/43S/16M/1L, `0` game classes; 100% of external callers are in already-`SKIPPED` `0x88xxxx`!)
   - Boundary: BEFORE `0x88FF80` (`.c:705744`, `SKIPPED`), START `0x890210` (`.c:705869`, UTF-8/16 classifier), END `0x892460` (`.c:707630`, `prologInitProcessor`), AFTER `0x8924A0` (`.c:707642`, `CNetWorking` `EnterCriticalSection`).
   - Proofs: `0x890210` (`.c:705869`), `0x890A80` (`.c:706349`, `UTF-16`), `0x8912D0` (`.c:706836`, `IMPLIED`/`REQUIRED`/`FIXED`), `0x891F00` (`.c:707352`, `ENTITY`/`ATTLIST`/`ELEMENT`), `0x8922F0` (`.c:707553`, `DOCTYPE`), `0x892460` (`.c:707630`).

---

### Part 2: 10 New Verified AST / Pattern Rules (`4,787` Non-Overlapping `TODO`)

1. **A1 `EMPTY_CONST_STUB`** (`MODERNIZE`, **413** TODO: 413T) — Fixes existing rule missing IDA's empty `;` body (`void foo(){;}`) and float const returns (`return 1.0;`).
   - Proofs: `0x404150` (`.c:133078`), `0x405A40` (`.c:133769`, `return 1.0;`), `0x483F20` (`.c:203634`), `0x4DC2A0` (`.c:255153`), `0x542D10` (`.c:312466`), `0x70D4D0` (`.c:522350`).
2. **A2 `MSVC_SCALAR_DTOR`** (`MODERNIZE`, **598** TODO: 598S) — Fixes existing rule missing `j__free(` (which only checked `j_j__free(`/`operator delete(` with `<=20` lines). Strictly requires `len(buf) <= 25` + `if ( (a2 & 1) != 0 ) (j__free|j_j__free|operator delete)(...)`.
   - Proofs: `0x402A60` (`.c:132585`), `0x404C50` (`.c:133430`), `0x4913F0` (`.c:211199`), `0x53B6F0` (`.c:308061`), `0x68B200` (`.c:467754`), `0x892C20` (`.c:707957`).
3. **A3 `STL_FREE_DEALLOC`** (`MODERNIZE`, **146** TODO: 146T, `0` classes) — Pure `std::allocator<T>::deallocate` (`j__free(Block);`).
   - Proofs: `0x40C580` (`.c:137839`), `0x4A2FA0` (`.c:221724`), `0x4E5270` (`.c:260781`), `0x5365B0` (`.c:305923`), `0x5F1060` (`.c:397159`), `0x66D190` (`.c:455720`).
4. **A4 `STL_PTR_CAT_DISPATCH`** (`MODERNIZE`, **552** TODO: 287T/241S/24M, `0` classes) — MSVC8/9 `std::_Ptr_cat` empty-tag returner (`char v1; return v1;`, 151 funcs) + direct callers (`std::_Copy_opt`/`_Uninit_copy`/`_Destroy_range` tag dispatchers, including 24 `std::deque` iterator copy dispatchers like `0x496F60` `.c:214570`).
   - Proofs: `0x40E610` (`.c:139071`, `return v1;`), `0x40E130` (`.c:138852`), `0x496F60` (`.c:214570`), `0x4C26E0` (`.c:239059`), `0x51A9A0` (`.c:290873`), `0x5DD420` (`.c:387439`).
5. **A5 `STL_EXC_ALLOCATOR`** (`MODERNIZE`, **278** TODO: 247S/31L, `0` classes, `0` non-STL strings across all 278!) — MSVC STL `std::allocator::allocate` (`_TI2_AVbad_alloc_std__`), `length_error`/`out_of_range` throwers (`"vector<T> too long"`, `"list<T> too long"`, `"deque<T> too long"`, `"map/set<T> too long"`, `"invalid map/set<T> iterator"`, etc.).
   - Proofs: `0x40C620` (`.c:137863`, `std::_Tree::erase`), `0x4AD720` (`.c:227284`), `0x4FB490` (`.c:273068`), `0x542C60` (`.c:312430`), `0x5F22B0` (`.c:397721`), `0x695F50` (`.c:472319`).
6. **A6 `STL_MEMMOVE_COPY`** (`MODERNIZE`, **116** TODO: 46T/70S, `0` classes) — Pure zero-`sub_` `memmove_s` (`<=25` lines) STL `_Copy_opt`/`_Move_backward_opt` helpers.
   - Proofs: `0x40E6C0` (`.c:139099`), `0x4C3AD0` (`.c:239756`), `0x51AB00` (`.c:290929`), `0x6961E0` (`.c:472430`), `0x7422E0` (`.c:545140`), `0x908CD0` (`.c:789944`).
7. **A7 `STL_CONTAINER_METHODS`** (`MODERNIZE`, **1,383** TODO: 413T/970S, `0` classes, `0` gameplay strings) — Exact MSVC8/9 STL container & iterator templates: `vector::size/cap/_Tidy/_Buy`, `list::clear/_Tidy/_Buynode/_Insert/iter++`, `_Tree::_Min/_Max`, `deque::operator[]`, `_Construct`, `_Fill_n`, `_Destroy_range`, `_Container_val` ctor, leaf iter `op==`/`op-`/`op+=`/`op-=`, post-inc/add-offset, and callee-verified `op!=` (`!iter_eq`) & `begin/end` (`iter_ctor`).
   - Proofs: `0x40B930` (`.c:137348`, `vector::size`), `0x4AD250` (`.c:227146`, `iter::op==`), `0x5112C0` (`.c:285674`, `_Construct`), `0x606C10` (`.c:408410`, `list::clear`), `0x429320` (`.c:153129`, `vector::_Tidy`), `0x496AA0` (`.c:214423`, `deque::op[]`).
8. **A8 `PURE_LEAF_ACCESSORS`** (`MODERNIZE`, **1,217** TODO: 613T/604S, `0` calls, `<=20` lines) — Pure zero-call single/pair-field getters/setters (`result = this; this[N] = a2; return result;`, `*this = a2; return this;`, global/float/byte/word/indexed/equality getters, out-param `result = a2; *a2 = [*]this[N]; return result;`, null-guard pointer getters `if (this[N]) return *(T*)(this[N]+M); else return 0/-1;`).
   - Proofs: `0x401760` (`.c:131983`), `0x402710` (`.c:132476`), `0x45A9B0` (`.c:180497`), `0x4E7400` (`.c:261874`), `0x56B0F0` (`.c:334625`), `0x415630` (`.c:143146`).
9. **A9 `POD_MEMSET_CTOR`** (`MODERNIZE`, **73** TODO: 73T, `0` classes) — Exact `memset(this, 0, N); return this;` POD default zero-init constructors.
   - Proofs: `0x41F4A0` (`.c:148604`), `0x4223F0` (`.c:149785`), `0x4BD080` (`.c:236216`), `0x58B2E0` (`.c:353599`), `0x5BCDE0` (`.c:370888`), `0x626FF0` (`.c:424279`).
10. **A10 `VTABLE_ONLY_CTOR`** (`MODERNIZE`, **11** TODO: 11T, zero calls) — Pure `*this = &Class::vftable; return this;` interface base ctors (`IQBI_Processor`, `IMouseObserver`, `IScrollObserver`, `ChatSystem::IAction`, etc.).
    - Proofs: `0x40E6F0` (`.c:139106`), `0x42A3B0` (`.c:153757`), `0x433F70` (`.c:159378`), `0x526DD0` (`.c:297934`), `0x5E97A0` (`.c:393672`), `0x5F8CA0` (`.c:401516`).

---

### Copy-Pasteable Code for `apply_symbol_claims.py`

#### 1) Append to `NON_GAMEPLAY_RANGES` (and optionally change existing `0x005CDC60` start to `0x005CDB50` instead of adding R2 separately):
```python
    (0x005CA0D0, 0x005CB30F, "SKIP_LEGACY", "non-gameplay static lib (HackShield SDK / AhnLab HSMS client glue .c:377918..378541; replaced by SynaptixGuard)"),
    (0x005CDB50, 0x005CDC5F, "MODERNIZE",   "non-gameplay static lib (DirectShow BaseClasses CTextureRenderer ctor & CBaseRenderer stubs .c:379637..379677; modernized in x64)"),
    (0x0078E980, 0x007960BF, "MODERNIZE",   "non-gameplay static lib (TinyXML 2.x static XML parser .c:579533..582981; modernized in x64)"),
    (0x007960C0, 0x007997FF, "MODERNIZE",   "non-gameplay static lib (Generic Win32 GetPrivateProfile* CIniFile utility + STL vectors .c:582982..584736; modernized in x64)"),
    (0x00799800, 0x007A253F, "SKIP_LEGACY", "non-gameplay static lib (GameAnalytics HTTP telemetry SDK .c:584737..589613; not ported)"),
    (0x007A2540, 0x007A515F, "MODERNIZE",   "non-gameplay static lib (RapidJSON static JSON parser .c:589614..591203; modernized in x64)"),
    (0x007A5160, 0x007A6B4F, "MODERNIZE",   "non-gameplay static lib (Static MD5 hash library .c:591204..591730; modernized via CNG/BCrypt in x64)"),
    (0x007A6B50, 0x007AFFFF, "SKIP_LEGACY", "non-gameplay static lib (SMTP crash-mailer AES/MIME crypto & CSmtp client .c:591731..595670; not ported)"),
    (0x00890000, 0x0089249F, "SKIP_LEGACY", "non-gameplay static lib (Expat XML parser xmltok/xmlrole tail .c:705869..707641; not ported)"),
```

#### 2) Extended `boilerplate_triage()` predicates + idempotent reset prefixes:
Add `"MSVC STL template"`, `"Pure leaf accessor"`, `"POD memset-zero"`, `"Vtable-only interface"` to the idempotency reset `r["notes"].startswith(...)` list in `main()`, and extend `boilerplate_triage()` with a 2-pass scan (pass 1 collects `ptr_cat_set`, `iter_eq_set`, `iter_ctor_set` across `RF_Online_415.bin.c`; pass 2 evaluates A1..A10 in order on `todo_addrs`):
```python
VAR_DECL_EXT_RE = re.compile(r"^(const\s+)?(unsigned\s+|signed\s+)?(int|char|void|short|long|__int64|_DWORD|_BYTE|_WORD|_QWORD|BOOL|float|double|DWORD|WORD|BYTE|LONG|ULONG|HRESULT|LPVOID|HANDLE|size_t)\s*\**\s*[a-zA-Z_]\w*(\[\d+\])?\s*;")
CALL_TOK_RE = re.compile(r"(?<![(\*])\b([A-Za-z_]\w*)\s*\(")
C_KW_TYPES = {"if","while","for","switch","return","sizeof","float","double","int","char","void","short","long","unsigned","signed","__int64","_DWORD","_BYTE","_WORD","_QWORD","DWORD","WORD","BYTE","BOOL","LONG","ULONG","size_t"}
A1_EMPTY_RE = re.compile(r"^(;|return(\s+(-?\d+(\.\d+)?f?|0x[0-9A-Fa-f]+|this|a1))?\s*;)$")
A2_DTOR_RE = re.compile(r"if\s*\(\s*\(a2\s*&\s*1\)\s*!=\s*0\s*\)\s*(?:\{\s*)?(?:j__free|j_j__free|operator delete)\(\s*(?:\([^)]*\))?(?:this|a1|Block)(?:\s*-\s*\d+)?\s*\)")
A3_FREE_RE = re.compile(r"^(return\s+)?(j__free|j_j__free|operator delete)\((a1|Block|this)\)\s*;$")
STL_EXC_KWS = ("_TI2_AVbad_alloc_std__", "_TI3_AVlength_error_std__", "_TI3_AVout_of_range_std__", '"vector<T> too long"', '"list<T> too long"', '"deque<T> too long"', '"map/set<T> too long"', '"invalid map/set<T> iterator"', '"invalid vector<T> subscript"', '"invalid deque<T> subscript"', '"string too long"', '"invalid string position"')
R_CONSTRUCT = re.compile(r"result = sub_[0-9A-Fa-f]+\(\d+u?, a1\);\s*v\d+ = \([^)]+\)result;\s*if \( result \)")
R_FILL = re.compile(r"(?:while \( a2 \)\s*\{\s*\*a1 = \*a3;\s*result = --a2;\s*\+\+a1;\s*\}|while \( 1 \)\s*\{\s*result = a1;\s*if \( a1 == a2 \)\s*break;\s*\*a1\+\+ = \*a3;\s*\}|for \( result = a1; result != a2; \+\+result \)\s*\*result = \*a3;\s*return result;)")
R_DESTROY = re.compile(r"while \( 1 \)\s*\{\s*result = a1;\s*if \( a1 == a2 \)\s*break;\s*sub_[0-9A-Fa-f]+\(a1\);\s*(?:\+\+a1|a1 \+= \d+);\s*\}")
R_VEC_TIDY = re.compile(r"if\s*\(\s*this\[1\]\s*\)\s*\{\s*sub_[0-9A-Fa-f]+\(this\[1\],\s*this\[2\]\);\s*sub_[0-9A-Fa-f]+\(\(void \*\)this\[1\],\s*\(this\[3\] - this\[1\]\)\s*(?:>>|/)\s*\d+\);\s*\}")
R_VEC_BUY = re.compile(r"this\[1\] = 0;\s*this\[2\] = 0;\s*this\[3\] = 0;\s*if\s*\(\s*!a2\s*\)\s*return 0;\s*if\s*\(\s*sub_[0-9A-Fa-f]+\(\) < a2\s*\)")
R_LIST_CLR = re.compile(r"Block = \*\(void \*\*\)sub_[0-9A-Fa-f]+\(this\[1\]\);\s*\*\(_DWORD \*\)sub_[0-9A-Fa-f]+\(this\[1\]\) = this\[1\];\s*\*\(_DWORD \*\)sub_[0-9A-Fa-f]+\(this\[1\]\) = this\[1\];\s*this\[2\] = 0;")
R_LIST_TIDY = re.compile(r"sub_[0-9A-Fa-f]+\(this\);\s*v\d+ = sub_[0-9A-Fa-f]+\(this\[1\]\);\s*sub_[0-9A-Fa-f]+\(v\d+\);\s*v\d+ = sub_[0-9A-Fa-f]+\(this\[1\]\);\s*sub_[0-9A-Fa-f]+\(v\d+\);\s*sub_[0-9A-Fa-f]+\(\(void \*\)this\[1\],\s*1u?\);")
R_LIST_BUY = re.compile(r"Block(?:\[0\])? = sub_[0-9A-Fa-f]+\(1u\);.*sub_[0-9A-Fa-f]+\(\(int\)Block", re.S)
R_LIST_INS = re.compile(r"v\d+ = sub_[0-9A-Fa-f]+\(&a2\);\s*v\d+ = a3;\s*v\d+ = \(int \*\)sub_[0-9A-Fa-f]+\(v\d+\);\s*v\d+ = sub_[0-9A-Fa-f]+\(this,\s*v\d+,\s*\*v\d+,\s*v\d+\);")
R_VAL_CTOR = re.compile(r"v\d+ = this;\s*v\d+ = this;\s*sub_[0-9A-Fa-f]+\(&v\d+(?:,\s*\(int\)&a\d+)?\);\s*sub_[0-9A-Fa-f]+\(v\d+,\s*(?:a2,\s*)?\(char\)v\d+\);")
R_DEQ_IDX = re.compile(r"if\s*\(\s*\*\(_DWORD \*\)\(\*this \+ 8\) <= v\d+\s*\)\s*v\d+ -= \*\(_DWORD \*\)\(\*this \+ 8\);")
R_TREE_MM = re.compile(r"(?:while\s*\(\s*1\s*\)\s*\{\s*v\d+ = \(int \*\)sub_[0-9A-Fa-f]+\(a1\);\s*if\s*\(\s*\*\(_BYTE \*\)sub_[0-9A-Fa-f]+\(\*v\d+\)\s*\)\s*break;|for \( i = \*\(_DWORD \*\)\(a1 \+ \d+\); !\*\(_BYTE \*\)\(i \+ \d+\); i = \*\(_DWORD \*\)\(i \+ \d+\) \)\s*result = i;)")
LHS_FIELD = r"(?:\*\s*\([A-Za-z0-9_ *]+\)\s*\(?(?:this|a1)(?:\s*\+\s*\d+)?\)?|\*(?:this|a1)|(?:this|a1)\[\d+\]|(?:this|a1)->\w+|(?:dword|byte|word|flt|dbl)_[0-9A-Fa-f]+)"
RHS_VAL = r"(?:a2|a1|-?\d+|0x[0-9A-Fa-f]+|\*(?:this|a1|a2|a3)|(?:this|a1)\[\d+\])"
GET_EXPR = r"(?:&?(?:dword|byte|word|flt|dbl|unk)_[0-9A-Fa-f]+|\*?(?:\([A-Za-z0-9_ *]+\)\s*)?\(?(?:this|a1)(?:\[\d+\]|->\w+|\s*\+\s*\d+)*\)?|\*(?:this|a1)\[\d+\]|(?:this|a1)\[\d+\]\s*==\s*(?:a2|-?\d+)|(?:this|a1)\[a2\s*\+\s*\d+\]|(?:this|a1)\[\d+\]\s*\+\s*\d+\s*\*\s*a2|\(int\)this\s*\+\s*\d+\s*\*\s*a2\s*\+\s*\d+)"
SET_SINGLE_RE = re.compile(rf"^{LHS_FIELD}\s*=\s*{RHS_VAL}\s*;$")
GET_SINGLE_RE = re.compile(rf"^return\s+{GET_EXPR}\s*;$")
GET_RES_RE = re.compile(rf"^result\s*=\s*{GET_EXPR}\s*;$")
RET_SIMPLE_RE = re.compile(r"^return\s+(this|a1|a2|result|-?\d+|0x[0-9A-Fa-f]+)\s*;$")
OUT_DEREF_RE = re.compile(r"^\*a2\s*=\s*\*?this\[\d+\]\s*;$")
MEMSET_CTOR_RE = re.compile(r"^memset\(this,\s*0,\s*(0x[0-9A-Fa-f]+|\d+)u?\);$")
VTABLE_CTOR_RE = re.compile(r"^(\*\(_DWORD \*\))?\*?(this|a1)\s*=\s*&.+`vftable'[^;]*;$")
```
(Exact match order A1→A10 yields the verified `4,787` non-overlapping `TODO` count after R1..R9.)
