#include "world/WorldWave11Avatar.h"

#include <algorithm>
#include <cmath>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CActionQueue (sub_0044AA30..sub_0044C640)
// ---------------------------------------------------------------------------
void ActionQueueState::Enqueue(const ActionQueueEntry& entry, bool setActive)
{
    // sub_0044AA30 (.c:171845)
    const std::size_t q = (entry.queueIndex == 0u) ? 0u : 1u;
    queues_[q].push_back(entry);
    if (setActive)
    {
        activeSerials_[q] = entry.actorSerial;
    }
}

bool ActionQueueState::RemoveByActor(std::uint8_t queueIndex, std::uint32_t actorKind, std::uint32_t actorSerial)
{
    // sub_0044AB50 (.c:171889), sub_0044AC80 (.c:171915)
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    auto& vec = queues_[q];
    for (auto it = vec.begin(); it != vec.end(); ++it)
    {
        if (it->actorKind == actorKind && it->actorSerial == actorSerial)
        {
            if (actorKind == 9u)
            {
                ++towerResetCount_;
            }
            if (activeSerials_[q] == actorSerial)
            {
                activeSerials_[q] = 0u;
            }
            vec.erase(it);
            return true;
        }
    }
    return false;
}

void ActionQueueState::ClearQueue(std::uint8_t queueIndex)
{
    // sub_0044AE10 (.c:171984)
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    for (const auto& entry : queues_[q])
    {
        if (entry.actorKind == 9u)
        {
            ++towerResetCount_;
        }
    }
    queues_[q].clear();
    activeSerials_[q] = 0u;
}

const ActionQueueEntry* ActionQueueState::GetAt(std::uint8_t queueIndex, std::size_t index) const noexcept
{
    // sub_0044AF20 (.c:172008)
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    if (index >= queues_[q].size())
    {
        return nullptr;
    }
    return &queues_[q][index];
}

ActionQueueEntry* ActionQueueState::FindByActor(std::uint8_t queueIndex, std::uint32_t actorKind,
                                                std::uint32_t actorSerial) noexcept
{
    // sub_0044AFD0 (.c:172037)
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    for (auto& entry : queues_[q])
    {
        if (entry.actorKind == actorKind && entry.actorSerial == actorSerial)
        {
            return &entry;
        }
    }
    return nullptr;
}

void ActionQueueState::SyncCrossQueueFlags(std::uint8_t queueIndex) noexcept
{
    // sub_0044B160 (.c:172076)
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    const std::uint8_t otherQueue = (q == 0u) ? 1u : 0u;
    for (const auto& entry : queues_[q])
    {
        if (ActionQueueEntry* peer = FindByActor(otherQueue, entry.actorKind, entry.actorSerial))
        {
            if (q != 0u)
            {
                peer->readyFlag52 = true;
            }
        }
    }
}

void ActionQueueState::RemoveOwnerEntries(std::uint32_t ownerKind, std::uint32_t ownerSerial)
{
    // sub_0044B270 (.c:172134)
    for (std::uint8_t q = 0u; q < 2u; ++q)
    {
        while (RemoveByActor(q, ownerKind, ownerSerial))
        {
        }
    }
}

std::size_t ActionQueueState::PruneExpired(std::uint32_t nowMs)
{
    // sub_0044B430 (.c:172200), sub_0044A6B0 (.c:171732)
    std::size_t removed = 0u;
    for (std::size_t q = 0u; q < 2u; ++q)
    {
        auto& vec = queues_[q];
        for (auto it = vec.begin(); it != vec.end();)
        {
            if ((nowMs - it->timestampMs) > kActionQueueEntryTimeoutMs)
            {
                if (it->actorKind == 9u)
                {
                    ++towerResetCount_;
                }
                if (activeSerials_[q] == it->actorSerial)
                {
                    activeSerials_[q] = 0u;
                }
                it = vec.erase(it);
                ++removed;
            }
            else
            {
                ++it;
            }
        }
    }
    return removed;
}

std::size_t ActionQueueState::SweepProcessedZeroTicks()
{
    // sub_0044B4E0 (.c:172235)
    std::size_t removed = 0u;
    auto& vec = queues_[0];
    for (auto it = vec.begin(); it != vec.end();)
    {
        if (it->processedFlag53)
        {
            it->processedFlag53 = false;
            it->appliedDamage = 0u;
            if (it->remainingTicks == 0u)
            {
                if (activeSerials_[0] == it->actorSerial)
                {
                    activeSerials_[0] = 0u;
                }
                it = vec.erase(it);
                ++removed;
                continue;
            }
        }
        ++it;
    }
    return removed;
}

std::size_t ActionQueueState::Size(std::uint8_t queueIndex) const noexcept
{
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    return queues_[q].size();
}

std::uint32_t ActionQueueState::ActiveActorSerial(std::uint8_t queueIndex) const noexcept
{
    const std::size_t q = (queueIndex == 0u) ? 0u : 1u;
    return activeSerials_[q];
}

ActionExecStepResult StepActionQueueExecution(ActionQueueEntry& entry, float currentHp, float targetHp,
                                              bool sfAllowed, std::uint32_t hitRollParity) noexcept
{
    // sub_0044B640 (.c:172303), sub_0044B8D0 (.c:172388), sub_0044BAB0 (.c:172464),
    // sub_0044BFA0 (.c:172617), sub_0044C1C0 (.c:172707)
    ActionExecStepResult out{};
    out.updatedHp = currentHp;
    if (currentHp <= 0.0f)
    {
        out.enteredIdle = true;
        out.emittedStateId = 0x50000000u;
        return out;
    }
    if (!entry.readyFlag52)
    {
        return out;
    }

    entry.readyFlag52 = false;
    entry.processedFlag53 = true;

    if (!sfAllowed && entry.sfCategory != 4u)
    {
        out.emittedStateId = (entry.sfCategory == 1u) ? 1610612740u : 1610612739u;
        return out;
    }

    out.executed = true;
    if (entry.remainingTicks > 0u)
    {
        // sub_0044BE30 + sub_0044BFA0 + sub_0044C0C0
        if (entry.remainingTicks <= 1u)
        {
            entry.appliedDamage = entry.remainingDamage;
            entry.remainingDamage = 0u;
            entry.totalDamage = 0u;
            out.updatedHp = targetHp;
        }
        else
        {
            const std::uint32_t avg = entry.remainingDamage / entry.remainingTicks;
            const std::uint32_t jitterMax = static_cast<std::uint32_t>(static_cast<double>(entry.totalDamage) * 0.1) + 1u;
            const std::uint32_t jitter = hitRollParity % jitterMax;
            entry.appliedDamage = (hitRollParity & 1u) != 0u ? (avg + jitter) : (avg > jitter ? avg - jitter : 0u);
            const float ratio = (entry.totalDamage > 0u)
                                    ? static_cast<float>(entry.appliedDamage) / static_cast<float>(entry.totalDamage)
                                    : 0.0f;
            const float stepHp = (currentHp - targetHp) * ratio;
            out.updatedHp = (currentHp > stepHp) ? (currentHp - stepHp) : 0.0f;
            entry.remainingDamage = (entry.remainingDamage > entry.appliedDamage)
                                        ? (entry.remainingDamage - entry.appliedDamage)
                                        : 0u;
        }
        --entry.remainingTicks;

        if (entry.hitReactionFlag14)
        {
            out.emittedHitStateId = 1610612737u;
        }
        out.emittedStateId = (entry.sfCategory == 1u) ? 1610612740u
                             : (entry.sfCategory == 4u) ? 1610612736u
                                                        : 1610612739u;
    }
    else
    {
        out.emittedStateId = entry.isCriticalFlag229 ? 1610612742u
                             : (entry.castMode51 == 0u ? 1610612741u : 0u);
    }
    entry.executedFlag50 = true;
    return out;
}

std::uint32_t ComputeKnockbackDecayDurationMs(std::int32_t knockbackTier) noexcept
{
    // sub_0044C840 (.c:172934)
    return (knockbackTier <= 1) ? 230u : 130u;
}

float StepKnockbackDecaySpeed(float speed, std::uint32_t elapsedMs, std::int32_t tier, bool& outFinished) noexcept
{
    // sub_0044C640 (.c:172870)
    const std::uint32_t limit = ComputeKnockbackDecayDurationMs(tier);
    if (elapsedMs > limit)
    {
        outFinished = true;
        return 0.0f;
    }
    outFinished = false;
    if (speed > 40.0f && tier <= 1)
    {
        const float next = speed * 0.5f;
        return (next < 0.2f) ? 0.0f : next;
    }
    return speed;
}

// ---------------------------------------------------------------------------
// 2. CSF_Manager (sub_00447A30..sub_004491E0)
// ---------------------------------------------------------------------------
int ExtendedSfManager::UpsertClassSkill(const ClassSkillSlot& slot)
{
    // sub_00447A30 (.c:170390)
    if (slot.sfCategory != 2u || classSkills_.size() >= kMaxClassSkills)
    {
        return 0;
    }
    for (auto& existing : classSkills_)
    {
        if (existing.effectId == slot.effectId && existing.sfCategory == slot.sfCategory)
        {
            existing.level = slot.level;
            existing.startTimeMs = slot.startTimeMs;
            existing.totalDurationMs = slot.totalDurationMs;
            existing.remainingMs = slot.totalDurationMs;
            return 2;
        }
    }
    ClassSkillSlot copy = slot;
    copy.remainingMs = copy.totalDurationMs;
    classSkills_.push_back(copy);
    return 1;
}

const ClassSkillSlot* ExtendedSfManager::FindClassSkillByEffectId(std::uint32_t effectId) const noexcept
{
    // sub_00447C20 (.c:170426)
    for (const auto& s : classSkills_)
    {
        if (s.effectId == effectId)
        {
            return &s;
        }
    }
    return nullptr;
}

bool ExtendedSfManager::RemoveClassSkillByEffectId(std::uint32_t effectId)
{
    // sub_00447CA0 (.c:170439)
    for (std::size_t i = 0; i < classSkills_.size(); ++i)
    {
        if (classSkills_[i].effectId == effectId)
        {
            return RemoveClassSkillAt(i);
        }
    }
    return false;
}

bool ExtendedSfManager::RemoveClassSkillAt(std::size_t index)
{
    // sub_00447D30 (.c:170462)
    if (index >= classSkills_.size())
    {
        return false;
    }
    classSkills_.erase(classSkills_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

std::uint32_t ExtendedSfManager::QueryClassSkillRemainingMs(std::uint32_t effectId) const noexcept
{
    // sub_00447FD0 (.c:170511)
    const ClassSkillSlot* found = FindClassSkillByEffectId(effectId);
    return found ? found->remainingMs : 0u;
}

void ExtendedSfManager::UpsertTimedSlot(std::uint8_t subCategory, const ClassSkillSlot& slot)
{
    const std::size_t idx = (subCategory == 2u) ? 0u : 1u;
    for (auto& existing : timedSlots_[idx])
    {
        if (existing.effectId == slot.effectId)
        {
            existing = slot;
            return;
        }
    }
    timedSlots_[idx].push_back(slot);
}

bool ExtendedSfManager::RemoveTimedSlot(std::uint8_t subCategory, std::uint32_t effectId)
{
    // sub_004483C0 (.c:170616), sub_004484C0 (.c:170649)
    const std::size_t idx = (subCategory == 2u) ? 0u : 1u;
    auto& vec = timedSlots_[idx];
    for (auto it = vec.begin(); it != vec.end(); ++it)
    {
        if (it->effectId == effectId)
        {
            vec.erase(it);
            return true;
        }
    }
    return false;
}

const ClassSkillSlot* ExtendedSfManager::FindByEffectType(std::uint8_t effectTypeByte) const noexcept
{
    // sub_004488A0 (.c:170707)
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (const auto& s : timedSlots_[i])
        {
            if (s.effectTypeByte == effectTypeByte)
            {
                return &s;
            }
        }
    }
    return nullptr;
}

const ClassSkillSlot* ExtendedSfManager::FindByCategoryAndId(std::uint8_t sfCategory,
                                                             std::uint32_t effectId) const noexcept
{
    // sub_00448970 (.c:170733)
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (const auto& s : timedSlots_[i])
        {
            if (s.sfCategory == sfCategory && s.effectId == effectId)
            {
                return &s;
            }
        }
    }
    return nullptr;
}

std::uint32_t ExtendedSfManager::QueryTimedRemainingMs(std::uint32_t effectId) const noexcept
{
    // sub_004491E0 (.c:170937)
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (const auto& s : timedSlots_[i])
        {
            if (s.effectId == effectId)
            {
                return s.remainingMs;
            }
        }
    }
    return 0u;
}

void ExtendedSfManager::ClearAll() noexcept
{
    // sub_00448A70 (.c:170757)
    timedSlots_[0].clear();
    timedSlots_[1].clear();
    classSkills_.clear();
}

// ---------------------------------------------------------------------------
// 3. CAppliedSF (sub_00444BC0..sub_004468B0)
// ---------------------------------------------------------------------------
void ApplySpecialSfOpcode(AppliedSfStatState& state, std::uint8_t opcode, bool isLocalPlayer) noexcept
{
    // sub_00444BC0 (.c:168861)
    switch (opcode)
    {
    case 26u:
        state.forceKillRequested = true;
        break;
    case 33u:
        if (isLocalPlayer)
        {
            state.stealthRequested = true;
        }
        break;
    case 34u:
        if (isLocalPlayer)
        {
            state.detectRequested = true;
        }
        break;
    default:
        break;
    }
}

void ApplyItemStatModifiers(AppliedSfStatState& state, std::span<const ItemStatModEntry> entries, bool equip,
                            bool isWeapon, float weaponMinAtk, float weaponMaxAtk, float armorDef) noexcept
{
    // sub_00445C10 (.c:169451), sub_00446820 (.c:169886), sub_004468B0 (.c:169916)
    const float sign = equip ? 1.0f : -1.0f;
    for (const auto& e : entries)
    {
        if (e.modCategory == 1u)
        {
            ApplySpecialSfOpcode(state, e.modCode, true);
        }
        else if (e.modCategory == 2u || e.modCategory == 3u)
        {
            if (e.modCode == 6u)
            {
                for (float& res : state.elementalResist)
                {
                    res += sign * e.value;
                }
            }
            else if (e.modCode == 7u || e.modCode == 21u)
            {
                state.defenseBonus += sign * e.value;
            }
            else if (e.modCode == 3u)
            {
                for (std::size_t i = 4; i < 7; ++i)
                {
                    state.minAttack[i] += sign * e.value;
                }
            }
            else if (e.modCode == 4u)
            {
                for (std::size_t i = 4; i < 7; ++i)
                {
                    state.maxAttack[i] += sign * e.value;
                }
            }
        }
    }

    if (isWeapon)
    {
        for (float& res : state.elementalResist)
        {
            res += sign * armorDef;
        }
    }
    for (std::size_t i = 0; i < 7; ++i)
    {
        state.maxAttack[i] += sign * weaponMaxAtk;
        state.minAttack[i] += sign * weaponMinAtk;
    }
}

std::int32_t FindSetSlotIndexById(const AppliedSfStatState& state, std::int32_t setId) noexcept
{
    // sub_00446040 (.c:169625), sub_004460F0 (.c:169649)
    if (setId == -1)
    {
        return -1;
    }
    for (std::size_t i = 0; i < state.activeSetIds.size(); ++i)
    {
        if (state.activeSetIds[i] == setId)
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// 4. CSFItem (sub_0045B710, sub_0045B7D0, sub_00464760, sub_00465F70)
// ---------------------------------------------------------------------------
std::int32_t ComputeForceIconKey(std::uint32_t actionId, std::uint32_t effectId, std::uint8_t level) noexcept
{
    // sub_0045B710 (.c:180933)
    const std::int32_t base = static_cast<std::int32_t>(effectId * 16u);
    const std::int32_t tier = (static_cast<std::int32_t>(level) - 1) / 3;
    switch (actionId)
    {
    case 1073741825u:
        return base | tier;
    case 1073741826u:
        return base | (tier + 3);
    case 1610612739u:
        return base | (tier + 6);
    default:
        return -1;
    }
}

std::int32_t ComputeSkillIconKey(std::uint32_t actionId, std::uint32_t effectId, std::uint8_t level) noexcept
{
    // sub_0045B7D0 (.c:180951)
    const std::int32_t base = static_cast<std::int32_t>(effectId << 8u);
    const std::int32_t lvl = static_cast<std::int32_t>(level);
    switch (actionId)
    {
    case 805306369u:
        return base | (lvl - 1);
    case 805306370u:
        return base | (lvl + 6);
    case 1610612740u:
        return base | (lvl + 13);
    default:
        return -1;
    }
}

bool CheckSfItemTargetMask(const SfTargetMaskFlags& mask, bool hasTarget, bool targetIsSelf,
                           bool targetIsPlayer, std::uint8_t casterRace, std::uint8_t targetRace,
                           bool targetIsMonster, std::uint32_t& outErrorCode) noexcept
{
    // sub_00464760 (.c:185798)
    outErrorCode = 0u;
    if (!hasTarget)
    {
        return false;
    }
    if (mask.allowSelf)
    {
        if (targetIsSelf)
        {
            return true;
        }
    }
    else if (targetIsSelf)
    {
        outErrorCode = kW11MsgCannotSelfCast;
        return false;
    }
    if (mask.allowSameRace && targetIsPlayer && (casterRace / 2u) == (targetRace / 2u))
    {
        return true;
    }
    if (mask.allowOtherRace && targetIsPlayer && (casterRace / 2u) != (targetRace / 2u))
    {
        return true;
    }
    return mask.allowMonster && targetIsMonster;
}

SfMasteryResult ComputeSfMasteryLevelAndProgress(std::uint32_t hitCount, float classCoeff) noexcept
{
    // sub_00465F70 (.c:186656)
    SfMasteryResult out{};
    const float coeff = (classCoeff > 0.0f) ? classCoeff : 1.0f;
    const float rawRatio = static_cast<float>(hitCount + 1u) / coeff;
    const float lvlFloat = std::sqrt(rawRatio) + 0.9999f;
    const std::uint8_t lvl = static_cast<std::uint8_t>(std::max(1, static_cast<int>(lvlFloat)));
    if (lvl >= kSfMaxMasteryLevel)
    {
        out.level = kSfMaxMasteryLevel;
        out.progressPercent = kSfMaxProgressPercent;
        return out;
    }

    out.level = lvl;
    const double prevThreshold = std::floor(static_cast<double>(coeff) * static_cast<double>((lvl - 1u) * (lvl - 1u)));
    const double currThreshold = std::floor(static_cast<double>(coeff) * static_cast<double>(lvl * lvl));
    const double span = currThreshold - prevThreshold;
    const double rel = static_cast<double>(hitCount) - prevThreshold;
    float pct = (span > 0.0) ? static_cast<float>(rel / span * 100.0) : 0.0f;
    if (pct >= kSfMaxProgressPercent)
    {
        pct = kSfMaxProgressPercent;
    }
    else if (pct < 0.0f)
    {
        pct = 0.0f;
    }
    out.progressPercent = pct;
    return out;
}

} // namespace synaptix::world
