#include "world/WorldWave6Systems.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synaptix::world
{
namespace
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] PotionCooldownGroup DecodeMacroPotionGroup(std::uint16_t abilityId) noexcept
{
    switch (abilityId)
    {
    case 1u:
        return PotionCooldownGroup::FpPotion;
    case 2u:
        return PotionCooldownGroup::SpPotion;
    case 3u:
        return PotionCooldownGroup::CurePotion;
    case 4u:
        return PotionCooldownGroup::BoosterPotion;
    default:
        return PotionCooldownGroup::HpPotion;
    }
}

[[nodiscard]] EntityId FindAssistTargetBySerial(const EntityStore& store, std::uint32_t targetSerial) noexcept
{
    if (targetSerial == 0u)
    {
        return {};
    }
    constexpr std::array<EntityKind, 4> kHostileKinds{
        EntityKind::Monster, EntityKind::Player, EntityKind::Animus, EntityKind::GuardTower};
    for (EntityKind kind : kHostileKinds)
    {
        const EntityId id = store.FindBySerial(kind, targetSerial);
        if (id.IsValid())
        {
            return id;
        }
    }
    return {};
}
} // namespace

void MacroRunner::SetConfig(const core::MacroConfig& config)
{
    config_ = config;
}

void MacroRunner::SetSlotTriggeredImmediate(std::size_t slotIndex) noexcept
{
    if (slotIndex < core::kMacroSlotCount)
    {
        const std::uint8_t interval = config_.slots[slotIndex].intervalSec;
        slotElapsedSec_[slotIndex] = static_cast<float>(interval > 0u ? interval : 1u);
    }
}

void MacroRunner::ResetTimers() noexcept
{
    slotElapsedSec_.fill(0.0f);
}

std::vector<MacroExecutionCommand> MacroRunner::Step(float dtSeconds, const PlayerVitalsSnapshot& vitals,
                                                     WorldWave5Parity& wave5, bool actorCanAct)
{
    std::vector<MacroExecutionCommand> commands;
    if (dtSeconds < 0.0f)
    {
        return commands;
    }

    // 1. Auto-Potion threshold checks (Hp/Fp/Sp), gated strictly by WorldWave5Parity independent cooldowns
    if (config_.autoPotion.enabled && vitals.hp > 0u)
    {
        const auto checkVital = [&](std::uint32_t cur, std::uint32_t maxVal, std::uint8_t thresholdPct,
                                    PotionCooldownGroup group, MacroCommandKind kind)
        {
            if (maxVal == 0u || thresholdPct == 0u)
            {
                return;
            }
            const std::uint64_t scaledCur = static_cast<std::uint64_t>(cur) * 100ull;
            const std::uint64_t scaledThreshold =
                static_cast<std::uint64_t>(maxVal) * static_cast<std::uint64_t>(thresholdPct);
            if (scaledCur < scaledThreshold && wave5.TryUsePotion(group))
            {
                MacroExecutionCommand cmd{};
                cmd.kind = kind;
                cmd.slotIndex = 0xFFu;
                commands.push_back(std::move(cmd));
            }
        };

        checkVital(vitals.hp, vitals.maxHp, config_.autoPotion.hpThresholdPct, PotionCooldownGroup::HpPotion,
                   MacroCommandKind::AutoPotionHp);
        checkVital(vitals.fp, vitals.maxFp, config_.autoPotion.fpThresholdPct, PotionCooldownGroup::FpPotion,
                   MacroCommandKind::AutoPotionFp);
        checkVital(vitals.sp, vitals.maxSp, config_.autoPotion.spThresholdPct, PotionCooldownGroup::SpPotion,
                   MacroCommandKind::AutoPotionSp);
    }

    // 2. Timed F1..F10 macro execution slots
    if (!running_)
    {
        return commands;
    }

    for (std::size_t i = 0; i < core::kMacroSlotCount; ++i)
    {
        const core::MacroSlotConfig& slot = config_.slots[i];
        if (slot.kind == core::MacroSlotKind::Empty || slot.intervalSec == 0u)
        {
            continue;
        }
        slotElapsedSec_[i] += dtSeconds;
        const float interval = static_cast<float>(slot.intervalSec);
        if (slotElapsedSec_[i] < interval)
        {
            continue;
        }
        slotElapsedSec_[i] = std::fmod(slotElapsedSec_[i], interval);

        switch (slot.kind)
        {
        case core::MacroSlotKind::SkillOrBuff:
            if (actorCanAct && slot.abilityId != 0u)
            {
                commands.push_back(
                    MacroExecutionCommand{MacroCommandKind::SlotSkillOrBuff, static_cast<std::uint8_t>(i),
                                          slot.abilityId, {}});
            }
            break;
        case core::MacroSlotKind::Chat:
            if (!slot.chatCommand.empty())
            {
                commands.push_back(MacroExecutionCommand{MacroCommandKind::SlotChat, static_cast<std::uint8_t>(i), 0u,
                                                         slot.chatCommand});
            }
            break;
        case core::MacroSlotKind::Potion:
        {
            const PotionCooldownGroup group = DecodeMacroPotionGroup(slot.abilityId);
            if (wave5.TryUsePotion(group))
            {
                commands.push_back(MacroExecutionCommand{MacroCommandKind::SlotPotion, static_cast<std::uint8_t>(i),
                                                         slot.abilityId, {}});
            }
            break;
        }
        case core::MacroSlotKind::Empty:
            break;
        }
    }
    return commands;
}

float WorldWave6Systems::NormalizeAngleRad(float angleRad) noexcept
{
    float wrapped = std::fmod(angleRad + kPi, kTwoPi);
    if (wrapped < 0.0f)
    {
        wrapped += kTwoPi;
    }
    return wrapped - kPi;
}

float WorldWave6Systems::ShortestAngleDeltaRad(float fromYawRad, float toYawRad) noexcept
{
    return NormalizeAngleRad(toYawRad - fromYawRad);
}

std::uint32_t WorldWave6Systems::StepRemoteEntityInterpolation(EntityStore& store, float dtSeconds,
                                                               const RemoteInterpolationConfig& cfg)
{
    if (dtSeconds <= 0.0f)
    {
        return 0u;
    }

    const float posAlpha = std::clamp(1.0f - std::exp(-std::max(0.01f, cfg.posResponsiveness) * dtSeconds), 0.0f, 1.0f);
    const float yawAlpha = std::clamp(1.0f - std::exp(-std::max(0.01f, cfg.yawResponsiveness) * dtSeconds), 0.0f, 1.0f);

    EntityColumns cols = store.Columns();
    const std::uint32_t count = store.Count();
    std::uint32_t updated = 0u;

    for (std::uint32_t i = 0; i < count; ++i)
    {
        if ((cols.flags[i] & (EntityFlag::LocalAvatar | EntityFlag::Corpse)) != 0u)
        {
            continue;
        }
        const float dx = cols.targetX[i] - cols.x[i];
        const float dz = cols.targetZ[i] - cols.z[i];
        const float distSq = dx * dx + dz * dz;
        if (distSq <= cfg.minArrivalDist * cfg.minArrivalDist)
        {
            if (distSq > 0.0f || (cols.flags[i] & EntityFlag::Moving) != 0u)
            {
                cols.x[i] = cols.targetX[i];
                cols.z[i] = cols.targetZ[i];
                cols.flags[i] &= ~EntityFlag::Moving;
                if (cols.animState[i] == 1u)
                {
                    cols.animState[i] = 0u;
                }
            }
            continue;
        }

        const float dist = std::sqrt(distSq);
        const float desiredYaw = std::atan2(dx, dz);
        if (dist >= cfg.snapThresholdDist)
        {
            cols.x[i] = cols.targetX[i];
            cols.z[i] = cols.targetZ[i];
            cols.yaw[i] = NormalizeAngleRad(desiredYaw);
            cols.flags[i] &= ~EntityFlag::Moving;
            if (cols.animState[i] == 1u)
            {
                cols.animState[i] = 0u;
            }
            ++updated;
            continue;
        }

        cols.x[i] += dx * posAlpha;
        cols.z[i] += dz * posAlpha;
        const float yawDelta = ShortestAngleDeltaRad(cols.yaw[i], desiredYaw);
        cols.yaw[i] = NormalizeAngleRad(cols.yaw[i] + yawDelta * yawAlpha);
        cols.flags[i] |= EntityFlag::Moving;
        if (cols.animState[i] != 2u)
        {
            cols.animState[i] = 1u;
        }
        ++updated;
    }
    return updated;
}

void WorldWave6Systems::SetPartyMemberTarget(std::uint32_t memberSerial, std::uint32_t targetSerial)
{
    if (memberSerial != 0u)
    {
        if (targetSerial == 0u)
        {
            partyMemberTargets_.erase(memberSerial);
        }
        else
        {
            partyMemberTargets_[memberSerial] = targetSerial;
        }
    }
}

void WorldWave6Systems::ClearPartyMemberTarget(std::uint32_t memberSerial) noexcept
{
    partyMemberTargets_.erase(memberSerial);
}

AssistTargetResult WorldWave6Systems::AcquireAssistTarget(const EntityStore& store, const EndgameSystems& endgame,
                                                          const core::Vec3& playerPos, std::uint32_t localSerial,
                                                          float assistRadius) const noexcept
{
    return AcquireAssistTarget(store, endgame, playerPos, localSerial, assistRadius, &partyMemberTargets_);
}

AssistTargetResult WorldWave6Systems::AcquireAssistTarget(
    const EntityStore& store, const EndgameSystems& endgame, const core::Vec3& playerPos, std::uint32_t localSerial,
    float assistRadius, const std::unordered_map<std::uint32_t, std::uint32_t>* memberTargets) noexcept
{
    const float maxRadiusSq = std::max(0.0f, assistRadius) * std::max(0.0f, assistRadius);
    const ConstEntityColumns cols = store.ConstColumns();
    const std::uint32_t count = store.Count();

    // 1. Try assisting the active party leader's target if alive and within assist radius
    if (memberTargets != nullptr)
    {
        for (const PartyMemberState& member : endgame.PartyMembers())
        {
            if (!member.leader || member.serial == 0u || member.serial == localSerial)
            {
                continue;
            }
            const auto targetIt = memberTargets->find(member.serial);
            if (targetIt == memberTargets->end() || targetIt->second == 0u || targetIt->second == localSerial)
            {
                break;
            }
            const EntityId candidateId = FindAssistTargetBySerial(store, targetIt->second);
            if (!candidateId.IsValid())
            {
                break;
            }
            const std::uint32_t dense = store.DenseIndexOf(candidateId);
            if (dense < count && (cols.flags[dense] & EntityFlag::Alive) != 0u &&
                (cols.flags[dense] & EntityFlag::Corpse) == 0u &&
                (cols.flags[dense] & EntityFlag::LocalAvatar) == 0u)
            {
                const float dx = cols.x[dense] - playerPos.x;
                const float dy = cols.y[dense] - playerPos.y;
                const float dz = cols.z[dense] - playerPos.z;
                if (dx * dx + dy * dy + dz * dz <= maxRadiusSq)
                {
                    return AssistTargetResult{candidateId, cols.netSerial[dense], true};
                }
            }
            break;
        }
    }

    // 2. Fallback: nearest alive non-corpse hostile monster within assist radius
    float bestDistSq = maxRadiusSq;
    AssistTargetResult best{};
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (cols.kind[i] != EntityKind::Monster)
        {
            continue;
        }
        if ((cols.flags[i] & EntityFlag::Alive) == 0u || (cols.flags[i] & EntityFlag::Corpse) != 0u ||
            (cols.flags[i] & EntityFlag::LocalAvatar) != 0u)
        {
            continue;
        }
        if (localSerial != 0u && cols.netSerial[i] == localSerial)
        {
            continue;
        }
        const float dx = cols.x[i] - playerPos.x;
        const float dy = cols.y[i] - playerPos.y;
        const float dz = cols.z[i] - playerPos.z;
        const float distSq = dx * dx + dy * dy + dz * dz;
        if (distSq <= bestDistSq)
        {
            bestDistSq = distSq;
            best.entityId = store.IdAtDense(i);
            best.targetSerial = cols.netSerial[i];
            best.fromPartyLeader = false;
        }
    }
    return best;
}
} // namespace synaptix::world
