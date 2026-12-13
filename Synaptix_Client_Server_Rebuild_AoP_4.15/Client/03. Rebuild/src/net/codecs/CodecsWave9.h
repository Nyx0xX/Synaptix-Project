#pragma once

#include "core/Result.h"
#include "net/wire/WireWave9.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::net
{

// [7, 23] sub_5665C0 (RF_Online_415.bin.c:331541) — item use/equip state removal notice
struct ItemDeleteUseEvent
{
    std::uint8_t storageCode = 0;
    std::uint16_t itemSerial = 0;
};

enum class ItemActorNoticeKind : std::uint8_t
{
    None = 0,
    CountNotice = 1,      // NDLanguage 0xAF3 (combinedMode == 0 || 0x100)
    SkillGradeNotice = 2, // NDLanguage 0xC52 (combinedMode == 0x340, channel 33)
    GeneralNotice = 3,    // NDLanguage 0xAF4 (0x140/0x240/0x440/0x540/0x640, channel 33)
};

// [7, 58] sub_568700 (RF_Online_415.bin.c:332936) — actor-targeted world effect spawn + optional notice
struct ItemActorEffectSpawnEvent
{
    std::uint16_t combinedMode = 0;   // ((modeAndCount & 3) << 6) | (modeHigh << 8)
    std::uint8_t countOrLevel = 0;    // (modeAndCount >> 2) & 0x3F
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t extraItemIndex = 0;
    std::uint16_t skillOrForceIdx = 0;
    std::uint32_t actorSerial = 0;
    std::string actorName;
    bool announce = false;
    std::uint32_t effectType = wire::kItemActorSpawnEffectType;
    std::uint32_t effectId = wire::kItemActorSpawnEffectId;
    ItemActorNoticeKind noticeKind = ItemActorNoticeKind::None;
    std::uint32_t noticeStringId = 0;
    std::uint8_t noticeChannel = 0;
};

// [7, 23] sub_5665C0 (.c:331541)
[[nodiscard]] std::vector<std::uint8_t> EncodeItemDeleteUse(const ItemDeleteUseEvent& ev);
[[nodiscard]] core::Result<ItemDeleteUseEvent> DecodeItemDeleteUse(std::span<const std::uint8_t> payload);

// [7, 58] sub_568700 (.c:332936)
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeItemActorEffectSpawn(
    const ItemActorEffectSpawnEvent& ev);
[[nodiscard]] core::Result<ItemActorEffectSpawnEvent> DecodeItemActorEffectSpawn(
    std::span<const std::uint8_t> payload);

} // namespace synaptix::net
