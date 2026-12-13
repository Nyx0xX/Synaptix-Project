#pragma once

#include "core/ByteReader.h"
#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/codecs/CodecsAuthWorld.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::net
{
struct RecoverVitals
{
    std::uint32_t hp = 0;
    std::uint32_t fp = 0;
    std::uint32_t sp = 0; // ZoneProtocol calls stamina ST; client calls it SP
    std::uint32_t dp = 0;
};

struct MaxHfspVitals
{
    std::uint32_t maxHp = 0;
    std::uint32_t maxFp = 0;
    std::uint32_t maxSp = 0;
};

struct AttackDamageEntry
{
    std::uint8_t dstId = 0;
    std::uint32_t dstSerial = 0;
    std::uint32_t damage = 0;
    bool active = false;
    std::uint32_t activeDamage = 0;
};

struct AttackGenResult
{
    std::uint8_t attackerId = 0;
    std::uint32_t attackerSerial = 0;
    std::uint8_t attackPart = 0;
    std::uint16_t bulletIndex = 0;
    bool critical = false;
    bool wpActive = false;
    std::vector<AttackDamageEntry> damages;
};

struct AttackSkillResult
{
    std::uint8_t attackerId = 0;
    std::uint32_t attackerSerial = 0;
    std::uint8_t effectCode = 0;
    std::uint16_t skillIndex = 0;
    std::uint8_t skillLevel = 0;
    std::uint8_t attackPart = 0;
    std::uint16_t bulletIndex = 0;
    bool critical = false;
    float targetX = 0.0f;
    float targetZ = 0.0f;
    bool wpActive = false;
    std::vector<AttackDamageEntry> damages;
};

struct AttackForceResult
{
    std::uint8_t attackerId = 0;
    std::uint32_t attackerSerial = 0;
    std::uint8_t forceIndex = 0;
    std::uint8_t forceLevel = 0;
    float areaX = 0.0f;
    float areaZ = 0.0f;
    std::uint8_t attackPart = 0;
    bool critical = false;
    bool wpActive = false;
    std::vector<AttackDamageEntry> damages;
};

struct AttackGenRequest
{
    std::uint8_t dstId = 0;
    std::uint16_t dstIndex = 0;
    std::uint8_t attPart = 0;
    std::uint16_t bulletSerial = 0xFFFFu;
    std::uint16_t effBtSerial = 0xFFFFu;
};

struct AttackSkillRequest
{
    std::uint8_t dstId = 0;
    std::uint16_t dstIndex = 0;
    std::uint8_t skillIndex = 0;
    std::uint16_t bulletSerial = 0xFFFFu;
    std::uint16_t consumeSerial = 0xFFFFu;
    core::Vec3 targetPos{};
    core::Vec3 castPos{};
    std::uint16_t effBtSerial = 0xFFFFu;
};

struct AttackForceRequest
{
    std::uint8_t dstId = 0;
    std::uint16_t dstIndex = 0;
    core::Vec3 areaPos{};
    std::uint16_t forceSerial = 0xFFFFu;
    core::Vec3 castPos{};
    std::uint16_t effBtSerial = 0xFFFFu;
};

struct AttackUnitRequest
{
    std::uint8_t dstId = 0;
    std::uint16_t dstIndex = 0;
    std::uint8_t weaponPart = 0;
};

struct ActorDieEvent
{
    std::uint16_t netIndex = 0;
    std::uint32_t serial = 0;
};

struct BuffStateEvent
{
    bool active = true;
    std::uint8_t effectCode = 0;
    std::uint16_t effectIndex = 0;
    std::uint16_t leftTimeSec = 0;
    std::uint32_t actorSerial = 0;
};

struct SiegeEvent
{
    enum class Action : std::uint8_t
    {
        EnterResult = 0,
        OtherEnter,
        ExitResult,
        OtherExit,
    };
    Action action = Action::EnterResult;
    std::uint8_t errCode = 0;
    std::uint32_t serial = 0;
    std::uint8_t siegeState = 0;
    std::uint16_t itemIndex = 0;
};

struct AnimusEvent
{
    enum class Action : std::uint8_t
    {
        SummonResult = 0,
        RecallResult,
        ModeAck,
        TargetResult,
        HpTick,
        FpTick,
        ExpTick,
        LevelUp,
        Attack,
    };
    Action action = Action::SummonResult;
    std::uint8_t errCode = 0;
    std::uint8_t reasonCode = 0;
    std::uint16_t animusIndex = 0;
    std::uint32_t animusSerial = 0;
    std::uint32_t targetSerial = 0;
    std::uint16_t hp = 0;
    std::uint16_t fp = 0;
    std::uint16_t ownerFp = 0;
    std::uint64_t exp = 0;
    std::uint16_t skillOrDmg = 0;
};

struct UnitPartChoice
{
    std::uint8_t tableOrSlot = 0;
    std::uint16_t itemIndex = 0;
};

struct UnitEvent
{
    enum class Action : std::uint8_t
    {
        BuyFrameResult = 0,
        SellFrameResult,
        TuneResult,
        SellResult,
        BulletFillResult,
        DeliveryResult,
        ReturnResult,
        BoardLeaveResult,
        BoosterResult,
        AlterFee,
        LeaveAck,
        WeaponDurability,
        TakenNotify,
        DestroyedNotify,
    };
    Action action = Action::BuyFrameResult;
    std::uint8_t errCode = 0;
    std::uint8_t slot = 0;
    std::uint8_t frameCode = 0;
    std::uint16_t keyIndex = 0;
    std::uint32_t keySerial = 0;
    std::uint32_t dalant = 0;
    std::uint32_t gold = 0;
    std::uint32_t feeOrGauge = 0;
    std::uint16_t durability = 0;
};

struct WorldEffectEvent
{
    enum class Action : std::uint8_t
    {
        ClassRefinePrompt = 0,
        ClassRefineResult,
        OtherClassRefine,
        RewardItem,
        PvpPointSet,
        PvpPointDelta,
        AlterFp,
        AlterPvpCash,
        MaxDegree,
        ToleranceUpdate,
        AttrResistUpdate,
        ClientFlagNotice,
        BonusRate,
        EventTimer,
        StatusNotice,
        MasteryFlags,
        PointAdjust,
        AllPoints,
        OtherUnitState,
        OtherScale,
        OtherTarget,
        OtherAnim,
    };
    Action action = Action::StatusNotice;
    std::uint8_t subType = 0;
    std::uint8_t errOrReason = 0;
    std::uint32_t serial = 0;
    std::uint32_t value0 = 0;
    std::uint32_t value1 = 0;
    std::uint32_t value2 = 0;
    std::uint16_t itemIndex = 0;
    std::uint16_t itemSerial = 0;
    double doubleValue = 0.0;
    float floatValue = 0.0f;
    std::array<std::int16_t, 4> resists{};
    std::array<std::uint8_t, 8> flags{};
};

// [11,2], [11,3], [11,12], [11,14], [11,133], [5,x], [17,x] — Vitals, Attack & Assist
[[nodiscard]] core::Result<RecoverVitals> DecodeRecover(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<MaxHfspVitals> DecodeMaxHfsp(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<std::uint32_t> DecodeAlterHp(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<std::uint32_t> DecodeAlterSp(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<std::uint32_t> DecodeMaxDp(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<AttackGenResult> DecodeAttackGenResult(std::span<const std::uint8_t> payload, WireMode mode);
[[nodiscard]] core::Result<AttackSkillResult> DecodeAttackSkillResult(std::span<const std::uint8_t> payload,
                                                                      WireMode mode);
[[nodiscard]] core::Result<AttackForceResult> DecodeAttackForceResult(std::span<const std::uint8_t> payload,
                                                                      WireMode mode);
[[nodiscard]] core::Result<AttackGenResult> DecodeAttackSelfDestructResult(std::span<const std::uint8_t> payload,
                                                                           WireMode mode);
[[nodiscard]] std::vector<std::uint8_t> EncodeEffectCancelRequest(std::uint8_t contType, std::uint16_t effectCode,
                                                                  std::uint32_t rawCode);
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackGenRequest(const AttackGenRequest& req);
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackSkillRequest(const AttackSkillRequest& req);
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackForceRequest(const AttackForceRequest& req);
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackUnitRequest(const AttackUnitRequest& req);
[[nodiscard]] core::Result<ActorDieEvent> DecodePlayerDie(std::span<const std::uint8_t> payload);
[[nodiscard]] core::Result<BuffStateEvent> DecodeAssistInsert(std::span<const std::uint8_t> payload,
                                                                std::uint32_t localSerial);
[[nodiscard]] core::Result<BuffStateEvent> DecodeAssistDelete(std::span<const std::uint8_t> payload);

// [28, x] Siege codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeSiegeEnterRequest(std::int16_t kitSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeSiegeExitRequest();
[[nodiscard]] core::Result<SiegeEvent> DecodeSiegePacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [22, x] Summon / Animus codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusSummonRequest(std::uint32_t itemSerial, std::uint16_t x,
                                                                  std::uint16_t z);
[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusTargetRequest(std::uint8_t dstId, std::uint16_t dstIndex,
                                                                  std::uint32_t dstSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeAnimusModeRequest(std::uint8_t mode);
[[nodiscard]] core::Result<AnimusEvent> DecodeAnimusPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [23, x] Unit / MAU codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitMountRequest(std::uint8_t slot, std::uint32_t keySerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitBuyFrameRequest(std::uint8_t frameCode, std::uint32_t npcSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitSellFrameRequest(std::uint8_t slot, std::uint32_t npcSerial);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUnitTuneRequest(std::uint8_t frameCode,
                                                                           std::uint32_t npcSerial,
                                                                           std::span<const UnitPartChoice> parts);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitSellRequest(std::uint8_t slot, std::uint32_t npcSerial,
                                                               std::uint32_t keySerial);
[[nodiscard]] core::Result<std::vector<std::uint8_t>> EncodeUnitBulletFillRequest(
    std::uint8_t frameCode, std::uint32_t npcSerial, std::span<const UnitPartChoice> bullets);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitDeliveryRequest(std::uint8_t slot, std::uint32_t npcSerial,
                                                                   std::int16_t x, std::int16_t y, std::int16_t z,
                                                                   std::uint32_t unitKeySerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitBoosterRequest(std::int16_t x, std::int16_t y, std::int16_t z);
[[nodiscard]] std::vector<std::uint8_t> EncodeUnitWeaponUpgradeRequest(std::uint8_t slot, std::uint8_t param,
                                                                        std::uint8_t partType);
[[nodiscard]] core::Result<UnitEvent> DecodeUnitPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [11, x] Event / Effect extended codecs
[[nodiscard]] std::vector<std::uint8_t> EncodeEventClassRefineRequest(std::int16_t classIdx, std::uint8_t selectIdx);
[[nodiscard]] std::vector<std::uint8_t> EncodeEventSelectRewardRequest(std::uint32_t itemIdx,
                                                                       const std::array<std::uint8_t, 5>& parts);
[[nodiscard]] core::Result<WorldEffectEvent> DecodeWorldEffectPacket(std::uint8_t subType,
                                                                     std::span<const std::uint8_t> payload);

namespace detail
{
[[nodiscard]] core::Result<void> DecodeAttackDamageList(core::ByteReader& reader, std::uint8_t listNum, WireMode mode,
                                                        const char* tag, std::vector<AttackDamageEntry>& out);
} // namespace detail
} // namespace synaptix::net
