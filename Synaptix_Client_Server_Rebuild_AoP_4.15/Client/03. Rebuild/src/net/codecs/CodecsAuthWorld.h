#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/WirePackets.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::net
{
// Dual-mode wire schema selector: native Vanilla 4.15 vs SynaptixGuard StatUncap (32-bit HP/SP/FP/DP & damage).
enum class WireMode : std::uint8_t
{
    Vanilla415,
    StatUncap,
};

enum class ActorKind : std::uint8_t
{
    Player,
    Monster,
    Animus,
    GuardTower,
    ItemBox,
    ParkingUnit,
    Trap,
};

struct BaseDownloadState
{
    std::uint8_t retCode = 0;
    std::uint16_t zoneIndex = 0;
    std::uint32_t expRate = 0;
    std::array<std::uint16_t, 3> classHistory{};
    std::uint32_t hp = 0;
    std::uint32_t sp = 0;
    std::uint32_t fp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t maxSp = 0;
    std::uint32_t maxFp = 0;
    std::uint32_t dp = 0;
    std::uint32_t maxDp = 0;
    double pvpPoint = 0.0;
    double pvpCashBag = 0.0;
    double pvpTempCash = 0.0;
    std::uint32_t pvpRank = 0;
    std::uint8_t pvpClass = 0;
    std::uint8_t movePlusKey = 0;
    std::uint16_t moveXorKey = 0;
    std::uint16_t mapIndex = 0;
    core::Vec3 position{};
    std::uint8_t holyMasterState = 0;
    std::uint32_t guildSerial = 0;
    std::uint8_t guildGrade = 0;
    std::uint8_t honorGuildRank = 0;
    std::array<wire::BaseDownloadEquip, 8> equipList{};
    std::array<wire::BaseDownloadEmbellish, 7> embellishList{};
};

struct MoveRequest
{
    std::uint8_t moveType = 0;
    core::Vec3 cur{};
    std::uint32_t serial = 0;
    std::int16_t tarX = 0;
    std::int16_t tarZ = 0;
    std::uint8_t direct = 0;
    float addSpeed = 0.0f;
};

struct RealMoveRequest
{
    std::uint32_t serial = 0;
    core::Vec3 cur{};
};

struct MoveErrorEvent
{
    std::uint8_t errCode = 0;
    core::Vec3 cur{};
};

struct ActorMoveEvent
{
    ActorKind kind = ActorKind::Player;
    std::uint16_t netIndex = 0;
    std::uint32_t serial = 0;
    std::uint16_t recIndex = 0;
    std::uint8_t raceCode = 0;
    core::Vec3 cur{};
    float targetX = 0.0f;
    float targetZ = 0.0f;
    bool hasTarget = false;
    std::int16_t addSpeed = 0;
    std::uint8_t direct = 0;
    std::uint8_t yAngle = 0;
};

struct ActorStopEvent
{
    std::uint32_t serial = 0;
    core::Vec3 cur{};
};

struct ActorDespawnEvent
{
    ActorKind kind = ActorKind::Player;
    std::uint16_t netIndex = 0;
    std::uint32_t serial = 0;
    std::uint8_t reasonCode = 0;
};

struct OtherShapeEvent
{
    std::uint16_t index = 0;
    std::uint32_t serial = 0;
    std::uint16_t equipVer = 0;
    std::uint8_t recIndex = 0;
    std::uint8_t faceIndex = 0;
    std::uint8_t hairIndex = 0;
    std::array<wire::OtherShapeModel, 8> modelPerPart{};
    std::string name;
};

struct ItemLockActionCmd
{
    std::uint8_t subOpcode = 0;
    std::uint8_t storageType = 0;
    std::uint8_t slotIndex = 0;
    std::uint32_t itemSerial = 0;
};

struct ItemLockEntryState
{
    std::uint8_t storageType = 0;
    std::uint8_t slotIndex = 0;
    std::uint8_t lockState = 0;
    std::uint32_t remainingSec = 0;
    std::uint32_t itemSerial = 0;
};

struct ItemLockStateEvent
{
    std::vector<ItemLockEntryState> entries;
};

struct ItemLockErrorEvent
{
    std::uint32_t stringId = 0;
};

struct MountStateEvent
{
    std::uint32_t characterSerial = 0;
    std::uint16_t zoneIndex = 0;
    bool equipped = false;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t itemSerial = 0;
    std::uint64_t durability = 0;
    std::uint32_t upgrade = 0;
    std::uint8_t cashMethod = 0;
    std::uint32_t itemTime = 0;
};

struct CharCreateRequest
{
    std::uint8_t slotIndex = 0;
    std::string name;
    std::uint8_t raceSexCode = 0;
    std::string classCode;
    std::uint32_t baseShape = 0;
};

struct CharCreatedEvent
{
    std::uint8_t retCode = 0;
    std::uint8_t slotIndex = 0;
};

struct CharDeletedEvent
{
    std::uint8_t retCode = 0;
    std::uint8_t slotIndex = 0;
};

struct MapTransitionResult
{
    std::uint8_t retCode = 0;
    std::uint8_t mapIndex = 0;
    core::Vec3 startPos{};
    std::uint8_t mapInMode = 3;
    std::uint8_t zoneCode = 0;
};

struct ItemBoxCreateEvent
{
    std::uint16_t netIndex = 0;
    std::uint32_t serial = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    core::Vec3 position{};
    std::uint32_t ownerSerial = 0;
};

struct ItemBoxDestroyEvent
{
    std::uint32_t serial = 0;
};

// Native `sub_553EB0` movement obfuscation called by `[4,1]`, `[4,2]`, `[4,19]` using `[3,4]` keys + `subType`.
void CryptMovePayloadInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint16_t xorKey,
                             std::uint8_t subType) noexcept;
void DecryptMovePayloadInPlace(std::span<std::uint8_t> bytes, std::uint8_t plusKey, std::uint16_t xorKey,
                               std::uint8_t subType) noexcept;

// [3,4] BaseDownloadResult
[[nodiscard]] core::Result<BaseDownloadState> DecodeBaseDownloadResult(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeBaseDownloadResult(const BaseDownloadState& state);

// [4,1], [4,2], [4,19] client->server requests (obfuscated when useObfuscation == true)
[[nodiscard]] std::vector<std::uint8_t> EncodeMoveRequest(const MoveRequest& req, std::uint8_t plusKey,
                                                           std::uint16_t xorKey, bool includeAoPAddSpeed = true,
                                                           bool useObfuscation = true);
[[nodiscard]] core::Result<MoveRequest> DecodeMoveRequest(std::span<const std::uint8_t> payload, std::uint8_t plusKey,
                                                          std::uint16_t xorKey, bool useObfuscation = true);
[[nodiscard]] std::vector<std::uint8_t> EncodeRealMoveRequest(const RealMoveRequest& req, std::uint8_t plusKey,
                                                               std::uint16_t xorKey, bool useObfuscation = true);
[[nodiscard]] core::Result<RealMoveRequest> DecodeRealMoveRequest(std::span<const std::uint8_t> payload,
                                                                  std::uint8_t plusKey, std::uint16_t xorKey,
                                                                  bool useObfuscation = true);
[[nodiscard]] std::vector<std::uint8_t> EncodePlayerStopRequest(const RealMoveRequest& req, std::uint8_t plusKey,
                                                                 std::uint16_t xorKey, bool useObfuscation = true);

// [4,x] & [3,x] actor movement / spawn / destroy decoders
[[nodiscard]] core::Result<MoveErrorEvent> DecodeMoveErrorResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodePlayerMove(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeMonsterMove(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodePlayerFixPosition(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeMonsterFixPosition(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorStopEvent> DecodePlayerStop(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodePlayerRealMove(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeMonsterRealMove(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeMonsterCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeAnimusCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeTowerCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ItemBoxCreateEvent> DecodeItemBoxCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ItemBoxCreateEvent> DecodeItemBoxFixPosition(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ItemBoxDestroyEvent> DecodeItemBoxDestroy(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeParkingUnitCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeParkingUnitFixPosition(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorDespawnEvent> DecodeParkingUnitDestroy(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeTrapCreate(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeTrapFixPosition(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorDespawnEvent> DecodeTrapDestroy(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorDespawnEvent> DecodePlayerDestroy(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorDespawnEvent> DecodeMonsterDestroy(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ActorMoveEvent> DecodeOtherNewView(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeOtherShapeRequest(std::uint16_t index, std::uint8_t reqType = 0,
                                                                std::uint8_t cashChangeStateFlag = 0);
[[nodiscard]] core::Result<OtherShapeEvent> DecodeOtherShapeAll(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<OtherShapeEvent> DecodeOtherShapePart(std::span<const std::uint8_t> payload);

// [8,1..2], [4,26..29] Portal & GM map transition codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeMovePortalRequest(
    std::uint8_t portalIndex, std::array<std::uint16_t, 3> consumeItemSerial = {0xFFFFu, 0xFFFFu, 0xFFFFu});
[[nodiscard]] core::Result<MapTransitionResult> DecodeMovePortalResult(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeGotoBasePortalRequest(std::uint16_t itemSerial = 0xFFFFu);
[[nodiscard]] core::Result<MapTransitionResult> DecodeGotoBasePortalResult(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeGotoAvatorRequest(std::string_view avatorName);
[[nodiscard]] core::Result<MapTransitionResult> DecodeGotoAvatorResult(std::span<const std::uint8_t> payload);

// [85,17] ItemLock & [250,16] MountSystem custom guard protocols
[[nodiscard]] std::vector<std::uint8_t> EncodeItemLockAction(const ItemLockActionCmd& cmd);
[[nodiscard]] std::vector<std::uint8_t> EncodeItemLockQueryRequest();
[[nodiscard]] core::Result<ItemLockStateEvent> DecodeItemLockStateNotify(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<ItemLockErrorEvent> DecodeItemLockErrorNotify(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<MountStateEvent> DecodeMountState(std::span<const std::uint8_t> payload);

// [1,10..13] Character Create / Delete
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeAddCharRequest(const CharCreateRequest& req);
[[nodiscard]] core::Result<CharCreatedEvent> DecodeAddCharResult(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeDelCharRequest(std::uint8_t slotIndex);
[[nodiscard]] core::Result<CharDeletedEvent> DecodeDelCharResult(std::span<const std::uint8_t> payload);
} // namespace synaptix::net
