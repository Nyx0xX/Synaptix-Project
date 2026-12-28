# SynaptixZoneServer (`synaptix-zoned`): status of every message

Written new on 2026-12-28 after stage 7 of the native parity audit. The exact layouts are in
`docs/contract/PACKETS.md`, the proof for every rule is in `NATIVE_PARITY_AUDIT.md`.

**What the words mean**

- `DONE`: the server handles the request with the layout and the rules of the original, as far as the audit
  could read them, and automatic tests of this repository cover the system. It does **not** mean that a real
  client was tried.
- `MISSING`: the server ignores the request (nothing is answered and the connection stays open).
- `WONT_IMPLEMENT`: decided by the owner (Decision 2 in `docs/OPEN_QUESTIONS.md`).
- Tried by the owner with the original client, on commit `50b502c`: booster cloak, skill and force range, skill buttons after
  a new login, mailbox. Everything of stage 3 to 7 still waits for that test.

## 1. Counts

| What | Count |
|---|---:|
| Requests of the client in the native `ClientLineAnalysis` | **298** |
| `DONE` | **297** |
| `MISSING` | **1** |
| Native handlers without an opcode of the client: `WONT_IMPLEMENT` or internal | **29** |
| Different messages from the original server to the client | **669** |
| of these sent by `synaptix-zoned` | **620** |
| not sent | **49** |

## 2. Formulas

All formulas of the first list (vital points, mastery, combat, crafting, dungeons) were replaced by the native ones in
stage 3 to 5. See the sections "Stage 3" to "Stage 5" of the audit.

## 3. Requests of the client

| Opcode | Native handler | N | Status | Dispatched at | Note |
|---|---|---:|---|---|---|
| `[1, 1]` | `EnterWorldRequest` | 202471 | DONE | `lobby_and_spawn.rs:613` |  |
| `[1, 6]` | `MoveLobbyRequest` | 202474 | DONE | `lobby_and_spawn.rs:663` |  |
| `[1, 8]` | `RegedCharRequest` | 202477 | DONE | `lobby_and_spawn.rs:664` |  |
| `[1, 10]` | `AddCharRequest` | 202480 | DONE | `lobby_and_spawn.rs:665` |  |
| `[1, 12]` | `DelCharRequest` | 202483 | DONE | `lobby_and_spawn.rs:666` |  |
| `[1, 14]` | `SelCharRequest` | 202486 | DONE | `lobby_and_spawn.rs:667` |  |
| `[1, 17]` | `TutorialProcessReport` | 202489 | DONE | `lobby_and_spawn.rs:668` |  |
| `[1, 22]` | `AliveCharRequest` | 202492 | DONE | `lobby_and_spawn.rs:671` |  |
| `[1, 26]` | `NotifyLocalTimeRequest` | 202495 | DONE | `lobby_and_spawn.rs:672` |  |
| `[2, 1]` | `ChatOperatorRequest` | 202507 | DONE | `chat_and_gm.rs:298` |  |
| `[2, 2]` | `ChatCircleRequest` | 202510 | DONE | `chat_and_gm.rs:320` |  |
| `[2, 3]` | `ChatFarRequest` | 202513 | DONE | `chat_and_gm.rs:330` |  |
| `[2, 5]` | `ChatPartyRequest` | 202516 | DONE | `chat_and_gm.rs:330` |  |
| `[2, 6]` | `ChatRaceRequest` | 202519 | DONE | `chat_and_gm.rs:340` |  |
| `[2, 7]` | `ChatCheatRequest` | 202522 | DONE | `chat_and_gm.rs:345` |  |
| `[2, 8]` | `ChatManageRequest` | 202525 | DONE | `chat_and_gm.rs:340` |  |
| `[2, 9]` | `ChatMgrWhisperRequest` | 202528 | DONE | `chat_and_gm.rs:356` |  |
| `[2, 10]` | `ChatMapRecvYesOrNo` | 202531 | DONE | `chat_and_gm.rs:376` |  |
| `[2, 11]` | `ChatMapRequest` | 202534 | DONE | `chat_and_gm.rs:381` |  |
| `[2, 12]` | `ChatRaceBossRequest` | 202537 | DONE | `chat_and_gm.rs:387` |  |
| `[2, 13]` | `ChatGuildEstSenRequest` | 202540 | DONE | `chat_and_gm.rs:405` |  |
| `[2, 14]` | `ChatRePresentationRequest` | 202543 | DONE | `chat_and_gm.rs:387` |  |
| `[2, 15]` | `ChatAllRecvYesOrNo` | 202546 | DONE | `chat_and_gm.rs:410` |  |
| `[2, 16]` | `ChatAllRequest` | 202549 | DONE | `chat_and_gm.rs:416` |  |
| `[2, 17]` | `ChatGreetingMsg_GM` | 202552 | DONE | `chat_and_gm.rs:457` |  |
| `[2, 18]` | `ChatGreetingMsg_RACE` | 202555 | DONE | `chat_and_gm.rs:457` |  |
| `[2, 19]` | `ChatGreetingMsg_GUILD` | 202558 | DONE | `chat_and_gm.rs:457` |  |
| `[2, 20]` | `ChatTradeRequestMsg` | 202561 | DONE | `chat_and_gm.rs:424` |  |
| `[2, 99]` | `ChatGuildRequest` | 202564 | DONE | `chat_and_gm.rs:435` |  |
| `[2, 101]` | `ChatMultiFarRequest` | 202567 | DONE | `chat_and_gm.rs:440` |  |
| `[2, 104]` | `ChatRaceBossCryRequest` | 202570 | DONE | `chat_and_gm.rs:446` |  |
| `[2, 105]` | `ChatGmNoticeRequest` | 202573 | DONE | `chat_and_gm.rs:462` |  |
| `[3, 1]` | `NewPosStartRequest` | 202585 | DONE | `lobby_and_spawn.rs:696` |  |
| `[3, 3]` | `BaseDownloadRequest` | 202588 | DONE | `lobby_and_spawn.rs:697` |  |
| `[3, 5]` | `InvenDownloadRequest` | 202591 | DONE | `lobby_and_spawn.rs:698` |  |
| `[3, 7]` | `CumDownloadRequest` | 202594 | DONE | `lobby_and_spawn.rs:699` |  |
| `[3, 9]` | `ForceDownloadRequest` | 202597 | DONE | `lobby_and_spawn.rs:700` |  |
| `[3, 11]` | `QuestDownloadRequest` | 202600 | DONE | `lobby_and_spawn.rs:701` |  |
| `[3, 13]` | `SpecialDownloadRequest` | 202603 | DONE | `lobby_and_spawn.rs:702` |  |
| `[3, 30]` | `OtherShapeRequest` | 202606 | DONE | `lobby_and_spawn.rs:703` |  |
| `[3, 37]` | `Revival` | 202609 | DONE | `lobby_and_spawn.rs:704` |  |
| `[3, 41]` | `ExitWorldRequest` | 202612 | DONE | `lobby_and_spawn.rs:709` |  |
| `[3, 46]` | `LinkBoardDownloadRequest` | 202615 | DONE | `lobby_and_spawn.rs:711` |  |
| `[3, 49]` | `MacroDownLoadRequest` | 202618 | DONE | `lobby_and_spawn.rs:712` |  |
| `[3, 54]` | `AMP_DownloadRequest` | 202621 | DONE | `lobby_and_spawn.rs:714` |  |
| `[4, 1]` | `NextPoint` | 202633 | DONE | `lobby_and_spawn.rs:715` |  |
| `[4, 2]` | `RealMovPosRequest` | 202636 | DONE | `lobby_and_spawn.rs:716` |  |
| `[4, 19]` | `Stop` | 202639 | DONE | `lobby_and_spawn.rs:717` |  |
| `[4, 26]` | `GotoBasePortalRequest` | 202642 | DONE | `lobby_and_spawn.rs:718` |  |
| `[4, 28]` | `GotoAvatorRequest` | 202645 | DONE | `lobby_and_spawn.rs:719` |  |
| `[4, 31]` | `MoveTypeChangeRequeset` | 202648 | DONE | `lobby_and_spawn.rs:720` |  |
| `[4, 32]` | `MoveInfoRequeset` | 202651 | DONE | `lobby_and_spawn.rs:721` |  |
| `[4, 33]` | `PlayerInfoResult` | 202654 | DONE | `lobby_and_spawn.rs:1194` |  |
| `[5, 1]` | `AttackPersonalRequest` | 202666 | DONE | `lobby_and_spawn.rs:729` |  |
| `[5, 2]` | `AttackSkillRequest` | 202669 | DONE | `lobby_and_spawn.rs:734` |  |
| `[5, 3]` | `AttackForceRequest` | 202672 | DONE | `lobby_and_spawn.rs:739` |  |
| `[5, 4]` | `AttackUnitRequest` | 202675 | DONE | `lobby_and_spawn.rs:744` |  |
| `[5, 5]` | `AttackTestRequest` | 202678 | DONE | `lobby_and_spawn.rs:1195` |  |
| `[5, 55]` | `AttackSiegeRequest` | 202681 | DONE | `lobby_and_spawn.rs:749` |  |
| `[7, 2]` | `ItemboxTakeRequest` | 202694 | DONE | `lobby_and_spawn.rs:1113` |  |
| `[7, 5]` | `ThrowStorageRequest` | 202697 | DONE | `lobby_and_spawn.rs:1118` |  |
| `[7, 7]` | `UsePotionRequest` | 202700 | DONE | `lobby_and_spawn.rs:1123` |  |
| `[7, 9]` | `EquipPartRequest` | 202703 | DONE | `lobby_and_spawn.rs:1128` |  |
| `[7, 11]` | `EmbellishRequest` | 202706 | DONE | `lobby_and_spawn.rs:1133` |  |
| `[7, 13]` | `OffPartRequest` | 202709 | DONE | `lobby_and_spawn.rs:1138` |  |
| `[7, 15]` | `MakeItemRequest` | 202712 | DONE | `lobby_and_spawn.rs:1143` |  |
| `[7, 17]` | `UpgradeItemRequest` | 202715 | DONE | `lobby_and_spawn.rs:1148` |  |
| `[7, 19]` | `DownGradeItemRequest` | 202718 | DONE | `lobby_and_spawn.rs:1153` |  |
| `[7, 21]` | `AddBagRequest` | 202721 | DONE | `lobby_and_spawn.rs:1158` |  |
| `[7, 26]` | `UseRecoverLossExpItemRequest` | 202724 | DONE | `lobby_and_spawn.rs:810` |  |
| `[7, 28]` | `CombineItemRequest` | 202727 | DONE | `lobby_and_spawn.rs:1164` |  |
| `[7, 30]` | `ExchangeItemRequest` | 202730 | DONE | `lobby_and_spawn.rs:1169` |  |
| `[7, 32]` | `CombineExItemRequest` | 202733 | DONE | `lobby_and_spawn.rs:1174` |  |
| `[7, 35]` | `CombineExItemAcceptRequest` | 202736 | DONE | `lobby_and_spawn.rs:1179` |  |
| `[7, 37]` | `UseFireCrackerItemRequest` | 202739 | DONE | `lobby_and_spawn.rs:1184` |  |
| `[7, 45]` | `SetItemCheckRequest` | 202742 | DONE | `lobby_and_spawn.rs:1189` |  |
| `[7, 46]` | `UseSoccerBallItemRequest` | 202745 | DONE | `lobby_and_spawn.rs:1200` |  |
| `[7, 49]` | `UseRadarItemRequest` | 202748 | DONE | `minor_requests.rs:119` |  |
| `[7, 51]` | `RadarCharListRequest` | 202751 | DONE | `minor_requests.rs:119` |  |
| `[7, 59]` | `NPCLinkCheckItemRequest` | 202754 | DONE | `minor_requests.rs:119` |  |
| `[7, 63]` | `UseRecallTeleportItemRequest` | 202757 | DONE | `lobby_and_spawn.rs:713` |  |
| `[7, 66]` | `CharacterRenameCash` | 202760 | DONE | `lobby_and_spawn.rs:1163` |  |
| `[7, 75]` | `TalikCrystalExchangeRequest` | 202763 | DONE | `minor_requests.rs:119` |  |
| `[8, 1]` | `MovePortalRequest` | 202775 | DONE | `lobby_and_spawn.rs:1208` |  |
| `[8, 3]` | `RegistBindRequest` | 202778 | DONE | `lobby_and_spawn.rs:1209` |  |
| `[8, 9]` | `EnterReturnGateRequest` | 202781 | DONE | `lobby_and_spawn.rs:1222` |  |
| `[11, 6]` | `SelectClassRequest` | 202793 | DONE | `lobby_and_spawn.rs:803` |  |
| `[11, 24]` | `InitClassRequest` | 202796 | DONE | `lobby_and_spawn.rs:804` |  |
| `[11, 26]` | `InitClassCostRequest` | 202799 | DONE | `lobby_and_spawn.rs:809` |  |
| `[11, 28]` | `CanSelectClassRequest` | 202802 | DONE | `minor_requests.rs:119` |  |
| `[11, 33]` | `SelectPcBangRewardRequest` | 202805 | DONE | `lobby_and_spawn.rs:1201` |  |
| `[12, 1]` | `BuyStoreRequest` | 202817 | DONE | `lobby_and_spawn.rs:1302` |  |
| `[12, 4]` | `SellStoreRequest` | 202820 | DONE | `lobby_and_spawn.rs:1307` |  |
| `[12, 8]` | `StoreListRequest` | 202823 | DONE | `lobby_and_spawn.rs:1312` |  |
| `[12, 10]` | `ExchangeDalantForGoldRequest` | 202826 | DONE | `lobby_and_spawn.rs:1313` |  |
| `[12, 11]` | `ExchangeGoldForDalantRequest` | 202829 | DONE | `lobby_and_spawn.rs:1318` |  |
| `[12, 17]` | `LimitItemNumRequest` | 202832 | DONE | `lobby_and_spawn.rs:1323` |  |
| `[12, 19]` | `TalikRecorverList` | 202835 | DONE | `lobby_and_spawn.rs:1328` |  |
| `[12, 21]` | `PvpCashRecorverWithTalik` | 202838 | DONE | `lobby_and_spawn.rs:1329` |  |
| `[12, 23]` | `PcBangPrimiumCouponRequest` | 202841 | **MISSING** | - | PC room coupon: only for nation 410 |
| `[13, 2]` | `ForceInvenChangeRequest` | 202854 | DONE | `lobby_and_spawn.rs:1227` |  |
| `[13, 4]` | `AnimusInvenChangeRequest` | 202857 | DONE | `lobby_and_spawn.rs:1232` |  |
| `[13, 6]` | `ResSeparationRequest` | 202860 | DONE | `lobby_and_spawn.rs:1334` |  |
| `[13, 8]` | `ResDivisionRequest` | 202863 | DONE | `lobby_and_spawn.rs:1339` |  |
| `[13, 12]` | `PotionSocketSeparationRequest` | 202866 | DONE | `lobby_and_spawn.rs:1344` |  |
| `[13, 14]` | `PotionSocketDivisionRequest` | 202869 | DONE | `lobby_and_spawn.rs:1349` |  |
| `[13, 16]` | `AlterItemSlotRequest` | 202872 | DONE | `lobby_and_spawn.rs:1354` |  |
| `[13, 17]` | `AlterLinkBoardSlotRequest` | 202875 | DONE | `lobby_and_spawn.rs:680` |  |
| `[13, 18]` | `PvpRankListRequest` | 202878 | DONE | `lobby_and_spawn.rs:907` |  |
| `[13, 21]` | `ModeChangeRequest` | 202881 | DONE | `lobby_and_spawn.rs:1359` |  |
| `[13, 22]` | `GustureRequest` | 202884 | DONE | `lobby_and_spawn.rs:1360` |  |
| `[13, 25]` | `AlterWindowInfoRequest` | 202887 | DONE | `lobby_and_spawn.rs:681` |  |
| `[13, 26]` | `SetTargetObjectRequest` | 202890 | DONE | `lobby_and_spawn.rs:1392` |  |
| `[13, 28]` | `ReleaseTargetObjectRequest` | 202893 | DONE | `lobby_and_spawn.rs:682` |  |
| `[13, 30]` | `PartyReqBlockReport` | 202896 | DONE | `lobby_and_spawn.rs:683` |  |
| `[13, 31]` | `WhisperBlockReport` | 202899 | DONE | `lobby_and_spawn.rs:684` |  |
| `[13, 32]` | `TradeBlockReport` | 202902 | DONE | `lobby_and_spawn.rs:685` |  |
| `[13, 35]` | `GuildBattleBlockReport` | 202905 | DONE | `lobby_and_spawn.rs:686` |  |
| `[13, 36]` | `PlayerMacroUpdate` | 202908 | DONE | `lobby_and_spawn.rs:687` |  |
| `[13, 37]` | `TotalGuildRankRequest` | 202911 | DONE | `lobby_and_spawn.rs:1361` |  |
| `[13, 39]` | `WeeklyGuildRankRequest` | 202914 | DONE | `lobby_and_spawn.rs:1361` |  |
| `[13, 103]` | `SetRaceBossCryMsgRequest` | 202917 | DONE | `minor_requests.rs:119` |  |
| `[13, 104]` | `NotifyRaceBossCryMsg` | 202920 | DONE | `minor_requests.rs:119` |  |
| `[13, 106]` | `SetGroupTargetObjectRequest` | 202923 | DONE | `lobby_and_spawn.rs:1402` |  |
| `[13, 108]` | `ReleaseGroupTargetObjectRequest` | 202926 | DONE | `lobby_and_spawn.rs:1407` |  |
| `[13, 113]` | `SetGroupMapPointRequest` | 202932 | DONE | `minor_requests.rs:119` |  |
| `[13, 115]` | `RequestPatriarchPunishment` | 202935 | DONE | `lobby_and_spawn.rs:1237` |  |
| `[13, 118]` | `RequestTaxRate` | 202938 | DONE | `lobby_and_spawn.rs:874` |  |
| `[13, 120]` | `RequestChangeTaxRate` | 202941 | DONE | `lobby_and_spawn.rs:875` |  |
| `[13, 127]` | `RequestUILockInit` | 202944 | DONE | `lobby_and_spawn.rs:688` |  |
| `[13, 129]` | `RequestUILockUserCertify` | 202947 | DONE | `lobby_and_spawn.rs:689` |  |
| `[13, 131]` | `RequestUILockUpdateInfo` | 202950 | DONE | `lobby_and_spawn.rs:692` |  |
| `[13, 134]` | `RequestUILockFindPW` | 202953 | DONE | `lobby_and_spawn.rs:695` |  |
| `[13, 145]` | `RequestTLLogoutTime` | 202956 | DONE | `lobby_and_spawn.rs:1206` |  |
| `[14, 1]` | `MineStartRequest` | 202968 | DONE | `lobby_and_spawn.rs:880` |  |
| `[14, 3]` | `MineCancleRequest` | 202971 | DONE | `lobby_and_spawn.rs:885` |  |
| `[14, 9]` | `ResCuttingRequest` | 202974 | DONE | `lobby_and_spawn.rs:886` |  |
| `[14, 11]` | `OreIntoBagRequest` | 202977 | DONE | `lobby_and_spawn.rs:891` |  |
| `[14, 13]` | `CuttingCompleteRequest` | 202980 | DONE | `lobby_and_spawn.rs:902` |  |
| `[14, 15]` | `OpenUI` | 202984 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 17]` | `CloseUI` | 202988 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 18]` | `StartWorkMachine` | 202992 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 19]` | `StopWorkMachine` | 202996 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 20]` | `SelectOreType` | 203000 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 21]` | `GetOutOre` | 203004 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 23]` | `MoveOrePos` | 203008 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 24]` | `BatteryCharge` | 203012 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 26]` | `OreMerge` | 203016 | DONE | `lobby_and_spawn.rs:903` |  |
| `[14, 42]` | `make_storagebox` | 203020 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 44]` | `install` | 203024 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 46]` | `uninstall` | 203028 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 48]` | `selectore` | 203032 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 50]` | `insert_battery` | 203036 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 52]` | `extract_battery` | 203040 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 56]` | `pop_ore` | 203044 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 61]` | `Open_InvenUI` | 203048 | DONE | `lobby_and_spawn.rs:899` |  |
| `[14, 63]` | `Open_InfoUI` | 203052 | DONE | `lobby_and_spawn.rs:899` |  |
| `[16, 1]` | `PartyJoinInvitation` | 203064 | DONE | `lobby_and_spawn.rs:927` |  |
| `[16, 3]` | `PartyJoinInvitationAnswer` | 203067 | DONE | `lobby_and_spawn.rs:932` |  |
| `[16, 4]` | `PartyJoinApplication` | 203070 | DONE | `lobby_and_spawn.rs:937` |  |
| `[16, 6]` | `PartyJoinApplicatiohAnswer` | 203073 | DONE | `lobby_and_spawn.rs:942` |  |
| `[16, 9]` | `PartyLeaveSelfRequest` | 203076 | DONE | `lobby_and_spawn.rs:947` |  |
| `[16, 11]` | `PartyLeaveCompulsionRequest` | 203079 | DONE | `lobby_and_spawn.rs:948` |  |
| `[16, 13]` | `PartyDisjointRequest` | 203082 | DONE | `lobby_and_spawn.rs:953` |  |
| `[16, 15]` | `PartySuccessionRequest` | 203085 | DONE | `lobby_and_spawn.rs:954` |  |
| `[16, 17]` | `PartyLockRequest` | 203088 | DONE | `lobby_and_spawn.rs:959` |  |
| `[16, 28]` | `AlterPartyLootShareRequest` | 203091 | DONE | `lobby_and_spawn.rs:964` |  |
| `[16, 31]` | `AwayPartyInvitation` | 203094 | DONE | `lobby_and_spawn.rs:969` |  |
| `[16, 34]` | `AwayPartyInvitationAnswer` | 203097 | DONE | `lobby_and_spawn.rs:974` |  |
| `[17, 1]` | `ForceRequest` | 203109 | DONE | `lobby_and_spawn.rs:754` |  |
| `[17, 4]` | `SkillRequest` | 203112 | DONE | `lobby_and_spawn.rs:759` |  |
| `[17, 7]` | `ClassSkillRequest` | 203115 | DONE | `lobby_and_spawn.rs:764` |  |
| `[17, 18]` | `MakeTowerRequest` | 203118 | DONE | `lobby_and_spawn.rs:769` |  |
| `[17, 20]` | `BackTowerRequest` | 203121 | DONE | `lobby_and_spawn.rs:774` |  |
| `[17, 27]` | `MakeTrapRequest` | 203124 | DONE | `lobby_and_spawn.rs:779` |  |
| `[17, 34]` | `DecideRecallRequest` | 203127 | DONE | `lobby_and_spawn.rs:1242` |  |
| `[17, 38]` | `BackTrapRequest` | 203130 | DONE | `lobby_and_spawn.rs:784` |  |
| `[17, 40]` | `ForceRecallTeleportRequest` | 203133 | DONE | `lobby_and_spawn.rs:1247` |  |
| `[17, 41]` | `SkillRecallTeleportRequest` | 203136 | DONE | `lobby_and_spawn.rs:1247` |  |
| `[17, 42]` | `ClassSkillRecallTeleportRequest` | 203139 | DONE | `lobby_and_spawn.rs:1247` |  |
| `[17, 99]` | `ThrowSkillRequest` | 203145 | DONE | `lobby_and_spawn.rs:1252` |  |
| `[17, 102]` | `ThrowUnitRequest` | 203148 | DONE | `lobby_and_spawn.rs:1257` |  |
| `[18, 1]` | `DTradeAskRequest` | 203160 | DONE | `lobby_and_spawn.rs:980` |  |
| `[18, 4]` | `DTradeAnswerRequest` | 203163 | DONE | `lobby_and_spawn.rs:985` |  |
| `[18, 7]` | `DTradeCancleRequest` | 203166 | DONE | `lobby_and_spawn.rs:990` |  |
| `[18, 10]` | `DTradeLockRequest` | 203169 | DONE | `lobby_and_spawn.rs:991` |  |
| `[18, 13]` | `DTradeAddRequest` | 203172 | DONE | `lobby_and_spawn.rs:992` |  |
| `[18, 16]` | `DTradeDelRequest` | 203175 | DONE | `lobby_and_spawn.rs:997` |  |
| `[18, 19]` | `DTradeBetRequest` | 203178 | DONE | `lobby_and_spawn.rs:1002` |  |
| `[18, 22]` | `DTradeOKRequest` | 203181 | DONE | `lobby_and_spawn.rs:1007` |  |
| `[20, 1]` | `ObjectServerPosRequest` | 203191 | DONE | `minor_requests.rs:119` |  |
| `[22, 1]` | `AnimusRecallRequest` | 203200 | DONE | `lobby_and_spawn.rs:811` |  |
| `[22, 3]` | `AnimusReturnRequest` | 203203 | DONE | `lobby_and_spawn.rs:816` |  |
| `[22, 5]` | `AnimusCommandRequest` | 203206 | DONE | `lobby_and_spawn.rs:817` |  |
| `[22, 7]` | `AnimusTargetRequest` | 203209 | DONE | `lobby_and_spawn.rs:822` |  |
| `[23, 1]` | `UnitFrameBuyRequest` | 203221 | DONE | `lobby_and_spawn.rs:827` |  |
| `[23, 3]` | `UnitSellRequest` | 203224 | DONE | `lobby_and_spawn.rs:832` |  |
| `[23, 5]` | `UnitPartTuningRequest` | 203227 | DONE | `lobby_and_spawn.rs:837` |  |
| `[23, 7]` | `UnitFrameRepairRequest` | 203230 | DONE | `lobby_and_spawn.rs:842` |  |
| `[23, 9]` | `UnitBulletFillRequest` | 203233 | DONE | `lobby_and_spawn.rs:847` |  |
| `[23, 11]` | `UnitPackFillRequest` | 203236 | DONE | `lobby_and_spawn.rs:852` |  |
| `[23, 13]` | `UnitDeliveryRequest` | 203239 | DONE | `lobby_and_spawn.rs:857` |  |
| `[23, 15]` | `UnitReturnRequest` | 203242 | DONE | `lobby_and_spawn.rs:862` |  |
| `[23, 17]` | `UnitTakeRequest` | 203245 | DONE | `lobby_and_spawn.rs:863` |  |
| `[23, 19]` | `UnitLeaveRequest` | 203248 | DONE | `lobby_and_spawn.rs:864` |  |
| `[23, 23]` | `UnitBulletReplaceRequest` | 203251 | DONE | `lobby_and_spawn.rs:869` |  |
| `[24, 3]` | `SelectWaitedQuestReport` | 203264 | DONE | `lobby_and_spawn.rs:1013` |  |
| `[24, 9]` | `QuestSelectRewardReport` | 203267 | DONE | `lobby_and_spawn.rs:1018` |  |
| `[24, 10]` | `NPCDialogRequest` | 203270 | DONE | `lobby_and_spawn.rs:1023` |  |
| `[24, 11]` | `NPCWatchingRequest` | 203273 | DONE | `lobby_and_spawn.rs:1028` |  |
| `[24, 14]` | `BriefPassReport` | 203276 | DONE | `lobby_and_spawn.rs:1033` |  |
| `[24, 17]` | `NPCQuestRequest` | 203279 | DONE | `lobby_and_spawn.rs:1038` |  |
| `[24, 20]` | `NPCQuestListRequest` | 203282 | DONE | `lobby_and_spawn.rs:1043` |  |
| `[24, 49]` | `QuestGiveupRequest` | 203285 | DONE | `lobby_and_spawn.rs:1048` |  |
| `[25, 24]` | `MoveToOwnStoneMapRequest` | 203295 | DONE | `lobby_and_spawn.rs:1262` |  |
| `[26, 1]` | `ProposeVoteRequest` | 203303 | DONE | `lobby_and_spawn.rs:1265` |  |
| `[26, 5]` | `CastVoteRequest` | 203307 | DONE | `lobby_and_spawn.rs:1270` |  |
| `[27, 1]` | `GuildEstablishRequest` | 203319 | DONE | `guild.rs:1603` |  |
| `[27, 5]` | `GuildDownloadRequest` | 203322 | DONE | `guild.rs:1604` |  |
| `[27, 6]` | `GuildJoinApplyRequest` | 203325 | DONE | `guild.rs:1605` |  |
| `[27, 10]` | `GuildJoinApplyCancelRequest` | 203328 | DONE | `guild.rs:1606` |  |
| `[27, 13]` | `GuildJoinAcceptRequest` | 203331 | DONE | `guild.rs:1607` |  |
| `[27, 16]` | `GuildSelfLeaveRequest` | 203334 | DONE | `guild.rs:1608` |  |
| `[27, 19]` | `GuildOfferSuggestRequest` | 203337 | DONE | `guild.rs:1609` |  |
| `[27, 21]` | `GuildCancelSuggestRequest` | 203340 | DONE | `guild.rs:1610` |  |
| `[27, 25]` | `GuildVoteRequest` | 203343 | DONE | `guild.rs:1611` |  |
| `[27, 33]` | `GuildQueryInfoRequest` | 203346 | DONE | `guild.rs:1612` |  |
| `[27, 35]` | `GuildPushMoneyRequest` | 203349 | DONE | `guild.rs:1613` |  |
| `[27, 47]` | `GuildBattlePossibleGuildBattleList` | 203352 | DONE | `guild.rs:1614` |  |
| `[27, 50]` | `GuildBattleRankListRequest` | 203358 | DONE | `guild.rs:1615` |  |
| `[27, 56]` | `GuildBattleJoinGuildBattleRequest` | 203361 | DONE | `guild.rs:1616` |  |
| `[27, 58]` | `GuildBattleReservedScheduleRequest` | 203364 | DONE | `guild.rs:1617` |  |
| `[27, 62]` | `GuildBattleCurrentBattleInfoRequest` | 203370 | DONE | `guild.rs:1618` |  |
| `[27, 70]` | `GuildBattleTakeGravityStoneRequest` | 203376 | DONE | `guild.rs:1619` |  |
| `[27, 71]` | `GuildBattleGetGravityStoneRequest` | 203382 | DONE | `guild.rs:1620` |  |
| `[27, 73]` | `GuildBattleGoalRequest` | 203388 | DONE | `guild.rs:1621` |  |
| `[27, 102]` | `GuildRoomRentRequest` | 203391 | DONE | `guild.rs:1622` |  |
| `[27, 104]` | `GuildRoomEnterRequest` | 203394 | DONE | `guild.rs:1623` |  |
| `[27, 106]` | `GuildRoomOutRequest` | 203397 | DONE | `guild.rs:1624` |  |
| `[27, 108]` | `GuildRoomRestTimeRequest` | 203400 | DONE | `guild.rs:1626` |  |
| `[27, 111]` | `GuildHonorListRequest` | 203403 | DONE | `guild.rs:1627` |  |
| `[27, 113]` | `GuildSetHonorRequest` | 203406 | DONE | `guild.rs:1628` |  |
| `[27, 115]` | `GuildListRequest` | 203409 | DONE | `guild.rs:1629` |  |
| `[27, 118]` | `GuildNextHonorListRequest` | 203412 | DONE | `guild.rs:1630` |  |
| `[27, 123]` | `GuildManageRequest` | 203415 | DONE | `guild.rs:1631` |  |
| `[28, 1]` | `TransformSiegeModeRequest` | 203426 | DONE | `lobby_and_spawn.rs:1275` |  |
| `[28, 4]` | `ReleaseSiegeModeRequest` | 203430 | DONE | `lobby_and_spawn.rs:1280` |  |
| `[29, 4]` | `BillingInfoRequest` | 203440 | DONE | `minor_requests.rs:119` |  |
| `[30, 3]` | `ATradeRegItemRequest` | 203450 | DONE | `lobby_and_spawn.rs:1055` |  |
| `[30, 9]` | `ATradeAdjustPriceRequest` | 203453 | DONE | `lobby_and_spawn.rs:1060` |  |
| `[30, 11]` | `ATradeClearItemRequest` | 203456 | DONE | `lobby_and_spawn.rs:1065` |  |
| `[30, 23]` | `ATradeTaxRateRequest` | 203459 | DONE | `lobby_and_spawn.rs:1070` |  |
| `[30, 30]` | `ATradeBuyItemRequest` | 203462 | DONE | `lobby_and_spawn.rs:1071` |  |
| `[30, 32]` | `ATradeRegedListRequest` | 203465 | DONE | `lobby_and_spawn.rs:1076` |  |
| `[30, 34]` | `ATradeReRegistRequest` | 203468 | DONE | `lobby_and_spawn.rs:1081` |  |
| `[31, 3]` | `BuddyDownloadRequest` | 203480 | DONE | `lobby_and_spawn.rs:1511` |  |
| `[31, 8]` | `BuddyAddRequest` | 203483 | DONE | `lobby_and_spawn.rs:1512` |  |
| `[31, 12]` | `BuddyAddAnswer` | 203486 | DONE | `lobby_and_spawn.rs:1517` |  |
| `[31, 15]` | `BuddyDelRequest` | 203489 | DONE | `lobby_and_spawn.rs:1522` |  |
| `[33, 5]` | `TransShipRenewTicketRequest` | 203499 | DONE | `lobby_and_spawn.rs:710` |  |
| `[34, 1]` | `TrunkEstRequest` | 203508 | DONE | `lobby_and_spawn.rs:1412` |  |
| `[34, 3]` | `TrunkDownloadRequest` | 203511 | DONE | `lobby_and_spawn.rs:1417` |  |
| `[34, 5]` | `TrunkChangePasswdRequest` | 203514 | DONE | `lobby_and_spawn.rs:1422` |  |
| `[34, 7]` | `TrunkExtendRequest` | 203517 | DONE | `lobby_and_spawn.rs:1427` |  |
| `[34, 9]` | `TrunkAlterItemSlotRequest` | 203520 | DONE | `lobby_and_spawn.rs:1428` |  |
| `[34, 10]` | `TrunkResDivisionRequest` | 203523 | DONE | `lobby_and_spawn.rs:1433` |  |
| `[34, 12]` | `TrunkPotionDivisionRequest` | 203526 | DONE | `lobby_and_spawn.rs:1438` |  |
| `[34, 14]` | `TrunkIoMoveRequest` | 203529 | DONE | `lobby_and_spawn.rs:1443` |  |
| `[34, 15]` | `TrunkIoSwapRequest` | 203532 | DONE | `lobby_and_spawn.rs:1448` |  |
| `[34, 16]` | `TrunkIoMergeRequest` | 203535 | DONE | `lobby_and_spawn.rs:1453` |  |
| `[34, 18]` | `TrunkIoMoneyRequest` | 203538 | DONE | `lobby_and_spawn.rs:1458` |  |
| `[34, 20]` | `TrunkPwHintIndexRequest` | 203541 | DONE | `lobby_and_spawn.rs:1463` |  |
| `[34, 22]` | `TrunkHintAnswerRequest` | 203544 | DONE | `lobby_and_spawn.rs:1464` |  |
| `[34, 24]` | `TrunkCreateCostIsFreeRequest` | 203547 | DONE | `lobby_and_spawn.rs:1469` |  |
| `[35, 201]` | `DarkHoleOpenRequest` | 203559 | DONE | `lobby_and_spawn.rs:1283` |  |
| `[35, 203]` | `DarkHoleEnterRequest` | 203562 | DONE | `lobby_and_spawn.rs:1288` |  |
| `[35, 205]` | `DarkHoleGiveupOutRequest` | 203565 | DONE | `lobby_and_spawn.rs:1293` |  |
| `[35, 207]` | `DarkHoleClearOutRequest` | 203568 | DONE | `lobby_and_spawn.rs:1296` |  |
| `[35, 210]` | `DarkHoleAnswerReenterRequest` | 203571 | DONE | `lobby_and_spawn.rs:1299` |  |
| `[52, 1]` | `BossSMSMsgRequest` | 203581 | DONE | `lobby_and_spawn.rs:1207` |  |
| `[56, 1]` | `Doit` | 203592 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 3]` | `Doit` | 203597 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 4]` | `Doit` | 203602 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 8]` | `Doit` | 203607 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 10]` | `Doit` | 203612 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 12]` | `Doit` | 203617 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 15]` | `Doit` | 203622 | DONE | `lobby_and_spawn.rs:912` |  |
| `[56, 16]` | `Doit` | 203627 | DONE | `lobby_and_spawn.rs:912` |  |
| `[57, 1]` | `GoodsList` | 203639 | DONE | `lobby_and_spawn.rs:1470` |  |
| `[57, 3]` | `Buy` | 203644 | DONE | `lobby_and_spawn.rs:1483` |  |
| `[58, 1]` | `PostSendRequest` | 203656 | DONE | `lobby_and_spawn.rs:1087` |  |
| `[58, 3]` | `PostListRequest` | 203659 | DONE | `lobby_and_spawn.rs:1092` |  |
| `[58, 5]` | `PostContentRequest` | 203662 | DONE | `lobby_and_spawn.rs:1093` |  |
| `[58, 9]` | `PostItemGoldRequest` | 203665 | DONE | `lobby_and_spawn.rs:1098` |  |
| `[58, 11]` | `PostDeleteRequest` | 203668 | DONE | `lobby_and_spawn.rs:1103` |  |
| `[58, 14]` | `PostReturnConfirmRequest` | 203671 | DONE | `lobby_and_spawn.rs:1108` |  |
| `[60, 1]` | `Request_EnableNuclearControl` | 203683 | DONE | `lobby_and_spawn.rs:913` |  |
| `[60, 2]` | `Request_SelectDropPosition` | 203688 | DONE | `lobby_and_spawn.rs:918` |  |

### Native handlers that no client packet reaches

| Handler | Status |
|---|---|
| `AnsyncConnectComplete` | **WONT_IMPLEMENT** |
| `BillingChangeType` | **WONT_IMPLEMENT** |
| `BillingCloseRequest` | **WONT_IMPLEMENT** |
| `BillingDestroyModule` | **WONT_IMPLEMENT** |
| `BillingExpireIPOverflow` | **WONT_IMPLEMENT** |
| `BillingExpirePCBang` | **WONT_IMPLEMENT** |
| `BillingExpirePersonal` | **WONT_IMPLEMENT** |
| `BillingRemaintimePCBang` | **WONT_IMPLEMENT** |
| `BillingRemaintimePersonal` | **WONT_IMPLEMENT** |
| `CancelRaceBossSMSMsg` | **internal, not wired** |
| `CashDBInfoRecvResult` | **WONT_IMPLEMENT** |
| `CheckIsBlockIPResult` | **WONT_IMPLEMENT** |
| `ChinaBillingChangePrimium` | **WONT_IMPLEMENT** |
| `ConEventTotalSalesCheck` | **WONT_IMPLEMENT** |
| `ConnectionStatusRequest` | **internal, not wired** |
| `DisconnectGuildWarCharacterRequest` | **internal, not wired** |
| `ExchangeGoldForPvPRequest` | **internal, not wired** |
| `ExpulsionSocket` | **WONT_IMPLEMENT** |
| `LogInControllServer` | **WONT_IMPLEMENT** |
| `LogInWebAgentServer` | **WONT_IMPLEMENT** |
| `ManageClientForceExitRequest` | **WONT_IMPLEMENT** |
| `ManageClientLimitRunRequest` | **WONT_IMPLEMENT** |
| `OpenControlInform` | **WONT_IMPLEMENT** |
| `OpenWorldFailureResult` | **WONT_IMPLEMENT** |
| `SendRaceBossMsgFromWebRequest` | **WONT_IMPLEMENT** |
| `SetPassablePacket` | **WONT_IMPLEMENT** |
| `TaiwanBillingUserCertify` | **WONT_IMPLEMENT** |
| `UserLoop` | **WONT_IMPLEMENT** |
| `ZoneAliveCheckRequest` | **internal, not wired** |

## 4. Messages to the client that are not sent

| Opcode | Native name | N | Why not |
|---|---|---:|---|
| `[2, 13]` | `_trans_gm_msg_inform_zocl` | 106091 | Only when the server is not in release mode |
| `[4, 6]` | `_npc_move_zocl` | 141164 | The original has the code but nothing calls it |
| `[4, 10]` | `_object_real_fixpositon_zocl` | 165325 | The original has the code but nothing calls it |
| `[4, 15]` | `_itembox_fixpositon_zocl` | 158401 | The original has the code but nothing calls it |
| `[4, 23]` | `_npc_real_move_zocl` | 141309 | The original has the code but nothing calls it |
| `[4, 24]` | `_animus_real_move_zocl` | 135186 | The original has the code but nothing calls it |
| `[4, 40]` | `_move_limit_map_zone_result_zocl` | 407317 | The original has the code but nothing calls it |
| `[4, 125]` | `_keeper_real_move_zocl` | 139672 | The original has the code but nothing calls it |
| `[4, 177]` | `_keeper_move_zocl` | 139622 | The original has the code but nothing calls it |
| `[5, 19]` | `_breakdown_equip_item_zocl` | 104879 | The original has the code but nothing calls it |
| `[5, 20]` | `_shield_equip_dur_dec_zocl` | 101734 | The original has the code but nothing calls it |
| `[7, 65]` | `_use_active_jade_result_zocl` | 110952 | The original has the code but nothing calls it |
| `[7, 69]` | `_add_lend_item_result_zocl` | 450914 | PC room coupons: only for nation 410 |
| `[12, 16]` | `_start_trade_inform_zocl` | 107795 | The original has the code but nothing calls it |
| `[13, 150]` | `_notify_effect_for_get_gold_box_item_zocl` | 111467 | The original has the code but nothing calls it |
| `[14, 28]` | `_pt_automine_charge_money_db_update_fail_zocl` | 306721 | Only when the database refuses a machine fee; our database is written later |
| `[16, 25]` | `_party_member_max_hfsp_upd` | 105908 | The original has the code but nothing calls it |
| `[18, 27]` | `_d_trade_unit_info_inform_zocl` | 107744 | The original has the code but nothing calls it |
| `[18, 28]` | `_d_trade_unit_add_inform_zocl` | 107775 | The original has the code but nothing calls it |
| `[23, 22]` | `_parkingunit_change_owner_zocl` | 158879 | The original has the code but nothing calls it |
| `[24, 15]` | `_insert_quest_item_inform_zocl` | 106986 | The original has the code but nothing calls it |
| `[24, 44]` | `_quest_no_complete_from_npc_zocl` | 271247 | The original has the code but nothing calls it |
| `[24, 46]` | `_quest_return_item_after_quest_zocl` | 271226 | The original has the code but nothing calls it |
| `[24, 47]` | `_quest_no_have_return_item_zocl` | 271268 | The original has the code but nothing calls it |
| `[24, 48]` | `_quest_no_have_give_item_zocl` | 271289 | The original has the code but nothing calls it |
| `[27, 38]` | `_guild_pop_money_fail_zocl` | 252513 | The original has the code but nothing calls it |
| `[27, 100]` | `_guild_atrade_tax_zocl` | 251943 | The original has the code but nothing calls it |
| `[27, 121]` | `_guild_force_leave_boradori` | 110554 | The original has the code but nothing calls it |
| `[29, 1]` | `_remaintime_inform_zocl` | 109040 | External billing: every account is free |
| `[29, 3]` | `_change_billing_type_inform_zocl` | 109071 | External billing: every account is free |
| `[29, 4]` | `_billing_login_request_zobi` | 271713 | External billing: every account is free |
| `[29, 5]` | `_billing_expire_inform_zocl` | 109093 | External billing: every account is free |
| `[29, 6]` | `_billing_logout_request_zobi` | 271506 | External billing: every account is free |
| `[29, 91]` | `_zoneserver_alive_check_result_zobi` | 271801 | External billing: every account is free |
| `[30, 36]` | `_unmannedtrader_re_regist_taxrate_update_inform_zocl` | 371646 | The original has the code but nothing calls it |
| `[30, 40]` | `_unmannedtrader_waiting_register_item_notify_register_success_zocl` | 369994 | Wait list of old listings: ours go online at once |
| `[35, 209]` | `_darkhole_ask_reenter_inform_zocl` | 104216 | The original has the code but nothing calls it |
| `[52, 3]` | `_boss_sms_refuse_inform_zocl` | 287212 | Needs the external web agent |
| `[52, 4]` | `_boss_sms_send_inform_zocl` | 287135 | Needs the external web agent |
| `[52, 5]` | `_boss_sms_cancel_result_zocl` | 287246 | Needs the external web agent |
| `[55, 4]` | `_gm_msg_gmcall_response_zocl` | 290109 | The original has the code but nothing calls it |
| `[55, 5]` | `_gm_msg_gmcall_list_response_zocl` | 290185 | The original has the code but nothing calls it |
| `[55, 6]` | `_gm_msg_gm_accept_response_zocl` | 290211 | The original has the code but nothing calls it |
| `[58, 13]` | `_post_return_zocl` | 110079 | Mail to a full box is refused at once here |
| `[59, 6]` | `_notify_coupon_ensure_time_zocl` | 450806 | PC room coupons: only for nation 410 |
| `[59, 7]` | `_notify_cont_play_time_zocl` | 450834 | PC room coupons: only for nation 410 |
| `[59, 8]` | `_notify_coupon_error_zocl` | 450857 | PC room coupons: only for nation 410 |
| `[59, 9]` | `_notify_remain_coupon_zocl` | 450882 | PC room coupons: only for nation 410 |
| `[59, 16]` | `_notify_not_use_premium_cashitem_zocl` | 111536 | No item of the shipped data is both in the cash shop and only for PC rooms |

All other native messages are sent. `PACKETS.md` marks each one.
