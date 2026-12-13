#pragma once

#include "net/wire/WireCore.h"

#include <cstdint>

namespace synaptix::net::wire
{
// ===========================================================================
// Wave-7 Remaining Legacy System [1], Init [3], Move [4] Wire Definitions
// Verified directly against RF_Online_415.bin.c (.c lines noted per struct).
// ===========================================================================

// System [1, x]
inline constexpr std::uint8_t kSubServerNotify = 16;   // sub_55E910 (.c:326881)
inline constexpr std::uint8_t kSubAliveCharRes = 23;   // sub_55BBD0 (.c:325496)

// Init [3, x]
inline constexpr std::uint8_t kSubForceDownloadRes = 10;  // sub_55D700 (.c:326284)
inline constexpr std::uint8_t kSubUnitDownloadRes = 14;   // sub_55DC10 (.c:326450)
inline constexpr std::uint8_t kSubAnimusDownloadRes = 15; // sub_55E010 (.c:326568)
inline constexpr std::uint8_t kSubAnimusDestroy = 26;     // sub_557330 (.c:323109)
inline constexpr std::uint8_t kSubTowerDestroy = 27;      // sub_5574B0 (.c:323178)
inline constexpr std::uint8_t kSubLinkerDownloadRes = 45; // sub_55E270 (.c:326643)
inline constexpr std::uint8_t kSubMacroDownloadRes = 50;  // sub_5579B0 (.c:323386)
inline constexpr std::uint8_t kSubAmpDownloadRes = 55;    // sub_559AA0 (.c:324465)

// Move [4, x]
inline constexpr std::uint8_t kSubAnimusMove = 7; // sub_59FA50 (.c:365339)

#pragma pack(push, 1)

// [1,7] sub_55AB50 (.c:324983)
struct MoveoutUserResultZone
{
    std::uint8_t retCode{};
    std::uint32_t zoneIp{};
    std::uint16_t zonePort{};
    std::uint32_t zoneKey{};
};
static_assert(sizeof(MoveoutUserResultZone) == 11);

// [1,16] sub_55E910 (.c:326881) & ZoneProtocol.gen.h
struct ServerNotifyZone
{
    std::uint16_t notifyCode{};
    std::uint32_t pushIp{};
};
static_assert(sizeof(ServerNotifyZone) == 6);

// [1,21] sub_55BA70 / sub_534C00 (.c:325440, .c:305039)
struct NotArrangedCharEntryWire
{
    std::uint32_t recordNum{};
    std::uint8_t slotIndex{};
    std::uint8_t raceSexCode{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
    char avatorName[17]{};
    char worldName[33]{};
    char classCode[5]{};
};
static_assert(sizeof(NotArrangedCharEntryWire) == 69);

// [1,22] sub_55BAD0 (.c:325461)
struct AliveCharRequestClzo
{
    std::uint8_t slotIndex{};
    std::uint32_t recordNum{};
    char avatorName[17]{};
    std::uint8_t checkFlag{};
};
static_assert(sizeof(AliveCharRequestClzo) == 23);

// [1,23] sub_55BBD0 / sub_5353E0 (.c:325496, .c:305305) — _REGED_AVATOR_DB (74 B)
struct AliveCharResultZone
{
    std::uint8_t retCode{};
    std::uint32_t serial{};
    char avatorName[17]{};
    std::uint32_t recordNum{};
    std::uint8_t raceSexCode{};
    std::uint8_t slotIndex{};
    char classCode[5]{};
    std::uint8_t level{};
    std::uint32_t dalant{};
    std::uint32_t gold{};
    std::uint32_t baseShape{};
    std::int16_t equipPart[8]{};
    std::uint8_t equipUpgrade[8]{};
    std::uint32_t lastConnTime{};
};
static_assert(sizeof(AliveCharResultZone) == 74);

// [3,10] sub_55D700 (.c:326284)
struct ForceDownloadHeaderZone
{
    std::uint8_t retCode{};
    std::uint8_t count{};
};
static_assert(sizeof(ForceDownloadHeaderZone) == 2);

struct ForceDownloadEntryWire
{
    std::uint16_t itemIndex{};
    std::uint32_t masteryCumul{};
    std::uint8_t tail[5]{};
};
static_assert(sizeof(ForceDownloadEntryWire) == 11);

// [3,14] sub_55DC10 (.c:326450)
struct UnitDownloadPartPairWire
{
    std::uint16_t index{0xFFFFu};
    std::uint16_t amount{};
};
static_assert(sizeof(UnitDownloadPartPairWire) == 4);

struct UnitDownloadEntryWire
{
    std::uint8_t keySlot{};
    std::uint8_t listSlotIndex{};
    std::uint8_t frameCode{255u};
    std::uint32_t hp{};
    std::uint8_t partCodes[6]{};
    UnitDownloadPartPairWire bullets[2]{};
    UnitDownloadPartPairWire spares[8]{};
    std::int32_t pullingFee{};
    std::uint32_t cutTime{};
    std::uint16_t booster{};
};
static_assert(sizeof(UnitDownloadEntryWire) == 63);

// [3,15] sub_55E010 (.c:326568)
struct AnimusDownloadEntryWire
{
    std::int8_t animusType{};
    std::uint32_t expLo{};
    std::uint32_t expHi{};
    std::uint16_t hp{};
    std::uint16_t fp{};
    std::uint8_t tail[5]{};
};
static_assert(sizeof(AnimusDownloadEntryWire) == 18);

// [3,26] sub_557330 (.c:323109)
struct ObjectDestroyByIndexWire
{
    std::uint16_t objIndex{};
    std::uint32_t objSerial{};
    std::uint8_t destroyCode{};
};
static_assert(sizeof(ObjectDestroyByIndexWire) == 7);

// [3,27] sub_5574B0 (.c:323178) & ZoneProtocol.gen.h
struct TowerDestroyZocl
{
    std::uint16_t objIndex{};
    std::uint32_t objSerial{};
    std::uint8_t destroyCode{};
    std::uint32_t masterSerial{};
};
static_assert(sizeof(TowerDestroyZocl) == 11);

// [3,39] sub_558B10 (.c:323985)
struct PlayerMapOutWire
{
    std::uint8_t reason{};
    std::uint32_t objSerial{};
    std::uint8_t mapCode{};
};
static_assert(sizeof(PlayerMapOutWire) == 6);

// [3,45] sub_55E270 (.c:326643)
struct LinkerDownloadWire
{
    std::uint16_t linkCodes[50]{};
    std::uint8_t linkLock{};
    std::uint32_t skillWin[2]{};
    std::uint32_t forceWin[2]{};
    std::uint32_t charWin[2]{};
    std::uint32_t animusWin[2]{};
    std::uint32_t invenFlag{};
    std::uint32_t invenWindow[5]{};
};
static_assert(sizeof(LinkerDownloadWire) == 157);

// [3,50] sub_5579B0 (.c:323386)
struct MacroDownloadWire
{
    std::uint32_t potionItems[3]{};
    std::uint32_t potionThresholds[3]{};
    std::uint32_t skillMacros[30]{};
    char chatMacros[2][5][81]{};
};
static_assert(sizeof(MacroDownloadWire) == 954);

// [3,55] sub_559AA0 (.c:324465)
struct AmpDownloadHeaderWire
{
    std::uint8_t ampFlags{};
    std::uint8_t count{};
};
static_assert(sizeof(AmpDownloadHeaderWire) == 2);

struct AmpDownloadEntryWire
{
    std::uint8_t bagSlot{};
    std::uint8_t tableCode{};
    std::uint16_t itemIndex{};
    std::uint8_t flagOrQty{};
};
static_assert(sizeof(AmpDownloadEntryWire) == 5);

// [4,7] sub_59FA50 -> sub_59DD70 (.c:365339, .c:364485)
struct AnimusMoveZocl
{
    std::uint32_t serial{};
    std::int16_t curPos[3]{};
    std::int16_t tarPos[2]{};
    float speed{};
};
static_assert(sizeof(AnimusMoveZocl) == 18);

#pragma pack(pop)
} // namespace synaptix::net::wire
