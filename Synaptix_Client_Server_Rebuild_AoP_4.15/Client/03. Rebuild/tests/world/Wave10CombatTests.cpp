#include "TestHarness.h"
#include "world/WorldWave10Combat.h"

#include <cmath>

namespace synaptix::world::tests
{
namespace
{
[[nodiscard]] bool Near(float a, float b, float eps = 1.0e-3f) noexcept
{
    return std::fabs(a - b) <= eps;
}
} // namespace

SYN_TEST(Wave10Combat, Shortest360YawTurnWrapsAndInterpolatesSmoothly)
{
    // Wraparound shortest delta: 350 -> 10 is +20 deg, 10 -> 350 is -20 deg (sub_4097A0)
    SYN_CHECK(Near(ComputeShortestYawDeltaDegrees(350.0f, 10.0f), 20.0f));
    SYN_CHECK(Near(ComputeShortestYawDeltaDegrees(10.0f, 350.0f), -20.0f));
    SYN_CHECK(Near(ComputeShortestYawDeltaDegrees(0.0f, 180.0f), 180.0f));
    SYN_CHECK(Near(NormalizeYawDegrees(-30.0f), 330.0f));

    // Smooth step from 350 deg toward +X/+Z target at ~10 deg, clamped by turn rate * dt
    AvatarYawTurnInput in{};
    in.avatarPos = {0.0f, 0.0f, 0.0f};
    in.targetPos = {std::sin(DegreesToRadians(10.0f)) * 10.0f, 0.0f,
                    std::cos(DegreesToRadians(10.0f)) * 10.0f};
    in.currentYawDeg = 350.0f;
    in.turnRateDegPerSec = 100.0f;
    in.dtSeconds = 0.1f; // max step = 10 deg
    in.avatarStateFlags = kCombatFlagCanTurnState;

    const AvatarYawTurnResult step1 = StepAvatarYawTurn(in);
    SYN_REQUIRE(step1.allowed);
    SYN_CHECK(Near(step1.targetYawDeg, 10.0f, 1.0e-2f));
    SYN_CHECK(Near(step1.shortestDeltaDeg, 20.0f, 1.0e-2f));
    SYN_CHECK(Near(step1.updatedYawDeg, 0.0f, 1.0e-2f));
    SYN_CHECK(Near(step1.remainingErrorDeg, 10.0f, 1.0e-2f));
    SYN_CHECK(Near(step1.turnScale, 1.0f));

    // Mounted unit applies 0.75 turn scale (sub_4097A0 .c:136087)
    in.inMountedUnit = true;
    const AvatarYawTurnResult mountedStep = StepAvatarYawTurn(in);
    SYN_REQUIRE(mountedStep.allowed);
    SYN_CHECK(Near(mountedStep.turnScale, kAvatarMountedTurnScale));
    SYN_CHECK(Near(mountedStep.updatedYawDeg, 357.5f, 1.0e-2f));

    // Action lock 0x200000 or missing 0x10000000 blocks turning
    in.hasActionLock0x200000 = true;
    const AvatarYawTurnResult blocked = StepAvatarYawTurn(in);
    SYN_CHECK(!blocked.allowed);
}

SYN_TEST(Wave10Combat, EquipmentAndTableRequirementsDispatchAndEmitExactCodes)
{
    // Missing table record emits 0x563 (sub_41E540 .c:148041)
    AvatarEquipmentReqInput missing{};
    missing.hasTableRecord = false;
    const AvatarEquipmentReqResult missingRes = EvaluateAvatarEquipmentAndTableEffect(missing);
    SYN_CHECK(!missingRes.passed);
    SYN_CHECK_EQ(missingRes.messageCode, kCombatMsgItemTableMissing);

    // Table type 0 (HP) requires currentHp < maxHp; table type 0x26 is out of range (sub_41D210)
    AvatarEquipmentReqInput hpFull{};
    hpFull.itemTableType = 0u;
    hpFull.currentHp = 100u;
    hpFull.maxHp = 100u;
    SYN_CHECK(!CheckAvatarItemTableRequirement(hpFull));
    hpFull.currentHp = 80u;
    SYN_CHECK(CheckAvatarItemTableRequirement(hpFull));

    AvatarEquipmentReqInput invalidTable{};
    invalidTable.itemTableType = 0x26u;
    SYN_CHECK(!CheckAvatarItemTableRequirement(invalidTable));

    // Table type 35 (0x23) updates attack range/scale and applies timed effect with 0xA7 (sub_41E540)
    AvatarEquipmentReqInput scaleItem{};
    scaleItem.itemTableType = kItemTableTypeRangeScale;
    scaleItem.avatarLevel = 50u;
    scaleItem.requiredLevel = 45u;
    scaleItem.avatarRaceClassMask = 0x04u;
    scaleItem.requiredRaceClassMask = 0x04u;
    scaleItem.recordDurationOrScale = 30000u;
    scaleItem.nowMs = 1000u;
    const AvatarEquipmentReqResult scaleRes = EvaluateAvatarEquipmentAndTableEffect(scaleItem);
    SYN_REQUIRE(scaleRes.passed);
    SYN_CHECK(scaleRes.attackRangeScaleUpdated);
    SYN_CHECK(Near(scaleRes.updatedAttackRangeScale, 30000.0f));
    SYN_CHECK(scaleRes.appliedTimedEffect);
    SYN_CHECK_EQ(scaleRes.effectExpiryMs, 31000u);
    SYN_CHECK_EQ(scaleRes.messageCode, kCombatMsgItemEffectNotice);

    // Zone restriction mode 3 with grade 8/9 blocks and emits 0xA7
    scaleItem.isRestrictedGrade8Or9 = true;
    scaleItem.zoneRestrictionMode = 3u;
    const AvatarEquipmentReqResult zoneBlocked = EvaluateAvatarEquipmentAndTableEffect(scaleItem);
    SYN_CHECK(!zoneBlocked.passed);
    SYN_CHECK_EQ(zoneBlocked.messageCode, kCombatMsgItemEffectNotice);

    // Table type 27 (0x1B) special code 55 requires activeSpecialType == 52 and emits 0xE98
    AvatarEquipmentReqInput specialItem{};
    specialItem.itemTableType = kItemTableTypeAnimusSpecial;
    specialItem.hasActiveAnimusOrBuff = true;
    specialItem.currentSkillLevel = 3u;
    specialItem.recordMaxSkillLevel = 5.0f;
    specialItem.recordSpecialCode = 55u;
    specialItem.activeSpecialType = 52;
    const AvatarEquipmentReqResult specialRes = EvaluateAvatarEquipmentAndTableEffect(specialItem);
    SYN_REQUIRE(specialRes.passed);
    SYN_CHECK_EQ(specialRes.messageCode, kCombatMsgSpecialEffect55);
}

SYN_TEST(Wave10Combat, AttackInitiationGatesAndWeaponSlotDispatch)
{
    // Blocked by 0x200000 or missing 0x8000 (sub_411710)
    AttackInitiationInput in{};
    in.hasActionLock0x200000 = true;
    SYN_CHECK_EQ(EvaluateAttackInitiation(in).resultCode, 0);

    in.hasActionLock0x200000 = false;
    in.hasAttackReady0x8000 = false;
    SYN_CHECK_EQ(EvaluateAttackInitiation(in).resultCode, 0);

    // Weapon slot 6 launcher (subtype 11) with ammo ready resolves WeaponSkillAttack
    in.hasAttackReady0x8000 = true;
    in.hasTarget = true;
    in.targetSerial = 42u;
    in.actionType = 4u;
    in.hasWeaponSlot6 = true;
    in.weaponSubtype = 11u;
    in.weaponAmmoSkillReady = true;
    in.weaponAmmoSkillId = 777u;
    in.downstreamResult = 2;

    const AttackInitiationResult res = EvaluateAttackInitiation(in);
    SYN_CHECK_EQ(res.resultCode, 2);
    SYN_CHECK(res.path == AttackInitiationPath::WeaponSkillAttack);
    SYN_CHECK(res.targetUpdated);
    SYN_CHECK_EQ(res.resolvedSkillId, 777u);
    SYN_CHECK(res.clearedPendingFlag);

    // Mounted unit (rideMode == 2) uses unit weapon slot 0x29
    in.avatarRideMode = 2u;
    in.unitHasWeaponSlot0x29 = true;
    in.unitWeaponSkillId = 900u;
    const AttackInitiationResult unitRes = EvaluateAttackInitiation(in);
    SYN_CHECK_EQ(unitRes.resolvedSkillId, 900u);
    SYN_CHECK(unitRes.path == AttackInitiationPath::WeaponSkillAttack);
}

SYN_TEST(Wave10Combat, CastRestrictionsRangeDelayEligibilityAndDispatch)
{
    // Cast restrictions (sub_4131B0): stun 0x86, mounted 0x88, state 0x70000004 -> 0x89, FP 0x8E, shield 0x92
    CastRestrictionInput cr{};
    cr.isStunned = true;
    SYN_CHECK_EQ(CheckCombatCastRestrictions(cr).failureCode, kCombatMsgStunned);

    cr.isStunned = false;
    cr.inMountedUnit = true;
    cr.unitWeaponRestricted0x28 = true;
    SYN_CHECK_EQ(CheckCombatCastRestrictions(cr).failureCode, kCombatMsgMountedUnitBlocked);

    cr.inMountedUnit = false;
    cr.unitWeaponRestricted0x28 = false;
    cr.avatarStateFlags = kCombatFlagRestrictedState;
    SYN_CHECK_EQ(CheckCombatCastRestrictions(cr).failureCode, kCombatMsgRestrictedState);

    cr.avatarStateFlags = 0u;
    cr.costFp = 120u;
    cr.currentFp = 100u;
    SYN_CHECK_EQ(CheckCombatCastRestrictions(cr).failureCode, kCombatMsgInsufficientFp);

    cr.costFp = 20u;
    cr.requiresShield = true;
    cr.hasShieldSlot7 = false;
    SYN_CHECK_EQ(CheckCombatCastRestrictions(cr).failureCode, kCombatMsgMissingShield);

    cr.hasShieldSlot7 = true;
    SYN_CHECK(CheckCombatCastRestrictions(cr).allowed);

    // Skill range check (sub_413880): siege kit 0x5F6, unreachable 0x7EC, approach +2.0f
    SkillRangeCheckInput sr{};
    sr.avatarPos = {0.0f, 0.0f, 0.0f};
    sr.targetPos = {50.0f, 0.0f, 0.0f};
    sr.weaponBaseRange = 20.0f;
    sr.skillBonusRange = 10.0f;
    sr.hasSiegeKitSlot27 = true;
    sr.siegeMinRange = 10.0f;
    const SkillRangeCheckResult siegeOut = CheckSkillRange(sr);
    SYN_CHECK(siegeOut.status == SkillRangeStatus::OutOfSiegeRange);
    SYN_CHECK_EQ(siegeOut.failureCode, kCombatMsgOutOfSiegeRange);

    sr.hasSiegeKitSlot27 = false;
    sr.targetHasFlag0x20000 = true;
    const SkillRangeCheckResult unreach = CheckSkillRange(sr);
    SYN_CHECK(unreach.status == SkillRangeStatus::TargetUnreachable);
    SYN_CHECK_EQ(unreach.failureCode, kCombatMsgTargetOutOfReach);

    sr.targetHasFlag0x20000 = false;
    const SkillRangeCheckResult approach = CheckSkillRange(sr);
    SYN_CHECK(approach.status == SkillRangeStatus::NeedsApproach);
    SYN_CHECK(Near(approach.approachDistance, 22.0f)); // 50 - 30 + 2

    // Attack delay (sub_414550): ranged weapon + launcher + force + clamp >= 0
    AttackDelayInput ad{};
    ad.baseDelayMs = 1000;
    ad.actionType = 4u;
    ad.hasWeaponSlot6 = true;
    ad.weaponType = 6u; // ranged
    ad.attackDelayModRanged = -150;
    ad.globalAttackSpeedMod = -100;
    SYN_CHECK_EQ(ComputeAttackDelayMs(ad), 750);

    ad.weaponType = 11u; // launcher
    ad.attackDelayModSpecial = -200;
    ad.launcherDelayMod = -50;
    SYN_CHECK_EQ(ComputeAttackDelayMs(ad), 650);

    ad.actionType = 1u; // force
    ad.forceDelayMod = -1200;
    SYN_CHECK_EQ(ComputeAttackDelayMs(ad), 0);

    // SF target eligibility (sub_412ED0): same race buff allowed, cross-race buff emits 0x84, PvP ally debuff emits 0x8E7
    SkillTargetEligibilityInput el{};
    el.casterRaceCode = 0u; // Bellato M
    el.targetRaceCode = 1u; // Bellato F (same race: 0>>1 == 1>>1)
    el.isFriendlySkill = true;
    SYN_CHECK(ValidateSkillTargetEligibility(el).eligible);

    el.targetRaceCode = 2u; // Cora M
    const SkillTargetEligibilityResult crossBuff = ValidateSkillTargetEligibility(el);
    SYN_CHECK(!crossBuff.eligible);
    SYN_CHECK_EQ(crossBuff.failureCode, kCombatMsgCannotBuffTarget);

    el.targetRaceCode = 1u;
    el.isFriendlySkill = false;
    el.casterPvpMode = true;
    el.targetPvpMode = true;
    el.casterAllianceId = 7u;
    el.targetAllianceId = 7u;
    const SkillTargetEligibilityResult pvpAlly = ValidateSkillTargetEligibility(el);
    SYN_CHECK(!pvpAlly.eligible);
    SYN_CHECK_EQ(pvpAlly.failureCode, kCombatMsgPvpCannotDebuff);

    // Action dispatch (sub_4126E0)
    ActionDispatchInput disp{};
    disp.avatarStateFlags = kCombatFlagMovingState;
    disp.sfClass = 1u; // Force
    disp.isAttackSkill = true;
    disp.autoAttackEnabled = false;
    const ActionDispatchResult dispRes = DispatchValidatedAction(disp);
    SYN_CHECK(dispRes.kind == ActionDispatchKind::CastForceAttack);
    SYN_CHECK(dispRes.stopMovementSent);
    SYN_CHECK(dispRes.clearPendingAction);
}

SYN_TEST(Wave10Combat, HotbarSlotResolutionPeriodicTickAnd15uTargetInteraction)
{
    // Hotbar slot mapping (sub_40B370)
    HotbarSlotResolveInput hb{};
    hb.slotIndex = 2u;
    hb.slotMapping[2] = 0x13u; // UpgradeWindow27
    hb.activeStateTable[4] = 0x13u;
    const HotbarSlotResolveResult hbOk = ResolveAvatarHotbarSlot(hb);
    SYN_REQUIRE(hbOk.resolved);
    SYN_CHECK(hbOk.targetWindow == HotbarSlotWindowTarget::UpgradeWindow27);

    hb.slotMapping[2] = 0x7Fu; // unmatched -> 0xBFE
    const HotbarSlotResolveResult hbFail = ResolveAvatarHotbarSlot(hb);
    SYN_CHECK(!hbFail.resolved);
    SYN_CHECK_EQ(hbFail.failureCode, kCombatMsgInvalidActionSlot);

    // 1000ms periodic combat tick (sub_40F180)
    PeriodicCombatTickState tickState{};
    PeriodicCombatTickInput tickIn{};
    tickIn.nowMs = 5000u;
    tickIn.hasCombatTarget = true;
    tickIn.targetAlive = true;
    tickIn.avatarPos = {0.0f, 0.0f, 0.0f};
    tickIn.targetPos = {10.0f, 0.0f, 0.0f}; // +90 deg
    tickIn.currentYawDeg = 0.0f;

    const PeriodicCombatTickResult t1 = TickPeriodicCombat(tickState, tickIn);
    SYN_REQUIRE(t1.ticked);
    SYN_CHECK(t1.turnedTowardTarget);
    SYN_CHECK(t1.triggeredAttack);
    SYN_CHECK(Near(t1.updatedYawDeg, 90.0f, 1.0e-2f));

    // Sub-1000ms call does not re-fire
    tickIn.nowMs = 5500u;
    const PeriodicCombatTickResult t2 = TickPeriodicCombat(tickState, tickIn);
    SYN_CHECK(!t2.ticked);

    // 15.0u target interaction (sub_40F8D0) + 0x70000004 state flag gate
    TargetInteractionInput ti{};
    ti.hasTarget = true;
    ti.targetKind = TargetInteractionKind::Npc;
    ti.avatarPos = {0.0f, 0.0f, 0.0f};
    ti.targetPos = {12.0f, 0.0f, 0.0f};
    ti.avatarStateFlags = kCombatFlagRestrictedState; // 0x70000004 / 1879048196
    const TargetInteractionResult tiBlocked = EvaluateTargetInteraction(ti);
    SYN_CHECK(tiBlocked.status == TargetInteractionStatus::BlockedByStateFlag);
    SYN_CHECK_EQ(tiBlocked.messageCode, kCombatMsgRestrictedInteract);

    ti.avatarStateFlags = 0u;
    ti.combatMode = 1u;
    ti.hasAutoActionActive = true;
    const TargetInteractionResult tiOk = EvaluateTargetInteraction(ti);
    SYN_CHECK(tiOk.status == TargetInteractionStatus::Interacted);
    SYN_CHECK(tiOk.exitedCombatMode);
    SYN_CHECK(tiOk.cancelledAutoAction);
    SYN_CHECK_EQ(tiOk.messageCode, kCombatMsgInteractCancelAuto);
    SYN_CHECK(Near(tiOk.faceTargetYawDeg, 90.0f, 1.0e-2f));

    // > 15.0u returns NeedsApproach with dist - 15.0 + 2.0
    ti.targetPos = {25.0f, 0.0f, 0.0f};
    const TargetInteractionResult tiFar = EvaluateTargetInteraction(ti);
    SYN_CHECK(tiFar.status == TargetInteractionStatus::NeedsApproach);
    SYN_CHECK(Near(tiFar.approachDistance, 12.0f)); // 25 - 15 + 2
}

} // namespace synaptix::world::tests
