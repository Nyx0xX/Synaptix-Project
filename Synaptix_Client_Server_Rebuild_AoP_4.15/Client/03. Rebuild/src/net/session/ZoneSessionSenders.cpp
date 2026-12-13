#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::net
{
core::Result<void> ZoneSession::SendMoveRequest(const MoveRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMoveRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload =
        EncodeMoveRequest(req, baseDownload_.movePlusKey, baseDownload_.moveXorKey, true, true);
    return SendEncrypted(wire::kTypeMove, wire::kSubMoveReq, payload);
}

core::Result<void> ZoneSession::SendRealMoveRequest(const RealMoveRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendRealMoveRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload =
        EncodeRealMoveRequest(req, baseDownload_.movePlusKey, baseDownload_.moveXorKey, true);
    return SendEncrypted(wire::kTypeMove, wire::kSubRealMoveReq, payload);
}

core::Result<void> ZoneSession::SendPlayerStopRequest(const RealMoveRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPlayerStopRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload =
        EncodePlayerStopRequest(req, baseDownload_.movePlusKey, baseDownload_.moveXorKey, true);
    return SendEncrypted(wire::kTypeMove, wire::kSubPlayerStopReq, payload);
}

core::Result<void> ZoneSession::SendChatMap(std::string_view text)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendChatMap requires FieldReady state");
    }
    const core::Result<std::vector<std::uint8_t>> payload = EncodeChatTextRequest(text);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeChat, wire::kSubChatMapReq, payload.Value());
}

core::Result<void> ZoneSession::SendChatGmNotice(std::string_view text)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendChatGmNotice requires FieldReady state");
    }
    const core::Result<std::vector<std::uint8_t>> payload = EncodeChatTextRequest(text);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeChat, wire::kSubChatGmNoticeReq, payload.Value());
}

core::Result<void> ZoneSession::SendChatCheat(std::string_view command)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendChatCheat requires FieldReady state");
    }
    const core::Result<std::vector<std::uint8_t>> payload = EncodeChatCheatRequest(command);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeChat, wire::kSubChatCheatReq, payload.Value());
}

core::Result<void> ZoneSession::SendChatMessage(ChatChannel channel, std::string_view text, std::string_view targetName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendChatMessage requires FieldReady state");
    }
    if (channel == ChatChannel::Whisper)
    {
        const auto payload = EncodeChatWhisperRequest(targetName, text);
        if (!payload)
        {
            return payload.GetError();
        }
        return SendEncrypted(wire::kTypeChat, wire::kSubChatWhisperReq, payload.Value());
    }
    const auto payload = EncodeChatTextRequest(text);
    if (!payload)
    {
        return payload.GetError();
    }
    std::uint8_t sub = wire::kSubChatNormalReq;
    switch (channel)
    {
    case ChatChannel::Normal:
        sub = wire::kSubChatNormalReq;
        break;
    case ChatChannel::Party:
        sub = wire::kSubChatPartyReq;
        break;
    case ChatChannel::Guild:
        sub = wire::kSubChatGuildReq;
        break;
    case ChatChannel::Race:
        sub = wire::kSubChatRaceReq;
        break;
    case ChatChannel::Trade:
        sub = wire::kSubChatTradeReq;
        break;
    case ChatChannel::Map:
        sub = wire::kSubChatMapReq;
        break;
    case ChatChannel::GmNotice:
        sub = wire::kSubChatGmNoticeReq;
        break;
    case ChatChannel::Whisper:
        break;
    }
    return SendEncrypted(wire::kTypeChat, sub, payload.Value());
}

core::Result<void> ZoneSession::SendLootItem(std::uint16_t itemIndex, std::uint16_t itemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendLootItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubLootItemReq, EncodeLootItemRequest(itemIndex, itemSerial));
}

core::Result<void> ZoneSession::SendDropItem(std::uint8_t storageCode, std::uint16_t itemSerial,
                                             std::uint8_t overlapNum)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendDropItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubDropItemReq,
                         EncodeDropItemRequest(storageCode, itemSerial, overlapNum));
}

core::Result<void> ZoneSession::SendEquipPart(std::uint8_t storageCode, std::uint16_t itemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendEquipPart requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubEquipPartReq, EncodeEquipPartRequest(storageCode, itemSerial));
}

core::Result<void> ZoneSession::SendOffPart(std::uint8_t partType, std::uint16_t itemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendOffPart requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubOffPartReq, EncodeOffPartRequest(partType, itemSerial));
}

core::Result<void> ZoneSession::SendShopBuy(std::uint16_t storeIndex, std::span<const ShopOrderEntry> orders,
                                            std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendShopBuy requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubShopBuyReq,
                         EncodeShopBuyRequest(storeIndex, orders, npcSerial));
}

core::Result<void> ZoneSession::SendShopSell(std::uint16_t storeIndex, std::span<const ShopOrderEntry> orders,
                                             std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendShopSell requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubShopSellReq,
                         EncodeShopSellRequest(storeIndex, orders, npcSerial));
}

core::Result<void> ZoneSession::SendShopRepairAll(std::uint16_t storeIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendShopRepairAll requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItemTrade, wire::kSubShopRepairReq, EncodeShopRepairRequest(storeIndex));
}

core::Result<void> ZoneSession::SendStorageMove(std::uint8_t storageCode, std::uint16_t srcSerial,
                                                std::uint16_t dstSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendStorageMove requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeInventory, wire::kSubStorageMoveReq,
                         EncodeStorageMoveRequest(storageCode, srcSerial, dstSerial));
}

core::Result<void> ZoneSession::SendTradeOk(const std::array<std::uint32_t, 4>& tradeSeed)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendTradeOk requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeTrade, wire::kSubTradeOkReq, EncodeTradeOkRequest(tradeSeed));
}

core::Result<void> ZoneSession::SendPartyInvite(std::uint16_t dstIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyInvite requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyInviteReq, EncodePartyInviteRequest(dstIndex));
}

core::Result<void> ZoneSession::SendPartyJoinAnswer(bool accept, std::uint16_t inviterIndex,
                                                    std::uint32_t inviterSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyJoinAnswer requires FieldReady state");
    }
    std::uint32_t resolvedSerial = inviterSerial;
    if (resolvedSerial == 0 && inviterIndex == pendingPartyInviterIndex_)
    {
        resolvedSerial = pendingPartyInviterSerial_;
    }
    pendingPartyInviterIndex_ = 0;
    pendingPartyInviterSerial_ = 0;
    if (!accept)
    {
        return {};
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyInviteAcceptReq,
                         EncodePartyJoinAnswerRequest(inviterIndex, resolvedSerial));
}

core::Result<void> ZoneSession::SendPartyLeave()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPartyLeave requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeParty, wire::kSubPartyLeaveReq, {});
}

core::Result<void> ZoneSession::SendQuestAccept(std::uint32_t questCode, std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendQuestAccept requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeJournal, wire::kSubQuestAcceptReq,
                         EncodeQuestAcceptRequest(questCode, npcSerial));
}

core::Result<void> ZoneSession::SendGuildEstablish(std::string_view guildName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGuildEstablish requires FieldReady state");
    }
    const auto payload = EncodeGuildEstablishRequest(guildName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildEstablishReq, payload.Value());
}

core::Result<void> ZoneSession::SendGuildApply(std::string_view guildName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGuildApply requires FieldReady state");
    }
    const auto payload = EncodeGuildApplyRequest(guildName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildApplyReq, payload.Value());
}

core::Result<void> ZoneSession::SendGuildLeave()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGuildLeave requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildLeaveReq, EncodeGuildLeaveRequest());
}

core::Result<void> ZoneSession::SendGuildApplierList()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGuildApplierList requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildApplierListReq, EncodeGuildApplierListRequest());
}

core::Result<void> ZoneSession::SendGuildEmblem(std::uint32_t emblemCode)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGuildEmblem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildEmblemReq, EncodeGuildEmblemRequest(emblemCode));
}

core::Result<void> ZoneSession::SendBuddyList()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBuddyList requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeBuddy, wire::kSubBuddyListReq, EncodeBuddyListRequest());
}

core::Result<void> ZoneSession::SendBuddyAdd(std::int16_t dstIndex, std::uint32_t dstSerial, std::string_view dstName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBuddyAdd requires FieldReady state");
    }
    const auto payload = EncodeBuddyAddRequest(dstIndex, dstSerial, dstName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeBuddy, wire::kSubBuddyAddReq, payload.Value());
}

core::Result<void> ZoneSession::SendBuddyAddAnswer(bool accept, std::int16_t reqIndex, std::uint32_t reqSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBuddyAddAnswer requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeBuddy, wire::kSubBuddyAddAnswerReq,
                         EncodeBuddyAddAnswerRequest(accept, reqIndex, reqSerial));
}

core::Result<void> ZoneSession::SendBuddyDelete(std::uint32_t buddySerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBuddyDelete requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeBuddy, wire::kSubBuddyDelReq, EncodeBuddyDeleteRequest(buddySerial));
}

core::Result<void> ZoneSession::SendVoteChat(std::uint8_t targetScope, std::string_view message)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendVoteChat requires FieldReady state");
    }
    const auto payload = EncodeVoteChatRequest(targetScope, message);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeVote, wire::kSubVoteChatReq, payload.Value());
}

core::Result<void> ZoneSession::SendPatriarchVote(std::uint32_t candidateSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchVote requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeVote, wire::kSubVoteCastReq, EncodePatriarchVoteRequest(candidateSerial));
}

core::Result<void> ZoneSession::SendPatriarchCandidateList()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchCandidateList requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchCandidateReq, {});
}

core::Result<void> ZoneSession::SendPatriarchRankList()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchRankList requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchRankReq, {});
}

core::Result<void> ZoneSession::SendPatriarchAppoint(std::uint8_t slot, std::string_view charName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchAppoint requires FieldReady state");
    }
    const auto payload = EncodePatriarchAppointRequest(slot, charName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchAppointReq, payload.Value());
}

core::Result<void> ZoneSession::SendPatriarchSetTaxRate(std::uint8_t taxRate)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchSetTaxRate requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchTaxRateReq, EncodePatriarchTaxRateRequest(taxRate));
}

core::Result<void> ZoneSession::SendPatriarchPunish(std::uint8_t mode, std::string_view charName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchPunish requires FieldReady state");
    }
    const auto payload = EncodePatriarchPunishRequest(mode, charName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchPunishReq, payload.Value());
}

core::Result<void> ZoneSession::SendPatriarchHistory()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPatriarchHistory requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePatriarch, wire::kSubPatriarchHistoryReq, {});
}

core::Result<void> ZoneSession::SendPostList()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostList requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostListReq, {});
}

core::Result<void> ZoneSession::SendPostSend(std::string_view receiver, std::string_view title,
                                             std::string_view content, std::uint16_t itemSerial,
                                             std::uint8_t itemAmount, std::uint32_t gold)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostSend requires FieldReady state");
    }
    const auto payload = EncodePostSendRequest(receiver, title, content, itemSerial, itemAmount, gold);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostSendReq, payload.Value());
}

core::Result<void> ZoneSession::SendPostRead(std::uint32_t mailSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostRead requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostReadReq, EncodePostSerialRequest(mailSerial));
}

core::Result<void> ZoneSession::SendPostDelete(std::uint32_t mailSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostDelete requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostDeleteReq, EncodePostSerialRequest(mailSerial));
}

core::Result<void> ZoneSession::SendPostReturn(std::uint32_t mailSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostReturn requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostReturnReq, EncodePostSerialRequest(mailSerial));
}

core::Result<void> ZoneSession::SendPostRecvItem(std::uint32_t mailSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendPostRecvItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypePost, wire::kSubPostRecvItemReq, EncodePostSerialRequest(mailSerial));
}

core::Result<void> ZoneSession::SendNuclearItem(std::uint16_t itemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendNuclearItem requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeNuclear, wire::kSubNuclearItemReq, EncodeNuclearItemRequest(itemSerial));
}

core::Result<void> ZoneSession::SendNuclearTarget(const core::Vec3& target)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendNuclearTarget requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeNuclear, wire::kSubNuclearTargetReq, EncodeNuclearTargetRequest(target));
}

core::Result<void> ZoneSession::SendDynamicPortalUse(std::uint32_t portalSerial, std::uint8_t destIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendDynamicPortalUse requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeDynamicPortal, wire::kSubDyPortalUseReq,
                         EncodeDynamicPortalUseRequest(portalSerial, destIndex));
}

core::Result<void> ZoneSession::SendSiegeEnter(std::int16_t kitSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendSiegeEnter requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeSiege, wire::kSubSiegeEnterReq, EncodeSiegeEnterRequest(kitSerial));
}

core::Result<void> ZoneSession::SendSiegeExit()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendSiegeExit requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeSiege, wire::kSubSiegeExitReq, EncodeSiegeExitRequest());
}

core::Result<void> ZoneSession::SendAnimusMode(std::uint8_t mode)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAnimusMode requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAnimus, wire::kSubAnimusModeReq, EncodeAnimusModeRequest(mode));
}

core::Result<void> ZoneSession::SendAnimusTarget(std::uint8_t dstId, std::uint16_t dstIndex, std::uint32_t dstSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAnimusTarget requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAnimus, wire::kSubAnimusTargetReq,
                         EncodeAnimusTargetRequest(dstId, dstIndex, dstSerial));
}

core::Result<void> ZoneSession::SendUnitBuyFrame(std::uint8_t frameCode, std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitBuyFrame requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitBuyFrameReq, EncodeUnitBuyFrameRequest(frameCode, npcSerial));
}

core::Result<void> ZoneSession::SendUnitSellFrame(std::uint8_t slot, std::uint32_t npcSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitSellFrame requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitSellFrameReq, EncodeUnitSellFrameRequest(slot, npcSerial));
}

core::Result<void> ZoneSession::SendUnitTune(std::uint8_t frameCode, std::uint32_t npcSerial,
                                             std::span<const UnitPartChoice> parts)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitTune requires FieldReady state");
    }
    const auto payload = EncodeUnitTuneRequest(frameCode, npcSerial, parts);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitTuneReq, payload.Value());
}

core::Result<void> ZoneSession::SendUnitSell(std::uint8_t slot, std::uint32_t npcSerial, std::uint32_t keySerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitSell requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitSellReq, EncodeUnitSellRequest(slot, npcSerial, keySerial));
}

core::Result<void> ZoneSession::SendUnitBulletFill(std::uint8_t frameCode, std::uint32_t npcSerial,
                                                   std::span<const UnitPartChoice> bullets)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitBulletFill requires FieldReady state");
    }
    const auto payload = EncodeUnitBulletFillRequest(frameCode, npcSerial, bullets);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitBulletFillReq, payload.Value());
}

core::Result<void> ZoneSession::SendUnitDelivery(std::uint8_t slot, std::uint32_t npcSerial, std::int16_t x,
                                                 std::int16_t y, std::int16_t z, std::uint32_t unitKeySerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitDelivery requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitDeliveryReq,
                         EncodeUnitDeliveryRequest(slot, npcSerial, x, y, z, unitKeySerial));
}

core::Result<void> ZoneSession::SendUnitReturn()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitReturn requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitReturnReq, {});
}

core::Result<void> ZoneSession::SendUnitBoardLeave()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitBoardLeave requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitBoardLeaveReq, {});
}

core::Result<void> ZoneSession::SendUnitBooster(std::int16_t x, std::int16_t y, std::int16_t z)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitBooster requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitBoosterReq, EncodeUnitBoosterRequest(x, y, z));
}

core::Result<void> ZoneSession::SendUnitWeaponUpgrade(std::uint8_t slot, std::uint8_t param, std::uint8_t partType)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitWeaponUpgrade requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitWeaponUpgradeReq,
                         EncodeUnitWeaponUpgradeRequest(slot, param, partType));
}

core::Result<void> ZoneSession::SendBossSms(std::string_view message)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendBossSms requires FieldReady state");
    }
    const auto payload = EncodeBossSmsRequest(message);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeBossSms, wire::kSubBossSmsReq, payload.Value());
}

core::Result<void> ZoneSession::SendEventClassRefine(std::int16_t classIdx, std::uint8_t selectIdx)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendEventClassRefine requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeEffect, wire::kSubEventClassRefineReq,
                         EncodeEventClassRefineRequest(classIdx, selectIdx));
}

core::Result<void> ZoneSession::SendEventSelectReward(std::uint32_t itemIdx, const std::array<std::uint8_t, 5>& parts)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendEventSelectReward requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeEffect, wire::kSubEventSelectRewardReq,
                         EncodeEventSelectRewardRequest(itemIdx, parts));
}

core::Result<void> ZoneSession::SendUnitMount(std::uint8_t slot, std::uint32_t keySerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitMount requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitMountReq, EncodeUnitMountRequest(slot, keySerial));
}

core::Result<void> ZoneSession::SendUnitDismount(std::uint8_t slot, std::uint32_t keySerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendUnitDismount requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeUnit, wire::kSubUnitDismountReq, EncodeUnitMountRequest(slot, keySerial));
}

core::Result<void> ZoneSession::SendAnimusSummon(std::uint32_t itemSerial, std::uint16_t x, std::uint16_t z)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAnimusSummon requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAnimus, wire::kSubAnimusSummonReq, EncodeAnimusSummonRequest(itemSerial, x, z));
}

core::Result<void> ZoneSession::SendAnimusRecall()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAnimusRecall requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAnimus, wire::kSubAnimusRecallReq, {});
}

core::Result<void> ZoneSession::SendMineStart(std::uint8_t mineArea, std::uint8_t oreType, std::int16_t posCode)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMineStart requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubMineStartReq,
                         EncodeMineStartRequest(mineArea, oreType, posCode));
}

core::Result<void> ZoneSession::SendMovePortalRequest(std::uint8_t portalIndex)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendMovePortalRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload = EncodeMovePortalRequest(portalIndex);
    return SendEncrypted(wire::kTypeMap, wire::kSubMovePortalReq, payload);
}

core::Result<void> ZoneSession::SendGotoBasePortalRequest(std::uint16_t itemSerial)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGotoBasePortalRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload = EncodeGotoBasePortalRequest(itemSerial);
    return SendEncrypted(wire::kTypeMove, wire::kSubGotoBasePortalReq, payload);
}

core::Result<void> ZoneSession::SendGotoAvatorRequest(std::string_view avatorName)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendGotoAvatorRequest requires FieldReady state");
    }
    const core::Result<std::vector<std::uint8_t>> payload = EncodeGotoAvatorRequest(avatorName);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeMove, wire::kSubGotoAvatorReq, payload.Value());
}

core::Result<void> ZoneSession::SendOtherShapeRequest(std::uint16_t index, std::uint8_t reqType,
                                                      std::uint8_t cashChangeStateFlag)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendOtherShapeRequest requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload = EncodeOtherShapeRequest(index, reqType, cashChangeStateFlag);
    return SendEncrypted(wire::kTypeInit, wire::kSubOtherShapeReq, payload);
}

core::Result<void> ZoneSession::SendAttackGenRequest(const AttackGenRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackGenRequest requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAttack, wire::kSubAttackGenReq, EncodeAttackGenRequest(req));
}

core::Result<void> ZoneSession::SendAttackSkillRequest(const AttackSkillRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackSkillRequest requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAttack, wire::kSubAttackSkillReq, EncodeAttackSkillRequest(req));
}

core::Result<void> ZoneSession::SendAttackForceRequest(const AttackForceRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackForceRequest requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAttack, wire::kSubAttackForceReq, EncodeAttackForceRequest(req));
}

core::Result<void> ZoneSession::SendAttackUnitRequest(const AttackUnitRequest& req)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendAttackUnitRequest requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAttack, wire::kSubAttackUnitReq, EncodeAttackUnitRequest(req));
}

core::Result<void> ZoneSession::SendItemLockAction(const ItemLockActionCmd& cmd)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemLockAction requires FieldReady state");
    }
    const std::vector<std::uint8_t> payload = EncodeItemLockAction(cmd);
    return SendEncrypted(wire::kTypeItemLock, 17, payload);
}

core::Result<void> ZoneSession::SendItemLockQuery()
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendItemLockQuery requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeItemLock, 17, EncodeItemLockQueryRequest());
}

core::Result<void> ZoneSession::SendCancelContinuousEffect(std::uint8_t contType, std::uint16_t effectCode,
                                                           std::uint32_t rawCode)
{
    if (state_ != ZoneState::FieldReady)
    {
        return core::MakeError("ZoneSession::SendCancelContinuousEffect requires FieldReady state");
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistCancelReq,
                         EncodeEffectCancelRequest(contType, effectCode, rawCode));
}
} // namespace synaptix::net
