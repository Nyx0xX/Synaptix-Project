#include "net/codecs/CodecsWave11.h"

#include "net/codecs/CodecHelpers.h"

#include <cstring>
#include <format>

namespace synaptix::net
{
using namespace detail;

// [27, 19] Guild manage command — sub_58F5A0 (RF_Online_415.bin.c:356003) / sub_58F780 (.c:356071)
core::Result<std::vector<std::uint8_t>> EncodeGuildLegacyManageRequest(const GuildLegacyManageCommand& cmd)
{
    if (cmd.text.size() > wire::kMaxGuildLegacyManageTextLen)
    {
        return core::MakeError(
            std::format("GuildLegacyManage[27,19]: text length {} exceeds max {}", cmd.text.size(),
                        wire::kMaxGuildLegacyManageTextLen));
    }

    wire::GuildLegacyManageHeaderClzo hdr{};
    hdr.opCode = cmd.opCode;
    for (std::size_t i = 0; i < 4u; ++i)
    {
        hdr.params[i] = cmd.params[i];
    }
    hdr.textLen = static_cast<std::uint8_t>(cmd.text.size());

    // sub_58F780 returns 83 - (64 - textLen) = 19 + textLen (18B header + textLen + 1B NUL).
    std::vector<std::uint8_t> out(sizeof(hdr) + cmd.text.size() + 1u, 0u);
    std::memcpy(out.data(), &hdr, sizeof(hdr));
    if (!cmd.text.empty())
    {
        std::memcpy(out.data() + sizeof(hdr), cmd.text.data(), cmd.text.size());
    }
    return out;
}

// [27, 13] Guild applier batch accept/reject — sub_58EA50 (RF_Online_415.bin.c:355663)
std::vector<std::uint8_t> EncodeGuildApplierDecisionRequest(std::uint8_t decision, std::uint32_t applierSerial)
{
    return SerializeStruct(wire::GuildApplierDecisionClzo{decision, applierSerial});
}

// [2, 17/18/19] Chat extended channels w/ optional Purifier — sub_5A7180 / sub_5A7360 / sub_5A7540 (.c:369332..369498)
core::Result<std::vector<std::uint8_t>> EncodeChatChannelExtendedRequest(std::string_view text,
                                                                         const core::Purifier* purifier)
{
    std::string filtered;
    std::string_view finalView = text;
    if (purifier != nullptr)
    {
        filtered = purifier->PurifyText(text, true).purifiedText;
        finalView = filtered;
    }

    if (finalView.size() > wire::kMaxChatExtendedLen)
    {
        return core::MakeError(
            std::format("ChatChannelExtended[2,17..19]: text length {} exceeds max {}", finalView.size(),
                        wire::kMaxChatExtendedLen));
    }

    // sub_5A7320 / sub_5A7500 / sub_5A76E0: return 257 - (255 - len) = 2 + len (1B len + body + 1B NUL).
    std::vector<std::uint8_t> out(2u + finalView.size(), 0u);
    out[0] = static_cast<std::uint8_t>(finalView.size());
    if (!finalView.empty())
    {
        std::memcpy(out.data() + 1u, finalView.data(), finalView.size());
    }
    return out;
}

// [7, 11] Equip embellish request — sub_565020 (.c:330700) / sub_565090 (.c:330719)
std::vector<std::uint8_t> EncodeEquipEmbellishRequest(std::uint8_t storageCode, std::uint16_t slotIndexA,
                                                      std::uint16_t slotIndexB)
{
    return SerializeStruct(wire::EquipEmbellishRequestClzo{storageCode, slotIndexA, 0u, slotIndexB});
}

// [17, 99] Assist bullet skill request — sub_57F260 (RF_Online_415.bin.c:346191)
std::vector<std::uint8_t> EncodeAssistBulletSkillRequest(std::uint16_t bulletItemSerial, std::uint8_t dstId,
                                                         std::uint16_t dstIndex, std::uint32_t dstSerial,
                                                         const std::array<std::uint16_t, 3>& domainCrc)
{
    wire::AssistBulletSkillReqClzo w{};
    w.bulletItemSerial = bulletItemSerial;
    w.dstId = dstId;
    w.dstIndex = dstIndex;
    w.dstSerial = dstSerial;
    for (std::size_t i = 0; i < 3u; ++i)
    {
        w.domainCrc[i] = domainCrc[i];
    }
    return SerializeStruct(w);
}

// [17, 102] Assist rune skill request — sub_57F4C0 (RF_Online_415.bin.c:346285)
std::vector<std::uint8_t> EncodeAssistRuneSkillRequest(std::uint8_t dstId, std::uint16_t dstIndex,
                                                       std::uint32_t dstSerial,
                                                       const std::array<std::uint16_t, 3>& domainCrc)
{
    wire::AssistRuneSkillReqClzo w{};
    w.dstId = dstId;
    w.dstIndex = dstIndex;
    w.dstSerial = dstSerial;
    for (std::size_t i = 0; i < 3u; ++i)
    {
        w.domainCrc[i] = domainCrc[i];
    }
    return SerializeStruct(w);
}

// [14, 21] Auto-mine take ore request — sub_58A8B0 (RF_Online_415.bin.c:353188)
std::vector<std::uint8_t> EncodeAutoMineTakeOreRequest(const AutoMineTakeOreCommand& cmd)
{
    return SerializeStruct(wire::AutoMineTakeOreReqClzo{
        cmd.srcStorage,
        cmd.srcSlotIndex,
        cmd.srcTableCode,
        cmd.srcItemIndex,
        cmd.amount,
        cmd.dstStorage,
        static_cast<std::int8_t>(-1),
        static_cast<std::int16_t>(-1),
        cmd.oreSerialOrFlag,
    });
}

// [7, 28] Item combine/mix request (fixed 0x195 = 405 bytes) — sub_567600 (RF_Online_415.bin.c:332272)
core::Result<std::vector<std::uint8_t>> EncodeItemCombineMixRequest(
    std::uint16_t toolItemSerial, std::uint16_t recipeOrMixIdx,
    std::span<const ItemCombineMaterialEntry> materials)
{
    if (materials.size() > wire::kMaxItemCombineMaterials)
    {
        return core::MakeError(
            std::format("ItemCombineMix[7,28]: material count {} exceeds max {}", materials.size(),
                        wire::kMaxItemCombineMaterials));
    }

    wire::ItemCombineMixReqClzo w{};
    w.toolItemSerial = toolItemSerial;
    w.recipeOrMixIdx = recipeOrMixIdx;
    w.materialCount = static_cast<std::uint8_t>(materials.size());
    for (std::size_t i = 0; i < materials.size(); ++i)
    {
        w.materials[i].storageCode = materials[i].storageCode;
        w.materials[i].itemSerial = materials[i].itemSerial;
        w.materials[i].quantity = materials[i].quantity;
    }
    return SerializeStruct(w);
}

} // namespace synaptix::net
