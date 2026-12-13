#include "world/WorldWave10Combat.h"

#include <algorithm>
#include <cmath>

namespace synaptix::world
{
namespace
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;

[[nodiscard]] float Distance3D(const core::Vec3& a, const core::Vec3& b) noexcept
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float dz = b.z - a.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

[[nodiscard]] bool IsSameRace(std::uint8_t casterRaceCode, std::uint8_t targetRaceCode) noexcept
{
    // sub_413120 (.c:141849): (int)this[16448] >> 1 == a2 / 2
    return (casterRaceCode >> 1u) == (targetRaceCode >> 1u);
}

[[nodiscard]] bool IsRangedWeapon(std::uint8_t weaponType) noexcept
{
    // sub_414550 (.c:142618, 142645): 5 (bow), 6 (firearm), 8 (throw)
    return weaponType == 5u || weaponType == 6u || weaponType == 8u;
}

[[nodiscard]] bool IsSpecialLauncherOrStaffWeapon(std::uint8_t weaponType) noexcept
{
    // sub_414550 (.c:142622, 142649): 7 (staff), 11 (launcher)
    return weaponType == 7u || weaponType == 11u;
}
} // namespace

// ---------------------------------------------------------------------------
// 1. CAvatar shortest-360° yaw turn (sub_4097A0 .c:136038)
// ---------------------------------------------------------------------------
float NormalizeYawDegrees(float yawDeg) noexcept
{
    float wrapped = std::fmod(yawDeg, 360.0f);
    if (wrapped < 0.0f)
    {
        wrapped += 360.0f;
    }
    if (wrapped >= 360.0f || wrapped == -0.0f)
    {
        wrapped = 0.0f;
    }
    return wrapped;
}

float DegreesToRadians(float deg) noexcept
{
    return deg * kDegToRad;
}

float ComputeShortestYawDeltaDegrees(float currentYawDeg, float targetYawDeg) noexcept
{
    // Mirrors sub_4097A0 (.c:136064-136083) shortest-arc 360° wraparound signed delta.
    const float cur = NormalizeYawDegrees(currentYawDeg);
    const float tgt = NormalizeYawDegrees(targetYawDeg);
    const float absDiff = std::fabs(cur - tgt);

    if (absDiff <= 180.0f)
    {
        return (tgt < cur) ? -absDiff : absDiff;
    }
    if (tgt >= cur)
    {
        return -(360.0f - tgt + cur);
    }
    return (360.0f - cur + tgt);
}

float ComputeTargetYawDegrees(const core::Vec3& fromPos, const core::Vec3& targetPos,
                              float fallbackYawDeg) noexcept
{
    // Mirrors sub_89D3D0 called from sub_4097A0 (.c:136062).
    const float dx = targetPos.x - fromPos.x;
    const float dz = targetPos.z - fromPos.z;
    if ((dx * dx + dz * dz) <= 1.0e-8f)
    {
        return NormalizeYawDegrees(fallbackYawDeg);
    }
    const float rad = std::atan2(dx, dz);
    return NormalizeYawDegrees(rad * kRadToDeg);
}

AvatarYawTurnResult StepAvatarYawTurn(const AvatarYawTurnInput& input) noexcept
{
    AvatarYawTurnResult out{};
    const float curYaw = NormalizeYawDegrees(input.currentYawDeg);
    out.updatedYawDeg = curYaw;
    out.updatedYawRad = DegreesToRadians(curYaw);

    // sub_4097A0 (.c:136060): requires state 0x10000000 and no 0x200000 lock.
    if ((input.avatarStateFlags & kCombatFlagCanTurnState) == 0u || input.hasActionLock0x200000)
    {
        return out;
    }

    out.allowed = true;
    out.turnScale = input.inMountedUnit ? kAvatarMountedTurnScale : 1.0f;
    out.targetYawDeg = ComputeTargetYawDegrees(input.avatarPos, input.targetPos, curYaw);
    out.targetYawRad = DegreesToRadians(out.targetYawDeg);

    const float deltaDeg = ComputeShortestYawDeltaDegrees(curYaw, out.targetYawDeg);
    out.shortestDeltaDeg = deltaDeg;
    out.shortestDeltaRad = DegreesToRadians(deltaDeg);

    float stepDeg = 0.0f;
    if (input.dtSeconds > 0.0f && input.turnRateDegPerSec > 0.0f)
    {
        const float maxStep = input.turnRateDegPerSec * out.turnScale * input.dtSeconds;
        stepDeg = std::clamp(deltaDeg, -maxStep, maxStep);
    }

    out.updatedYawDeg = NormalizeYawDegrees(curYaw + stepDeg);
    out.updatedYawRad = DegreesToRadians(out.updatedYawDeg);
    out.remainingErrorDeg = ComputeShortestYawDeltaDegrees(out.updatedYawDeg, out.targetYawDeg);
    out.remainingErrorRad = DegreesToRadians(out.remainingErrorDeg);
    return out;
}

// ---------------------------------------------------------------------------
// 2. CAvatar equipment/monster/table requirements (sub_41D210 & sub_41E540)
// ---------------------------------------------------------------------------
bool CheckAvatarItemTableRequirement(const AvatarEquipmentReqInput& input) noexcept
{
    // sub_41D210 (.c:147362-147432): validate item pointer and table type in [0, 0x25].
    if (!input.hasItemData || input.itemTableType > kItemTableTypeMax)
    {
        return false;
    }

    if (input.avatarLevel < input.requiredLevel)
    {
        return false;
    }
    if (input.requiredRaceClassMask != 0u &&
        (input.avatarRaceClassMask & input.requiredRaceClassMask) == 0u)
    {
        return false;
    }

    switch (input.itemTableType)
    {
    case 0u:
        // sub_41D210 (.c:147373): HP check (currentHp < maxHp)
        return input.currentHp < input.maxHp;
    case 1u:
        // sub_41D210 (.c:147379): FP check (currentFp < maxFp)
        return input.currentFp < input.maxFp;
    case 2u:
        // sub_41D210 (.c:147385): SP check (currentSp < maxSp)
        return input.currentSp < input.maxSp;
    case kItemTableTypeAnimusSpecial:
    {
        // sub_41D210 (.c:147391-147426): animus / special scroll check
        if (!input.hasActiveAnimusOrBuff)
        {
            return false;
        }
        if (!input.hasTableRecord)
        {
            return true;
        }
        const auto maxLevel = static_cast<std::uint8_t>(static_cast<int>(input.recordMaxSkillLevel));
        if (maxLevel < input.currentSkillLevel)
        {
            return false;
        }
        if (input.recordSpecialCode == 55u)
        {
            return input.activeSpecialType == 52;
        }
        if (input.recordSpecialCode == 56u)
        {
            return input.activeSpecialType == 53;
        }
        return true;
    }
    default:
        // Table types 3..0x25 (excluding 0x1B) pass after level/race/class gates.
        return true;
    }
}

AvatarEquipmentReqResult EvaluateAvatarEquipmentAndTableEffect(
    const AvatarEquipmentReqInput& input) noexcept
{
    AvatarEquipmentReqResult out{};

    // sub_41E540 (.c:148039-148044): missing table record emits 0x563.
    if (!input.hasTableRecord)
    {
        out.messageCode = kCombatMsgItemTableMissing;
        return out;
    }

    if (!CheckAvatarItemTableRequirement(input))
    {
        return out;
    }

    // sub_41E540 (.c:148045-148053): table type 35 (0x23) updates attack range/scale.
    if (input.itemTableType == kItemTableTypeRangeScale)
    {
        out.attackRangeScaleUpdated = true;
        out.updatedAttackRangeScale = static_cast<float>(input.recordDurationOrScale);
    }
    else if (input.hasActiveRangeScaleOverride && input.recordDurationOrScale != 0u)
    {
        out.attackRangeScaleUpdated = true;
        out.updatedAttackRangeScale = 0.0f;
    }

    if (input.recordDurationOrScale != 0u)
    {
        // sub_41E540 (.c:148054-148069): map/zone gate for grade 8/9 items emits 0xA7 and aborts.
        if (input.isRestrictedGrade8Or9 &&
            (!input.mapAllowsGrade8Or9 || input.zoneRestrictionMode == 3u))
        {
            out.messageCode = kCombatMsgItemEffectNotice;
            return out;
        }

        // sub_41E540 (.c:148073-148098): allocate active timed effect slot and emit 0xA7.
        if (input.activePotionSlotCount < input.maxPotionSlots)
        {
            out.passed = true;
            out.appliedTimedEffect = true;
            out.assignedSlot = input.activePotionSlotCount;
            out.effectExpiryMs = input.nowMs + input.recordDurationOrScale;
            out.messageCode = kCombatMsgItemEffectNotice;
            return out;
        }

        out.passed = true;
        return out;
    }

    // sub_41E540 (.c:148101-148114): table type 27 with 0 duration emits 0xE98 / 0xE99.
    out.passed = true;
    if (input.itemTableType == kItemTableTypeAnimusSpecial)
    {
        if (input.recordSpecialCode == 55u)
        {
            out.messageCode = kCombatMsgSpecialEffect55;
        }
        else if (input.recordSpecialCode == 56u)
        {
            out.messageCode = kCombatMsgSpecialEffect56;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// 3. CAvatar attack/skill/range/restriction gates & dispatch
// ---------------------------------------------------------------------------
AttackInitiationResult EvaluateAttackInitiation(const AttackInitiationInput& input) noexcept
{
    AttackInitiationResult out{};

    // sub_411710 (.c:140901-140904): flag 0x200000 blocks, global lock blocks, requires flag 0x8000.
    if (input.hasActionLock0x200000 || input.globalCombatLock || !input.hasAttackReady0x8000)
    {
        return out;
    }

    if (input.hasTarget)
    {
        out.targetUpdated = true;
        // sub_411710 (.c:140909-140913): unit/tower target while in PvP/siege lock returns 0.
        if (input.targetIsUnitOrTower && input.avatarInPvpOrSiegeMode)
        {
            return out;
        }
    }

    if (input.actionType == 4u)
    {
        std::uint32_t skillId = 0xFFFFFFFFu;
        if (input.avatarRideMode == 2u)
        {
            // sub_411710 (.c:140918-140925): mounted unit weapon slot 0x29.
            if (input.unitHasWeaponSlot0x29)
            {
                skillId = input.unitWeaponSkillId;
            }
        }
        else if (input.hasWeaponSlot6 &&
                 (input.weaponSubtype == 11u || input.weaponSubtype == 6u) &&
                 input.weaponAmmoSkillReady)
        {
            // sub_411710 (.c:140929-140949): weapon slot 6 launcher (11) or firearm/bow (6).
            skillId = input.weaponAmmoSkillId;
        }

        out.resolvedSkillId = skillId;
        if (skillId == 0xFFFFFFFFu)
        {
            out.path = AttackInitiationPath::NormalAttack;
        }
        else
        {
            out.path = AttackInitiationPath::WeaponSkillAttack;
        }
    }
    else
    {
        out.path = AttackInitiationPath::SkillOrForceAttack;
    }

    out.resultCode = input.downstreamResult;
    if (out.resultCode == 2)
    {
        // sub_411710 (.c:140980-140981): sub_41EE10(this, 0)
        out.clearedPendingFlag = true;
    }
    return out;
}

CastRestrictionResult CheckCombatCastRestrictions(const CastRestrictionInput& input) noexcept
{
    CastRestrictionResult out{};

    // sub_4131B0 (.c:141875-141894): stun (0x86), canAct (0x87), unit 0x28 (0x88), state 0x70000004 (0x89).
    if (input.isStunned)
    {
        out.failureCode = kCombatMsgStunned;
        return out;
    }
    if (!input.canAct)
    {
        out.failureCode = kCombatMsgCannotAct;
        return out;
    }
    if (input.inMountedUnit && input.unitWeaponRestricted0x28)
    {
        out.failureCode = kCombatMsgMountedUnitBlocked;
        return out;
    }
    if (input.avatarStateFlags == kCombatFlagRestrictedState)
    {
        out.failureCode = kCombatMsgRestrictedState;
        return out;
    }

    // sub_413340 (.c:141943-141984): combat mode (0x8A), action class matrix (0x8B), req buff (0x8C), cast lock.
    if (input.isAttackSkill && !input.inCombatMode)
    {
        out.failureCode = kCombatMsgRequiresCombatMode;
        return out;
    }
    const std::uint8_t foldedClass = (input.actionClass == 2u || input.actionClass == 3u)
                                         ? 0u
                                         : (input.actionClass & 1u);
    for (std::uint8_t i = 0u; i < 4u; ++i)
    {
        const std::size_t idx = static_cast<std::size_t>(foldedClass) * 4u + i;
        if (input.actionClassRestrictionMatrix[idx] && ((input.skillSubMask & (1u << i)) != 0u))
        {
            out.failureCode = kCombatMsgActionClassRestricted;
            return out;
        }
    }
    if (input.requiredBuffId != 0xFFu && !input.hasRequiredBuff)
    {
        out.failureCode = kCombatMsgMissingRequiredBuff;
        return out;
    }
    if (input.hasActiveCastLock)
    {
        return out;
    }

    // sub_413480 (.c:141988-142026): HP (0x8D), FP (0x8E), SP (0x8F) cost checks.
    if (input.costHp + 1u > input.currentHp)
    {
        out.failureCode = kCombatMsgInsufficientHp;
        return out;
    }
    const float scaledFp = static_cast<float>(input.costFp) * input.fpCostScale;
    if (scaledFp > static_cast<float>(input.currentFp))
    {
        out.failureCode = kCombatMsgInsufficientFp;
        return out;
    }
    if (input.costSp > input.currentSp)
    {
        out.failureCode = kCombatMsgInsufficientSp;
        return out;
    }

    // sub_413570 (.c:142030-142047): self-target restore blocked when resource already full (0x506).
    if (input.targetIsSelf)
    {
        if ((input.skillRestoresHp && input.currentHp >= input.maxHp) ||
            (input.skillRestoresFp && input.currentFp >= input.maxFp) ||
            (input.skillRestoresSp && input.currentSp >= input.maxSp))
        {
            out.failureCode = kCombatMsgSelfResourceFull;
            return out;
        }
    }

    // sub_413690 (.c:142069-142106): weapon & shield requirements (skipped when mounted unit).
    if (!input.inMountedUnit)
    {
        if (input.requiresSpecificWeapon)
        {
            if (!input.hasWeaponSlot6)
            {
                out.failureCode = kCombatMsgMissingWeapon;
                return out;
            }
            if (input.equippedWeaponType >= 16u ||
                (input.allowedWeaponTypeMask & static_cast<std::uint16_t>(1u << input.equippedWeaponType)) == 0u)
            {
                out.failureCode = kCombatMsgWrongWeaponType;
                return out;
            }
        }
        if (input.requiresShield && !input.hasShieldSlot7)
        {
            out.failureCode = kCombatMsgMissingShield;
            return out;
        }
    }

    out.allowed = true;
    return out;
}

SkillRangeCheckResult CheckSkillRange(const SkillRangeCheckInput& input) noexcept
{
    SkillRangeCheckResult out{};
    out.effectiveMaxRange = input.weaponBaseRange + input.skillBonusRange + (input.targetRadius * 0.5f);

    // sub_413880 (.c:142151): self-only, target==self, or global skill bypasses range check.
    if (input.selfOnlyOrGlobal || input.targetIsSelf)
    {
        out.status = SkillRangeStatus::InRange;
        return out;
    }

    out.distance = Distance3D(input.avatarPos, input.targetPos);

    // sub_413880 (.c:142166-142177): siege kit slot 27 enforces [siegeMinRange, effectiveMaxRange].
    if (input.hasSiegeKitSlot27)
    {
        if (out.distance < input.siegeMinRange || out.distance > out.effectiveMaxRange)
        {
            out.status = SkillRangeStatus::OutOfSiegeRange;
            out.failureCode = kCombatMsgOutOfSiegeRange;
            return out;
        }
        out.status = SkillRangeStatus::InRange;
        return out;
    }

    if (out.effectiveMaxRange > out.distance)
    {
        out.status = SkillRangeStatus::InRange;
        return out;
    }

    // sub_413880 (.c:142181-142188): unapproachable target (0x20000) emits 0x7EC.
    if (input.hasTargetActor && input.targetHasFlag0x20000)
    {
        out.status = SkillRangeStatus::TargetUnreachable;
        out.failureCode = kCombatMsgTargetOutOfReach;
        return out;
    }

    // sub_413880 (.c:142193, 142199): approach distance = dist - maxRange + 2.0f.
    out.status = SkillRangeStatus::NeedsApproach;
    out.approachDistance = out.distance - out.effectiveMaxRange + kAvatarApproachPadding;
    return out;
}

std::int32_t ComputeAttackDelayMs(const AttackDelayInput& input) noexcept
{
    // Mirrors sub_414550 (.c:142597-142671).
    std::int32_t delay = input.baseDelayMs;

    if (!input.inMountedUnit)
    {
        switch (input.actionType)
        {
        case 0u:
        case 2u:
        {
            std::int32_t branchDelay = input.baseDelayMs + input.skillDelayModMelee;
            if (input.hasWeaponSlot6)
            {
                if (IsRangedWeapon(input.weaponType))
                {
                    branchDelay = input.baseDelayMs + input.skillDelayModRanged;
                }
                else if (IsSpecialLauncherOrStaffWeapon(input.weaponType))
                {
                    branchDelay = input.baseDelayMs + input.launcherDelayMod + input.skillDelayModSpecial;
                }
            }
            delay = branchDelay + input.globalAttackSpeedMod;
            break;
        }
        case 1u:
            delay = input.baseDelayMs + input.forceDelayMod;
            break;
        case 3u:
        case 4u:
        {
            std::int32_t branchDelay = input.baseDelayMs + input.attackDelayModMelee;
            if (input.hasWeaponSlot6)
            {
                if (IsRangedWeapon(input.weaponType))
                {
                    branchDelay = input.baseDelayMs + input.attackDelayModRanged;
                }
                else if (IsSpecialLauncherOrStaffWeapon(input.weaponType))
                {
                    branchDelay = input.baseDelayMs + input.launcherDelayMod + input.attackDelayModSpecial;
                }
            }
            delay = branchDelay + input.globalAttackSpeedMod;
            break;
        }
        default:
            break;
        }
    }

    return std::max<std::int32_t>(delay, 0);
}

SkillTargetEligibilityResult ValidateSkillTargetEligibility(
    const SkillTargetEligibilityInput& input) noexcept
{
    // Mirrors sub_412ED0 (.c:141753-141838).
    SkillTargetEligibilityResult out{};
    bool eligible = true;

    if (input.targetIsPlayerOrSelf)
    {
        const bool sameRace = IsSameRace(input.casterRaceCode, input.targetRaceCode);
        if (sameRace && !input.isFriendlySkill)
        {
            if (input.casterPvpMode && input.targetPvpMode)
            {
                if (input.casterAllianceId == input.targetAllianceId)
                {
                    eligible = false;
                }
            }
            else
            {
                eligible = !input.casterChaosModeDisabled;
                if (input.targetIsChaosOrEnemy)
                {
                    eligible = true;
                }
            }
        }
        else if (!sameRace && input.isFriendlySkill)
        {
            eligible = false;
        }
        else if (sameRace && input.isFriendlySkill)
        {
            if (input.casterPvpMode != input.targetPvpMode ||
                input.casterAllianceId != input.targetAllianceId)
            {
                eligible = false;
            }
        }
    }
    else
    {
        eligible = false;
    }

    out.eligible = eligible;
    if (!eligible)
    {
        if (input.casterPvpMode)
        {
            out.failureCode = input.isFriendlySkill ? kCombatMsgPvpCannotBuff : kCombatMsgPvpCannotDebuff;
        }
        else if (input.targetPvpMode)
        {
            out.failureCode = kCombatMsgPvpTargetProtected;
        }
        else
        {
            out.failureCode = input.isFriendlySkill ? kCombatMsgCannotBuffTarget : kCombatMsgCannotDebuffTarget;
        }
    }
    return out;
}

ActionDispatchResult DispatchValidatedAction(const ActionDispatchInput& input) noexcept
{
    // Mirrors sub_4126E0 (.c:141455-141522).
    ActionDispatchResult out{};
    if (!input.hasAction)
    {
        return out;
    }

    if (input.avatarStateFlags == kCombatFlagMovingState)
    {
        out.stopMovementSent = true;
    }

    if (!input.isGlobalSkill && input.targetIsSpecialObject)
    {
        out.kind = ActionDispatchKind::SpecialObjectAttack;
        return out;
    }

    switch (input.sfClass)
    {
    case 0u:
        out.kind = input.isAttackSkill ? ActionDispatchKind::CastSkillAttack
                                       : ActionDispatchKind::CastSkillSupport;
        break;
    case 1u:
        out.kind = input.isAttackSkill ? ActionDispatchKind::CastForceAttack
                                       : ActionDispatchKind::CastForceSupport;
        break;
    case 2u:
        out.kind = input.isAttackSkill ? ActionDispatchKind::CastSkillAttack
                                       : ActionDispatchKind::CastClassSkillSupport;
        break;
    case 3u:
        if (input.isAttackSkill)
        {
            out.kind = ActionDispatchKind::CastSkillAttack;
        }
        else
        {
            out.kind = input.inMountedUnit ? ActionDispatchKind::CastUnitSkillSupport
                                           : ActionDispatchKind::CastBulletSkillSupport;
        }
        break;
    default:
        return out;
    }

    if (!input.autoAttackEnabled)
    {
        out.clearPendingAction = true;
    }
    return out;
}

HotbarSlotResolveResult ResolveAvatarHotbarSlot(const HotbarSlotResolveInput& input) noexcept
{
    // Mirrors sub_40B370 (.c:137112-137183).
    HotbarSlotResolveResult out{};
    if (!input.hasTargetActor || input.slotIndex >= input.slotMapping.size())
    {
        return out;
    }

    const std::uint8_t requestedCode = input.slotMapping[input.slotIndex];
    std::size_t matchedIndex = input.activeStateTable.size();
    for (std::size_t i = 0u; i < input.activeStateTable.size(); ++i)
    {
        if (input.activeStateTable[i] == requestedCode)
        {
            matchedIndex = i;
            break;
        }
    }

    if (matchedIndex >= input.activeStateTable.size())
    {
        out.failureCode = kCombatMsgInvalidActionSlot;
        return out;
    }

    out.matchedActionCode = requestedCode;
    switch (requestedCode)
    {
    case 1u:
        if (!input.shopDataCached)
        {
            if (!input.shopActorFound)
            {
                out.failureCode = kCombatMsgInvalidActionSlot;
                return out;
            }
            out.requestedShopRefresh = true;
        }
        out.targetWindow = HotbarSlotWindowTarget::NpcShopWindow9;
        out.resolved = true;
        return out;
    case 0x0Au:
        out.targetWindow = HotbarSlotWindowTarget::TrunkWindow12;
        out.resolved = true;
        return out;
    case 0x0Bu:
        out.targetWindow = HotbarSlotWindowTarget::TradeWindow13;
        out.resolved = true;
        return out;
    case 0x13u:
        out.targetWindow = HotbarSlotWindowTarget::UpgradeWindow27;
        out.resolved = true;
        return out;
    case 0x14u:
        out.targetWindow = HotbarSlotWindowTarget::ProcessWindow28;
        out.resolved = true;
        return out;
    case 0x16u:
        out.targetWindow = HotbarSlotWindowTarget::SpecialDialogWindow;
        out.resolved = true;
        return out;
    default:
        out.failureCode = kCombatMsgInvalidActionSlot;
        return out;
    }
}

// ---------------------------------------------------------------------------
// 4. CAvatar 1000ms periodic combat tick (sub_40F180) & 15.0u interaction (sub_40F8D0)
// ---------------------------------------------------------------------------
PeriodicCombatTickResult TickPeriodicCombat(PeriodicCombatTickState& state,
                                            const PeriodicCombatTickInput& input) noexcept
{
    // Mirrors sub_40F180 (.c:139464-139550) 1000ms (0x3E8) periodic timer gate.
    PeriodicCombatTickResult out{};
    out.updatedYawDeg = NormalizeYawDegrees(input.currentYawDeg);

    if (!state.initialized)
    {
        state.initialized = true;
        state.lastTickMs = input.nowMs - (kPeriodicCombatTickIntervalMs * 2u);
    }

    if ((input.nowMs - state.lastTickMs) < kPeriodicCombatTickIntervalMs)
    {
        return out;
    }
    state.lastTickMs = input.nowMs;
    out.ticked = true;

    if (input.isDead || !input.canAct || !input.inNormalMode)
    {
        return out;
    }
    if (input.isFirstPerson && ((input.directionMask & 2u) != 0u))
    {
        return out;
    }

    // Combat target tick: validate live target, face target via sub_4097A0, trigger attack.
    if (input.directionMask == 0u)
    {
        if (input.hasCombatTarget && input.targetAlive)
        {
            AvatarYawTurnInput turnIn{};
            turnIn.avatarPos = input.avatarPos;
            turnIn.targetPos = input.targetPos;
            turnIn.currentYawDeg = input.currentYawDeg;
            turnIn.turnRateDegPerSec = input.turnRateDegPerSec;
            turnIn.dtSeconds = 1.0f;
            turnIn.avatarStateFlags = input.avatarStateFlags;

            const AvatarYawTurnResult turnRes = StepAvatarYawTurn(turnIn);
            if (turnRes.allowed)
            {
                out.turnedTowardTarget = true;
                out.updatedYawDeg = turnRes.updatedYawDeg;
                if (input.hasAttackReady0x8000)
                {
                    out.triggeredAttack = true;
                }
            }
        }
        return out;
    }

    // Directional movement tick from sub_40F180 (.c:139492-139546).
    float moveYawDeg = 0.0f;
    switch (input.directionMask)
    {
    case 1u:  moveYawDeg = 360.0f - input.cameraYawDeg; break;
    case 2u:  moveYawDeg = 180.0f - input.cameraYawDeg; break;
    case 4u:  moveYawDeg = 360.0f - input.cameraYawDeg - 90.0f; break;
    case 5u:  moveYawDeg = 360.0f - input.cameraYawDeg - 45.0f; break;
    case 6u:  moveYawDeg = 360.0f - input.cameraYawDeg - 135.0f; break;
    case 8u:  moveYawDeg = 360.0f - input.cameraYawDeg + 90.0f; break;
    case 9u:  moveYawDeg = 360.0f - input.cameraYawDeg + 45.0f; break;
    case 10u: moveYawDeg = 360.0f - input.cameraYawDeg + 135.0f; break;
    default:  return out;
    }

    const float stepDist = input.hasMoveSpeedBoost ? kAvatarPeriodicStepDistBoosted
                                                   : kAvatarPeriodicStepDistDefault;
    const float rad = moveYawDeg * kTwoPi / 360.0f;
    out.projectedMoveTarget = {
        std::sin(rad) * stepDist + input.avatarPos.x,
        input.avatarPos.y,
        std::cos(rad) * stepDist + input.avatarPos.z
    };
    if (Distance3D(input.avatarPos, out.projectedMoveTarget) > kAvatarPeriodicMinMoveDelta)
    {
        out.triggeredMoveStep = true;
    }
    return out;
}

TargetInteractionResult EvaluateTargetInteraction(const TargetInteractionInput& input) noexcept
{
    // Mirrors sub_40F8D0 (.c:139688-139762) + sub_40F580 (.c:139597) 0x70000004 state flag gate.
    TargetInteractionResult out{};
    out.dispatchedKind = input.targetKind;

    if (!input.hasTarget)
    {
        out.status = TargetInteractionStatus::NoTarget;
        return out;
    }

    if (input.avatarStateFlags == kCombatFlagRestrictedState)
    {
        out.status = TargetInteractionStatus::BlockedByStateFlag;
        out.messageCode = kCombatMsgRestrictedInteract;
        return out;
    }

    if (!input.hasInteractCapability)
    {
        out.status = TargetInteractionStatus::BlockedByCapability;
        out.messageCode = kCombatMsgNoInteractCapability;
        return out;
    }

    if (!input.canAct || input.avatarStateFlags == kCombatFlagMovingState || !input.inNormalMode)
    {
        out.status = TargetInteractionStatus::BlockedByAvatarState;
        return out;
    }

    out.distance = Distance3D(input.avatarPos, input.targetPos);
    if (out.distance <= kAvatarTargetInteractRange)
    {
        // sub_40F8D0 (.c:139716-139736): save combat mode, drop combat/run/auto, face target.
        out.savedCombatMode = (input.combatMode == 2u) ? 1u : input.combatMode;
        out.exitedCombatMode = (input.combatMode == 1u);
        out.exitedRunMode = input.isRunning;
        if (input.hasAutoActionActive)
        {
            out.cancelledAutoAction = true;
            out.messageCode = kCombatMsgInteractCancelAuto;
        }
        out.faceTargetYawDeg = ComputeTargetYawDegrees(input.avatarPos, input.targetPos, 0.0f);
        out.status = TargetInteractionStatus::Interacted;
        return out;
    }

    // sub_40F8D0 (.c:139740): approach = dist - 15.0 + 2.0
    out.status = TargetInteractionStatus::NeedsApproach;
    out.approachDistance = out.distance - kAvatarTargetInteractRange + kAvatarApproachPadding;
    return out;
}

} // namespace synaptix::world
