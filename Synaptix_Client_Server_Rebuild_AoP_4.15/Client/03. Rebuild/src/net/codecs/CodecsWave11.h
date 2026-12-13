#pragma once

#include "core/Purifier.h"
#include "core/Result.h"
#include "net/wire/WireCombat.h"
#include "net/wire/WireWave11.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::net
{

struct GuildLegacyManageCommand
{
    std::uint8_t opCode = 0; // Native wire op: 4 (case 0), 0 (case 2), 2 (case 5), 1 (case 6), 6 (case 7)
    std::array<std::uint32_t, 4> params{};
    std::string text; // Optional trailing text <= 64 bytes
};

struct AutoMineTakeOreCommand
{
    std::uint8_t srcStorage = 0;
    std::uint8_t srcSlotIndex = 0;
    std::uint8_t srcTableCode = 0;
    std::uint16_t srcItemIndex = 0;
    std::uint8_t amount = 0;
    std::uint8_t dstStorage = 0;
    std::uint8_t oreSerialOrFlag = 0;
};

struct ItemCombineMaterialEntry
{
    std::uint8_t storageCode = 0;
    std::uint16_t itemSerial = 0;
    std::uint8_t quantity = 0;
};

// sub_567BA0 (.c:332493) — initializes 24-slot combine selector array to -1
[[nodiscard]] constexpr wire::ItemCombineSlotInitState MakeDefaultItemCombineSlotState() noexcept
{
    wire::ItemCombineSlotInitState state{};
    state.active = 0;
    state.slots.fill(-1);
    return state;
}

// sub_585E40 (.c:350267) — initializes [11,33] EventSelectRewardReqClzo to -1 / 0xFF sentinel values
[[nodiscard]] constexpr wire::EventSelectRewardReqClzo MakeDefaultEventSelectRewardRequest() noexcept
{
    wire::EventSelectRewardReqClzo w{};
    w.itemIdx = 0xFFFFFFFFu;
    for (std::uint8_t& part : w.parts)
    {
        part = 0xFFu;
    }
    return w;
}

// [27, 19] Guild manage command — sub_58F5A0 (.c:356003) / sub_58F780 (.c:356071)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeGuildLegacyManageRequest(
    const GuildLegacyManageCommand& cmd);

// [27, 13] Guild applier batch accept/reject entry — sub_58EA50 (.c:355663)
[[nodiscard]] std::vector<std::uint8_t> EncodeGuildApplierDecisionRequest(std::uint8_t decision,
                                                                          std::uint32_t applierSerial);

// [2, 17/18/19] Chat channels 17/18/19 with optional Purifier filtering — sub_5A7180 / sub_5A7360 / sub_5A7540 (.c:369332..369498)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeChatChannelExtendedRequest(
    std::string_view text, const core::Purifier* purifier = nullptr);

// [7, 11] Equip embellish (ring/amulet) request — sub_565020 (.c:330700) / sub_565090 (.c:330719)
[[nodiscard]] std::vector<std::uint8_t> EncodeEquipEmbellishRequest(std::uint8_t storageCode,
                                                                    std::uint16_t slotIndexA,
                                                                    std::uint16_t slotIndexB);

// [17, 99] Assist bullet skill request — sub_57F260 (.c:346191)
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistBulletSkillRequest(
    std::uint16_t bulletItemSerial, std::uint8_t dstId, std::uint16_t dstIndex, std::uint32_t dstSerial,
    const std::array<std::uint16_t, 3>& domainCrc = {});

// [17, 102] Assist rune skill request — sub_57F4C0 (.c:346285)
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistRuneSkillRequest(
    std::uint8_t dstId, std::uint16_t dstIndex, std::uint32_t dstSerial,
    const std::array<std::uint16_t, 3>& domainCrc = {});

// [14, 21] Auto-mine take ore request — sub_58A8B0 (.c:353188)
[[nodiscard]] std::vector<std::uint8_t> EncodeAutoMineTakeOreRequest(const AutoMineTakeOreCommand& cmd);

// [7, 28] Item combine/mix request (fixed 405 bytes) — sub_567600 (.c:332272)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeItemCombineMixRequest(
    std::uint16_t toolItemSerial, std::uint16_t recipeOrMixIdx,
    std::span<const ItemCombineMaterialEntry> materials);

} // namespace synaptix::net
