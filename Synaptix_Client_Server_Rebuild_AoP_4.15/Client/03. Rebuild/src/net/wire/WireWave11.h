#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace synaptix::net::wire
{

// Wave 11 IDA final-sweep C2S sub-message IDs.
// Note: kSubEquipEmbellishReq = 11 (WireEconomy.h), kSubAssistBulletSkillReq = 99 &
// kSubAssistRuneSkillReq = 102 (WireWave3PartA.h), kSubAutoMineTakeOreReq = 21 (WireWave3Economy.h),
// and kSubEventSelectRewardReq = 33 (WireCombat.h) are already defined in existing wire headers.
inline constexpr std::uint8_t kSubChatExtended17Req = 17;        // [2,17] sub_5A7180 (.c:369332)
inline constexpr std::uint8_t kSubChatExtended18Req = 18;        // [2,18] sub_5A7360 (.c:369388)
inline constexpr std::uint8_t kSubChatExtended19Req = 19;        // [2,19] sub_5A7540 (.c:369444)
inline constexpr std::uint8_t kSubGuildApplierDecisionReq = 13;  // [27,13] sub_58EA50 (.c:355663)
inline constexpr std::uint8_t kSubGuildLegacyManageReq = 19;     // [27,19] sub_58F5A0 (.c:356003)
inline constexpr std::uint8_t kSubItemCombineMixReq = 28;        // [7,28] sub_567600 (.c:332272)

inline constexpr std::size_t kMaxGuildLegacyManageTextLen = 64; // sub_58F780 (.c:356071)
inline constexpr std::size_t kMaxItemCombineMaterials = 100;    // sub_567600 (.c:332272)
inline constexpr std::size_t kMaxChatExtendedLen = 254;         // sub_5A7320 (.c:369383: 2 + len, NUL-terminated)

#pragma pack(push, 1)

// [27, 19] Guild manage command header — sub_58F5A0 (.c:356003) / sub_58F760 (.c:356064) / sub_58F780 (.c:356071)
// Total wire frame size = 19 + textLen (includes 1 trailing NUL byte when textLen == 0).
struct GuildLegacyManageHeaderClzo
{
    std::uint8_t opCode{};
    std::uint32_t params[4]{};
    std::uint8_t textLen{};
};
static_assert(sizeof(GuildLegacyManageHeaderClzo) == 18);

// [27, 13] Guild applier batch accept/reject entry — sub_58EA50 (.c:355663)
struct GuildApplierDecisionClzo
{
    std::uint8_t decision{};
    std::uint32_t applierSerial{};
};
static_assert(sizeof(GuildApplierDecisionClzo) == 5);

// [7, 11] Equip embellish (ring/amulet) request — sub_565020 (.c:330700) / sub_565090 (.c:330719)
struct EquipEmbellishRequestClzo
{
    std::uint8_t storageCode{};
    std::uint16_t slotIndexA{};
    std::uint8_t pad{};
    std::uint16_t slotIndexB{};
};
static_assert(sizeof(EquipEmbellishRequestClzo) == 6);

// [17, 99] Assist bullet skill cast request — sub_57F260 (.c:346191)
struct AssistBulletSkillReqClzo
{
    std::uint16_t bulletItemSerial{};
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint8_t pad{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistBulletSkillReqClzo) == 16);

// [17, 102] Assist rune skill cast request — sub_57F4C0 (.c:346285)
struct AssistRuneSkillReqClzo
{
    std::uint8_t dstId{};
    std::uint16_t dstIndex{};
    std::uint32_t dstSerial{};
    std::uint8_t pad{};
    std::uint16_t domainCrc[3]{};
};
static_assert(sizeof(AssistRuneSkillReqClzo) == 14);

// [14, 21] Auto-mine take ore request — sub_58A8B0 (.c:353188)
struct AutoMineTakeOreReqClzo
{
    std::uint8_t srcStorage{};
    std::uint8_t srcSlotIndex{};
    std::uint8_t srcTableCode{};
    std::uint16_t srcItemIndex{};
    std::uint8_t amount{};
    std::uint8_t dstStorage{};
    std::int8_t dstPad0{-1};
    std::int16_t dstPad1{-1};
    std::uint8_t oreSerialOrFlag{};
};
static_assert(sizeof(AutoMineTakeOreReqClzo) == 11);

// [7, 28] Item combine/mix slot entry & fixed 405-byte request — sub_567600 (.c:332272)
struct ItemCombineSlotEntryClzo
{
    std::uint8_t storageCode{};
    std::uint16_t itemSerial{};
    std::uint8_t quantity{};
};
static_assert(sizeof(ItemCombineSlotEntryClzo) == 4);

struct ItemCombineMixReqClzo
{
    std::uint16_t toolItemSerial{};
    std::uint16_t recipeOrMixIdx{};
    std::uint8_t materialCount{};
    ItemCombineSlotEntryClzo materials[kMaxItemCombineMaterials]{};
};
static_assert(sizeof(ItemCombineMixReqClzo) == 0x195u);

#pragma pack(pop)

// sub_567BA0 (.c:332493) — 25-byte combine UI slot state initializer (-1 sentinel per slot)
struct ItemCombineSlotInitState
{
    std::uint8_t active = 0;
    std::array<std::int8_t, 24> slots{};
};

} // namespace synaptix::net::wire
