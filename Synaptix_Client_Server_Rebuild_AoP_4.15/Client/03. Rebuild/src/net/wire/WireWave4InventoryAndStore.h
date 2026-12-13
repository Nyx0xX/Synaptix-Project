#pragma once

#include "net/wire/WireCore.h"
#include "net/wire/WireEconomy.h"
#include "net/wire/WireSocial.h"

#include <cstdint>

namespace synaptix::net::wire
{
// Wave-4 wire definitions verified against RF_Online_415.bin.c:
// - ItemArrangement [13, x] + UILock [13, 127..137] (CNetMsgProcessor_ItemArrangement, sub_569CE0)
// - Journal [24, x] extended (CNetMsgProcessor_Journal, sub_587FA0)
// - ItemTrade / NPC Store [12, x] extended (CNetMsgProcessor_ItemTrade, sub_577120)

// --- ItemArrangement [13, x] (`sub_569CE0`) ---
// Existing in WireEconomy.h: kSubStorageMoveReq(2), kSubStorageSplitReq(6), kSubStorageCombineReq(18).
inline constexpr std::uint8_t kSubInvForceStorageMoveReq = 2;
inline constexpr std::uint8_t kSubInvForceStorageMoveRes = 3;
inline constexpr std::uint8_t kSubInvAnimusStorageMoveReq = 4;
inline constexpr std::uint8_t kSubInvAnimusStorageMoveRes = 5;
inline constexpr std::uint8_t kSubInvBagSplitReq = 6;
inline constexpr std::uint8_t kSubInvBagSplitRes = 7;
inline constexpr std::uint8_t kSubInvBagMergeReq = 8;
inline constexpr std::uint8_t kSubInvBagMergeRes = 9;
inline constexpr std::uint8_t kSubInvExtSplitReq = 12;
inline constexpr std::uint8_t kSubInvExtSplitRes = 13;
inline constexpr std::uint8_t kSubInvExtMergeReq = 14;
inline constexpr std::uint8_t kSubInvExtMergeRes = 15;
inline constexpr std::uint8_t kSubInvAlterSlotReq = 16;
inline constexpr std::uint8_t kSubInvLinkBoardSaveReq = 17;
inline constexpr std::uint8_t kSubInvSocialListReq = 18;
inline constexpr std::uint8_t kSubInvSocialListOpenZocl = 19;
inline constexpr std::uint8_t kSubInvSocialListDataZocl = 20;
inline constexpr std::uint8_t kSubInvCombatModeReq = 21;
inline constexpr std::uint8_t kSubInvGestureReq = 22;
inline constexpr std::uint8_t kSubInvGestureZocl = 23;
inline constexpr std::uint8_t kSubInvSocialStatusZocl = 24;
inline constexpr std::uint8_t kSubInvUiOptionSaveReq = 25;
inline constexpr std::uint8_t kSubInvTargetInfoReq = 26;
inline constexpr std::uint8_t kSubInvTargetInfoRes = 27;
inline constexpr std::uint8_t kSubInvTargetHpRefreshReq = 28;
inline constexpr std::uint8_t kSubInvTargetHpUpdateZocl = 29;
inline constexpr std::uint8_t kSubInvAutoLootReq = 30;
inline constexpr std::uint8_t kSubInvTradeBlockReq = 31;
inline constexpr std::uint8_t kSubInvPartyBlockReq = 32;
inline constexpr std::uint8_t kSubInvChipHudShowZocl = 33;
inline constexpr std::uint8_t kSubInvChipHudHideZocl = 34;
inline constexpr std::uint8_t kSubInvChipHudToggleReq = 35;
inline constexpr std::uint8_t kSubInvPvpRankReq = 37;
inline constexpr std::uint8_t kSubInvPvpRankZocl = 38;
inline constexpr std::uint8_t kSubInvRaceRankReq = 39;
inline constexpr std::uint8_t kSubInvRaceRankZocl = 40;
inline constexpr std::uint8_t kSubInvRankVersionZocl = 41;
inline constexpr std::uint8_t kSubInvTargetBuffsZocl = 100;
inline constexpr std::uint8_t kSubInvRaceCouncilZocl = 101;
inline constexpr std::uint8_t kSubInvTaxPoolZocl = 102;
inline constexpr std::uint8_t kSubInvPatriarchNoticesZocl = 105;
inline constexpr std::uint8_t kSubInvBeaconSetReq = 106;
inline constexpr std::uint8_t kSubInvBeaconAddZocl = 107;
inline constexpr std::uint8_t kSubInvBeaconClearReq = 108;
inline constexpr std::uint8_t kSubInvBeaconDelZocl = 109;
inline constexpr std::uint8_t kSubInvBeaconUpdateZocl = 110;
inline constexpr std::uint8_t kSubInvSpecialNoticeZocl = 111;
inline constexpr std::uint8_t kSubInvTargetBuffsExZocl = 112;
inline constexpr std::uint8_t kSubInvMinimapPingReq = 113;
inline constexpr std::uint8_t kSubInvMinimapPingZocl = 114;
inline constexpr std::uint8_t kSubInvPatriarchCandidateZocl = 116;
inline constexpr std::uint8_t kSubInvPatriarchVoteCastZocl = 117;
inline constexpr std::uint8_t kSubInvPatriarchTaxZocl = 119;
inline constexpr std::uint8_t kSubInvPatriarchVoteReq = 120;
inline constexpr std::uint8_t kSubInvPatriarchVoteRes = 121;
inline constexpr std::uint8_t kSubInvPatriarchResultZocl = 122;
inline constexpr std::uint8_t kSubInvWarRatioZocl = 123;
inline constexpr std::uint8_t kSubInvPvpStatsZocl = 124;
inline constexpr std::uint8_t kSubInvPvpStatsHideZocl = 125;
inline constexpr std::uint8_t kSubInvPvpPointDeltaZocl = 126;

// --- UILock / 2nd Password [13, 127..137] (`CGUILock*`) ---
inline constexpr std::uint8_t kSubUiLockCreateReq = 127;
inline constexpr std::uint8_t kSubUiLockCreateRes = 128;
inline constexpr std::uint8_t kSubUiLockCertifyReq = 129;
inline constexpr std::uint8_t kSubUiLockCertifyRes = 130;
inline constexpr std::uint8_t kSubUiLockChangePwReq = 131;
inline constexpr std::uint8_t kSubUiLockChangePwRes = 132;
inline constexpr std::uint8_t kSubUiLockInformZocl = 133;
inline constexpr std::uint8_t kSubUiLockForgetPwReq = 134;
inline constexpr std::uint8_t kSubUiLockForgetPwRes = 135;
inline constexpr std::uint8_t kSubUiLockResetHintReq = 136;
inline constexpr std::uint8_t kSubUiLockResetHintRes = 137;

inline constexpr std::uint8_t kSubInvFatigueStateZocl = 143;
inline constexpr std::uint8_t kSubInvFatigueStateAltZocl = 144;
inline constexpr std::uint8_t kSubInvFatigueQueryReq = 145;
inline constexpr std::uint8_t kSubInvBonusTimeZocl = 146;
inline constexpr std::uint8_t kSubInvBonusNoticeZocl = 147;
inline constexpr std::uint8_t kSubInvUpgradeBroadcastZocl = 149;

// --- Journal [24, x] extended (`sub_587FA0`) ---
// Existing in WireSocial.h: kSubQuestStartInform(1), kSubQuestCompleteInform(5), kSubQuestProgressInform(6),
// kSubQuestFailInform(7), kSubQuestRewardPrompt(8), kSubQuestRewardSelectReq(9), kSubQuestAcceptReq(17),
// kSubQuestAcceptRes(18), kSubQuestStartInformAlt(111).
inline constexpr std::uint8_t kSubQuestTimerSyncZocl = 2;
inline constexpr std::uint8_t kSubQuestReservedZocl = 4;
inline constexpr std::uint8_t kSubQuestTriggerAReq = 10;
inline constexpr std::uint8_t kSubQuestTriggerBReq = 11;
inline constexpr std::uint8_t kSubQuestEventAckReq = 14;
inline constexpr std::uint8_t kSubQuestItemGrantNoticeZocl = 15;
inline constexpr std::uint8_t kSubQuestTimerStateZocl = 19;
inline constexpr std::uint8_t kSubNpcQuestListReq = 20;
inline constexpr std::uint8_t kSubNpcQuestListZocl = 21;
inline constexpr std::uint8_t kSubQuestGiveUpReq = 49;
inline constexpr std::uint8_t kSubQuestGiveUpRes = 50;

// --- ItemTrade / NPC Store [12, x] extended (`sub_577120`) ---
// Existing in WireEconomy.h: kSubShopBuyReq(1), kSubShopBuySuccessRes(2), kSubShopBuyFailRes(3),
// kSubShopSellReq(4), kSubShopSellRes(5), kSubShopRepairReq(19).
inline constexpr std::uint8_t kSubStoreBuyCartReq = 1;
inline constexpr std::uint8_t kSubStoreSellCartReq = 4;
inline constexpr std::uint8_t kSubStoreListReq = 8;
inline constexpr std::uint8_t kSubStoreListRes = 9;
inline constexpr std::uint8_t kSubStoreDalantToGoldReq = 10;
inline constexpr std::uint8_t kSubStoreGoldToDalantReq = 11;
inline constexpr std::uint8_t kSubStoreExchangeRes = 13;
inline constexpr std::uint8_t kSubStoreExchangeHistoryZocl = 14;
inline constexpr std::uint8_t kSubStoreExchangeRatesZocl = 15;
inline constexpr std::uint8_t kSubStoreLimitedStockReq = 17;
inline constexpr std::uint8_t kSubStoreLimitedStockZocl = 18;
inline constexpr std::uint8_t kSubStoreBuffCatalogReq = 19;
inline constexpr std::uint8_t kSubStoreBuffCatalogZocl = 20;
inline constexpr std::uint8_t kSubStoreBuffBuyReq = 21;
inline constexpr std::uint8_t kSubStoreBuffBuyRes = 22;
inline constexpr std::uint8_t kSubStoreBuffCloseReq = 23;

#pragma pack(push, 1)

// --- ItemArrangement [13, x] wire structs ---
struct InvStorageMoveReqClzo
{
    std::uint8_t bySrcStore{};
    std::uint16_t wSrcSerial{};
    std::uint8_t byPad{};
    std::uint16_t wDstSerial{0xFFFFu};
};
static_assert(sizeof(InvStorageMoveReqClzo) == 6);

struct InvStackSplitReqClzo
{
    std::uint16_t wItemSerial{};
    std::uint8_t bySplitQty{};
};
static_assert(sizeof(InvStackSplitReqClzo) == 3);

struct InvStackSplitResZocl
{
    std::uint8_t byErr{};
    std::uint16_t wOrigSerial{};
    std::uint8_t byOrigRem{};
    std::uint16_t wNewSerial{};
    std::uint8_t byNewQty{};
};
static_assert(sizeof(InvStackSplitResZocl) == 7);

struct InvStackMergeReqClzo
{
    std::uint16_t wSrcSerial{};
    std::uint16_t wDstSerial{};
    std::uint8_t byMoveQty{};
};
static_assert(sizeof(InvStackMergeReqClzo) == 5);

struct InvStackMergeResZocl
{
    std::uint8_t byErr{};
    std::uint16_t wSrcSerial{};
    std::uint8_t bySrcRem{};
    std::uint16_t wDstSerial{};
    std::uint8_t byDstQty{};
};
static_assert(sizeof(InvStackMergeResZocl) == 7);

struct InvSlotMoveEntryClzo
{
    std::uint8_t byStorage{};
    std::uint32_t dwSerial{};
    std::uint8_t byClientSlot{};
};
static_assert(sizeof(InvSlotMoveEntryClzo) == 6);

struct InvLinkSlotEntryClzo
{
    std::uint8_t bySlotIdx{};
    std::uint8_t byLinkType{};
    std::uint16_t wLinkKey{};
};
static_assert(sizeof(InvLinkSlotEntryClzo) == 4);

struct InvLinkBoardSaveHeaderClzo
{
    std::uint8_t byActivePage{};
    std::uint8_t byCount{};
};
static_assert(sizeof(InvLinkBoardSaveHeaderClzo) == 2);

struct InvSocialListReqClzo
{
    std::uint8_t byListType{};
    std::uint8_t byParam{};
    std::uint8_t byPage{};
};
static_assert(sizeof(InvSocialListReqClzo) == 3);

struct InvSocialListOpenZocl
{
    std::uint8_t byListType{};
    std::uint8_t byPage{};
    std::uint8_t byOp{};
};
static_assert(sizeof(InvSocialListOpenZocl) == 3);

struct InvSocialListDataHeaderZocl
{
    std::uint8_t byType{};
    std::uint8_t byState{};
    std::uint8_t byPage{};
    std::uint16_t wDataLen{};
};
static_assert(sizeof(InvSocialListDataHeaderZocl) == 5);

struct InvCombatModeReqClzo
{
    std::uint8_t byCombatMode{};
    std::uint8_t bySubFlag{};
};
static_assert(sizeof(InvCombatModeReqClzo) == 2);

struct InvGestureBroadcastZocl
{
    std::uint32_t dwPlayerSerial{};
    std::uint8_t byGestureId{};
};
static_assert(sizeof(InvGestureBroadcastZocl) == 5);

struct InvUiOptionSaveReqClzo
{
    std::uint32_t chatCfg[2]{};
    std::uint32_t chat2[2]{};
    std::uint32_t hudCfg[2]{};
    std::uint32_t optCfg[2]{};
    std::uint32_t eqCfg{};
    std::uint8_t extra[20]{};
};
static_assert(sizeof(InvUiOptionSaveReqClzo) == 56);

struct InvTargetInfoReqClzo
{
    std::uint8_t bIsKeeper{};
    std::uint8_t byObjId{};
    std::uint16_t wObjIdx{};
    std::uint32_t dwObjSerial{};
};
static_assert(sizeof(InvTargetInfoReqClzo) == 8);

struct InvTargetInfoResZocl
{
    std::uint8_t byErr{};
    std::uint8_t bKeeper{};
    std::uint8_t byObjId{};
    std::uint32_t dwSerial{};
    std::uint16_t wHpRate10k{};
    std::uint8_t byFlag9{};
    std::uint8_t byFlag10{};
};
static_assert(sizeof(InvTargetInfoResZocl) == 11);

struct InvTargetHpUpdateZocl
{
    std::uint8_t byPad{};
    std::uint8_t byObjId{};
    std::uint32_t dwSerial{};
    std::uint16_t wHpRate10k{};
};
static_assert(sizeof(InvTargetHpUpdateZocl) == 8);

struct InvChipHudShowZocl
{
    std::uint16_t wChipHp10k[3]{};
};
static_assert(sizeof(InvChipHudShowZocl) == 6);

struct InvRankQueryReqClzo
{
    std::uint32_t dwVersion{};
    std::uint8_t byTab{};
};
static_assert(sizeof(InvRankQueryReqClzo) == 5);

struct InvRankVersionZocl
{
    std::uint32_t dwVersion{};
    std::uint8_t byTab{};
};
static_assert(sizeof(InvRankVersionZocl) == 5);

struct InvPvpRankEntryZocl
{
    std::uint8_t byRace{};
    char szName[17]{};
    std::uint8_t byGrade{};
    char szGuild[17]{};
};
static_assert(sizeof(InvPvpRankEntryZocl) == 36);

struct InvPvpRankBoardZocl
{
    std::uint32_t dwVersion{};
    std::uint8_t byTab{};
    std::uint8_t bHasSelf{};
    std::uint8_t byCount{};
    InvPvpRankEntryZocl entries[10]{};
    InvPvpRankEntryZocl selfEntry{};
};
static_assert(sizeof(InvPvpRankBoardZocl) == 403);

struct InvRaceRankEntryZocl
{
    std::uint8_t byRace{};
    char szName[17]{};
    std::uint8_t byGrade{};
    std::uint32_t dwScore{};
};
static_assert(sizeof(InvRaceRankEntryZocl) == 23);

struct InvRaceRankBoardZocl
{
    std::uint32_t dwVersion{};
    std::uint8_t byTab{};
    std::uint8_t bHasSelf{};
    std::uint8_t byCount{};
    InvRaceRankEntryZocl entries[10]{};
    InvRaceRankEntryZocl selfEntry{};
};
static_assert(sizeof(InvRaceRankBoardZocl) == 260);

struct InvTargetBuffsHeaderZocl
{
    std::uint32_t dwTargetSerial{};
    std::uint8_t byBuffCnt{};
};
static_assert(sizeof(InvTargetBuffsHeaderZocl) == 5);

struct InvTargetBuffZocl
{
    std::uint16_t wPackedCode{};
};
static_assert(sizeof(InvTargetBuffZocl) == 2);

struct InvTargetBuffExZocl
{
    std::uint16_t wPackedCode{};
    std::uint8_t byLevel{};
};
static_assert(sizeof(InvTargetBuffExZocl) == 3);

struct InvRaceCouncilZocl
{
    char szPatriarch[17]{};
    char szArchons[4][17]{};
    char szArchonGuilds[4][17]{};
    char szSubLeaders[4][17]{};
};
static_assert(sizeof(InvRaceCouncilZocl) == 221);

struct InvTaxPoolHeaderZocl
{
    std::uint64_t qwTaxPool{};
};
static_assert(sizeof(InvTaxPoolHeaderZocl) == 8);

struct InvPatriarchNoticesZocl
{
    char notices[10][65]{};
};
static_assert(sizeof(InvPatriarchNoticesZocl) == 650);

struct InvBeaconSetReqClzo
{
    std::uint8_t byMarkType{};
    std::uint8_t byObjId{};
    std::uint16_t wObjIdx{};
    std::uint32_t dwObjSerial{};
};
static_assert(sizeof(InvBeaconSetReqClzo) == 8);

struct InvBeaconAddZocl
{
    std::uint8_t byErr{};
    std::uint8_t byMarkType{};
    std::uint8_t byFlag2{};
    std::uint8_t byObjId{};
    std::uint32_t dwSerial{};
    float fPos[3]{};
};
static_assert(sizeof(InvBeaconAddZocl) == 20);

struct InvBeaconUpdateZocl
{
    std::uint8_t byMarkType{};
    std::uint8_t byFlag1{};
    std::uint8_t byObjId{};
    std::uint32_t dwSerial{};
    float fPos[3]{};
};
static_assert(sizeof(InvBeaconUpdateZocl) == 19);

struct InvMinimapPingReqClzo
{
    std::uint8_t byPingType{};
    float fWorldX{};
    float fWorldZ{};
};
static_assert(sizeof(InvMinimapPingReqClzo) == 9);

struct InvMinimapPingZocl
{
    std::uint8_t byErr{};
    std::uint8_t byPingType{};
    std::uint8_t byFlag2{};
    std::uint8_t byFlag3{};
    float fPos[3]{};
};
static_assert(sizeof(InvMinimapPingZocl) == 16);

struct InvPatriarchVoteCastZocl
{
    std::uint8_t byRace{};
    std::uint32_t dwParam{};
};
static_assert(sizeof(InvPatriarchVoteCastZocl) == 5);

struct InvPatriarchTaxZocl
{
    std::uint8_t byParam0{};
    std::uint8_t byParam1{};
};
static_assert(sizeof(InvPatriarchTaxZocl) == 2);

struct InvPatriarchVoteResZocl
{
    std::uint8_t byErr{};
    std::uint8_t byCandidateIdx{};
};
static_assert(sizeof(InvPatriarchVoteResZocl) == 2);

struct InvPatriarchResultZocl
{
    std::uint8_t byResult{};
    std::uint8_t byVal1{};
    std::uint8_t byVal2{};
    std::uint32_t dwVal3{};
};
static_assert(sizeof(InvPatriarchResultZocl) == 7);

struct InvWarRatioZocl
{
    std::uint8_t byLeftMax{};
    std::uint8_t byLeftCur{};
    std::uint32_t dwRightMax{};
    std::uint32_t dwRightCur{};
};
static_assert(sizeof(InvWarRatioZocl) == 10);

struct InvPvpStatsZocl
{
    std::uint32_t dwKills{};
    std::uint32_t dwDeaths{};
    double dPvpPt{};
    double dTempPt{};
};
static_assert(sizeof(InvPvpStatsZocl) == 24);

struct InvPvpPointDeltaZocl
{
    std::uint32_t dwSerial{};
    double dDeltaPt{};
};
static_assert(sizeof(InvPvpPointDeltaZocl) == 12);

// --- UILock [13, 127..137] wire structs ---
struct UiLockCreateReqClzo
{
    char szPassword[13]{};
    char szConfirmPw[13]{};
    std::uint8_t byHintIdx{};
    char szHintAns[17]{};
};
static_assert(sizeof(UiLockCreateReqClzo) == 44);

struct UiLockCreateResZocl
{
    std::uint8_t byErr{};
    std::uint8_t byHintIdx{};
};
static_assert(sizeof(UiLockCreateResZocl) == 2);

struct UiLockCertifyReqClzo
{
    char szPassword[33]{};
};
static_assert(sizeof(UiLockCertifyReqClzo) == 33);

struct UiLockCertifyResZocl
{
    std::uint8_t byErr{};
    std::uint8_t byFailCount{};
};
static_assert(sizeof(UiLockCertifyResZocl) == 2);

struct UiLockChangePwReqClzo
{
    char szOldPw[13]{};
    char szNewPw[13]{};
    char szConfirmPw[13]{};
    std::uint8_t byHintIdx{};
    char szHintAns[17]{};
};
static_assert(sizeof(UiLockChangePwReqClzo) == 57);

struct UiLockInformZocl
{
    std::uint8_t bHasLock{};
    std::uint8_t byFailCount{};
    std::uint8_t byHintIdx{};
    std::uint8_t byHintFailCount{};
};
static_assert(sizeof(UiLockInformZocl) == 4);

struct UiLockHintAnsReqClzo
{
    char szHintAns[17]{};
};
static_assert(sizeof(UiLockHintAnsReqClzo) == 17);

struct UiLockForgetPwResZocl
{
    std::uint8_t byErr{};
    std::uint8_t byHintFailCount{};
    char szPassword[13]{};
};
static_assert(sizeof(UiLockForgetPwResZocl) == 15);

struct UiLockResetHintResZocl
{
    std::uint8_t byErr{};
    std::uint8_t byHintFailCount{};
};
static_assert(sizeof(UiLockResetHintResZocl) == 2);

struct InvFatigueStateZocl
{
    std::uint8_t byState{};
    std::uint8_t unk1[3]{};
    std::uint8_t byFlag4{};
    std::uint8_t unk5{};
    std::uint32_t dwVal6{};
    std::uint32_t dwVal10{};
};
static_assert(sizeof(InvFatigueStateZocl) == 14);

struct InvBonusTimeZocl
{
    std::uint32_t bDone{};
    std::uint32_t dwRemainSec{};
};
static_assert(sizeof(InvBonusTimeZocl) == 8);

struct InvUpgradeBroadcastHeaderZocl
{
    std::uint8_t byKind{};
    std::uint8_t byTableCode{};
    std::uint16_t wItemIdx{};
    std::uint8_t byUpgradeLv{};
    std::uint32_t dwPlayerSerial{};
};
static_assert(sizeof(InvUpgradeBroadcastHeaderZocl) == 9);

// --- Journal [24, x] Wave-4 wire structs ---
struct QuestRewardSelectReqClzo
{
    std::uint8_t byQuestSlot{};
    std::uint8_t byActIndex{};
    std::uint8_t byRewardChoiceIdx{};
};
static_assert(sizeof(QuestRewardSelectReqClzo) == 3);

struct QuestTimerSyncZocl
{
    std::uint8_t byQuestSlot{};
    std::uint32_t dwRemainSec{};
};
static_assert(sizeof(QuestTimerSyncZocl) == 5);

struct QuestFailInformZocl
{
    std::uint8_t byFailReason{};
    std::uint8_t byQuestSlot{};
};
static_assert(sizeof(QuestFailInformZocl) == 2);

struct QuestItemGrantNoticeZocl
{
    std::uint8_t byTableCode{};
    std::uint16_t wItemIndex{};
};
static_assert(sizeof(QuestItemGrantNoticeZocl) == 3);

// --- ItemTrade / NPC Store [12, x] Wave-4 wire structs ---
struct StorePosEntryZocl
{
    std::uint32_t dwStoreIdx{};
    float fPos[3]{};
};
static_assert(sizeof(StorePosEntryZocl) == 16);

struct StoreExchangeResZocl
{
    std::uint8_t byErr{};
    std::uint32_t dwNewDalant{};
    std::uint32_t dwNewGold{};
};
static_assert(sizeof(StoreExchangeResZocl) == 9);

struct StoreExchangeHistoryZocl
{
    std::uint16_t wRaceHistory[3][12]{};
};
static_assert(sizeof(StoreExchangeHistoryZocl) == 72);

struct StoreExchangeRatesZocl
{
    std::uint8_t bSkipRaceRates{};
    float fGoldRate{};
    float fDalantRate{};
    std::uint16_t wTaxRate{};
    std::uint16_t wRaceRate[3]{};
    float fFeeRate{};
};
static_assert(sizeof(StoreExchangeRatesZocl) == 21);

struct StoreLimitedStockHeaderZocl
{
    std::uint32_t dwNpcSerial{};
    std::uint8_t byCount{};
};
static_assert(sizeof(StoreLimitedStockHeaderZocl) == 5);

struct StoreLimitedStockEntryZocl
{
    std::uint32_t dwItemSlotKey{};
    std::uint8_t byPad{};
    std::uint8_t byRemainStock{};
};
static_assert(sizeof(StoreLimitedStockEntryZocl) == 6);

struct StoreBuffCatalogZocl
{
    std::uint8_t byPad{};
    std::uint8_t buffGoodsData[56]{};
};
static_assert(sizeof(StoreBuffCatalogZocl) == 57);

struct StoreBuffBuyReqClzo
{
    std::uint32_t dwGoodsIndex{};
    std::uint8_t byOption{};
};
static_assert(sizeof(StoreBuffBuyReqClzo) == 5);

#pragma pack(pop)
} // namespace synaptix::net::wire
