#pragma once

#include <cstdint>

namespace synaptix::net::wire
{

// Wave 9 IDA large-sweep S2C opcodes under kTypeItem (7) — CNetworkMgr::sub_5648F0 (.c:330435)
inline constexpr std::uint8_t kSubItemDeleteUseZocl = 23;         // 0x17: sub_5665C0 (.c:331541)
inline constexpr std::uint8_t kSubItemActorEffectSpawnZocl = 58;  // 0x3A: sub_568700 (.c:332936)

// Fixed CAniEffect spawn constants emitted in sub_568700 (.c:332982-332983)
inline constexpr std::uint32_t kItemActorSpawnEffectType = 8u;
inline constexpr std::uint32_t kItemActorSpawnEffectId = 0x50F20F30u; // decimal 1358040880

// KeepAlive [101, x] and SpeedHack Security Check [102, x] — sub_896FE0 (.c:710815-710947)
inline constexpr std::uint8_t kSubKeepAliveReq = 1;
inline constexpr std::uint8_t kSubKeepAliveAck2 = 2;
inline constexpr std::uint8_t kSubKeepAliveAck3 = 3;
inline constexpr std::uint32_t kSpeedHackMaxIntervalMs = 5000u; // 0x1388
inline constexpr std::uint32_t kSpeedHackWarnMinMs = 4700u;     // 0x125C
inline constexpr std::uint32_t kSpeedHackHardRejectMs = 4500u;  // 0x1194
inline constexpr std::uint8_t kSpeedHackMaxStrikes = 5u;

#pragma pack(push, 1)

// [7, 23] CNetMsgProcessor_Item::sub_5665C0 (RF_Online_415.bin.c:331541)
struct ItemDeleteUseZocl
{
    std::uint8_t storageCode{}; // +0: source inventory/equip/board container code
    std::uint16_t itemSerial{}; // +1: serial of item used/consumed/deleted
};
static_assert(sizeof(ItemDeleteUseZocl) == 3);

// [7, 58] CNetMsgProcessor_Item::sub_568700 (RF_Online_415.bin.c:332936)
struct ItemActorEffectSpawnZocl
{
    std::uint8_t modeHigh{};        // +0: ((modeAndCount & 3) << 6) | (modeHigh << 8)
    std::uint8_t modeAndCount{};    // +1: bits[1:0] subMode, bits[7:2] count/level (0..63)
    std::uint8_t tableCode{};       // +2: raw table code (mapped via byte_AA4F64)
    std::uint16_t itemIndex{};      // +3: primary item table index
    std::uint16_t extraItemIndex{}; // +5: extra item/gem index (used when combinedMode == 0x340)
    std::uint16_t skillOrForceIdx{}; // +7: skill/force index (used when combinedMode == 0x340)
    std::uint32_t actorSerial{};    // +9: target actor serial in dword_27BB998
    char actorName[17]{};           // +13: NUL-terminated actor name
    std::uint8_t announceFlag{};    // +30: non-zero emits NDLanguage 0xAF3 / 0xC52 / 0xAF4
};
static_assert(sizeof(ItemActorEffectSpawnZocl) == 31);

#pragma pack(pop)

} // namespace synaptix::net::wire
