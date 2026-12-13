#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "net/WirePackets.h"
#include "net/codecs/CodecsCombat.h"
#include "net/codecs/CodecsSocial.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::net
{
struct NotifyEvent
{
    enum class Action : std::uint8_t
    {
        EventState = 0,
        Banner,
        Countdown,
        SystemMessage,
        FatigueStage,
        PlayTime,
        FatigueNotice,
        RestHours,
        NumericParam,
        ItemExpiry,
        CashShopMode,
        BossMonsterNotice,
    };
    Action action = Action::EventState;
    std::uint8_t subType = 0;
    std::uint8_t code = 0;
    std::uint8_t hours = 0;
    std::uint8_t minutes = 0;
    std::uint16_t itemSerial = 0xFFFFu;
    std::uint32_t value0 = 0;
    std::uint32_t value1 = 0;
};

struct BillingEvent
{
    enum class Action : std::uint8_t
    {
        RemainTime = 0,
        CurrentType,
        ChangeType,
        ExpireWarn,
    };
    Action action = Action::RemainTime;
    std::int16_t billingType = 0;
    std::uint8_t modeOrExpire = 0;
    std::int32_t remainSecOrMin = 0;
    std::uint16_t year = 0;
    std::uint16_t month = 0;
    std::uint16_t day = 0;
    std::uint16_t hour = 0;
    std::uint16_t min = 0;
};

struct AssistExtendedEvent
{
    enum class Action : std::uint8_t
    {
        CastResult = 0,
        CastBroadcast,
        SkillMakeItem,
        ClearAllEffects,
        ClearOneEffect,
        TowerBuildResult,
        TowerDestroyResult,
        TowerHp,
        TowerComplete,
        TowerRebuild,
        BuffListSync,
        BuffRefresh,
        StealthLink,
        TwoObjLink,
        TrapDeployResult,
        TrapCount,
        TrapComplete,
        TrapDisarmResult,
        RecallInvite,
        RecallResult,
        OtherBuff,
        ClearOwnerBuff,
        SkillError,
        UnlockCast,
    };
    struct BuffEntry
    {
        std::uint16_t effectBit = 0;
        std::int16_t leftTimeSec = 0;
    };
    Action action = Action::CastResult;
    std::uint8_t subType = 0;
    std::uint8_t errCode = 0;
    std::uint8_t objId = 0;
    std::uint8_t levelOrMode = 0;
    std::uint16_t effectOrItemIdx = 0;
    std::uint16_t serial16 = 0;
    std::uint32_t srcSerial = 0;
    std::uint32_t dstSerial = 0;
    std::uint32_t value = 0;
    std::string callerName;
    std::vector<BuffEntry> buffs;
};

struct CombatExtendedEvent
{
    enum class Action : std::uint8_t
    {
        Error = 0,
        Cancel,
        UnitAttack,
        CounterAttack,
        TowerAttack,
        TrapAttack,
        ForceUnitAttack,
        ForceTriggerAck,
        UnitDurability,
        WeaponDurability,
        BulletCount,
        ConstraintError,
        CounterHp,
        StiffLock,
        SiegeAreaAttack,
        ForceCastBroadcast,
        DieBroadcast,
    };
    Action action = Action::Error;
    std::uint8_t subType = 0;
    std::uint8_t code = 0;
    std::uint8_t attPart = 0;
    std::uint8_t hitFlag = 0;
    std::uint32_t attackerSerial = 0;
    std::uint32_t targetSerial = 0;
    std::uint16_t itemOrSlot = 0;
    std::uint32_t value = 0;
    std::vector<AttackDamageEntry> targets;
};

struct MapExtendedEvent
{
    enum class Action : std::uint8_t
    {
        BindPointResult = 0,
        BindInfo,
        BindArea,
        PortalCreate,
        PortalDestroy,
        RecallAck,
    };
    Action action = Action::BindPointResult;
    std::uint8_t errCode = 0;
    std::uint16_t recIndex = 0;
    std::uint16_t objIndex = 0;
    std::uint32_t serialOrMap = 0;
    std::uint32_t timerSec = 0;
    core::Vec3 position{};
};

struct ChatExtendedEvent
{
    enum class Action : std::uint8_t
    {
        SendResult = 0,
        SpecialReceipt,
        NoticeBanner,
        SaveLog,
        RaceNoticeMulti,
        LeaderNotify,
        SystemPopup,
    };
    Action action = Action::SendResult;
    std::uint8_t subType = 0;
    std::uint8_t errOrKind = 0;
    std::uint8_t raceCode = 0;
    std::uint32_t senderSerial = 0;
    std::string senderName;
    std::string text;
    std::vector<std::string> subNames;
};

// [59, x] Notify
[[nodiscard]] core::Result<NotifyEvent> DecodeNotifyPacket(std::uint8_t subType, std::span<const std::uint8_t> payload);

// [29, x] Billing
[[nodiscard]] core::Result<BillingEvent> DecodeBillingPacket(std::uint8_t subType,
                                                             std::span<const std::uint8_t> payload);

// [17, x] Assist extended (also handles [17,12/13/14/114] vital ticks cleanly)
[[nodiscard]] core::Result<std::uint32_t> DecodeAssistVitalTick(std::span<const std::uint8_t> payload);
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistCastForceRequest(std::uint16_t forceItemSerial, std::uint8_t dstId,
                                                                     std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                                     const std::array<std::uint16_t, 3>& crc = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistCastSkillRequest(std::uint8_t skillIdx, std::uint8_t dstId,
                                                                     std::uint16_t dstIdx, std::uint32_t dstSerial,
                                                                     const std::array<std::uint16_t, 3>& crc = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistCastClassSkillRequest(
    std::uint16_t classSkillIdx, std::uint8_t dstId, std::uint16_t dstIdx, std::uint32_t dstSerial,
    const std::array<std::uint16_t, 3>& crc = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistTowerBuildRequest(std::uint16_t kitItemSerial, const core::Vec3& pos,
                                                                     std::uint16_t kitIdx,
                                                                     std::span<const std::uint16_t> matSerials = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistTowerDestroyRequest(std::uint32_t towerSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistTrapDeployRequest(std::uint16_t itemSerial, const core::Vec3& pos,
                                                                     std::uint16_t trapIdx,
                                                                     const std::array<std::uint16_t, 3>& crc = {});
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistTrapDisarmRequest(std::uint32_t trapSerial,
                                                                     std::uint16_t disarmItemSerial);
[[nodiscard]] std::vector<std::uint8_t> EncodeAssistRecallAnswerRequest(std::uint16_t callerIndex, bool accept);
[[nodiscard]] core::Result<AssistExtendedEvent> DecodeAssistPacket(std::uint8_t subType,
                                                                   std::span<const std::uint8_t> payload);

// [5, x] Combat extended
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackCounterRequest(std::uint8_t attType, std::uint8_t weaponPart,
                                                                   std::uint16_t bulletSerial, std::int16_t targetX,
                                                                   std::int16_t targetZ);
[[nodiscard]] std::vector<std::uint8_t> EncodeAttackSiegeRequest(std::uint8_t dstId, std::uint16_t dstIdx,
                                                                 std::int16_t posX, std::int16_t posZ,
                                                                 std::uint8_t attPart, std::uint16_t bulletSerial,
                                                                 std::uint16_t effBtSerial = 0xFFFFu);
[[nodiscard]] core::Result<CombatExtendedEvent> DecodeCombatExtendedPacket(std::uint8_t subType,
                                                                           std::span<const std::uint8_t> payload,
                                                                           WireMode mode);

// [8, x] Map extended
[[nodiscard]] std::vector<std::uint8_t> EncodeMapBindPointRequest(std::int16_t npcIndex);
[[nodiscard]] std::vector<std::uint8_t> EncodeMapRecallRequest(std::uint16_t targetIndex);
[[nodiscard]] core::Result<MapExtendedEvent> DecodeMapExtendedPacket(std::uint8_t subType,
                                                                     std::span<const std::uint8_t> payload);

// [2, x] Chat extended
[[nodiscard]] core::Result<ChatExtendedEvent> DecodeChatExtendedPacket(std::uint8_t subType,
                                                                       std::span<const std::uint8_t> payload);
} // namespace synaptix::net
