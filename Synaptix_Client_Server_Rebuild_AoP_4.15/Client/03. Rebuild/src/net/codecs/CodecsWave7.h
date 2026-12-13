#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/wire/WireWave7.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
// ===========================================================================
// Wave-7 Typed Domain Events (`sub_55AB50`..`sub_59FA50`)
// ===========================================================================

// [1,7] sub_55AB50
struct MoveoutUserEvent
{
    std::uint8_t retCode = 0;
    std::uint32_t zoneIp = 0;
    std::uint16_t zonePort = 0;
    std::uint32_t zoneKey = 0;
};

// [1,16] sub_55E910
struct ServerNotifyEvent
{
    std::uint16_t notifyCode = 0;
    std::uint32_t pushIp = 0;
};

// [1,21] sub_55BA70 / sub_534C00
struct NotArrangedCharEntry
{
    std::uint32_t recordNum = 0;
    std::uint8_t slotIndex = 0;
    std::uint8_t raceSexCode = 0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::string avatorName;
    std::string worldName;
    std::string classCode;
};

struct NotArrangedCharListEvent
{
    std::vector<NotArrangedCharEntry> entries;
};

// [1,23] sub_55BBD0 / sub_5353E0
struct AliveCharResultEvent
{
    std::uint8_t retCode = 0;
    std::uint32_t serial = 0;
    std::string avatorName;
    std::uint32_t recordNum = 0;
    std::uint8_t raceSexCode = 0;
    std::uint8_t slotIndex = 0;
    std::string classCode;
    std::uint8_t level = 0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::uint32_t lookBits = 0;
    std::array<std::int16_t, 8> equipPart{};
    std::array<std::uint8_t, 8> equipUpgrade{};
    std::uint32_t lastConnTime = 0;
};

// [3,10] sub_55D700
struct ForceDownloadEntry
{
    std::uint16_t itemIndex = 0;
    std::uint32_t masteryCumul = 0;
    std::array<std::uint8_t, 5> tail{};
};

struct ForceDownloadEvent
{
    std::uint8_t retCode = 0;
    std::vector<ForceDownloadEntry> forces;
};

// [3,14] sub_55DC10
struct UnitDownloadEntry
{
    std::uint8_t keySlot = 0;
    std::uint8_t listSlotIndex = 0;
    std::uint8_t frameCode = 255u;
    std::uint32_t hp = 0;
    std::array<std::uint8_t, 6> partCodes{};
    std::array<wire::UnitDownloadPartPairWire, 2> bullets{};
    std::array<wire::UnitDownloadPartPairWire, 8> spares{};
    std::int32_t pullingFee = 0;
    std::uint32_t cutTime = 0;
    std::uint16_t booster = 0;
};

struct UnitDownloadEvent
{
    std::vector<UnitDownloadEntry> units;
};

// [3,15] sub_55E010
struct AnimusDownloadEntry
{
    std::int8_t animusType = 0;
    std::uint64_t exp = 0;
    std::uint16_t hp = 0;
    std::uint16_t fp = 0;
};

struct AnimusDownloadEvent
{
    std::vector<AnimusDownloadEntry> animuses;
};

// [3,26] sub_557330, [3,27] sub_5574B0, [3,39] sub_558B10
struct ObjectDestroyWave7Event
{
    enum class Kind : std::uint8_t
    {
        AnimusDestroy = 0,
        TowerDestroy,
        PlayerMapOut,
    };

    Kind kind = Kind::AnimusDestroy;
    std::uint16_t objIndex = 0;
    std::uint32_t serial = 0;
    std::uint8_t codeOrReason = 0;
    std::uint8_t mapCode = 0;
    std::uint32_t masterSerial = 0;
};

// [3,45] sub_55E270
struct LinkerDownloadEvent
{
    std::array<std::uint16_t, 50> linkCodes{};
    std::uint8_t linkLock = 0;
    std::array<std::uint32_t, 2> skillWin{};
    std::array<std::uint32_t, 2> forceWin{};
    std::array<std::uint32_t, 2> charWin{};
    std::array<std::uint32_t, 2> animusWin{};
    std::uint32_t invenFlag = 0;
    std::array<std::uint32_t, 5> invenWindow{};
};

// [3,50] sub_5579B0
struct MacroDownloadEvent
{
    std::array<std::uint32_t, 3> potionItems{};
    std::array<std::uint32_t, 3> potionThresholds{};
    std::array<std::uint32_t, 30> skillMacros{};
    std::array<std::array<std::string, 5>, 2> chatMacros;
};

// [3,55] sub_559AA0
struct AmpDownloadEntry
{
    std::uint8_t bagSlot = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint8_t flagOrQty = 0;
};

struct AmpDownloadEvent
{
    std::uint8_t ampFlags = 0;
    std::vector<AmpDownloadEntry> entries;
};

// [4,7] sub_59FA50
struct AnimusMoveEvent
{
    std::uint32_t serial = 0;
    core::Vec3 position{};
    float targetX = 0.0f;
    float targetZ = 0.0f;
    float speed = 0.0f;
};

// ===========================================================================
// Wave-7 Packet Encoders & Decoders
// ===========================================================================
[[nodiscard]] std::vector<std::uint8_t> EncodeMoveoutUserResult(const MoveoutUserEvent& ev);
[[nodiscard]] core::Result<MoveoutUserEvent> DecodeMoveoutUserResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeServerNotify(std::uint16_t notifyCode, std::uint32_t pushIp = 0);
[[nodiscard]] core::Result<ServerNotifyEvent> DecodeServerNotify(std::span<const std::uint8_t> payload);

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeNotArrangedCharList(
    std::span<const NotArrangedCharEntry> entries);
[[nodiscard]] core::Result<NotArrangedCharListEvent> DecodeNotArrangedCharList(std::span<const std::uint8_t> payload);

[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeAliveCharRequest(std::uint8_t slotIndex,
                                                                            std::uint32_t recordNum,
                                                                            std::string_view avatorName,
                                                                            std::uint8_t checkFlag);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeAliveCharResult(const AliveCharResultEvent& ev);
[[nodiscard]] core::Result<AliveCharResultEvent> DecodeAliveCharResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeForceDownloadResult(const ForceDownloadEvent& ev);
[[nodiscard]] core::Result<ForceDownloadEvent> DecodeForceDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeUnitDownloadResult(std::span<const UnitDownloadEntry> units);
[[nodiscard]] core::Result<UnitDownloadEvent> DecodeUnitDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusDownloadResult(std::span<const AnimusDownloadEntry> animuses);
[[nodiscard]] core::Result<AnimusDownloadEvent> DecodeAnimusDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusDestroy(std::uint16_t objIndex, std::uint32_t serial,
                                                            std::uint8_t destroyCode);
[[nodiscard]] core::Result<ObjectDestroyWave7Event> DecodeAnimusDestroy(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeTowerDestroy(std::uint16_t objIndex, std::uint32_t serial,
                                                           std::uint8_t destroyCode, std::uint32_t masterSerial = 0);
[[nodiscard]] core::Result<ObjectDestroyWave7Event> DecodeTowerDestroy(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodePlayerMapOut(std::uint8_t reason, std::uint32_t serial,
                                                           std::uint8_t mapCode);
[[nodiscard]] core::Result<ObjectDestroyWave7Event> DecodePlayerMapOut(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeLinkerDownloadResult(const LinkerDownloadEvent& ev);
[[nodiscard]] core::Result<LinkerDownloadEvent> DecodeLinkerDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeMacroDownloadResult(const MacroDownloadEvent& ev);
[[nodiscard]] core::Result<MacroDownloadEvent> DecodeMacroDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeAmpDownloadResult(std::uint8_t ampFlags,
                                                                std::span<const AmpDownloadEntry> entries);
[[nodiscard]] core::Result<AmpDownloadEvent> DecodeAmpDownloadResult(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusMove(const AnimusMoveEvent& ev);
[[nodiscard]] core::Result<AnimusMoveEvent> DecodeAnimusMove(std::span<const std::uint8_t> payload);
} // namespace synaptix::net
