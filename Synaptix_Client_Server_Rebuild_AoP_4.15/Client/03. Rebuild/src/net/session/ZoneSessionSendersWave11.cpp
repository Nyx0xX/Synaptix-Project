#include "net/ZoneSession.h"

#include "net/WirePackets.h"

#include <format>

namespace synaptix::net
{
namespace
{
core::Result<void> CheckFieldReadyWave11(ZoneState state, std::string_view method)
{
    if (state != ZoneState::FieldReady)
    {
        return core::MakeError(std::format("ZoneSession::{} requires FieldReady state", method));
    }
    return {};
}
} // namespace

// [27, 19] sub_58F5A0 (RF_Online_415.bin.c:356003)
core::Result<void> ZoneSession::SendGuildLegacyManage(const GuildLegacyManageCommand& cmd)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendGuildLegacyManage"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodeGuildLegacyManageRequest(cmd);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeGuild, wire::kSubGuildLegacyManageReq, payload.Value());
}

// [27, 13] sub_58EA50 (RF_Online_415.bin.c:355663)
core::Result<std::size_t> ZoneSession::SendGuildApplierDecisions(std::uint8_t decision,
                                                                   std::span<const std::uint32_t> applierSerials)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendGuildApplierDecisions"); !ok)
    {
        return ok.GetError();
    }
    for (std::uint32_t serial : applierSerials)
    {
        if (auto rc = SendEncrypted(wire::kTypeGuild, wire::kSubGuildApplierDecisionReq,
                                    EncodeGuildApplierDecisionRequest(decision, serial));
            !rc)
        {
            return rc.GetError();
        }
    }
    return applierSerials.size();
}

// [2, 17/18/19] sub_5A7180 / sub_5A7360 / sub_5A7540 (RF_Online_415.bin.c:369332..369498)
core::Result<void> ZoneSession::SendChatChannelExtended(std::uint8_t subType, std::string_view text,
                                                        const core::Purifier* purifier)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendChatChannelExtended"); !ok)
    {
        return ok.GetError();
    }
    if (subType != wire::kSubChatExtended17Req && subType != wire::kSubChatExtended18Req &&
        subType != wire::kSubChatExtended19Req)
    {
        return core::MakeError(
            std::format("ZoneSession::SendChatChannelExtended: invalid subtype {} (expected 17..19)", subType));
    }
    const auto payload = EncodeChatChannelExtendedRequest(text, purifier);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeChat, subType, payload.Value());
}

// [7, 11] sub_565020 / sub_565090 (RF_Online_415.bin.c:330700..330758)
core::Result<void> ZoneSession::SendEquipEmbellish(std::uint8_t storageCode, std::uint16_t slotIndexA,
                                                   std::uint16_t slotIndexB)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendEquipEmbellish"); !ok)
    {
        return ok.GetError();
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubEquipEmbellishReq,
                         EncodeEquipEmbellishRequest(storageCode, slotIndexA, slotIndexB));
}

// [17, 99] sub_57F260 (RF_Online_415.bin.c:346191)
core::Result<void> ZoneSession::SendAssistBulletSkill(std::uint16_t bulletItemSerial, std::uint8_t dstId,
                                                      std::uint16_t dstIndex, std::uint32_t dstSerial,
                                                      const std::array<std::uint16_t, 3>& domainCrc)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendAssistBulletSkill"); !ok)
    {
        return ok.GetError();
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistBulletSkillReq,
                         EncodeAssistBulletSkillRequest(bulletItemSerial, dstId, dstIndex, dstSerial, domainCrc));
}

// [17, 102] sub_57F4C0 (RF_Online_415.bin.c:346285)
core::Result<void> ZoneSession::SendAssistRuneSkill(std::uint8_t dstId, std::uint16_t dstIndex,
                                                    std::uint32_t dstSerial,
                                                    const std::array<std::uint16_t, 3>& domainCrc)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendAssistRuneSkill"); !ok)
    {
        return ok.GetError();
    }
    return SendEncrypted(wire::kTypeAssist, wire::kSubAssistRuneSkillReq,
                         EncodeAssistRuneSkillRequest(dstId, dstIndex, dstSerial, domainCrc));
}

// [14, 21] sub_58A8B0 (RF_Online_415.bin.c:353188)
core::Result<void> ZoneSession::SendAutoMineTakeOre(const AutoMineTakeOreCommand& cmd)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendAutoMineTakeOre"); !ok)
    {
        return ok.GetError();
    }
    return SendEncrypted(wire::kTypeResource, wire::kSubAutoMineTakeOreReq, EncodeAutoMineTakeOreRequest(cmd));
}

// [7, 28] sub_567600 (RF_Online_415.bin.c:332272)
core::Result<void> ZoneSession::SendItemCombineMix(std::uint16_t toolItemSerial, std::uint16_t recipeOrMixIdx,
                                                   std::span<const ItemCombineMaterialEntry> materials)
{
    if (auto ok = CheckFieldReadyWave11(state_, "SendItemCombineMix"); !ok)
    {
        return ok.GetError();
    }
    const auto payload = EncodeItemCombineMixRequest(toolItemSerial, recipeOrMixIdx, materials);
    if (!payload)
    {
        return payload.GetError();
    }
    return SendEncrypted(wire::kTypeItem, wire::kSubItemCombineMixReq, payload.Value());
}

} // namespace synaptix::net
