#include "world/WorldWave11Actors.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synaptix::world
{
namespace
{
constexpr float kMinMoveDelta = 0.1000000014901161f;
constexpr std::uint32_t kSecondsPerDay = 0x15180u; // 86400
constexpr std::array<float, 4> kTrapSpeedByTier42{42.0f, 56.0f, 70.0f, 84.0f};
constexpr std::array<float, 7> kTrapSpeedByTier15{15.0f, 30.0f, 45.0f, 60.0f, 0.0f, 0.0f, 0.0f};

// Shared helper for sub_0045CB20 (.c:181619) & sub_0044E430 (.c:173914)
[[nodiscard]] std::uint8_t FindFirstNonzeroElement(std::span<const std::uint8_t, 5> elements) noexcept
{
    for (std::uint8_t i = 0u; i <= 4u; ++i)
    {
        if (elements[i] != 0u) return i;
    }
    return 0u;
}

// sub_0045C790 (.c:181494) & sub_0044E560 (.c:173950): trap/fixture action id -> anim index
[[nodiscard]] std::int32_t MapTrapActionToSubcode(std::uint32_t actionId) noexcept
{
    if (actionId > 0x50000000u)
    {
        if (actionId > 0x60000001u)
        {
            switch (actionId)
            {
            case 0x80000000u: return 0;
            case 0x90000005u: return 3;
            case 0x90000006u: return 4;
            default: return -1;
            }
        }
        if (actionId == 0x60000001u) return 10;
        if (actionId == 0x50000001u) return 2;
        return -1;
    }
    if (actionId == 0x50000000u) return 1;
    if (actionId > 0x10000002u)
    {
        if (actionId == 0x20000001u) return 8;
        if (actionId > 0x30000000u && actionId <= 0x30000002u) return 9;
        return -1;
    }
    switch (actionId)
    {
    case 0x10000002u: return 7;
    case 0x10000000u: return 5;
    case 0x10000001u: return 6;
    default: return -1;
    }
}

// sub_0045B650 (.c:180914)
[[nodiscard]] std::uint32_t EncodeTrapVfxId(
    std::uint32_t trapTypeId, std::int32_t subcode, std::uint8_t trapGrade) noexcept
{
    const std::uint32_t hi = (trapTypeId << 8) | (16u * static_cast<std::uint32_t>(subcode));
    return hi | (static_cast<std::uint32_t>(trapGrade) & 0xFu);
}

// sub_005C0A90 / sub_005C0AE0 / sub_005C0BB0 (.c:372754-372814)
[[nodiscard]] bool IsVfxEntryActive(const QueuedVfxEntry& e) noexcept
{
    constexpr std::array<std::uint32_t, 3> kMask{15u, 15u, 255u};
    constexpr std::array<std::uint8_t, 3> kMinVal{2u, 2u, 6u};
    constexpr std::array<std::uint8_t, 3> kMaxVal{6u, 6u, 14u};

    if (e.kind == 5u || e.kind == 7u)
    {
        const std::size_t idx = e.kind - 5u;
        const std::uint32_t masked = kMask[idx] & e.vfxId;
        if (masked <= kMinVal[idx] || masked >= kMaxVal[idx]) return false;
        if (e.kind == 5u && (e.vfxId & 0xF0000u) == 0xF0000u) return false;
        if (e.kind == 7u && e.targetSubFlag == 0u && e.targetSerial != 0xFFFFFFFFu) return false;
        return true;
    }
    switch (e.kind)
    {
    case 1u: return false;
    case 2u:
    case 3u:
    case 4u:
    {
        const std::uint32_t nib = (e.vfxId >> 4) & 0xFu;
        return nib == 5u || nib == 6u;
    }
    case 9u: return (e.vfxId & 0xFu) == 5u;
    default: return true;
    }
}

[[nodiscard]] std::uint32_t WeatherEntryTimeSec(const WeatherTimetableEntry& e) noexcept
{
    const auto sec = static_cast<std::uint32_t>(
        static_cast<std::int64_t>(static_cast<double>(e.hour) * 3600.0 + static_cast<double>(e.minute) * 60.0));
    return sec % kSecondsPerDay;
}

[[nodiscard]] const WeatherTimetableEntry* FindBestWeatherEntry(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec, bool findLatest, bool strictLess) noexcept
{
    float bestSec = findLatest ? -1000000.0f : 1000000.0f;
    const WeatherTimetableEntry* best = nullptr;
    for (const WeatherTimetableEntry& e : entries)
    {
        if (e.weatherType == 255u) continue;
        const float t = static_cast<float>(WeatherEntryTimeSec(e));
        const bool inWindow = findLatest
                                  ? (strictLess ? (static_cast<double>(timeOfDaySec) > static_cast<double>(t))
                                                : (static_cast<double>(timeOfDaySec) >= static_cast<double>(t)))
                                  : (static_cast<double>(timeOfDaySec) <= static_cast<double>(t));
        const bool better = findLatest ? (static_cast<double>(bestSec) <= static_cast<double>(t))
                                       : (static_cast<double>(bestSec) >= static_cast<double>(t));
        if (inWindow && better)
        {
            bestSec = t;
            best = &e;
        }
    }
    return best;
}

// sub_005D9B30 / sub_005D9BC0 / sub_005D9C50 (.c:385844-385879)
[[nodiscard]] bool GuideEndLessThan(const TutorialGuideEntry& e, std::uint8_t lv, std::uint8_t subVal) noexcept
{
    std::uint8_t h = e.minLevel;
    if (h == 0u && lv == 23u) h = 24u;
    if (h == 23u && lv == 0u) lv = 24u;
    return h < lv || (h == lv && e.minSubVal < subVal);
}

[[nodiscard]] bool GuideStartGreaterEq(const TutorialGuideEntry& e, std::uint8_t lv, std::uint8_t subVal) noexcept
{
    std::uint8_t h = e.minLevel;
    if (h == 0u && lv == 23u) h = 24u;
    if (h == 23u && lv == 0u) lv = 24u;
    return h > lv || (h == lv && e.minSubVal >= subVal);
}

[[nodiscard]] bool GuideMatchesPrompt(const TutorialGuideEntry& e, std::uint8_t lv, std::uint8_t subVal, std::uint8_t winVal) noexcept
{
    std::uint8_t h = e.minLevel;
    if (h == 0u && lv == 23u) h = 24u;
    return h <= lv && e.minSubVal <= subVal && winVal <= 10u;
}
} // namespace

// ===========================================================================
// 2. CCharacter & CCharacterMgr
// ===========================================================================

// sub_00440550 (.c:166513) — character move step, Y height snap & wall slide
CharacterMoveStepResult StepCharacterMoveAndSnap(const CharacterMoveStepInput& in) noexcept
{
    CharacterMoveStepResult out{};
    out.position = in.position;
    out.targetPos = in.targetPos;
    out.turnSpeed = in.isPlayerKind ? 3.0f : 12.0f;
    out.startedPathTurn = in.hasTargetMove;

    if (in.targetPos.x >= kMinMoveDelta || in.targetPos.y >= kMinMoveDelta || in.targetPos.z >= kMinMoveDelta)
    {
        if (in.moveStoppedByStep)
        {
            out.position.x = in.targetPos.x;
            out.position.z = in.targetPos.z;
            if (in.hasGroundSnap)
            {
                out.position.y = in.snappedGroundY;
                out.targetPos.y = in.snappedGroundY;
            }
            if (in.hasGroundSnap && in.pathWaypointReached)
            {
                if (in.hasSlideFallback) out.targetPos = in.slideTargetPos;
                out.slidToNextWaypoint = true;
            }
            else if (in.isLocalAvatar)
            {
                out.stoppedLocalCameraReset = true;
            }
            else
            {
                out.stoppedAtObstacle = true;
            }
        }
        out.updatedLookTarget = true;
    }
    return out;
}

// sub_00440F80 (.c:166885) — active SF/buff lifecycle modes 1..4
bool ApplyCharacterSfLifecycleMode(std::uint8_t mode, const CharacterSfLoopInput& loopIn,
                                   CharacterSfQueueEntry& entry) noexcept
{
    switch (mode)
    {
    case 4u: // sub_441000 (.c:166910)
        if (!loopIn.isCasterAction4) return false;
        entry.targetCurrentAppliedTime = 75.0f;
        entry.targetAppliedDistance = loopIn.comboStepKnockback;
        break;
    case 1u: // sub_4410E0 (.c:166955)
        entry.targetCurrentAppliedTime = entry.targetMaxSpeed * 1.0f;
        entry.targetAppliedDistance = 10.0f;
        break;
    case 2u: // sub_441150 (.c:166970)
    {
        const float maxDist = loopIn.isCasterAction4 ? 20.0f : (loopIn.casterRange * 0.75f);
        if (static_cast<double>(maxDist) <= static_cast<double>(entry.targetDist)) return false;
        entry.targetCurrentAppliedTime = entry.targetMaxSpeed * 5.0f;
        entry.targetAppliedDistance = (maxDist - entry.targetDist) + 2.0f;
        break;
    }
    case 3u: // sub_441240 (.c:167000)
        if (static_cast<double>(loopIn.casterRange) <= static_cast<double>(entry.targetDist) || loopIn.isCasterAction4)
        {
            return false;
        }
        entry.targetCurrentAppliedTime = 75.0f;
        entry.targetAppliedDistance = loopIn.casterRange - entry.targetDist;
        break;
    default:
        break;
    }
    return true;
}

// sub_00440D40 (.c:166798) — dispatch single SF queue target entry
void DispatchCharacterSfEntry(const CharacterSfLoopInput& loopIn, CharacterSfQueueEntry& entry,
                              bool comboStepReady, bool flagA4, bool flagA5,
                              CharacterSfLoopResult& out)
{
    if (!entry.validTarget) return;
    entry.hitNotified = true;

    std::uint8_t chosenMode = 0u;
    if (flagA4 && flagA5)
    {
        chosenMode = 3u;
    }
    else if (flagA5 && comboStepReady && entry.sfRemainingTime <= 0.0f)
    {
        if (!entry.alreadyAppliedOnTarget) chosenMode = 1u;
    }
    else if (loopIn.isCasterLocalOrPlayer && !entry.targetIsLocalOrSpecial && !entry.targetIsMoving)
    {
        chosenMode = 2u;
    }

    if (chosenMode != 0u && !entry.targetIsLocalOrSpecial && entry.targetCurrentHitCount < 2u &&
        ApplyCharacterSfLifecycleMode(chosenMode, loopIn, entry))
    {
        entry.targetKnockbackTriggered = true;
        ++out.modeAppliedCount;
        out.appliedModes.push_back(chosenMode);
    }
    ++out.dispatchedCount;
}

// sub_00440AD0 (.c:166705) — active SF/buff queue loop
CharacterSfLoopResult ProcessCharacterActiveSfQueue(
    const CharacterSfLoopInput& loopIn, std::span<CharacterSfQueueEntry> entries)
{
    CharacterSfLoopResult out{};
    if (!loopIn.sfQueueEnabled) return out;
    for (CharacterSfQueueEntry& entry : entries)
    {
        DispatchCharacterSfEntry(loopIn, entry, loopIn.comboStepReady, loopIn.flagA4, loopIn.flagA5, out);
    }
    if (loopIn.comboStepReady) out.clearedQueue = true;
    return out;
}

// sub_004418C0 (.c:167238) — death (0x50000000) & revive (0x50000001) state transitions
CharacterDeathReviveResult HandleCharacterDeathOrRevive(const CharacterDeathReviveInput& in) noexcept
{
    CharacterDeathReviveResult out{};
    out.flags = in.flags;
    out.currentAction = in.currentAction;
    if (in.actionId == 0x50000000u)
    {
        out.flags &= ~2304u;
        out.currentAction = 0xFFFFFFFFu;
        out.soundId = 0x50000000u;
        out.animSpeedScale = 1.0f;
        if (in.actorType == 2u)
        {
            out.clearedMoveSpeedAndSf = true;
            out.clearedSelectionAndTarget = true;
            out.notifiedUiMonitor = in.hasUiTargetMonitor;
        }
    }
    else if (in.actionId == 0x50000001u)
    {
        out.flags |= 2304u;
        if (in.actorType == 2u)
        {
            out.revived = true;
            out.reviveTimestampMs = in.currentTimeMs;
            out.enabledRender = true;
        }
    }
    return out;
}

// sub_00441B80 (.c:167335) — attack VFX spawn descriptor
ActorVfxSpawnDesc BuildCharacterAttackVfx(
    std::uint32_t actionId, bool hasTarget, std::uint32_t targetKind,
    std::uint32_t targetSerial, std::uint8_t targetSubFlag,
    const SkillWeaponItemContext& skill) noexcept
{
    ActorVfxSpawnDesc desc{};
    if ((actionId != 0x60000004u && actionId != 0x60000003u) || !hasTarget || !skill.hasSkillData)
    {
        return desc;
    }
    constexpr std::array<std::uint32_t, 4> kKindMap{5u, 7u, 5u, 6u};
    desc.kind = kKindMap[std::min<std::size_t>(skill.elementTier, 3u)];
    if (targetKind == 15u || targetKind == 0u)
    {
        desc.vfxId = static_cast<std::uint32_t>(BuildSkillVfxId(actionId, skill));
    }
    else if (targetKind == 1u || targetKind == 3u || targetKind == 4u)
    {
        desc.vfxId = static_cast<std::uint32_t>(BuildForceVfxId(actionId, skill));
    }
    desc.targetSerial = targetSerial;
    desc.targetSubFlag = targetSubFlag;
    desc.hitAttr = skill.hitAttr;
    return desc;
}

// sub_00441D60 (.c:167406) — hit VFX spawn descriptor
ActorVfxSpawnDesc BuildCharacterHitVfx(
    std::uint32_t actionId, std::uint8_t hitMode, bool hasOwner,
    std::uint32_t ownerKind, std::uint8_t ownerRaceSex,
    std::uint32_t ownerSerial) noexcept
{
    ActorVfxSpawnDesc desc{};
    if ((actionId != 0xB0000000u && actionId != 0xB0000001u) || hitMode > 1u || !hasOwner)
    {
        return desc;
    }
    if (ownerKind == 15u || ownerKind == 0u)
    {
        desc.kind = 1u;
        desc.ownerSerial = ownerSerial;
        desc.vfxId = (static_cast<std::uint32_t>(ownerRaceSex) << 16) | 0x1000u |
                     (16u * static_cast<std::uint32_t>(hitMode));
    }
    return desc;
}

// sub_00443D10 (.c:168369) — visual equip slot/bone/race-gender compatibility (incl. slots 7..10)
bool CheckCharacterEquipVisualCompat(const CharacterEquipCompatInput& in) noexcept
{
    if (!in.hasVisualTable) return false;
    const bool raceAllowed = (in.actorRaceSex < in.raceSexAllowed.size()) && (in.raceSexAllowed[in.actorRaceSex] == 1u);
    const std::uint8_t t = in.itemEquipSlotType;
    if (!raceAllowed || (t != 5u && t != 7u && t != 9u && t != 10u)) return false;

    const auto matchSlot = [&](std::size_t slot) noexcept -> bool
    {
        return slot < in.slotItemKinds.size() && in.slotItemKinds[slot] == in.itemKind &&
               in.slotTableIds[slot] == in.itemTableId;
    };
    if (in.itemKind == 10u) return matchSlot(7u) || matchSlot(8u);
    if (in.itemKind == 9u) return matchSlot(9u) || matchSlot(10u);
    if (in.itemKind < 9u) return matchSlot(in.targetSlotIndex);
    return false;
}

// sub_00444800 (.c:168687) — character color/scale/alpha multiplier 1.0f init
void InitCharacterColorScaleAlpha(CharacterVisualColorState& state) noexcept
{
    state.colorR.fill(1.0f);
    state.colorG.fill(1.0f);
    state.colorB.fill(1.0f);
    state.scaleAll = 1.0f;
    state.alpha = 1.0f;
    state.scaleX = 1.0f;
    state.dirtyFlag = 0u;
}

// sub_00444760 (.c:168668) — full visual state init
void InitCharacterVisualState(CharacterVisualColorState& state) noexcept
{
    InitCharacterColorScaleAlpha(state);
    state.tintBytes.fill(0u);
    state.blendBytes.fill(0u);
    state.primaryFactor = 1.0f;
    state.dualScale = {1.0f, 1.0f};
    state.tailBuffer.fill(0.0f);
    state.tailBuffer[6] = 1.0f;
    for (auto& acc : state.accessories)
    {
        acc = {-1, 0u, 0u};
    }
    state.postFlag = 0u;
}

// sub_00513DE0 (.c:287113) — actor-to-actor collision eligibility
bool IsActorCollisionEligible(
    const ActorCollisionActorInfo& local, const ActorCollisionActorInfo& target) noexcept
{
    if (!target.valid || target.hasIgnoreFlag0x1000 || local.hasBlockFlag0x200000 || local.moveState == 0xFFu)
    {
        return false;
    }
    const bool validMonster = target.isMonster && (target.monsterPose == 0u || target.monsterPose == 4u);
    if ((local.isLocalAvatar || !validMonster) && !target.isPlayer) return false;
    if (target.isPlayer && target.raceCode == local.raceCode) return false;
    if (target.isDead) return false;

    const float dx = target.position.x - local.position.x;
    const float dy = target.position.y - local.position.y;
    const float dz = target.position.z - local.position.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float minDiam = std::min(local.bboxDiameter, target.bboxDiameter);
    const float maxDiam = std::max(local.bboxDiameter, target.bboxDiameter);
    if (dist <= maxDiam * 0.25f) return false;

    const double localReach = static_cast<double>(local.moveSpeed) * (static_cast<double>(minDiam) * 2.0);
    return static_cast<double>(dist) < localReach * static_cast<double>(target.moveSpeed);
}

// sub_00514030 (.c:287175) — actor-to-actor collision radii (0.75/0.95) push-apart
ActorCollisionResult ResolveActorCollisionPushApart(
    const ActorCollisionActorInfo& local, const ActorCollisionActorInfo& target,
    bool isCameraFollowMode) noexcept
{
    ActorCollisionResult res{};
    if (!IsActorCollisionEligible(local, target)) return res;
    res.eligible = true;

    const float localScale = (local.combatStance == 2u) ? 0.75f : 1.0f;
    float targetScale = 1.0f;
    if (target.isMonster) targetScale = target.monsterScale * 0.94999999f;
    else if (target.combatStance == 2u) targetScale = 0.75f;
    res.localRadiusScale = localScale;
    res.targetRadiusScale = targetScale;

    const float sumR = (local.bboxDiameter * 0.5f) * localScale + (target.bboxDiameter * 0.5f) * targetScale;
    const auto distSqXZ = [](const core::Vec3& a, const core::Vec3& b) noexcept -> float
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return dx * dx + dz * dz;
    };

    if (distSqXZ(local.position, target.position) < sumR * sumR)
    {
        res.overlapped = true;
        if (distSqXZ(local.prevPosition, target.prevPosition) >= sumR * sumR)
        {
            res.resolvedByRollback = true;
            res.triggeredCameraBump = isCameraFollowMode;
        }
    }
    return res;
}

// ===========================================================================
// 3. CWeatherTimetable
// ===========================================================================

// sub_00774940 (.c:569188)
const WeatherTimetableEntry* FindLatestWeatherEntry(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept
{
    return FindBestWeatherEntry(entries, timeOfDaySec, true, false);
}

// sub_00774AC0 (.c:569232)
const WeatherTimetableEntry* FindEarliestWeatherEntry(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept
{
    return FindBestWeatherEntry(entries, timeOfDaySec, false, false);
}

// sub_00774C20 (.c:569270)
bool HasActiveWeatherTransitionBefore(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept
{
    const auto* best = FindBestWeatherEntry(entries, timeOfDaySec, true, true);
    return best != nullptr && best->transitionFlag != 0u;
}

// sub_00774DA0 (.c:569305)
bool FindWeatherTransitionWindow(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec, std::uint8_t weatherType,
    float& outPrevSec, float& outNextSec) noexcept
{
    if (entries.empty()) return false;
    float bestNext = 1000000.0f;
    std::size_t bestIdx = entries.size();
    for (std::size_t i = 0u; i < entries.size(); ++i)
    {
        const WeatherTimetableEntry& e = entries[i];
        if (e.weatherType == weatherType && e.transitionFlag != 0u)
        {
            const float t = static_cast<float>(WeatherEntryTimeSec(e));
            if (t > timeOfDaySec - 50.0f && static_cast<double>(bestNext) > static_cast<double>(t))
            {
                bestNext = t;
                bestIdx = i;
            }
        }
    }
    if (bestIdx >= entries.size()) return false;
    outNextSec = bestNext;

    std::size_t prevIdx = (bestIdx == 0u) ? (entries.size() - 1u) : (bestIdx - 1u);
    std::size_t steps = 0u;
    while (entries[prevIdx].recordId == -1)
    {
        if (++steps >= entries.size()) return false;
        prevIdx = (prevIdx == 0u) ? (entries.size() - 1u) : (prevIdx - 1u);
    }
    outPrevSec = static_cast<float>(WeatherEntryTimeSec(entries[prevIdx]));
    return true;
}

// ===========================================================================
// 4. CTrap / CCrystal / CEventChar / Fixture / UnmannedMiner / CBaseNpc / Misc
// ===========================================================================

// sub_0045AB30 (.c:180535)
TrapRenderResult StepTrapRenderAndScale(const TrapRenderInput& in) noexcept
{
    TrapRenderResult out{};
    out.updatedScale = in.scale;
    if (!in.initialized) return out;
    if ((in.flags & 2u) != 0u && (in.flags & 0x4000u) == 0u)
    {
        if (!in.hasMesh) return out;
        if (in.currentAction == 0x50000001u) out.updatedScale = in.scale - 0.009999999776482582f;
        out.tintedRender = (in.flags & 4u) != 0u;
        if (in.boneSyncSucceeded)
        {
            out.rendered = true;
            out.updatedPostStep = true;
        }
        if (in.currentAction == 0x50000001u || (in.flags & 4u) != 0u)
        {
            out.updatedScale = 1.0f;
            out.restoredScaleToOne = true;
        }
        return out;
    }
    out.updatedPostStep = true;
    return out;
}

// sub_0045B1C0 (.c:180739)
ActorVfxSpawnDesc BuildTrapVfxDescriptor(
    std::uint32_t actionId, std::uint32_t trapTypeId, std::uint8_t trapGrade,
    std::uint32_t targetSerial, const SkillWeaponItemContext& skill,
    bool hasTrapTarget, std::uint32_t trapTargetSerial,
    std::uint32_t trapTargetSubFlag, bool hasPlayerAttackVfx,
    const ActorVfxSpawnDesc& baseAttackVfx) noexcept
{
    if (hasPlayerAttackVfx) return baseAttackVfx;
    ActorVfxSpawnDesc desc{};
    const std::int32_t subcode = MapTrapActionToSubcode(actionId);
    switch (actionId >> 28)
    {
    case 2u: // sub_45B360
        desc.kind = 2u;
        desc.vfxId = EncodeTrapVfxId(trapTypeId, subcode, trapGrade);
        desc.ownerSerial = targetSerial;
        break;
    case 3u:
    case 4u: // sub_45B3D0 / sub_45B4E0
        if (skill.valid)
        {
            constexpr std::array<std::uint32_t, 4> kKindMap{5u, 7u, 5u, 6u};
            desc.kind = kKindMap[std::min<std::size_t>(skill.elementTier, 3u)];
            desc.vfxId = static_cast<std::uint32_t>(
                skill.isForceSkill ? BuildSkillVfxId(actionId, skill) : BuildForceVfxId(actionId, skill));
            desc.hitAttr = skill.hitAttr;
            desc.elementType = skill.skillGroup;
            if (desc.elementType == 4u || desc.elementType == 6u)
            {
                desc.scaleOrSpeed = kTrapSpeedByTier42[std::min<std::size_t>(skill.elementTier, 3u)];
            }
            else if (desc.elementType == 5u)
            {
                desc.scaleOrSpeed = kTrapSpeedByTier15[std::min<std::size_t>(skill.elementTier, 6u)];
            }
        }
        break;
    case 5u:
    case 8u:
    case 9u: // sub_45B2C0 / 45B310 / 45B600
        desc.kind = 2u;
        desc.vfxId = EncodeTrapVfxId(trapTypeId, subcode, trapGrade);
        break;
    case 6u: // sub_45B570
        desc.kind = 2u;
        if (hasTrapTarget)
        {
            desc.vfxId = EncodeTrapVfxId(trapTypeId, subcode, trapGrade);
            desc.targetSerial = trapTargetSerial;
            desc.targetSubFlag = trapTargetSubFlag;
        }
        break;
    default:
        break;
    }
    return desc;
}

// sub_0045C6F0 (.c:181473)
TrapStateTransitionResult HandleTrapStateTransition(std::uint32_t flags, std::uint32_t actionId) noexcept
{
    TrapStateTransitionResult out{};
    out.flags = flags;
    switch (actionId)
    {
    case 0x80000000u:
    case 0x90000006u:
        out.flags &= ~256u;
        out.soundActionId = actionId;
        out.playedSound = true;
        break;
    case 0x90000005u:
        out.soundActionId = actionId;
        out.playedSound = true;
        break;
    default:
        break;
    }
    return out;
}

// sub_0045CB20 (.c:181619)
std::uint8_t GetTrapDominantElement(std::span<const std::uint8_t, 5> elements) noexcept
{
    return FindFirstNonzeroElement(elements);
}

// sub_0045D770 (.c:182033)
CrystalStateTransitionResult HandleCrystalStateTransition(std::uint32_t flags, std::uint32_t actionId) noexcept
{
    CrystalStateTransitionResult out{};
    out.flags = flags;
    switch (actionId)
    {
    case 0x20000001u: out.flags |= 256u; out.setFlag = true; break;
    case 0x50000001u: out.flags |= 4u; out.setFlag = true; break;
    case 0x80000001u: out.flags &= ~256u; out.clearedFlag = true; break;
    default: break;
    }
    return out;
}

// sub_0045D4A0 (.c:181936)
EventCharTickResult StepEventCharTick(const EventCharTickInput& in) noexcept
{
    EventCharTickResult out{};
    out.posY = in.posY;
    out.lastFollowMoveSec = in.lastFollowMoveSec;
    out.attachedVfxHandle = in.attachedVfxHandle;

    if (in.actorType == 5u && in.currentAction == 0x50000001u)
    {
        if (in.isType1 && !in.flag4565) out.posY -= 2.0f * in.dtSeconds;
        if (in.currentTimeMs - in.actionStartMs >= 0x7D0u) out.addedFlags |= 0x80000000u;
    }
    else if (in.actorType == 8u && !in.animPlaying)
    {
        if (in.currentAction == 0x80000000u) out.triggeredAction = 0x10000000u;
        else if (in.currentAction == 0x80000001u) out.addedFlags |= 0x80000000u;
    }

    if (in.hasFollowTarget && in.currentAction != 0x10000001u &&
        (in.currentTimeSec - in.lastFollowMoveSec) > 0.02f)
    {
        out.issuedMoveToTarget = true;
        out.lastFollowMoveSec = in.currentTimeSec;
    }
    if (in.attachedVfxHandle != -1 && (in.flags & 0x20000u) != 0u)
    {
        out.attachedVfxHandle = -1;
        out.clearedAttachedVfx = true;
    }
    return out;
}

// sub_0045DCA0 (.c:182201)
EventCharModeResult SetEventCharActiveMode(const EventCharModeInput& in) noexcept
{
    EventCharModeResult out{};
    out.attachedVfxHandle = in.attachedVfxHandle;
    if (in.isDead) return out;
    out.applied = true;
    out.activeFlag4565 = in.mode;
    if (in.mode == 0u)
    {
        out.resetBoneBlend = true;
        out.enabledRender = true;
    }
    else if (in.mode == 1u)
    {
        out.triggeredAction = in.isKind5Or6 ? 0x80000001u : 0x50000001u;
    }
    if (in.attachedVfxHandle != -1) out.attachedVfxHandle = -1;
    return out;
}

// sub_0045AA20 (.c:180507)
void InitBaseNpcDefaults(BaseNpcInitState& state) noexcept
{
    state.meshPtr = 0u;
    state.recordPtr = 0u;
    state.variantFlag = 0u;
    state.actorKind = 2u;
    state.dialogId = 0u;
    state.effectApplied = 0u;
    state.subSlots.fill(0u);
    state.postFlag = 0u;
}

// sub_004427A0 (.c:167726) & sub_00442800 (.c:167741)
float GetCharacterMoveSpeedByMode(std::span<const float, 3> modeSpeeds, std::uint8_t mode) noexcept
{
    return (mode <= 2u) ? modeSpeeds[mode] : 0.0f;
}

float GetCharacterCurrentMoveSpeed(std::span<const float, 3> modeSpeeds, std::uint8_t currentMode) noexcept
{
    return GetCharacterMoveSpeedByMode(modeSpeeds, currentMode);
}

// sub_0044E430 (.c:173914)
std::uint8_t GetFixtureDominantElement(std::span<const std::uint8_t, 5> elements) noexcept
{
    return FindFirstNonzeroElement(elements);
}

// sub_0044E490 (.c:173927)
FixtureTransitionResult HandleFixtureStateTransition(
    std::uint32_t currentMode, std::uint32_t flags, std::uint32_t actionId) noexcept
{
    FixtureTransitionResult out{};
    out.mode = currentMode;
    out.flags = flags;
    switch (actionId)
    {
    case 0x80000000u: out.mode = 2u; out.flags &= ~256u; out.soundActionId = actionId; out.handled = true; break;
    case 0x90000005u: out.mode = 1u; out.soundActionId = actionId; out.handled = true; break;
    case 0x90000006u: out.mode = 4u; out.flags &= ~256u; out.soundActionId = actionId; out.handled = true; break;
    default: break;
    }
    return out;
}

// sub_0044E560 (.c:173950)
std::int32_t MapFixtureActionToAnimIndex(std::uint32_t actionId) noexcept
{
    return MapTrapActionToSubcode(actionId);
}

// sub_0044EA60 (.c:174142)
UnmannedMinerTickResult StepUnmannedMinerTick(const UnmannedMinerTickInput& in) noexcept
{
    UnmannedMinerTickResult out{};
    out.miningTimerStartSec = in.miningTimerStartSec;
    if (in.currentAction == 0x90000005u)
    {
        if (out.miningTimerStartSec == 0.0f) out.miningTimerStartSec = in.currentTimeSec;
        const float elapsed = in.currentTimeSec - out.miningTimerStartSec;
        const auto elapsedMs = static_cast<std::uint32_t>(elapsed >= 0.0f ? elapsed : 0.0f) * 1000u;
        if (elapsedMs >= in.miningDurationMs)
        {
            out.nextAction = 0x80000000u;
            out.triggeredAction = true;
            out.miningTimerStartSec = 0.0f;
        }
    }
    if (in.currentAction == 0x60000001u && !in.animPlaying && (in.hasBattery0 || in.hasBattery1))
    {
        out.nextAction = 0x20000001u;
        out.triggeredAction = true;
    }
    if (in.currentAction == 0x20000001u && !in.animPlaying)
    {
        out.nextAction = 0x20000001u;
        out.triggeredAction = true;
    }
    return out;
}

// sub_00433C80 (.c:159289) & sub_00433DC0 (.c:159325)
bool RemoveNameFromFilterList(NameFilterList& list, std::string_view name) noexcept
{
    if (name.empty()) return false;
    std::uint8_t foundIdx = 0u;
    bool found = false;
    for (std::uint8_t i = 0u; i < list.count && i < kMaxFilterListEntries; ++i)
    {
        if (list.entries[i] == name)
        {
            foundIdx = i;
            found = true;
            break;
        }
    }
    if (!found) return false;
    list.entries[foundIdx].clear();
    if (foundIdx != list.count - 1u)
    {
        list.entries[foundIdx] = std::move(list.entries[list.count - 1u]);
        list.entries[list.count - 1u].clear();
    }
    --list.count;
    return true;
}

bool ContainsNameInFilterList(const NameFilterList& list, std::string_view name) noexcept
{
    for (std::uint8_t i = 0u; i < list.count && i < kMaxFilterListEntries; ++i)
    {
        if (list.entries[i] == name) return true;
    }
    return false;
}

// sub_005C0D40 (.c:372840)
std::size_t ApplyVfxTargetImpact(std::span<QueuedVfxEntry> targetSfEntries) noexcept
{
    std::size_t applied = 0u;
    for (QueuedVfxEntry& e : targetSfEntries)
    {
        if (e.targetExists)
        {
            e.markedImpact = true;
            ++applied;
        }
    }
    return applied;
}

// sub_005C09C0 (.c:372711)
std::size_t FilterActiveVfxQueue(std::vector<QueuedVfxEntry>& queue)
{
    if (queue.empty()) return 0u;
    std::size_t removedCount = 0u;
    std::vector<QueuedVfxEntry> kept;
    kept.reserve(queue.size());
    for (QueuedVfxEntry& entry : queue)
    {
        bool keep = IsVfxEntryActive(entry);
        if (keep && entry.targetExists)
        {
            if (!entry.targetHasActiveSf && !entry.targetIsKind9) keep = false;
            else if (entry.elementType == 4u || entry.elementType == 5u || entry.elementType == 6u) entry.triggeredAreaNotify = true;
            else entry.markedImpact = true;
        }
        if (keep) kept.push_back(std::move(entry));
        else ++removedCount;
    }
    queue = std::move(kept);
    return removedCount;
}

// sub_005DA480 (.c:386075)
TutorialGuideStepResult StepTutorialGuidePrompt(
    TutorialGuideState& state, std::uint8_t level, std::uint8_t subVal, std::uint8_t windowVal,
    bool raceConditionReady, bool specialGuideFlag, bool subWindowAllowed)
{
    TutorialGuideStepResult out{};
    out.nextIndex = state.currentIndex;
    if (state.playerRace >= 3u) return out;
    const auto& list = state.raceGuides[state.playerRace];
    if (list.empty() || state.currentIndex >= list.size()) return out;
    const TutorialGuideEntry& entry = list[state.currentIndex];
    if (!GuideMatchesPrompt(entry, level, subVal, windowVal)) return out;

    out.triggered = true;
    if (raceConditionReady)
    {
        out.soundId = entry.soundIdRace;
        out.chatMessage = entry.messageRace;
    }
    else
    {
        const std::int32_t s1 = entry.soundIdCommon;
        if (s1 == 8 || s1 == 13 || (s1 > 9 && s1 < 12))
        {
            if (specialGuideFlag) out.soundId = s1;
        }
        else if (subWindowAllowed)
        {
            out.soundId = s1;
        }
        out.chatMessage = entry.messageCommon;
    }
    state.currentIndex = (state.currentIndex + 1u) % static_cast<std::uint32_t>(list.size());
    out.nextIndex = state.currentIndex;
    return out;
}

// sub_005DA630 (.c:386144)
bool SyncTutorialGuideIndexByLevel(TutorialGuideState& state, std::uint8_t level,
                                   std::uint8_t subVal) noexcept
{
    if (state.playerRace >= 3u) return false;
    const auto& list = state.raceGuides[state.playerRace];
    const std::size_t count = list.size();
    if (count == 0u) return false;
    std::size_t prev = count - 1u;
    for (std::size_t i = 0u; i < count; ++i)
    {
        if (GuideStartGreaterEq(list[i], level, subVal) && GuideEndLessThan(list[prev], level, subVal))
        {
            state.currentIndex = static_cast<std::uint32_t>(i);
            return true;
        }
        prev = (prev + 1u) % count;
    }
    return false;
}

// sub_0044E750 (.c:174028)
std::int32_t ResolveFixtureOrMinerAnimSlot(std::uint32_t actionId) noexcept
{
    switch (actionId)
    {
        case 0x50000000u: return 0;
        case 0x80000000u: return 1;
        case 0x60000000u: return 2;
        case 0x60000001u: return 3;
        case 0x60000005u: return 4;
        case 0x20000001u: return 5;
        case 0x90000005u: return 8;
        case 0x90000006u: return 9;  // -1879048186
        case 0x20000000u: return 12;
        case 0x60000006u: return 13;
        default:          return -1;
    }
}

// sub_005E18A0 (.c:389223)
bool HasQuestSlotType15(std::span<const std::uint8_t, 3> slotTypes) noexcept
{
    return std::any_of(slotTypes.begin(), slotTypes.end(), [](std::uint8_t t) noexcept { return t == 15u; });
}
} // namespace synaptix::world
