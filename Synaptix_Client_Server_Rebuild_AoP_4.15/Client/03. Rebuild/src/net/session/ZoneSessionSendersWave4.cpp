#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <format>
#include <string_view>

namespace synaptix::net
{
namespace
{
core::Result<void> CheckFieldReady(ZoneState state, std::string_view method)
{
    if (state != ZoneState::FieldReady)
    {
        return core::MakeError(std::format("ZoneSession::{} requires FieldReady state", method));
    }
    return {};
}
} // namespace

core::Result<void> ZoneSession::SendInvForceStorageMove(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                        std::uint16_t dstSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendInvForceStorageMove"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvForceStorageMoveReq,
                         EncodeInvStorageMoveRequest(srcStore, srcSerial, dstSerial));
}

core::Result<void> ZoneSession::SendInvAnimusStorageMove(std::uint8_t srcStore, std::uint16_t srcSerial,
                                                         std::uint16_t dstSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendInvAnimusStorageMove"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvAnimusStorageMoveReq,
                         EncodeInvStorageMoveRequest(srcStore, srcSerial, dstSerial));
}

core::Result<void> ZoneSession::SendInvBagSplit(std::uint16_t itemSerial, std::uint8_t splitQty)
{
    if (auto ok = CheckFieldReady(state_, "SendInvBagSplit"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvBagSplitReq,
                         EncodeInvStackSplitRequest(itemSerial, splitQty));
}

core::Result<void> ZoneSession::SendInvBagMerge(std::uint16_t srcSerial, std::uint16_t dstSerial, std::uint8_t moveQty)
{
    if (auto ok = CheckFieldReady(state_, "SendInvBagMerge"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvBagMergeReq,
                         EncodeInvStackMergeRequest(srcSerial, dstSerial, moveQty));
}

core::Result<void> ZoneSession::SendInvExtSplit(std::uint16_t itemSerial, std::uint8_t splitQty)
{
    if (auto ok = CheckFieldReady(state_, "SendInvExtSplit"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvExtSplitReq,
                         EncodeInvStackSplitRequest(itemSerial, splitQty));
}

core::Result<void> ZoneSession::SendInvExtMerge(std::uint16_t srcSerial, std::uint16_t dstSerial, std::uint8_t moveQty)
{
    if (auto ok = CheckFieldReady(state_, "SendInvExtMerge"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvExtMergeReq,
                         EncodeInvStackMergeRequest(srcSerial, dstSerial, moveQty));
}

core::Result<void> ZoneSession::SendInvAlterSlot(std::span<const InvSlotMoveEntry> moves)
{
    if (auto ok = CheckFieldReady(state_, "SendInvAlterSlot"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvAlterSlotReq, EncodeInvAlterSlotRequest(moves));
}

core::Result<void> ZoneSession::SendInvLinkBoardSave(std::uint8_t activePage, std::span<const InvLinkSlotEntry> links)
{
    if (auto ok = CheckFieldReady(state_, "SendInvLinkBoardSave"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvLinkBoardSaveReq,
                         EncodeInvLinkBoardSaveRequest(activePage, links));
}

core::Result<void> ZoneSession::SendInvSocialListQuery(std::uint8_t listType, std::uint8_t param, std::uint8_t page)
{
    if (auto ok = CheckFieldReady(state_, "SendInvSocialListQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvSocialListReq,
                         EncodeInvSocialListRequest(listType, param, page));
}

core::Result<void> ZoneSession::SendInvCombatMode(std::uint8_t combatMode, std::uint8_t subFlag)
{
    if (auto ok = CheckFieldReady(state_, "SendInvCombatMode"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvCombatModeReq,
                         EncodeInvCombatModeRequest(combatMode, subFlag));
}

core::Result<void> ZoneSession::SendInvGesture(std::uint8_t gestureId)
{
    if (auto ok = CheckFieldReady(state_, "SendInvGesture"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvGestureReq, EncodeInvGestureRequest(gestureId));
}

core::Result<void> ZoneSession::SendInvUiOptionSave(const wire::InvUiOptionSaveReqClzo& options)
{
    if (auto ok = CheckFieldReady(state_, "SendInvUiOptionSave"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvUiOptionSaveReq, EncodeInvUiOptionSaveRequest(options));
}

core::Result<void> ZoneSession::SendInvTargetInfoQuery(bool isKeeper, std::uint8_t objId, std::uint16_t objIdx,
                                                       std::uint32_t objSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendInvTargetInfoQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvTargetInfoReq,
                         EncodeInvTargetInfoRequest(isKeeper, objId, objIdx, objSerial));
}

core::Result<void> ZoneSession::SendInvTargetHpRefresh(bool isKeeper, std::uint8_t objId, std::uint16_t objIdx,
                                                       std::uint32_t objSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendInvTargetHpRefresh"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvTargetHpRefreshReq,
                         EncodeInvTargetInfoRequest(isKeeper, objId, objIdx, objSerial));
}

core::Result<void> ZoneSession::SendInvAutoLootToggle(bool enable)
{
    if (auto ok = CheckFieldReady(state_, "SendInvAutoLootToggle"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvAutoLootReq, EncodeInvToggleOptionRequest(enable));
}

core::Result<void> ZoneSession::SendInvTradeBlockToggle(bool enable)
{
    if (auto ok = CheckFieldReady(state_, "SendInvTradeBlockToggle"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvTradeBlockReq, EncodeInvToggleOptionRequest(enable));
}

core::Result<void> ZoneSession::SendInvPartyBlockToggle(bool enable)
{
    if (auto ok = CheckFieldReady(state_, "SendInvPartyBlockToggle"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvPartyBlockReq, EncodeInvToggleOptionRequest(enable));
}

core::Result<void> ZoneSession::SendInvChipHudToggle(std::uint8_t mode)
{
    if (auto ok = CheckFieldReady(state_, "SendInvChipHudToggle"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvChipHudToggleReq, EncodeInvSingleByteRequest(mode));
}

core::Result<void> ZoneSession::SendInvPvpRankQuery(std::uint32_t version, std::uint8_t tab)
{
    if (auto ok = CheckFieldReady(state_, "SendInvPvpRankQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvPvpRankReq, EncodeInvRankQueryRequest(version, tab));
}

core::Result<void> ZoneSession::SendInvRaceRankQuery(std::uint32_t version, std::uint8_t tab)
{
    if (auto ok = CheckFieldReady(state_, "SendInvRaceRankQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvRaceRankReq, EncodeInvRankQueryRequest(version, tab));
}

core::Result<void> ZoneSession::SendInvBeaconSet(std::uint8_t markType, std::uint8_t objId, std::uint16_t objIdx,
                                                 std::uint32_t objSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendInvBeaconSet"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvBeaconSetReq,
                         EncodeInvBeaconSetRequest(markType, objId, objIdx, objSerial));
}

core::Result<void> ZoneSession::SendInvBeaconClear(std::uint8_t markType)
{
    if (auto ok = CheckFieldReady(state_, "SendInvBeaconClear"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvBeaconClearReq, EncodeInvBeaconClearRequest(markType));
}

core::Result<void> ZoneSession::SendInvMinimapPing(std::uint8_t pingType, float worldX, float worldZ)
{
    if (auto ok = CheckFieldReady(state_, "SendInvMinimapPing"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvMinimapPingReq,
                         EncodeInvMinimapPingRequest(pingType, worldX, worldZ));
}

core::Result<void> ZoneSession::SendInvPatriarchVote(std::uint8_t candidateIdx)
{
    if (auto ok = CheckFieldReady(state_, "SendInvPatriarchVote"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvPatriarchVoteReq,
                         EncodeInvPatriarchVoteRequest(candidateIdx));
}

core::Result<void> ZoneSession::SendInvFatigueQuery(std::uint8_t flag)
{
    if (auto ok = CheckFieldReady(state_, "SendInvFatigueQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubInvFatigueQueryReq, EncodeInvSingleByteRequest(flag));
}

core::Result<void> ZoneSession::SendUiLockCreate(std::string_view password, std::string_view confirmPassword,
                                                 std::uint8_t hintIdx, std::string_view hintAnswer)
{
    if (auto ok = CheckFieldReady(state_, "SendUiLockCreate"); !ok)
        return ok.GetError();
    auto enc = EncodeUiLockCreateRequest(password, confirmPassword, hintIdx, hintAnswer);
    if (!enc)
        return enc.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubUiLockCreateReq, enc.Value());
}

core::Result<void> ZoneSession::SendUiLockCertify(std::string_view password)
{
    if (auto ok = CheckFieldReady(state_, "SendUiLockCertify"); !ok)
        return ok.GetError();
    auto enc = EncodeUiLockCertifyRequest(password);
    if (!enc)
        return enc.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubUiLockCertifyReq, enc.Value());
}

core::Result<void> ZoneSession::SendUiLockChangePassword(std::string_view oldPassword, std::string_view newPassword,
                                                         std::string_view confirmPassword, std::uint8_t hintIdx,
                                                         std::string_view hintAnswer)
{
    if (auto ok = CheckFieldReady(state_, "SendUiLockChangePassword"); !ok)
        return ok.GetError();
    auto enc = EncodeUiLockChangePasswordRequest(oldPassword, newPassword, confirmPassword, hintIdx, hintAnswer);
    if (!enc)
        return enc.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubUiLockChangePwReq, enc.Value());
}

core::Result<void> ZoneSession::SendUiLockForgetPassword()
{
    if (auto ok = CheckFieldReady(state_, "SendUiLockForgetPassword"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubUiLockForgetPwReq, EncodeStoreEmptyRequest());
}

core::Result<void> ZoneSession::SendUiLockResetHint(std::string_view hintAnswer)
{
    if (auto ok = CheckFieldReady(state_, "SendUiLockResetHint"); !ok)
        return ok.GetError();
    auto enc = EncodeUiLockHintAnswerRequest(hintAnswer);
    if (!enc)
        return enc.GetError();
    return SendEncrypted(wire::kTypeInventory, wire::kSubUiLockResetHintReq, enc.Value());
}

core::Result<void> ZoneSession::SendQuestRewardSelect(std::uint8_t questSlot, std::uint8_t actIndex,
                                                      std::uint8_t rewardChoiceIdx)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestRewardSelect"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestRewardSelectReq,
                         EncodeQuestRewardSelectRequest(questSlot, actIndex, rewardChoiceIdx));
}

core::Result<void> ZoneSession::SendQuestTriggerA(std::uint32_t questCode)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestTriggerA"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestTriggerAReq, EncodeQuestCodeRequest(questCode));
}

core::Result<void> ZoneSession::SendQuestTriggerB(std::uint32_t questCode)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestTriggerB"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestTriggerBReq, EncodeQuestCodeRequest(questCode));
}

core::Result<void> ZoneSession::SendQuestEventAck(std::uint8_t questSlot)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestEventAck"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestEventAckReq, EncodeQuestSlotRequest(questSlot));
}

core::Result<void> ZoneSession::SendQuestNpcAccept(std::uint32_t npcSerial, std::uint32_t questIdx)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestNpcAccept"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestAcceptReq,
                         EncodeNpcQuestAcceptRequest(npcSerial, questIdx));
}

core::Result<void> ZoneSession::SendQuestNpcList(std::uint32_t npcSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestNpcList"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubNpcQuestListReq, EncodeNpcQuestListRequest(npcSerial));
}

core::Result<void> ZoneSession::SendQuestGiveUp(std::uint8_t questSlot)
{
    if (auto ok = CheckFieldReady(state_, "SendQuestGiveUp"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestGiveUpReq, EncodeQuestSlotRequest(questSlot));
}

core::Result<void> ZoneSession::SendStoreBuyCart(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                 std::span<const StoreBuyCartEntry> entries)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreBuyCart"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreBuyCartReq,
                         EncodeStoreBuyCartRequest(storeIdx, npcSerial, entries));
}

core::Result<void> ZoneSession::SendStoreSellCart(std::uint32_t storeIdx, std::uint32_t npcSerial,
                                                  std::span<const StoreSellCartEntry> entries)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreSellCart"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreSellCartReq,
                         EncodeStoreSellCartRequest(storeIdx, npcSerial, entries));
}

core::Result<void> ZoneSession::SendStoreListQuery()
{
    if (auto ok = CheckFieldReady(state_, "SendStoreListQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreListReq, EncodeStoreEmptyRequest());
}

core::Result<void> ZoneSession::SendStoreDalantToGold(std::uint32_t amount)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreDalantToGold"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreDalantToGoldReq,
                         EncodeStoreCurrencyExchangeRequest(amount));
}

core::Result<void> ZoneSession::SendStoreGoldToDalant(std::uint32_t amount)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreGoldToDalant"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreGoldToDalantReq,
                         EncodeStoreCurrencyExchangeRequest(amount));
}

core::Result<void> ZoneSession::SendStoreLimitedStockQuery(std::uint32_t npcSerial)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreLimitedStockQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreLimitedStockReq,
                         EncodeStoreLimitedStockRequest(npcSerial));
}

core::Result<void> ZoneSession::SendStoreBuffCatalogQuery()
{
    if (auto ok = CheckFieldReady(state_, "SendStoreBuffCatalogQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreBuffCatalogReq, EncodeStoreEmptyRequest());
}

core::Result<void> ZoneSession::SendStoreBuffBuy(std::uint32_t goodsIndex, std::uint8_t option)
{
    if (auto ok = CheckFieldReady(state_, "SendStoreBuffBuy"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreBuffBuyReq, EncodeStoreBuffBuyRequest(goodsIndex, option));
}

core::Result<void> ZoneSession::SendStoreBuffClose()
{
    if (auto ok = CheckFieldReady(state_, "SendStoreBuffClose"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubStoreBuffCloseReq, EncodeStoreEmptyRequest());
}

core::Result<void> ZoneSession::SendMoveModeChange(std::uint8_t moveType)
{
    if (auto ok = CheckFieldReady(state_, "SendMoveModeChange"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeMove, wire::kSubMoveTypeChangeReq, EncodeMoveModeChangeRequest(moveType));
}

core::Result<void> ZoneSession::SendPositionActionA(std::uint32_t param)
{
    if (auto ok = CheckFieldReady(state_, "SendPositionActionA"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeMove, wire::kSubPositionActionAReq, EncodePositionParamRequest(param));
}

core::Result<void> ZoneSession::SendPositionActionB(std::uint32_t param)
{
    if (auto ok = CheckFieldReady(state_, "SendPositionActionB"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeMove, wire::kSubPositionActionBReq, EncodePositionParamRequest(param));
}

core::Result<void> ZoneSession::SendPositionTargetQuery(std::uint32_t param)
{
    if (auto ok = CheckFieldReady(state_, "SendPositionTargetQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeMove, wire::kSubPositionTargetQueryReq, EncodePositionParamRequest(param));
}

core::Result<void> ZoneSession::SendLimitMapExit(std::uint8_t pad)
{
    if (auto ok = CheckFieldReady(state_, "SendLimitMapExit"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeMove, wire::kSubLimitMapExitReq, EncodeLimitMapExitRequest(pad));
}

core::Result<void> ZoneSession::SendEventClassInitConfirm(std::uint8_t baseClassIdx)
{
    if (auto ok = CheckFieldReady(state_, "SendEventClassInitConfirm"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeEffect, wire::kSubEventClassInitConfirmReq,
                         EncodeEventClassInitConfirmRequest(baseClassIdx));
}

core::Result<void> ZoneSession::SendEventClassInitCheck(std::uint8_t pad)
{
    if (auto ok = CheckFieldReady(state_, "SendEventClassInitCheck"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeEffect, wire::kSubEventClassInitCheckReq, EncodeEventClassInitCheckRequest(pad));
}

core::Result<void> ZoneSession::SendEventPvpReset(std::uint8_t pad)
{
    if (auto ok = CheckFieldReady(state_, "SendEventPvpReset"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeEffect, wire::kSubEventPvpResetReq, EncodeEventPvpResetRequest(pad));
}

core::Result<void> ZoneSession::SendGuildBattleInfoQuery(std::uint8_t mode, std::uint32_t param)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleInfoQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleInfoReq, EncodeGuildBattleInfoRequest(mode, param));
}

core::Result<void> ZoneSession::SendGuildBattleChallenge(std::uint32_t targetGuildSerial, std::uint8_t mapIdx,
                                                         std::uint8_t option)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleChallenge"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleChallengeReq,
                         EncodeGuildBattleChallengeRequest(targetGuildSerial, mapIdx, option));
}

core::Result<void> ZoneSession::SendGuildBattleCancel(std::uint8_t pad)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleCancel"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleCancelReq, EncodeGuildBattleCancelRequest(pad));
}

core::Result<void> ZoneSession::SendGuildBattleReply(std::uint32_t challengerGuildSerial, std::uint8_t accept,
                                                     std::uint8_t option)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleReply"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleReplyReq,
                         EncodeGuildBattleReplyRequest(challengerGuildSerial, accept, option));
}

core::Result<void> ZoneSession::SendGuildBattleReady(std::uint8_t pad)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleReady"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleReadyReq, EncodeGuildBattleReadyRequest(pad));
}

core::Result<void> ZoneSession::SendGuildBattleActionA(std::uint32_t targetOrGoalId)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleActionA"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleActionAReq,
                         EncodeGuildBattleActionRequest(targetOrGoalId));
}

core::Result<void> ZoneSession::SendGuildBattleScoreGoal(std::uint16_t goalIdx, std::uint32_t param)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleScoreGoal"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleScoreGoalReq,
                         EncodeGuildBattleScoreGoalRequest(goalIdx, param));
}

core::Result<void> ZoneSession::SendGuildBattleActionB(std::uint32_t targetOrGoalId)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildBattleActionB"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildBattleActionBReq,
                         EncodeGuildBattleActionRequest(targetOrGoalId));
}

core::Result<void> ZoneSession::SendGuildRoomRent(std::uint32_t roomId, std::uint8_t roomType)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildRoomRent"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildRoomRentReq, EncodeGuildRoomRentRequest(roomId, roomType));
}

core::Result<void> ZoneSession::SendGuildRoomEnter(std::uint32_t roomId)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildRoomEnter"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildRoomEnterReq, EncodeGuildRoomEnterRequest(roomId));
}

core::Result<void> ZoneSession::SendGuildElectionSlate(std::span<const GuildElectionSlateEntry> entries)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildElectionSlate"); !ok)
        return ok.GetError();
    auto enc = EncodeGuildElectionSlateRequest(entries);
    if (!enc)
        return enc.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildElectionSlateReq, enc.Value());
}

core::Result<void> ZoneSession::SendGuildElectionQuery(std::uint8_t page)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildElectionQuery"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildElectionQueryReq, EncodeGuildElectionQueryRequest(page));
}

core::Result<void> ZoneSession::SendGuildManageCommand(std::uint8_t opCode, const std::array<std::uint32_t, 4>& params)
{
    if (auto ok = CheckFieldReady(state_, "SendGuildManageCommand"); !ok)
        return ok.GetError();
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildManageCommandReq,
                         EncodeGuildManageCommandRequest(opCode, params));
}
} // namespace synaptix::net
