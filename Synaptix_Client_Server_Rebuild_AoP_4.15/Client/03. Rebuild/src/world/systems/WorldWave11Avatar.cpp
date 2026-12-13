#include "world/WorldWave11Avatar.h"

#include <algorithm>
#include <cmath>

namespace synaptix::world
{
namespace
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;

[[nodiscard]] bool AabbIntersects(const SpatialAabb& a, const SpatialAabb& b) noexcept
{
    // sub_008A45C0 (.c:719935)
    return b.max.x >= a.min.x && a.max.x >= b.min.x &&
           b.max.y >= a.min.y && a.max.y >= b.min.y &&
           b.max.z >= a.min.z && a.max.z >= b.min.z;
}

[[nodiscard]] float Distance3D(const core::Vec3& a, const core::Vec3& b) noexcept
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float dz = b.z - a.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
} // namespace

// ---------------------------------------------------------------------------
// 1. CAvatar spatial rear check & 20.0u knockback
// ---------------------------------------------------------------------------
SpatialRearCheckResult EvaluateSpatialActorRearCheck(const SpatialRearCheckInput& input) noexcept
{
    // sub_00409A50 (.c:136168)
    SpatialRearCheckResult out{};
    const SpatialNodeCandidate* matched = nullptr;
    for (std::size_t i = 0; i < input.candidates.size(); ++i)
    {
        const SpatialNodeCandidate& cand = input.candidates[i];
        if (!cand.enabled)
        {
            continue;
        }
        const float extent = cand.radius * input.radiusScale;
        const core::Vec3 min{cand.position.x - extent, cand.position.y - extent, cand.position.z - extent};
        const core::Vec3 max{cand.position.x + extent, cand.position.y + extent, cand.position.z + extent};
        if (AabbIntersects(input.primaryBox, SpatialAabb{min, max}))
        {
            matched = &cand;
            out.matchedIndex = static_cast<std::int32_t>(i);
            break;
        }
    }

    if (!matched)
    {
        out.result = -1;
        return out;
    }

    const float extent = matched->radius * input.radiusScale;
    const SpatialAabb matchedBox{
        {matched->position.x - extent, matched->position.y - extent, matched->position.z - extent},
        {matched->position.x + extent, matched->position.y + extent, matched->position.z + extent}};
    if (kAvatarRearCheckThreshold > input.threshold)
    {
        out.result = AabbIntersects(input.secondaryBox, matchedBox) ? 1 : 0;
        return out;
    }

    const float yawDelta = std::fabs(input.attackYawDeg - matched->yawDeg);
    out.yawDeltaDeg = yawDelta;
    out.result = (yawDelta > kAvatarRearArcMinDeg && yawDelta < kAvatarRearArcMaxDeg) ? 1 : 0;
    return out;
}

AvatarKnockbackResult ComputeAvatarKnockbackStep(const AvatarKnockbackInput& input) noexcept
{
    // sub_0040EF30 (.c:139397)
    AvatarKnockbackResult out{};
    core::Vec3 dest = input.avatarPos;

    const bool samePos = (input.avatarPos.x == input.targetMovePos.x &&
                          input.avatarPos.y == input.targetMovePos.y &&
                          input.avatarPos.z == input.targetMovePos.z);
    if (samePos)
    {
        if (input.worldMoveBlocked)
        {
            out.cancelledMovement = true;
            return out;
        }
        const float rad = input.yawDeg * kDegToRad;
        dest.x += std::sin(rad) * kAvatarKnockbackStepDistance;
        dest.z += std::cos(rad) * kAvatarKnockbackStepDistance;
    }
    else
    {
        const float dx = input.targetMovePos.x - input.avatarPos.x;
        const float dy = input.targetMovePos.y - input.avatarPos.y;
        const float dz = input.targetMovePos.z - input.avatarPos.z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len > 1.0e-6f)
        {
            const float scale = kAvatarKnockbackStepDistance / len;
            dest.x = input.avatarPos.x + dx * scale;
            dest.y = input.avatarPos.y + dy * scale;
            dest.z = input.avatarPos.z + dz * scale;
        }
    }

    out.destination = dest;
    if (input.hasBlockingState2)
    {
        out.cancelledMovement = true;
        return out;
    }

    if (!input.destinationBlocked)
    {
        out.issuedMoveTo = true;
    }
    return out;
}

// ---------------------------------------------------------------------------
// 2. CAvatar combat/peace mode & class slot system
// ---------------------------------------------------------------------------
CombatModeToggleResult EvaluateCombatModeToggle(const CombatModeToggleInput& input) noexcept
{
    // sub_004101C0 (.c:140067)
    CombatModeToggleResult out{};
    if (input.mountState == 2u)
    {
        return out;
    }
    if (!input.canAct)
    {
        out.errorCode = kW11MsgCannotActMode;
        return out;
    }

    if (input.targetMode == 1u)
    {
        out.applied = true;
        out.enteredCombat = true;
    }
    else if (input.targetMode == 0u)
    {
        const bool atkGate = (input.lastAttackSec != 0.0f &&
                              (input.nowSeconds - input.lastAttackSec) < kAvatarPeaceCombatCooldownSec);
        const bool sfGate = (input.lastSkillSec != 0.0f &&
                             (input.nowSeconds - input.lastSkillSec) < kAvatarPeaceSkillCooldownSec);
        if (atkGate || sfGate)
        {
            out.errorCode = kW11MsgPeaceCooldownActive;
            return out;
        }
        out.applied = true;
        out.enteredPeace = true;
        out.resetTimers = true;
    }

    if (input.avatarStateFlags == 1u || input.avatarStateFlags == 0x70000004u)
    {
        out.broadcastedPacket = true;
    }
    return out;
}

void SetAvatarClassSlot(AvatarClassSlots& state, std::uint8_t slotIndex, std::int32_t classId,
                        std::uint8_t classType, std::uint8_t maxTier) noexcept
{
    // sub_00410D80 (.c:140510)
    if (slotIndex >= 4u)
    {
        return;
    }
    state.slots[slotIndex] = classId;
    state.slotClassTypes[slotIndex] = classType;
    state.slotMaxTiers[slotIndex] = maxTier;
}

std::uint8_t CountPromotedClassSlots(const AvatarClassSlots& state) noexcept
{
    // sub_00410FF0 (.c:140618)
    std::uint8_t count = 0u;
    for (std::size_t i = 1; i < 4; ++i)
    {
        if (state.slots[i] != -1)
        {
            ++count;
        }
    }
    return count;
}

bool HasAvatarClassId(const AvatarClassSlots& state, std::int32_t classId) noexcept
{
    // sub_00411260 (.c:140706)
    for (const std::int32_t id : state.slots)
    {
        if (id == classId)
        {
            return true;
        }
    }
    return false;
}

std::uint32_t ResolveClassTierErrorCode(std::uint32_t requiredClassTier) noexcept
{
    // sub_0041C5A0 (.c:146857)
    switch (requiredClassTier)
    {
    case 8u: return kW11MsgClassTier8Req;
    case 9u: return kW11MsgClassTier9Req;
    case 10u: return kW11MsgClassTier10Req;
    default: return 0u;
    }
}

bool CheckPromotionTierAvailable(const AvatarClassSlots& state, std::uint32_t& outErrorCode) noexcept
{
    // sub_0041D490 (.c:147442)
    outErrorCode = 0u;
    std::uint8_t maxTier = 0u;
    for (std::size_t i = 0; i < 4; ++i)
    {
        if (state.slots[i] != -1 && state.slotMaxTiers[i] > maxTier)
        {
            maxTier = state.slotMaxTiers[i];
        }
    }
    if (state.usedPromotions < maxTier) { return true; }
    outErrorCode = kW11MsgPromoTierFull;
    return false;
}

bool CheckSpecialistClassGate(const AvatarClassSlots& state, std::uint32_t itemEquipKind,
                              std::uint32_t& outErrorCode) noexcept
{
    // sub_0041D550 (.c:147472)
    outErrorCode = 0u;
    if (!state.classEquipAllowed || state.slots[0] == -1)
    {
        outErrorCode = kW11MsgUnitKeyClassMismatch;
        return false;
    }
    const bool isSpecialist = (state.slotClassTypes[0] == 3u);
    const bool allowed = (itemEquipKind < 4u) ? !isSpecialist : isSpecialist;
    if (!allowed) { outErrorCode = kW11MsgUnitKeyClassMismatch; }
    return allowed;
}

// ---------------------------------------------------------------------------
// 3. CAvatar attack/SF cast orchestrator, target masks, cooldown & GCD
// ---------------------------------------------------------------------------
std::int8_t MapHotbarCastCategory(std::uint8_t inputCategory) noexcept
{
    // sub_004115C0 (.c:140839)
    switch (inputCategory)
    {
    case 0u: return 5;
    case 1u: return 1;
    case 2u: return 2;
    case 3u: return 3;
    case 4u: return 4;
    default: return -1;
    }
}

SfTargetMaskResult EvaluateSfPreCastAndTargetMask(const SfTargetMaskInput& input) noexcept
{
    // sub_004121B0 (.c:141285), sub_004123D0 (.c:141349), sub_00412A70 (.c:141588),
    // sub_00412D30 (.c:141669), sub_00412DC0 (.c:141701)
    SfTargetMaskResult out{};
    if (!input.isValidSfCategory && input.sfCategory != 3u)
    {
        out.errorCode = kW11MsgInvalidSfCategory;
        return out;
    }
    if (input.isFriendlySupportOnly && input.hasTarget && !input.targetIsMonsterOrTower && !input.targetAllowedByFaction)
    {
        out.errorCode = kW11MsgSfFriendlyOnly;
        return out;
    }
    if (input.sfTargetMaskZero)
    {
        out.errorCode = kW11MsgSfTargetMaskZero;
        return out;
    }
    if (input.requiresSiegeMode && !input.inSiegeMode)
    {
        out.errorCode = kW11MsgSiegeSfRequired;
        return out;
    }
    if (input.inSiegeMode)
    {
        const bool siegeAmmoOk = (input.siegeSubMode == 0u && input.sfEffectId == 266476u) ||
                                 (input.siegeSubMode == 1u && input.sfEffectId == 266479u);
        if (!siegeAmmoOk)
        {
            out.errorCode = kW11MsgSiegeAmmoMismatch;
            return out;
        }
    }
    if (input.isStealthBlockedSf && input.isStealthedOrHidden)
    {
        out.errorCode = kW11MsgStealthCastBlocked;
        return out;
    }
    if (input.hasTarget && !input.targetIsAlive && !input.isReviveSf)
    {
        return out;
    }
    if (input.hasTarget && !input.targetAllowedByFaction)
    {
        return out;
    }

    if (input.maskSelfPos)
    {
        out.allowed = true;
        out.usedSelfPos = true;
        out.resolvedCastPos = input.avatarPos;
        return out;
    }
    if (input.maskAoeTerrain)
    {
        // sub_00412D30 (.c:141669)
        out.allowed = true;
        out.usedTerrainAoe = true;
        out.resolvedCastPos = input.hasTarget ? input.targetPos : input.terrainPickPos;
        return out;
    }
    if (!input.hasTarget)
    {
        // sub_00412DC0 (.c:141701)
        out.moveTowardTerrain = true;
        out.resolvedCastPos = input.terrainPickPos;
        return out;
    }

    out.resolvedCastPos = input.targetPos;
    if (input.maskMonster && input.targetIsMonsterOrTower)
    {
        out.allowed = true;
        return out;
    }
    if ((input.maskFriendly || input.maskHostile) && input.targetIsPlayerOrSelf)
    {
        out.allowed = true;
        return out;
    }
    out.errorCode = kW11MsgInvalidTargetMask;
    return out;
}

SfCooldownGateResult EvaluateSfCooldownAndBuffGate(const SfCooldownGateInput& input) noexcept
{
    // sub_00413B40 (.c:142240), sub_00413C30 (.c:142271),
    // sub_00413D50 (.c:142317), sub_004141D0 (.c:142496)
    SfCooldownGateResult out{};
    if (input.actionType == 3u || input.actionType == 4u)
    {
        const std::uint32_t elapsed = input.nowMs - input.lastNormalAttackMs;
        out.gateState = (elapsed < input.lastNormalDelayMs) ? 0 : 1;
    }
    else
    {
        const std::uint32_t itemElapsed = input.nowMs - input.lastSfItemCastMs;
        if (itemElapsed < input.sfItemDelayMs)
        {
            out.gateState = -1;
        }
        else if (input.sfQueueBusy || input.sameSfLocked)
        {
            out.gateState = 0;
        }
        else
        {
            const std::uint32_t gcdElapsed = input.nowMs - input.lastSkillMs;
            out.gateState = (gcdElapsed < kAvatarGcdBaseMs) ? 0 : 1;
        }
    }

    if (out.gateState < 1 && !input.gmBypass)
    {
        out.errorCode = (out.gateState == -1) ? kW11MsgSfCooldownNotReady : kW11MsgSfGlobalDelayBusy;
        return out;
    }

    // sub_00413C30 (.c:142271): buff/debuff duration overwrite threshold (< total / 10)
    if (input.isBuffOrDebuff && input.isPlayerTarget && !input.gmBypass)
    {
        if (input.activeRemainingDurationMs >= (input.newSfTotalDurationMs / 10u))
        {
            out.allowed = false;
            out.errorCode = kW11MsgSfStrongerBuffActive;
            return out;
        }
    }

    out.allowed = true;
    return out;
}

SfPostCastResult EvaluateSfPostCastContinuation(const SfPostCastInput& input) noexcept
{
    // sub_004128E0 (.c:141526)
    SfPostCastResult out{};
    if (!input.isForceCategory && input.autoAttackEnabled && input.targetMatchesLastAuto)
    {
        const bool inRange = !input.hasRangeCheck || (Distance3D(input.avatarPos, input.targetPos) <= input.effectiveRange);
        out.continueAutoAttack = inRange;
    }
    out.clearedCastQueue = true;
    out.resetAutoSkillFlags = input.isAutoSkillCast;
    return out;
}

void CommitSfCastCooldown(SfCastTimestamps& state, std::uint32_t nowMs, std::uint8_t actionType,
                          std::uint32_t computedDelayMs, bool resetTargetCacheOnType21) noexcept
{
    // sub_00413D50 (.c:142317)
    if (resetTargetCacheOnType21)
    {
        state.clearedTargetCache = true;
    }
    if (actionType == 3u)
    {
        state.lastNormalAttackMs = nowMs;
        state.lastNormalDelayMs = computedDelayMs;
    }
    else
    {
        state.lastSkillMs = nowMs;
        state.lastSkillDelayMs = computedDelayMs;
    }
    state.lastSfItemCastMs = nowMs;
}

NormalAttackCheckResult EvaluateNormalAttackCheck(const NormalAttackCheckInput& input) noexcept
{
    // sub_00411B60 (.c:141058), sub_00411EA0 (.c:141173)
    NormalAttackCheckResult out{};
    if (!input.hasTarget)
    {
        out.status = 1;
        out.errorCode = kW11MsgInvalidNormalTarget;
        return out;
    }
    if (!input.targetIsAlive || !input.inCombatMode || !input.canAct)
    {
        out.status = 1;
        return out;
    }
    if (!input.targetIsMonster && !input.freePvpEnabled)
    {
        out.status = 1;
        out.errorCode = kW11MsgCannotAttackTarget;
        return out;
    }

    const float dist = Distance3D(input.avatarPos, input.targetPos);
    if (input.hasSiegeKit)
    {
        if (dist < input.siegeMinRange || dist > input.attackRange)
        {
            out.status = 1;
            out.errorCode = kW11MsgOutOfSiegeRange;
            return out;
        }
    }
    else if (dist >= input.attackRange)
    {
        out.status = 0;
        out.approachDist = dist - input.attackRange + 2.0f;
        return out;
    }

    if (std::fabs(input.avatarPos.y - input.targetPos.y) >= input.attackRange || !input.cooldownReady)
    {
        out.status = 1;
        return out;
    }
    out.status = 2;
    return out;
}

// ---------------------------------------------------------------------------
// 4. Ranged ammo, MAU mount, anim selector, defense/evasion/absorb/PT, equip
// ---------------------------------------------------------------------------
RangedAmmoCompatResult EvaluateRangedAmmoCompat(const RangedAmmoCompatInput& input) noexcept
{
    // sub_00415320 (.c:143016)
    RangedAmmoCompatResult out{};
    if (!input.hasWeapon)
    {
        out.allowed = true;
        return out;
    }
    if (!input.raceCompatible)
    {
        return out;
    }
    if (!input.weaponRequiresAmmo)
    {
        out.allowed = true;
        return out;
    }

    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto& slot = input.ammoSlots[i];
        const bool specialWeapon = (input.weaponItemCode == kSpecialLauncherItemCode);
        if (!slot.present || slot.ammoSubtype != 20u || specialWeapon)
        {
            if (specialWeapon && slot.present && slot.ammoSubtype != 20u)
            {
                if (i == 1)
                {
                    out.errorCode = kW11MsgLauncherAmmoSlot13;
                }
            }
            else if (slot.present && slot.compatibleWithWeapon)
            {
                out.allowed = true;
                out.selectedSlot = static_cast<std::uint8_t>(12u + i);
                out.selectedAmmoSerial = slot.itemSerial;
                return out;
            }
        }
    }

    if (out.errorCode == 0u)
    {
        out.errorCode = kW11MsgAmmoIncompatible;
    }
    return out;
}

MauMountGateResult EvaluateMauMountGate(const MauMountGateInput& input) noexcept
{
    // sub_00415510 (.c:143095)
    MauMountGateResult out{};
    if (!input.hasUnitKey || !input.unitKeyValid)
    {
        out.errorCode = input.keyErrorCode;
        return out;
    }
    if (input.avatarDalant < input.requiredFee)
    {
        out.errorCode = kW11MsgMauInsufficientFee;
        return out;
    }
    if (input.pilotGrade < 3u && !input.hasLicenseBypass)
    {
        return out;
    }
    if (input.unitMaxHp == 0u || (static_cast<float>(input.unitHp) / static_cast<float>(input.unitMaxHp)) < 0.30f)
    {
        out.errorCode = kW11MsgMauLowDurability;
        return out;
    }
    out.allowed = true;
    return out;
}

std::uint8_t SelectAvatarAttackAnimIndex(bool hasTargetPlayer, bool hasOverride,
                                         std::uint8_t overrideIndex, int roll0To99) noexcept
{
    // sub_00415680 (.c:143161)
    if (!hasTargetPlayer)
    {
        return 0u;
    }
    if (hasOverride)
    {
        return overrideIndex;
    }
    static constexpr std::array<int, 5> kThresholds{23, 45, 63, 80, 100};
    const int clampedRoll = std::clamp(roll0To99, 0, 99);
    for (std::size_t i = 0; i < kThresholds.size(); ++i)
    {
        if (clampedRoll <= kThresholds[i])
        {
            return static_cast<std::uint8_t>(i);
        }
    }
    return 0u;
}

bool CheckWildcardOrListMatch(bool wildcardFlag, std::span<const std::uint8_t> allowedValues,
                              std::uint8_t candidate) noexcept
{
    // sub_00416580 (.c:143736)
    if (wildcardFlag)
    {
        return true;
    }
    for (const std::uint8_t v : allowedValues)
    {
        if (v == candidate)
        {
            return true;
        }
    }
    return false;
}

std::uint32_t ComputeAvatarTotalDefense(const AvatarDefenseStatsInput& input) noexcept
{
    // sub_0041A210 (.c:145836)
    double def = 0.0;
    if (input.isPlayerOrMonster)
    {
        def = static_cast<double>(input.baseDefense);
    }
    else
    {
        const double unitBase = static_cast<double>(input.unitBaseDefense);
        def = input.hasPromoDefBonus ? (unitBase + unitBase + static_cast<double>(input.unitDefBonus))
                                     : (unitBase + static_cast<double>(input.unitDefBonus));
    }
    if (input.hasDefenseMultiplierBuff)
    {
        def *= 1.5;
    }
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(def));
}

float ComputeArmorEvasion(const std::array<float, 5>& slotEvasion) noexcept
{
    // sub_0041A360 (.c:145870)
    static constexpr std::array<float, 5> kWeights{0.23f, 0.22f, 0.18f, 0.17f, 0.20f};
    float weighted = 0.0f;
    for (std::size_t i = 0; i < 5; ++i)
    {
        weighted += slotEvasion[i] * kWeights[i];
    }
    return weighted * 10.0f;
}

float ComputeArmorAbsorb(const std::array<float, 5>& slotAbsorb) noexcept
{
    // sub_0041A480 (.c:145913)
    static constexpr std::array<float, 5> kWeights{0.23f, 0.22f, 0.18f, 0.17f, 0.20f};
    float weighted = 0.0f;
    for (std::size_t i = 0; i < 5; ++i)
    {
        weighted += slotAbsorb[i] * kWeights[i];
    }
    if (weighted == 0.0f)
    {
        return 0.0f;
    }
    const float inv = 100.0f / weighted;
    return static_cast<float>(static_cast<int>(inv + 0.5f));
}

std::uint8_t ComputeMaxPtCap(const AvatarClassSlots& classes, std::span<const std::uint8_t> perClassMaxPt,
                             bool hasDoublePromoSameBase) noexcept
{
    // sub_0041BEC0 (.c:146594)
    std::uint8_t maxPt = 0u;
    for (std::size_t i = 0; i < 4; ++i)
    {
        if (classes.slots[i] != -1 && i < perClassMaxPt.size())
        {
            maxPt = std::max(maxPt, perClassMaxPt[i]);
        }
    }
    if (hasDoublePromoSameBase)
    {
        maxPt = static_cast<std::uint8_t>(static_cast<double>(maxPt) * 1.1);
    }
    return std::min(maxPt, kMaxAvatarPtCap);
}

bool CheckAvatarRaceCompat(std::uint32_t itemRaceMask, std::span<const std::uint8_t, 5> compatRow) noexcept
{
    // sub_0041C6D0 (.c:146917)
    const std::uint8_t maskRaceByte = static_cast<std::uint8_t>((itemRaceMask & 0x0FF00000u) >> 20u);
    for (const std::uint8_t entry : compatRow)
    {
        if (entry == maskRaceByte)
        {
            return true;
        }
    }
    return false;
}

bool CheckSpecialUse0x16Or0x17(bool isType0x16, bool isDeadOrFalling, bool siegeRestricted,
                               std::uint8_t pvpMode, std::uint32_t avatarLevel,
                               std::uint32_t requiredLevel, std::uint32_t& outErrorCode) noexcept
{
    // sub_0041C990 (.c:146997)
    outErrorCode = 0u;
    if (isDeadOrFalling)
    {
        outErrorCode = kW11MsgUseDeadOrFalling;
        return false;
    }
    if (siegeRestricted)
    {
        outErrorCode = kW11MsgUseBattleBlocked;
        return false;
    }
    if (pvpMode == 1u)
    {
        outErrorCode = kW11MsgUseChaosBlocked;
        return false;
    }
    if (!isType0x16)
    {
        return true;
    }
    if (avatarLevel >= requiredLevel)
    {
        return true;
    }
    outErrorCode = kW11MsgScrollLevelTooLow;
    return false;
}

bool CheckUnitKeyEligibility(bool hasClassFlag2, bool keyGradeGe4, std::uint8_t baseClassType,
                             std::uint32_t unitPt, std::uint32_t requiredPt,
                             std::uint32_t keyLevel, std::uint32_t avatarLevel,
                             std::uint32_t& outErrorCode) noexcept
{
    // sub_0041CD90 (.c:147176)
    outErrorCode = 0u;
    if (!hasClassFlag2 || (keyGradeGe4 && baseClassType != 3u) || (!keyGradeGe4 && baseClassType == 3u))
    {
        outErrorCode = kW11MsgUnitKeyClassMismatch;
        return false;
    }
    bool passed = true;
    if (unitPt < requiredPt)
    {
        outErrorCode = kW11MsgUnitKeyPtTooLow;
        passed = false;
    }
    if (keyLevel > 50u && static_cast<std::int32_t>(keyLevel - avatarLevel) >= 2)
    {
        outErrorCode = kW11MsgUnitKeyLevelGap;
        return false;
    }
    return passed;
}

bool CheckPotionUseGate(const EquipAndUseChecksInput& input, std::uint32_t& outErrorCode) noexcept
{
    // sub_0041CF30 (.c:147226), sub_0041D040 (.c:147262)
    outErrorCode = 0u;
    if (input.potionTargetBlocked)
    {
        outErrorCode = kW11MsgPotionPartyBlocked;
        return false;
    }
    if (input.potionRecoveryFlagBlocked)
    {
        outErrorCode = kW11MsgPotionRecoveryBlocked;
        return false;
    }
    if (input.potionCooldownActive)
    {
        outErrorCode = kW11MsgPotionCooldownActive;
        return false;
    }
    if (!input.potionReqPassed)
    {
        if (input.potionIsAnimusType)
        {
            outErrorCode = input.potionHasActiveAnimus ? kW11MsgAnimusEffectReq : kW11MsgAnimusHpFull;
        }
        else
        {
            outErrorCode = kW11MsgPotionReqFailed;
        }
        return false;
    }
    return true;
}

bool CheckTwoHandAndShieldConflict(const EquipAndUseChecksInput& input, std::uint32_t& outErrorCode) noexcept
{
    // sub_0041D660 (.c:147517)
    outErrorCode = 0u;
    if (input.equipWeaponSlot6)
    {
        if ((input.weaponSubtype == 3u || input.weaponSubtype == 4u) && input.hasShieldEquipped)
        {
            outErrorCode = kW11MsgTwoHandShieldConflict;
            return false;
        }
    }
    else if (input.equipShieldSlot7)
    {
        if (input.hasWeaponEquipped && (input.equippedWeaponSubtype == 3u || input.equippedWeaponSubtype == 4u))
        {
            outErrorCode = kW11MsgShieldTwoHandConflict;
            return false;
        }
        if (input.shieldBlockedByDebuff6)
        {
            return false;
        }
    }
    return true;
}

StealthStateResult EvaluateStealthModeTransition(std::int32_t stealthGrade, std::uint8_t currentMode,
                                                 std::uint8_t targetMode) noexcept
{
    // sub_0041EB80 (.c:148237)
    StealthStateResult out{};
    out.newStealthMode = currentMode;
    if (stealthGrade < 2)
    {
        return out;
    }
    out.applied = true;
    out.newStealthMode = targetMode;
    if (currentMode == 2u && targetMode != 2u)
    {
        out.setFlags |= 0x2000u;
        out.posXOffset = 1.0f;
    }
    if (targetMode != 0u)
    {
        out.setFlags |= 0x200000u;
        if (targetMode == 1u)
        {
            out.setFlags |= 0x2000u;
        }
        else if (targetMode == 2u)
        {
            out.clearFlags |= 0x2000u;
        }
    }
    else
    {
        out.clearFlags |= 0x200000u;
    }
    return out;
}

bool HasBuffSlotStatusTwo(std::span<const std::uint8_t> slotStatuses) noexcept
{
    // sub_004621C0 (.c:184600)
    const std::size_t count = std::min<std::size_t>(10, slotStatuses.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        if (slotStatuses[i] == 2u)
        {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// 5. CPlayer movement yaw, emotes/warps, equip step, action & interaction
// ---------------------------------------------------------------------------
PlayerMoveStepResult EvaluatePlayerMoveStep(std::uint32_t stateFlags, std::uint8_t mountState,
                                            std::uint8_t moveDirCode, float baseYawDeg,
                                            bool isLocalPlayer, bool equipSlot10Idle) noexcept
{
    // sub_0044F810 (.c:174531)
    PlayerMoveStepResult out{};
    if (stateFlags == 0x10000000u)
    {
        out.clearedMountReady2304 = (mountState == 1u);
        return out;
    }
    if (stateFlags == 0x10000001u)
    {
        const float offset = (moveDirCode == 1u) ? 180.0f
                           : (moveDirCode == 2u) ? 90.0f
                           : (moveDirCode == 3u) ? -90.0f : 0.0f;
        out.resolvedMoveYawDeg = baseYawDeg + offset;
        out.moved = !isLocalPlayer;
        out.resetEquipSlot10State3 = equipSlot10Idle;
    }
    return out;
}

std::uint32_t ResolveEmoteWarpCompletion(std::uint32_t currentActionId, bool animIdle,
                                         std::uint32_t& outClearFlags, bool& outDispatchEquip27) noexcept
{
    // sub_0044FAC0 (.c:174656)
    outClearFlags = 0u;
    outDispatchEquip27 = false;
    if (!animIdle) { return 0u; }
    switch (currentActionId)
    {
    case 0x90000003u: outClearFlags = 2304u; return 0x10000000u;
    case 0x90000004u: outClearFlags = 2304u; return 0x90000002u;
    case 0x9000000Cu:
    case 0x9000000Eu: outClearFlags = 256u; return 0x10000000u;
    case 0x9000000Du: outClearFlags = 256u; outDispatchEquip27 = true; return 0x10000000u;
    default: return 0u;
    }
}

bool CheckPlayerEquipStepTrigger(std::uint8_t equipType, std::uint8_t equipAnimState, bool animIdle) noexcept
{
    // sub_0044FD10 (.c:174729)
    return equipType >= 0x1Eu && equipAnimState == 2u && animIdle;
}

std::uint8_t DispatchPlayerActionCategory(std::uint32_t actionId) noexcept
{
    // sub_004504F0 (.c:174961)
    const std::uint8_t cat = static_cast<std::uint8_t>(actionId >> 28u);
    switch (cat)
    {
    case 1u: case 2u: case 3u: case 4u: case 5u: case 7u: case 9u: case 10u: return cat;
    default: return 0u;
    }
}

bool CheckPlayerInteractionEligibility(std::uint8_t actorKind, std::uint8_t localRace,
                                       std::uint8_t targetRace, std::uint8_t targetSubRace) noexcept
{
    // sub_004510A0 (.c:175344)
    const std::uint8_t localFaction = static_cast<std::uint8_t>(localRace / 2u);
    switch (actorKind)
    {
    case 0u: case 4u: return localFaction == static_cast<std::uint8_t>(targetRace / 2u);
    case 1u: return localFaction == targetSubRace || targetSubRace == 3u;
    case 5u: case 6u: case 10u: return localFaction == targetSubRace;
    default: return false;
    }
}

} // namespace synaptix::world
