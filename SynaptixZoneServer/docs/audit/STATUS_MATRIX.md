# SynaptixZoneServer (`synaptix-zoned`): status of every message

Written new on 2026-12-27 after stage 6 of the native parity audit. The exact layouts are in
`docs/contract/PACKETS.md`, the proof for every rule is in `NATIVE_PARITY_AUDIT.md`.

**What the words mean**

- `DONE`: the server handles the request with the layout and the rules of the original, as far as the audit
  could read them, and automatic tests of this repository cover the system. It does **not** mean that a real
  client was tried.
- `MISSING`: the server ignores the request (nothing is answered and the connection stays open).
- `WONT_IMPLEMENT`: decided by the owner (Decision 2 in `docs/OPEN_QUESTIONS.md`).
- Tried by the owner with the original client, on commit `50b502c`: booster cloak, skill and force range, skill buttons after
  a new login, mailbox. Everything of stage 3 to 6 still waits for that test.

## 1. Counts

| What | Count |
|---|---:|
| Requests of the client in the native `ClientLineAnalysis` | **298** |
| `DONE` | **268** |
| `MISSING` | **30** |
| Native handlers without an opcode of the client: `WONT_IMPLEMENT` or internal | **29** |
| Different messages from the original server to the client | **669** |
| of these sent by `synaptix-zoned` | **549** |
| not sent | **120** |

## 2. Formulas

All formulas of the first list (vital points, mastery, combat, crafting, dungeons) were replaced by the native ones in
stage 3 to 5. See the sections "Stage 3" to "Stage 5" of the audit.

## 3. Requests of the client

| Opcode | Native handler | N | Status | Dispatched at | Note |
|---|---|---:|---|---|---|
| `[1, 1]` | `EnterWorldRequest` | 202471 | DONE | `lobby_and_spawn.rs:613` |  |
| `[1, 6]` | `MoveLobbyRequest` | 202474 | DONE | `lobby_and_spawn.rs:650` |  |
| `[1, 8]` | `RegedCharRequest` | 202477 | DONE | `lobby_and_spawn.rs:651` |  |
| `[1, 10]` | `AddCharRequest` | 202480 | DONE | `lobby_and_spawn.rs:652` |  |
| `[1, 12]` | `DelCharRequest` | 202483 | DONE | `lobby_and_spawn.rs:653` |  |
| `[1, 14]` | `SelCharRequest` | 202486 | DONE | `lobby_and_spawn.rs:654` |  |
| `[1, 17]` | `TutorialProcessReport` | 202489 | DONE | `lobby_and_spawn.rs:655` |  |
| `[1, 22]` | `AliveCharRequest` | 202492 | DONE | `lobby_and_spawn.rs:658` |  |
| `[1, 26]` | `NotifyLocalTimeRequest` | 202495 | DONE | `lobby_and_spawn.rs:668` |  |
| `[2, 1]` | `ChatOperatorRequest` | 202507 | DONE | `chat_and_gm.rs:284` |  |
| `[2, 2]` | `ChatCircleRequest` | 202510 | DONE | `chat_and_gm.rs:306` |  |
| `[2, 3]` | `ChatFarRequest` | 202513 | DONE | `chat_and_gm.rs:316` |  |
| `[2, 5]` | `ChatPartyRequest` | 202516 | DONE | `chat_and_gm.rs:316` |  |
| `[2, 6]` | `ChatRaceRequest` | 202519 | DONE | `chat_and_gm.rs:326` |  |
| `[2, 7]` | `ChatCheatRequest` | 202522 | DONE | `chat_and_gm.rs:331` |  |
| `[2, 8]` | `ChatManageRequest` | 202525 | DONE | `chat_and_gm.rs:326` |  |
| `[2, 9]` | `ChatMgrWhisperRequest` | 202528 | DONE | `chat_and_gm.rs:342` |  |
| `[2, 10]` | `ChatMapRecvYesOrNo` | 202531 | DONE | `chat_and_gm.rs:362` |  |
| `[2, 11]` | `ChatMapRequest` | 202534 | DONE | `chat_and_gm.rs:367` |  |
| `[2, 12]` | `ChatRaceBossRequest` | 202537 | DONE | `chat_and_gm.rs:373` |  |
| `[2, 13]` | `ChatGuildEstSenRequest` | 202540 | DONE | `chat_and_gm.rs:391` |  |
| `[2, 14]` | `ChatRePresentationRequest` | 202543 | DONE | `chat_and_gm.rs:373` |  |
| `[2, 15]` | `ChatAllRecvYesOrNo` | 202546 | DONE | `chat_and_gm.rs:396` |  |
| `[2, 16]` | `ChatAllRequest` | 202549 | DONE | `chat_and_gm.rs:402` |  |
| `[2, 17]` | `ChatGreetingMsg_GM` | 202552 | **MISSING** | - | Greeting of a GM: refused on purpose |
| `[2, 18]` | `ChatGreetingMsg_RACE` | 202555 | **MISSING** | - | Greeting of a race leader: refused on purpose |
| `[2, 19]` | `ChatGreetingMsg_GUILD` | 202558 | **MISSING** | - | Greeting of a guild: refused on purpose |
| `[2, 20]` | `ChatTradeRequestMsg` | 202561 | DONE | `chat_and_gm.rs:410` |  |
| `[2, 99]` | `ChatGuildRequest` | 202564 | DONE | `chat_and_gm.rs:421` |  |
| `[2, 101]` | `ChatMultiFarRequest` | 202567 | DONE | `chat_and_gm.rs:426` |  |
| `[2, 104]` | `ChatRaceBossCryRequest` | 202570 | DONE | `chat_and_gm.rs:432` |  |
| `[2, 105]` | `ChatGmNoticeRequest` | 202573 | DONE | `chat_and_gm.rs:443` |  |
| `[3, 1]` | `NewPosStartRequest` | 202585 | DONE | `lobby_and_spawn.rs:692` |  |
| `[3, 3]` | `BaseDownloadRequest` | 202588 | DONE | `lobby_and_spawn.rs:693` |  |
| `[3, 5]` | `InvenDownloadRequest` | 202591 | DONE | `lobby_and_spawn.rs:694` |  |
| `[3, 7]` | `CumDownloadRequest` | 202594 | DONE | `lobby_and_spawn.rs:695` |  |
| `[3, 9]` | `ForceDownloadRequest` | 202597 | DONE | `lobby_and_spawn.rs:696` |  |
| `[3, 11]` | `QuestDownloadRequest` | 202600 | DONE | `lobby_and_spawn.rs:697` |  |
| `[3, 13]` | `SpecialDownloadRequest` | 202603 | DONE | `lobby_and_spawn.rs:698` |  |
| `[3, 30]` | `OtherShapeRequest` | 202606 | DONE | `lobby_and_spawn.rs:699` |  |
| `[3, 37]` | `Revival` | 202609 | DONE | `lobby_and_spawn.rs:700` |  |
| `[3, 41]` | `ExitWorldRequest` | 202612 | DONE | `lobby_and_spawn.rs:705` |  |
| `[3, 46]` | `LinkBoardDownloadRequest` | 202615 | DONE | `lobby_and_spawn.rs:706` |  |
| `[3, 49]` | `MacroDownLoadRequest` | 202618 | DONE | `lobby_and_spawn.rs:707` |  |
| `[3, 54]` | `AMP_DownloadRequest` | 202621 | DONE | `lobby_and_spawn.rs:709` |  |
| `[4, 1]` | `NextPoint` | 202633 | DONE | `lobby_and_spawn.rs:710` |  |
| `[4, 2]` | `RealMovPosRequest` | 202636 | DONE | `lobby_and_spawn.rs:711` |  |
| `[4, 19]` | `Stop` | 202639 | DONE | `lobby_and_spawn.rs:712` |  |
| `[4, 26]` | `GotoBasePortalRequest` | 202642 | DONE | `lobby_and_spawn.rs:713` |  |
| `[4, 28]` | `GotoAvatorRequest` | 202645 | DONE | `lobby_and_spawn.rs:714` |  |
| `[4, 31]` | `MoveTypeChangeRequeset` | 202648 | DONE | `lobby_and_spawn.rs:715` |  |
| `[4, 32]` | `MoveInfoRequeset` | 202651 | DONE | `lobby_and_spawn.rs:716` |  |
| `[4, 33]` | `PlayerInfoResult` | 202654 | **MISSING** | - | The original does nothing with it |
| `[5, 1]` | `AttackPersonalRequest` | 202666 | DONE | `lobby_and_spawn.rs:724` |  |
| `[5, 2]` | `AttackSkillRequest` | 202669 | DONE | `lobby_and_spawn.rs:729` |  |
| `[5, 3]` | `AttackForceRequest` | 202672 | DONE | `lobby_and_spawn.rs:734` |  |
| `[5, 4]` | `AttackUnitRequest` | 202675 | DONE | `lobby_and_spawn.rs:739` |  |
| `[5, 5]` | `AttackTestRequest` | 202678 | **MISSING** | - | Test tool of the original |
| `[5, 55]` | `AttackSiegeRequest` | 202681 | DONE | `lobby_and_spawn.rs:744` |  |
| `[7, 2]` | `ItemboxTakeRequest` | 202694 | DONE | `lobby_and_spawn.rs:1098` |  |
| `[7, 5]` | `ThrowStorageRequest` | 202697 | DONE | `lobby_and_spawn.rs:1103` |  |
| `[7, 7]` | `UsePotionRequest` | 202700 | DONE | `lobby_and_spawn.rs:1108` |  |
| `[7, 9]` | `EquipPartRequest` | 202703 | DONE | `lobby_and_spawn.rs:1113` |  |
| `[7, 11]` | `EmbellishRequest` | 202706 | DONE | `lobby_and_spawn.rs:1118` |  |
| `[7, 13]` | `OffPartRequest` | 202709 | DONE | `lobby_and_spawn.rs:1123` |  |
| `[7, 15]` | `MakeItemRequest` | 202712 | DONE | `lobby_and_spawn.rs:1128` |  |
| `[7, 17]` | `UpgradeItemRequest` | 202715 | DONE | `lobby_and_spawn.rs:1133` |  |
| `[7, 19]` | `DownGradeItemRequest` | 202718 | DONE | `lobby_and_spawn.rs:1138` |  |
| `[7, 21]` | `AddBagRequest` | 202721 | DONE | `lobby_and_spawn.rs:1143` |  |
| `[7, 26]` | `UseRecoverLossExpItemRequest` | 202724 | DONE | `lobby_and_spawn.rs:801` |  |
| `[7, 28]` | `CombineItemRequest` | 202727 | DONE | `lobby_and_spawn.rs:1148` |  |
| `[7, 30]` | `ExchangeItemRequest` | 202730 | DONE | `lobby_and_spawn.rs:1153` |  |
| `[7, 32]` | `CombineExItemRequest` | 202733 | DONE | `lobby_and_spawn.rs:1158` |  |
| `[7, 35]` | `CombineExItemAcceptRequest` | 202736 | DONE | `lobby_and_spawn.rs:1163` |  |
| `[7, 37]` | `UseFireCrackerItemRequest` | 202739 | DONE | `lobby_and_spawn.rs:1168` |  |
| `[7, 45]` | `SetItemCheckRequest` | 202742 | DONE | `lobby_and_spawn.rs:1173` |  |
| `[7, 46]` | `UseSoccerBallItemRequest` | 202745 | **MISSING** | - | Football event |
| `[7, 49]` | `UseRadarItemRequest` | 202748 | DONE | `minor_requests.rs:119` |  |
| `[7, 51]` | `RadarCharListRequest` | 202751 | DONE | `minor_requests.rs:119` |  |
| `[7, 59]` | `NPCLinkCheckItemRequest` | 202754 | DONE | `minor_requests.rs:119` |  |
| `[7, 63]` | `UseRecallTeleportItemRequest` | 202757 | DONE | `lobby_and_spawn.rs:708` |  |
| `[7, 66]` | `CharacterRenameCash` | 202760 | **MISSING** | - | Rename item of the cash shop |
| `[7, 75]` | `TalikCrystalExchangeRequest` | 202763 | DONE | `minor_requests.rs:119` |  |
| `[8, 1]` | `MovePortalRequest` | 202775 | DONE | `lobby_and_spawn.rs:1178` |  |
| `[8, 3]` | `RegistBindRequest` | 202778 | DONE | `lobby_and_spawn.rs:1179` |  |
| `[8, 9]` | `EnterReturnGateRequest` | 202781 | DONE | `lobby_and_spawn.rs:1192` |  |
| `[11, 6]` | `SelectClassRequest` | 202793 | DONE | `lobby_and_spawn.rs:798` |  |
| `[11, 24]` | `InitClassRequest` | 202796 | DONE | `lobby_and_spawn.rs:799` |  |
| `[11, 26]` | `InitClassCostRequest` | 202799 | DONE | `lobby_and_spawn.rs:800` |  |
| `[11, 28]` | `CanSelectClassRequest` | 202802 | DONE | `minor_requests.rs:119` |  |
| `[11, 33]` | `SelectPcBangRewardRequest` | 202805 | **MISSING** | - | PC cafe reward |
| `[12, 1]` | `BuyStoreRequest` | 202817 | DONE | `lobby_and_spawn.rs:1272` |  |
| `[12, 4]` | `SellStoreRequest` | 202820 | DONE | `lobby_and_spawn.rs:1277` |  |
| `[12, 8]` | `StoreListRequest` | 202823 | DONE | `lobby_and_spawn.rs:1282` |  |
| `[12, 10]` | `ExchangeDalantForGoldRequest` | 202826 | DONE | `lobby_and_spawn.rs:1283` |  |
| `[12, 11]` | `ExchangeGoldForDalantRequest` | 202829 | DONE | `lobby_and_spawn.rs:1288` |  |
| `[12, 17]` | `LimitItemNumRequest` | 202832 | DONE | `lobby_and_spawn.rs:1293` |  |
| `[12, 19]` | `TalikRecorverList` | 202835 | DONE | `lobby_and_spawn.rs:1298` |  |
| `[12, 21]` | `PvpCashRecorverWithTalik` | 202838 | DONE | `lobby_and_spawn.rs:1299` |  |
| `[12, 23]` | `PcBangPrimiumCouponRequest` | 202841 | **MISSING** | - | PC cafe coupon |
| `[13, 2]` | `ForceInvenChangeRequest` | 202854 | DONE | `lobby_and_spawn.rs:1197` |  |
| `[13, 4]` | `AnimusInvenChangeRequest` | 202857 | DONE | `lobby_and_spawn.rs:1202` |  |
| `[13, 6]` | `ResSeparationRequest` | 202860 | DONE | `lobby_and_spawn.rs:1304` |  |
| `[13, 8]` | `ResDivisionRequest` | 202863 | DONE | `lobby_and_spawn.rs:1309` |  |
| `[13, 12]` | `PotionSocketSeparationRequest` | 202866 | DONE | `lobby_and_spawn.rs:1314` |  |
| `[13, 14]` | `PotionSocketDivisionRequest` | 202869 | DONE | `lobby_and_spawn.rs:1319` |  |
| `[13, 16]` | `AlterItemSlotRequest` | 202872 | DONE | `lobby_and_spawn.rs:1324` |  |
| `[13, 17]` | `AlterLinkBoardSlotRequest` | 202875 | DONE | `lobby_and_spawn.rs:676` |  |
| `[13, 18]` | `PvpRankListRequest` | 202878 | DONE | `lobby_and_spawn.rs:892` |  |
| `[13, 21]` | `ModeChangeRequest` | 202881 | DONE | `lobby_and_spawn.rs:1329` |  |
| `[13, 22]` | `GustureRequest` | 202884 | DONE | `lobby_and_spawn.rs:1330` |  |
| `[13, 25]` | `AlterWindowInfoRequest` | 202887 | DONE | `lobby_and_spawn.rs:677` |  |
| `[13, 26]` | `SetTargetObjectRequest` | 202890 | DONE | `lobby_and_spawn.rs:1362` |  |
| `[13, 28]` | `ReleaseTargetObjectRequest` | 202893 | DONE | `lobby_and_spawn.rs:678` |  |
| `[13, 30]` | `PartyReqBlockReport` | 202896 | DONE | `lobby_and_spawn.rs:679` |  |
| `[13, 31]` | `WhisperBlockReport` | 202899 | DONE | `lobby_and_spawn.rs:680` |  |
| `[13, 32]` | `TradeBlockReport` | 202902 | DONE | `lobby_and_spawn.rs:681` |  |
| `[13, 35]` | `GuildBattleBlockReport` | 202905 | DONE | `lobby_and_spawn.rs:682` |  |
| `[13, 36]` | `PlayerMacroUpdate` | 202908 | DONE | `lobby_and_spawn.rs:683` |  |
| `[13, 37]` | `TotalGuildRankRequest` | 202911 | DONE | `lobby_and_spawn.rs:1361` |  |
| `[13, 39]` | `WeeklyGuildRankRequest` | 202914 | DONE | `lobby_and_spawn.rs:1361` |  |
| `[13, 103]` | `SetRaceBossCryMsgRequest` | 202917 | DONE | `minor_requests.rs:119` |  |
| `[13, 104]` | `NotifyRaceBossCryMsg` | 202920 | DONE | `minor_requests.rs:119` |  |
| `[13, 106]` | `SetGroupTargetObjectRequest` | 202923 | DONE | `lobby_and_spawn.rs:1372` |  |
| `[13, 108]` | `ReleaseGroupTargetObjectRequest` | 202926 | DONE | `lobby_and_spawn.rs:1377` |  |
| `[13, 113]` | `SetGroupMapPointRequest` | 202932 | DONE | `minor_requests.rs:119` |  |
| `[13, 115]` | `RequestPatriarchPunishment` | 202935 | DONE | `lobby_and_spawn.rs:1207` |  |
| `[13, 118]` | `RequestTaxRate` | 202938 | DONE | `lobby_and_spawn.rs:865` |  |
| `[13, 120]` | `RequestChangeTaxRate` | 202941 | DONE | `lobby_and_spawn.rs:866` |  |
| `[13, 127]` | `RequestUILockInit` | 202944 | DONE | `lobby_and_spawn.rs:684` |  |
| `[13, 129]` | `RequestUILockUserCertify` | 202947 | DONE | `lobby_and_spawn.rs:685` |  |
| `[13, 131]` | `RequestUILockUpdateInfo` | 202950 | DONE | `lobby_and_spawn.rs:688` |  |
| `[13, 134]` | `RequestUILockFindPW` | 202953 | DONE | `lobby_and_spawn.rs:691` |  |
| `[13, 145]` | `RequestTLLogoutTime` | 202956 | **MISSING** | - | Play time limit of minors |
| `[14, 1]` | `MineStartRequest` | 202968 | DONE | `lobby_and_spawn.rs:871` |  |
| `[14, 3]` | `MineCancleRequest` | 202971 | DONE | `lobby_and_spawn.rs:876` |  |
| `[14, 9]` | `ResCuttingRequest` | 202974 | DONE | `lobby_and_spawn.rs:877` |  |
| `[14, 11]` | `OreIntoBagRequest` | 202977 | DONE | `lobby_and_spawn.rs:882` |  |
| `[14, 13]` | `CuttingCompleteRequest` | 202980 | DONE | `lobby_and_spawn.rs:887` |  |
| `[14, 15]` | `OpenUI` | 202984 | **MISSING** | - | Guild mining machine |
| `[14, 17]` | `CloseUI` | 202988 | **MISSING** | - | Guild mining machine |
| `[14, 18]` | `StartWorkMachine` | 202992 | **MISSING** | - | Guild mining machine |
| `[14, 19]` | `StopWorkMachine` | 202996 | **MISSING** | - | Guild mining machine |
| `[14, 20]` | `SelectOreType` | 203000 | **MISSING** | - | Guild mining machine |
| `[14, 21]` | `GetOutOre` | 203004 | **MISSING** | - | Guild mining machine |
| `[14, 23]` | `MoveOrePos` | 203008 | **MISSING** | - | Guild mining machine |
| `[14, 24]` | `BatteryCharge` | 203012 | **MISSING** | - | Guild mining machine |
| `[14, 26]` | `OreMerge` | 203016 | **MISSING** | - | Guild mining machine |
| `[14, 42]` | `make_storagebox` | 203020 | **MISSING** | - | Personal mining machine |
| `[14, 44]` | `install` | 203024 | **MISSING** | - | Personal mining machine |
| `[14, 46]` | `uninstall` | 203028 | **MISSING** | - | Personal mining machine |
| `[14, 48]` | `selectore` | 203032 | **MISSING** | - | Personal mining machine |
| `[14, 50]` | `insert_battery` | 203036 | **MISSING** | - | Personal mining machine |
| `[14, 52]` | `extract_battery` | 203040 | **MISSING** | - | Personal mining machine |
| `[14, 56]` | `pop_ore` | 203044 | **MISSING** | - | Personal mining machine |
| `[14, 61]` | `Open_InvenUI` | 203048 | **MISSING** | - | Personal mining machine |
| `[14, 63]` | `Open_InfoUI` | 203052 | **MISSING** | - | Personal mining machine |
| `[16, 1]` | `PartyJoinInvitation` | 203064 | DONE | `lobby_and_spawn.rs:912` |  |
| `[16, 3]` | `PartyJoinInvitationAnswer` | 203067 | DONE | `lobby_and_spawn.rs:917` |  |
| `[16, 4]` | `PartyJoinApplication` | 203070 | DONE | `lobby_and_spawn.rs:922` |  |
| `[16, 6]` | `PartyJoinApplicatiohAnswer` | 203073 | DONE | `lobby_and_spawn.rs:927` |  |
| `[16, 9]` | `PartyLeaveSelfRequest` | 203076 | DONE | `lobby_and_spawn.rs:932` |  |
| `[16, 11]` | `PartyLeaveCompulsionRequest` | 203079 | DONE | `lobby_and_spawn.rs:933` |  |
| `[16, 13]` | `PartyDisjointRequest` | 203082 | DONE | `lobby_and_spawn.rs:938` |  |
| `[16, 15]` | `PartySuccessionRequest` | 203085 | DONE | `lobby_and_spawn.rs:939` |  |
| `[16, 17]` | `PartyLockRequest` | 203088 | DONE | `lobby_and_spawn.rs:944` |  |
| `[16, 28]` | `AlterPartyLootShareRequest` | 203091 | DONE | `lobby_and_spawn.rs:949` |  |
| `[16, 31]` | `AwayPartyInvitation` | 203094 | DONE | `lobby_and_spawn.rs:954` |  |
| `[16, 34]` | `AwayPartyInvitationAnswer` | 203097 | DONE | `lobby_and_spawn.rs:959` |  |
| `[17, 1]` | `ForceRequest` | 203109 | DONE | `lobby_and_spawn.rs:749` |  |
| `[17, 4]` | `SkillRequest` | 203112 | DONE | `lobby_and_spawn.rs:754` |  |
| `[17, 7]` | `ClassSkillRequest` | 203115 | DONE | `lobby_and_spawn.rs:759` |  |
| `[17, 18]` | `MakeTowerRequest` | 203118 | DONE | `lobby_and_spawn.rs:764` |  |
| `[17, 20]` | `BackTowerRequest` | 203121 | DONE | `lobby_and_spawn.rs:769` |  |
| `[17, 27]` | `MakeTrapRequest` | 203124 | DONE | `lobby_and_spawn.rs:774` |  |
| `[17, 34]` | `DecideRecallRequest` | 203127 | DONE | `lobby_and_spawn.rs:1212` |  |
| `[17, 38]` | `BackTrapRequest` | 203130 | DONE | `lobby_and_spawn.rs:779` |  |
| `[17, 40]` | `ForceRecallTeleportRequest` | 203133 | DONE | `lobby_and_spawn.rs:1217` |  |
| `[17, 41]` | `SkillRecallTeleportRequest` | 203136 | DONE | `lobby_and_spawn.rs:1217` |  |
| `[17, 42]` | `ClassSkillRecallTeleportRequest` | 203139 | DONE | `lobby_and_spawn.rs:1217` |  |
| `[17, 99]` | `ThrowSkillRequest` | 203145 | DONE | `lobby_and_spawn.rs:1222` |  |
| `[17, 102]` | `ThrowUnitRequest` | 203148 | DONE | `lobby_and_spawn.rs:1227` |  |
| `[18, 1]` | `DTradeAskRequest` | 203160 | DONE | `lobby_and_spawn.rs:965` |  |
| `[18, 4]` | `DTradeAnswerRequest` | 203163 | DONE | `lobby_and_spawn.rs:970` |  |
| `[18, 7]` | `DTradeCancleRequest` | 203166 | DONE | `lobby_and_spawn.rs:975` |  |
| `[18, 10]` | `DTradeLockRequest` | 203169 | DONE | `lobby_and_spawn.rs:976` |  |
| `[18, 13]` | `DTradeAddRequest` | 203172 | DONE | `lobby_and_spawn.rs:977` |  |
| `[18, 16]` | `DTradeDelRequest` | 203175 | DONE | `lobby_and_spawn.rs:982` |  |
| `[18, 19]` | `DTradeBetRequest` | 203178 | DONE | `lobby_and_spawn.rs:987` |  |
| `[18, 22]` | `DTradeOKRequest` | 203181 | DONE | `lobby_and_spawn.rs:992` |  |
| `[20, 1]` | `ObjectServerPosRequest` | 203191 | DONE | `minor_requests.rs:119` |  |
| `[22, 1]` | `AnimusRecallRequest` | 203200 | DONE | `lobby_and_spawn.rs:802` |  |
| `[22, 3]` | `AnimusReturnRequest` | 203203 | DONE | `lobby_and_spawn.rs:807` |  |
| `[22, 5]` | `AnimusCommandRequest` | 203206 | DONE | `lobby_and_spawn.rs:808` |  |
| `[22, 7]` | `AnimusTargetRequest` | 203209 | DONE | `lobby_and_spawn.rs:813` |  |
| `[23, 1]` | `UnitFrameBuyRequest` | 203221 | DONE | `lobby_and_spawn.rs:818` |  |
| `[23, 3]` | `UnitSellRequest` | 203224 | DONE | `lobby_and_spawn.rs:823` |  |
| `[23, 5]` | `UnitPartTuningRequest` | 203227 | DONE | `lobby_and_spawn.rs:828` |  |
| `[23, 7]` | `UnitFrameRepairRequest` | 203230 | DONE | `lobby_and_spawn.rs:833` |  |
| `[23, 9]` | `UnitBulletFillRequest` | 203233 | DONE | `lobby_and_spawn.rs:838` |  |
| `[23, 11]` | `UnitPackFillRequest` | 203236 | DONE | `lobby_and_spawn.rs:843` |  |
| `[23, 13]` | `UnitDeliveryRequest` | 203239 | DONE | `lobby_and_spawn.rs:848` |  |
| `[23, 15]` | `UnitReturnRequest` | 203242 | DONE | `lobby_and_spawn.rs:853` |  |
| `[23, 17]` | `UnitTakeRequest` | 203245 | DONE | `lobby_and_spawn.rs:854` |  |
| `[23, 19]` | `UnitLeaveRequest` | 203248 | DONE | `lobby_and_spawn.rs:855` |  |
| `[23, 23]` | `UnitBulletReplaceRequest` | 203251 | DONE | `lobby_and_spawn.rs:860` |  |
| `[24, 3]` | `SelectWaitedQuestReport` | 203264 | DONE | `lobby_and_spawn.rs:998` |  |
| `[24, 9]` | `QuestSelectRewardReport` | 203267 | DONE | `lobby_and_spawn.rs:1003` |  |
| `[24, 10]` | `NPCDialogRequest` | 203270 | DONE | `lobby_and_spawn.rs:1008` |  |
| `[24, 11]` | `NPCWatchingRequest` | 203273 | DONE | `lobby_and_spawn.rs:1013` |  |
| `[24, 14]` | `BriefPassReport` | 203276 | DONE | `lobby_and_spawn.rs:1018` |  |
| `[24, 17]` | `NPCQuestRequest` | 203279 | DONE | `lobby_and_spawn.rs:1023` |  |
| `[24, 20]` | `NPCQuestListRequest` | 203282 | DONE | `lobby_and_spawn.rs:1028` |  |
| `[24, 49]` | `QuestGiveupRequest` | 203285 | DONE | `lobby_and_spawn.rs:1033` |  |
| `[25, 24]` | `MoveToOwnStoneMapRequest` | 203295 | DONE | `lobby_and_spawn.rs:1232` |  |
| `[26, 1]` | `ProposeVoteRequest` | 203303 | DONE | `lobby_and_spawn.rs:1235` |  |
| `[26, 5]` | `CastVoteRequest` | 203307 | DONE | `lobby_and_spawn.rs:1240` |  |
| `[27, 1]` | `GuildEstablishRequest` | 203319 | DONE | `guild.rs:1579` |  |
| `[27, 5]` | `GuildDownloadRequest` | 203322 | DONE | `guild.rs:1580` |  |
| `[27, 6]` | `GuildJoinApplyRequest` | 203325 | DONE | `guild.rs:1581` |  |
| `[27, 10]` | `GuildJoinApplyCancelRequest` | 203328 | DONE | `guild.rs:1582` |  |
| `[27, 13]` | `GuildJoinAcceptRequest` | 203331 | DONE | `guild.rs:1583` |  |
| `[27, 16]` | `GuildSelfLeaveRequest` | 203334 | DONE | `guild.rs:1584` |  |
| `[27, 19]` | `GuildOfferSuggestRequest` | 203337 | DONE | `guild.rs:1585` |  |
| `[27, 21]` | `GuildCancelSuggestRequest` | 203340 | DONE | `guild.rs:1586` |  |
| `[27, 25]` | `GuildVoteRequest` | 203343 | DONE | `guild.rs:1587` |  |
| `[27, 33]` | `GuildQueryInfoRequest` | 203346 | DONE | `guild.rs:1588` |  |
| `[27, 35]` | `GuildPushMoneyRequest` | 203349 | DONE | `guild.rs:1589` |  |
| `[27, 47]` | `GuildBattlePossibleGuildBattleList` | 203352 | DONE | `guild.rs:1590` |  |
| `[27, 50]` | `GuildBattleRankListRequest` | 203358 | DONE | `guild.rs:1591` |  |
| `[27, 56]` | `GuildBattleJoinGuildBattleRequest` | 203361 | DONE | `guild.rs:1592` |  |
| `[27, 58]` | `GuildBattleReservedScheduleRequest` | 203364 | DONE | `guild.rs:1593` |  |
| `[27, 62]` | `GuildBattleCurrentBattleInfoRequest` | 203370 | DONE | `guild.rs:1594` |  |
| `[27, 70]` | `GuildBattleTakeGravityStoneRequest` | 203376 | DONE | `guild.rs:1595` |  |
| `[27, 71]` | `GuildBattleGetGravityStoneRequest` | 203382 | DONE | `guild.rs:1596` |  |
| `[27, 73]` | `GuildBattleGoalRequest` | 203388 | DONE | `guild.rs:1597` |  |
| `[27, 102]` | `GuildRoomRentRequest` | 203391 | DONE | `guild.rs:1598` |  |
| `[27, 104]` | `GuildRoomEnterRequest` | 203394 | DONE | `guild.rs:1599` |  |
| `[27, 106]` | `GuildRoomOutRequest` | 203397 | DONE | `guild.rs:1600` |  |
| `[27, 108]` | `GuildRoomRestTimeRequest` | 203400 | DONE | `guild.rs:1602` |  |
| `[27, 111]` | `GuildHonorListRequest` | 203403 | DONE | `guild.rs:1603` |  |
| `[27, 113]` | `GuildSetHonorRequest` | 203406 | DONE | `guild.rs:1604` |  |
| `[27, 115]` | `GuildListRequest` | 203409 | DONE | `guild.rs:1605` |  |
| `[27, 118]` | `GuildNextHonorListRequest` | 203412 | DONE | `guild.rs:1606` |  |
| `[27, 123]` | `GuildManageRequest` | 203415 | DONE | `guild.rs:1607` |  |
| `[28, 1]` | `TransformSiegeModeRequest` | 203426 | DONE | `lobby_and_spawn.rs:1245` |  |
| `[28, 4]` | `ReleaseSiegeModeRequest` | 203430 | DONE | `lobby_and_spawn.rs:1250` |  |
| `[29, 4]` | `BillingInfoRequest` | 203440 | DONE | `minor_requests.rs:119` |  |
| `[30, 3]` | `ATradeRegItemRequest` | 203450 | DONE | `lobby_and_spawn.rs:1040` |  |
| `[30, 9]` | `ATradeAdjustPriceRequest` | 203453 | DONE | `lobby_and_spawn.rs:1045` |  |
| `[30, 11]` | `ATradeClearItemRequest` | 203456 | DONE | `lobby_and_spawn.rs:1050` |  |
| `[30, 23]` | `ATradeTaxRateRequest` | 203459 | DONE | `lobby_and_spawn.rs:1055` |  |
| `[30, 30]` | `ATradeBuyItemRequest` | 203462 | DONE | `lobby_and_spawn.rs:1056` |  |
| `[30, 32]` | `ATradeRegedListRequest` | 203465 | DONE | `lobby_and_spawn.rs:1061` |  |
| `[30, 34]` | `ATradeReRegistRequest` | 203468 | DONE | `lobby_and_spawn.rs:1066` |  |
| `[31, 3]` | `BuddyDownloadRequest` | 203480 | DONE | `lobby_and_spawn.rs:1471` |  |
| `[31, 8]` | `BuddyAddRequest` | 203483 | DONE | `lobby_and_spawn.rs:1472` |  |
| `[31, 12]` | `BuddyAddAnswer` | 203486 | DONE | `lobby_and_spawn.rs:1477` |  |
| `[31, 15]` | `BuddyDelRequest` | 203489 | DONE | `lobby_and_spawn.rs:1482` |  |
| `[33, 5]` | `TransShipRenewTicketRequest` | 203499 | **MISSING** | - | Transport ship |
| `[34, 1]` | `TrunkEstRequest` | 203508 | DONE | `lobby_and_spawn.rs:1382` |  |
| `[34, 3]` | `TrunkDownloadRequest` | 203511 | DONE | `lobby_and_spawn.rs:1387` |  |
| `[34, 5]` | `TrunkChangePasswdRequest` | 203514 | DONE | `lobby_and_spawn.rs:1392` |  |
| `[34, 7]` | `TrunkExtendRequest` | 203517 | DONE | `lobby_and_spawn.rs:1397` |  |
| `[34, 9]` | `TrunkAlterItemSlotRequest` | 203520 | DONE | `lobby_and_spawn.rs:1398` |  |
| `[34, 10]` | `TrunkResDivisionRequest` | 203523 | DONE | `lobby_and_spawn.rs:1403` |  |
| `[34, 12]` | `TrunkPotionDivisionRequest` | 203526 | DONE | `lobby_and_spawn.rs:1408` |  |
| `[34, 14]` | `TrunkIoMoveRequest` | 203529 | DONE | `lobby_and_spawn.rs:1413` |  |
| `[34, 15]` | `TrunkIoSwapRequest` | 203532 | DONE | `lobby_and_spawn.rs:1418` |  |
| `[34, 16]` | `TrunkIoMergeRequest` | 203535 | DONE | `lobby_and_spawn.rs:1423` |  |
| `[34, 18]` | `TrunkIoMoneyRequest` | 203538 | DONE | `lobby_and_spawn.rs:1428` |  |
| `[34, 20]` | `TrunkPwHintIndexRequest` | 203541 | DONE | `lobby_and_spawn.rs:1433` |  |
| `[34, 22]` | `TrunkHintAnswerRequest` | 203544 | DONE | `lobby_and_spawn.rs:1434` |  |
| `[34, 24]` | `TrunkCreateCostIsFreeRequest` | 203547 | DONE | `lobby_and_spawn.rs:1439` |  |
| `[35, 201]` | `DarkHoleOpenRequest` | 203559 | DONE | `lobby_and_spawn.rs:1253` |  |
| `[35, 203]` | `DarkHoleEnterRequest` | 203562 | DONE | `lobby_and_spawn.rs:1258` |  |
| `[35, 205]` | `DarkHoleGiveupOutRequest` | 203565 | DONE | `lobby_and_spawn.rs:1263` |  |
| `[35, 207]` | `DarkHoleClearOutRequest` | 203568 | DONE | `lobby_and_spawn.rs:1266` |  |
| `[35, 210]` | `DarkHoleAnswerReenterRequest` | 203571 | DONE | `lobby_and_spawn.rs:1269` |  |
| `[52, 1]` | `BossSMSMsgRequest` | 203581 | **MISSING** | - | Paid text message to a race boss |
| `[56, 1]` | `Doit` | 203592 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 3]` | `Doit` | 203597 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 4]` | `Doit` | 203602 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 8]` | `Doit` | 203607 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 10]` | `Doit` | 203612 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 12]` | `Doit` | 203617 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 15]` | `Doit` | 203622 | DONE | `lobby_and_spawn.rs:897` |  |
| `[56, 16]` | `Doit` | 203627 | DONE | `lobby_and_spawn.rs:897` |  |
| `[57, 1]` | `GoodsList` | 203639 | DONE | `lobby_and_spawn.rs:1440` |  |
| `[57, 3]` | `Buy` | 203644 | DONE | `lobby_and_spawn.rs:1448` |  |
| `[58, 1]` | `PostSendRequest` | 203656 | DONE | `lobby_and_spawn.rs:1072` |  |
| `[58, 3]` | `PostListRequest` | 203659 | DONE | `lobby_and_spawn.rs:1077` |  |
| `[58, 5]` | `PostContentRequest` | 203662 | DONE | `lobby_and_spawn.rs:1078` |  |
| `[58, 9]` | `PostItemGoldRequest` | 203665 | DONE | `lobby_and_spawn.rs:1083` |  |
| `[58, 11]` | `PostDeleteRequest` | 203668 | DONE | `lobby_and_spawn.rs:1088` |  |
| `[58, 14]` | `PostReturnConfirmRequest` | 203671 | DONE | `lobby_and_spawn.rs:1093` |  |
| `[60, 1]` | `Request_EnableNuclearControl` | 203683 | DONE | `lobby_and_spawn.rs:898` |  |
| `[60, 2]` | `Request_SelectDropPosition` | 203688 | DONE | `lobby_and_spawn.rs:903` |  |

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

| Opcode | Native name | N | Group |
|---|---|---:|---|
| `[1, 16]` | `_server_notify_inform_zone` | 124222 | See the open list of the audit |
| `[2, 13]` | `_trans_gm_msg_inform_zocl` | 106091 | See the open list of the audit |
| `[2, 15]` | `_chat_steal_message_gm_zocl` | 448537 | See the open list of the audit |
| `[3, 39]` | `_other_map_out_zocl` | 102388 | See the open list of the audit |
| `[3, 61]` | `_other_shape_cash_rename_zocl` | 101901 | See the open list of the audit |
| `[4, 6]` | `_npc_move_zocl` | 141164 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 10]` | `_object_real_fixpositon_zocl` | 165325 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 15]` | `_itembox_fixpositon_zocl` | 158401 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 23]` | `_npc_real_move_zocl` | 141309 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 24]` | `_animus_real_move_zocl` | 135186 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 40]` | `_move_limit_map_zone_result_zocl` | 407317 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 41]` | `_state_inform_ex_zocl` | 102432 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 125]` | `_keeper_real_move_zocl` | 139672 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[4, 177]` | `_keeper_move_zocl` | 139622 | Moving merchants, forced position repair, forbidden zones, some state messages |
| `[5, 12]` | `_attack_test_result_zocl` | 101673 | Never called by the original (`[5, 12]` test, `[5, 19]`, `[5, 20]` item wear) |
| `[5, 19]` | `_breakdown_equip_item_zocl` | 104879 | Never called by the original (`[5, 12]` test, `[5, 19]`, `[5, 20]` item wear) |
| `[5, 20]` | `_shield_equip_dur_dec_zocl` | 101734 | Never called by the original (`[5, 12]` test, `[5, 19]`, `[5, 20]` item wear) |
| `[7, 34]` | `_make_item_cheatcode_setui_zocl` | 103016 | Football, rename, coupon and lent items |
| `[7, 47]` | `_use_soccer_ball_item_result_zocl` | 195026 | Football, rename, coupon and lent items |
| `[7, 48]` | `_use_soccer_ball_item_inform_zocl` | 195034 | Football, rename, coupon and lent items |
| `[7, 65]` | `_use_active_jade_result_zocl` | 110952 | Football, rename, coupon and lent items |
| `[7, 67]` | `_character_rename_cash_result_zocl` | 110974 | Football, rename, coupon and lent items |
| `[7, 69]` | `_add_lend_item_result_zocl` | 450914 | Football, rename, coupon and lent items |
| `[7, 71]` | `_lend_item_time_expired_zocl` | 111209 | Football, rename, coupon and lent items |
| `[8, 6]` | `_alter_region_inform_zocl` | 102630 | See the open list of the audit |
| `[11, 30]` | `_party_mode_monsterkillexp_inform_zocl` | 159385 | PC cafe, action points, emotions |
| `[11, 32]` | `_pc_room_charclass_info_zocl` | 111097 | PC cafe, action points, emotions |
| `[11, 34]` | `_pc_room_favor_item_error_zocl` | 111118 | PC cafe, action points, emotions |
| `[11, 36]` | `_alter_action_point_zocl` | 111327 | PC cafe, action points, emotions |
| `[11, 37]` | `_Init_action_point_zocl` | 111351 | PC cafe, action points, emotions |
| `[11, 154]` | `_monster_present_emotion_zocl` | 147405 | PC cafe, action points, emotions |
| `[12, 16]` | `_start_trade_inform_zocl` | 107795 | See the open list of the audit |
| `[13, 99]` | `_target_monster_aggro_inform_zocl` | 109490 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 110]` | `_refresh_group_target_position_zocl` | 108210 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 111]` | `_group_target_inform_zocl` | 108232 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 123]` | `_notify_race_boss_winrate_zocl` | 248004 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 143]` | `_notify_player_time_limit_Info_zocl` | 111246 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 144]` | `_notify_update_player_time_limit_Info_zocl` | 111283 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 146]` | `_time_limit_accum_logouttime_result_zocl` | 212499 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 147]` | `_notify_time_limit_panalty_status_zocl` | 111304 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 149]` | `_notify_gold_box_event_status_zocl` | 111382 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[13, 150]` | `_notify_effect_for_get_gold_box_item_zocl` | 111467 | Play time limit, golden box, aggro list for GMs, group target of raid parties |
| `[14, 16]` | `_pt_automine_info_zocl` | 306810 | Guild and personal mining machines |
| `[14, 22]` | `_pt_automine_getoutore_zocl` | 306427 | Guild and personal mining machines |
| `[14, 25]` | `_pt_automine_state_zocl` | 306612 | Guild and personal mining machines |
| `[14, 27]` | `_pt_automine_result_zocl` | 306642 | Guild and personal mining machines |
| `[14, 28]` | `_pt_automine_charge_money_db_update_fail_zocl` | 306721 | Guild and personal mining machines |
| `[14, 43]` | `_personal_amine_make_storage_zocl` | 312890 | Guild and personal mining machines |
| `[14, 45]` | `_personal_automine_install_zocl` | 311084 | Guild and personal mining machines |
| `[14, 47]` | `_personal_automine_uninstall_zocl` | 310536 | Guild and personal mining machines |
| `[14, 49]` | `_personal_automine_selore_zocl` | 312238 | Guild and personal mining machines |
| `[14, 51]` | `_personal_automine_battery_insert_zocl` | 312286 | Guild and personal mining machines |
| `[14, 53]` | `_personal_automine_battery_extract_zocl` | 312351 | Guild and personal mining machines |
| `[14, 54]` | `_personal_automine_delbattery_zocl` | 310959 | Guild and personal mining machines |
| `[14, 55]` | `_personal_amine_mineore_zocl` | 281592 | Guild and personal mining machines |
| `[14, 57]` | `_personal_automine_popore_zocl` | 312651 | Guild and personal mining machines |
| `[14, 58]` | `_personal_automine_stop_zocl` | 310985 | Guild and personal mining machines |
| `[14, 59]` | `_personal_amine_fixpos_zocl` | 311187 | Guild and personal mining machines |
| `[14, 60]` | `_personal_automine_alter_dur_zocl` | 311114 | Guild and personal mining machines |
| `[14, 62]` | `_personal_amine_errmsg_zocl` | 311153 | Guild and personal mining machines |
| `[14, 64]` | `_personal_amine_infoui_open_zocl` | 310970 | Guild and personal mining machines |
| `[14, 65]` | `_personal_automine_uninstall_circle_zocl` | 310543 | Guild and personal mining machines |
| `[14, 66]` | `_personal_automine_attacked_zocl` | 311120 | Guild and personal mining machines |
| `[14, 67]` | `_personal_automine_current_state_zocl` | 311219 | Guild and personal mining machines |
| `[16, 25]` | `_party_member_max_hfsp_upd` | 105908 | See the open list of the audit |
| `[18, 27]` | `_d_trade_unit_info_inform_zocl` | 107744 | See the open list of the audit |
| `[18, 28]` | `_d_trade_unit_add_inform_zocl` | 107775 | See the open list of the audit |
| `[22, 13]` | `_animus_recall_wait_time_free_inform_zocl` | 92759 | See the open list of the audit |
| `[23, 22]` | `_parkingunit_change_owner_zocl` | 158879 | See the open list of the audit |
| `[23, 25]` | `_unit_booster_charge_inform_zocl` | 102283 | See the open list of the audit |
| `[24, 15]` | `_insert_quest_item_inform_zocl` | 106986 | Hints of quests that teach other players |
| `[24, 44]` | `_quest_no_complete_from_npc_zocl` | 271247 | Hints of quests that teach other players |
| `[24, 46]` | `_quest_return_item_after_quest_zocl` | 271226 | Hints of quests that teach other players |
| `[24, 47]` | `_quest_no_have_return_item_zocl` | 271268 | Hints of quests that teach other players |
| `[24, 48]` | `_quest_no_have_give_item_zocl` | 271289 | Hints of quests that teach other players |
| `[27, 38]` | `_guild_pop_money_fail_zocl` | 252513 | Tax and tower notices of a guild |
| `[27, 84]` | `_guild_battle_restart_zocl` | 439842 | Tax and tower notices of a guild |
| `[27, 100]` | `_guild_atrade_tax_zocl` | 251943 | Tax and tower notices of a guild |
| `[27, 121]` | `_guild_force_leave_boradori` | 110554 | Tax and tower notices of a guild |
| `[29, 1]` | `_remaintime_inform_zocl` | 109040 | Billing by play time: every account is free |
| `[29, 3]` | `_change_billing_type_inform_zocl` | 109071 | Billing by play time: every account is free |
| `[29, 4]` | `_billing_login_request_zobi` | 271713 | Billing by play time: every account is free |
| `[29, 5]` | `_billing_expire_inform_zocl` | 109093 | Billing by play time: every account is free |
| `[29, 6]` | `_billing_logout_request_zobi` | 271506 | Billing by play time: every account is free |
| `[29, 91]` | `_zoneserver_alive_check_result_zobi` | 271801 | Billing by play time: every account is free |
| `[30, 36]` | `_unmannedtrader_re_regist_taxrate_update_inform_zocl` | 371646 | See the open list of the audit |
| `[30, 40]` | `_unmannedtrader_waiting_register_item_notify_register_success_zocl` | 369994 | See the open list of the audit |
| `[31, 17]` | `_buddy_renewal_zocl` | 110996 | See the open list of the audit |
| `[33, 1]` | `_trans_ship_state_inform_zocl` | 257657 | Transport ship |
| `[33, 2]` | `_trans_ship_kick_inform_zocl` | 257625 | Transport ship |
| `[33, 3]` | `_trans_ship_ticket_pass_inform_zocl` | 257605 | Transport ship |
| `[33, 4]` | `_trans_ship_ticket_inform_zocl` | 141245 | Transport ship |
| `[33, 6]` | `_trans_ship_renew_ticket_result_zocl` | 105082 | Transport ship |
| `[34, 26]` | `_Exttrunk_extend_result_zocl` | 108478 | See the open list of the audit |
| `[35, 209]` | `_darkhole_ask_reenter_inform_zocl` | 104216 | See the open list of the audit |
| `[52, 2]` | `_boss_sms_msg_result_zocl` | 287028 | Text message to a race boss, GM call window |
| `[52, 3]` | `_boss_sms_refuse_inform_zocl` | 287212 | Text message to a race boss, GM call window |
| `[52, 4]` | `_boss_sms_send_inform_zocl` | 287135 | Text message to a race boss, GM call window |
| `[52, 5]` | `_boss_sms_cancel_result_zocl` | 287246 | Text message to a race boss, GM call window |
| `[55, 4]` | `_gm_msg_gmcall_response_zocl` | 290109 | Text message to a race boss, GM call window |
| `[55, 5]` | `_gm_msg_gmcall_list_response_zocl` | 290185 | Text message to a race boss, GM call window |
| `[55, 6]` | `_gm_msg_gm_accept_response_zocl` | 290211 | Text message to a race boss, GM call window |
| `[56, 13]` | `_pt_result_appoint_zocl` | 296795 | Fault messages of the election |
| `[56, 14]` | `_pt_inform_appoint_zocl` | 296779 | Fault messages of the election |
| `[57, 7]` | `_cash_discount_event_inform_zocl` | 332003 | Discount and event notices of the cash shop |
| `[57, 8]` | `_cash_event_inform_zocl` | 332085 | Discount and event notices of the cash shop |
| `[57, 9]` | `_conditional_event_inform_zocl` | 332118 | Discount and event notices of the cash shop |
| `[57, 10]` | `_limitedsale_event_inform_zocl` | 332149 | Discount and event notices of the cash shop |
| `[58, 13]` | `_post_return_zocl` | 110079 | See the open list of the audit |
| `[59, 1]` | `_notice_move_limit_map_msg_zocl` | 407352 | Cash shop and PC cafe notices, forced move limits |
| `[59, 2]` | `_notice_buddha_event_msg_zocl` | 110690 | Cash shop and PC cafe notices, forced move limits |
| `[59, 3]` | `_notify_excepted_from_raceranking` | 110733 | Cash shop and PC cafe notices, forced move limits |
| `[59, 4]` | `_notify_jade_effect_error_zocl` | 110930 | Cash shop and PC cafe notices, forced move limits |
| `[59, 6]` | `_notify_coupon_ensure_time_zocl` | 450806 | Cash shop and PC cafe notices, forced move limits |
| `[59, 7]` | `_notify_cont_play_time_zocl` | 450834 | Cash shop and PC cafe notices, forced move limits |
| `[59, 8]` | `_notify_coupon_error_zocl` | 450857 | Cash shop and PC cafe notices, forced move limits |
| `[59, 9]` | `_notify_remain_coupon_zocl` | 450882 | Cash shop and PC cafe notices, forced move limits |
| `[59, 15]` | `_notify_max_pvp_point_zocl` | 111513 | Cash shop and PC cafe notices, forced move limits |
| `[59, 16]` | `_notify_not_use_premium_cashitem_zocl` | 111536 | Cash shop and PC cafe notices, forced move limits |
| `[59, 17]` | `_notify_buy_cashitem_mode` | 111580 | Cash shop and PC cafe notices, forced move limits |

All other native messages are sent. `PACKETS.md` marks each one.
