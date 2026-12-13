#include "TestHarness.h"
#include "world/WorldWave11Avatar.h"

#include <array>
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

SYN_TEST(Wave11Avatar, SpatialRearCheckAndKnockbackStep)
{
    // sub_00409A50 (.c:136168): 170..190 deg rear check
    const std::array<SpatialNodeCandidate, 2> nodes{{
        {false, {0.0f, 0.0f, 0.0f}, 0.0f, 5.0f},
        {true, {10.0f, 0.0f, 10.0f}, 180.0f, 5.0f},
    }};
    SpatialRearCheckInput rearIn{};
    rearIn.primaryBox = {{8.0f, -2.0f, 8.0f}, {12.0f, 2.0f, 12.0f}};
    rearIn.attackYawDeg = 0.0f; // delta = 180 -> strictly inside (170, 190)
    rearIn.threshold = 50.0f;
    rearIn.candidates = nodes;

    const SpatialRearCheckResult rearHit = EvaluateSpatialActorRearCheck(rearIn);
    SYN_CHECK_EQ(rearHit.matchedIndex, 1);
    SYN_CHECK_EQ(rearHit.result, 1);

    rearIn.attackYawDeg = 10.0f; // delta = 170 -> boundary excluded (> 170)
    SYN_CHECK_EQ(EvaluateSpatialActorRearCheck(rearIn).result, 0);

    // sub_0040EF30 (.c:139397): 20.0u knockback along direction or yaw
    AvatarKnockbackInput kb{};
    kb.avatarPos = {0.0f, 0.0f, 0.0f};
    kb.targetMovePos = {100.0f, 0.0f, 0.0f};
    const AvatarKnockbackResult kbRes = ComputeAvatarKnockbackStep(kb);
    SYN_REQUIRE(kbRes.issuedMoveTo);
    SYN_CHECK(Near(kbRes.destination.x, 20.0f));
    SYN_CHECK(Near(kbRes.destination.z, 0.0f));

    kb.hasBlockingState2 = true;
    SYN_CHECK(ComputeAvatarKnockbackStep(kb).cancelledMovement);
}

SYN_TEST(Wave11Avatar, CombatPeaceModeAndClassSlotGates)
{
    // sub_004101C0 (.c:140067): 10s attack / 15s skill cooldown gates on peace toggle
    CombatModeToggleInput modeIn{};
    modeIn.targetMode = 0u;
    modeIn.nowSeconds = 20.0f;
    modeIn.lastAttackSec = 12.0f; // 8s < 10s -> 0x8C5
    const CombatModeToggleResult blockedAtk = EvaluateCombatModeToggle(modeIn);
    SYN_CHECK(!blockedAtk.applied);
    SYN_CHECK_EQ(blockedAtk.errorCode, kW11MsgPeaceCooldownActive);

    modeIn.lastAttackSec = 5.0f;
    modeIn.lastSkillSec = 6.0f; // 14s < 15s -> 0x8C5
    SYN_CHECK_EQ(EvaluateCombatModeToggle(modeIn).errorCode, kW11MsgPeaceCooldownActive);

    modeIn.nowSeconds = 25.0f;
    const CombatModeToggleResult allowed = EvaluateCombatModeToggle(modeIn);
    SYN_CHECK(allowed.applied);
    SYN_CHECK(allowed.enteredPeace);
    SYN_CHECK(allowed.resetTimers);

    // sub_00410D80, sub_00410FF0, sub_00411260, sub_0041C5A0, sub_0041D490, sub_0041D550
    AvatarClassSlots slots{};
    SetAvatarClassSlot(slots, 0u, 10, 3u, 2u); // Specialist
    SetAvatarClassSlot(slots, 1u, 49, 3u, 3u);
    SYN_CHECK_EQ(CountPromotedClassSlots(slots), 1u);
    SYN_CHECK(HasAvatarClassId(slots, 49));
    SYN_CHECK(!HasAvatarClassId(slots, 99));
    SYN_CHECK_EQ(ResolveClassTierErrorCode(8u), kW11MsgClassTier8Req);
    SYN_CHECK_EQ(ResolveClassTierErrorCode(9u), kW11MsgClassTier9Req);
    SYN_CHECK_EQ(ResolveClassTierErrorCode(10u), kW11MsgClassTier10Req);

    std::uint32_t err = 0u;
    slots.usedPromotions = 2u;
    SYN_CHECK(CheckPromotionTierAvailable(slots, err));
    slots.usedPromotions = 3u;
    SYN_CHECK(!CheckPromotionTierAvailable(slots, err));
    SYN_CHECK_EQ(err, kW11MsgPromoTierFull);

    SYN_CHECK(CheckSpecialistClassGate(slots, 4u, err));
    SYN_CHECK(!CheckSpecialistClassGate(slots, 2u, err));
    SYN_CHECK_EQ(err, kW11MsgUnitKeyClassMismatch);
}

SYN_TEST(Wave11Avatar, SfCastMaskCooldownAndAmmoMauChecks)
{
    // sub_004123D0, sub_00412A70, sub_00412D30
    SfTargetMaskInput maskIn{};
    maskIn.hasTarget = false;
    maskIn.maskAoeTerrain = true;
    maskIn.terrainPickPos = {12.0f, 3.0f, 44.0f};
    const SfTargetMaskResult aoeRes = EvaluateSfPreCastAndTargetMask(maskIn);
    SYN_REQUIRE(aoeRes.allowed);
    SYN_CHECK(aoeRes.usedTerrainAoe);
    SYN_CHECK(Near(aoeRes.resolvedCastPos.x, 12.0f));

    maskIn.isStealthBlockedSf = true;
    maskIn.isStealthedOrHidden = true;
    const SfTargetMaskResult stealthErr = EvaluateSfPreCastAndTargetMask(maskIn);
    SYN_CHECK(!stealthErr.allowed);
    SYN_CHECK_EQ(stealthErr.errorCode, kW11MsgStealthCastBlocked);

    // sub_00413B40, sub_00413C30, sub_004141D0
    SfCooldownGateInput cdIn{};
    cdIn.nowMs = 5000u;
    cdIn.lastSfItemCastMs = 4500u;
    cdIn.sfItemDelayMs = 2000u;
    SYN_CHECK_EQ(EvaluateSfCooldownAndBuffGate(cdIn).errorCode, kW11MsgSfCooldownNotReady);

    cdIn.sfItemDelayMs = 100u;
    cdIn.isBuffOrDebuff = true;
    cdIn.isPlayerTarget = true;
    cdIn.newSfTotalDurationMs = 10000u;
    cdIn.activeRemainingDurationMs = 1500u; // >= 10000/10 -> 0x95
    SYN_CHECK_EQ(EvaluateSfCooldownAndBuffGate(cdIn).errorCode, kW11MsgSfStrongerBuffActive);

    // sub_004128E0, sub_00413D50
    SfPostCastInput postIn{};
    postIn.autoAttackEnabled = true;
    postIn.targetMatchesLastAuto = true;
    postIn.avatarPos = {0.0f, 0.0f, 0.0f};
    postIn.targetPos = {10.0f, 0.0f, 0.0f};
    postIn.effectiveRange = 15.0f;
    postIn.isAutoSkillCast = true;
    const SfPostCastResult postRes = EvaluateSfPostCastContinuation(postIn);
    SYN_CHECK(postRes.continueAutoAttack);
    SYN_CHECK(postRes.clearedCastQueue);
    SYN_CHECK(postRes.resetAutoSkillFlags);

    SfCastTimestamps ts{};
    CommitSfCastCooldown(ts, 12345u, 1u, 1500u, true);
    SYN_CHECK_EQ(ts.lastSkillMs, 12345u);
    SYN_CHECK_EQ(ts.lastSkillDelayMs, 1500u);
    SYN_CHECK_EQ(ts.lastSfItemCastMs, 12345u);
    SYN_CHECK(ts.clearedTargetCache);

    // sub_00415320, sub_00415510, sub_00415680, sub_00416580
    RangedAmmoCompatInput ammoIn{};
    ammoIn.hasWeapon = true;
    ammoIn.weaponRequiresAmmo = true;
    ammoIn.weaponItemCode = kSpecialLauncherItemCode;
    ammoIn.ammoSlots[1] = {true, 1u, false, 99u};
    SYN_CHECK_EQ(EvaluateRangedAmmoCompat(ammoIn).errorCode, kW11MsgLauncherAmmoSlot13);

    MauMountGateInput mauIn{};
    mauIn.avatarDalant = 500u;
    mauIn.requiredFee = 1000u;
    SYN_CHECK_EQ(EvaluateMauMountGate(mauIn).errorCode, kW11MsgMauInsufficientFee);
    mauIn.avatarDalant = 2000u;
    mauIn.unitHp = 20u;
    mauIn.unitMaxHp = 100u;
    SYN_CHECK_EQ(EvaluateMauMountGate(mauIn).errorCode, kW11MsgMauLowDurability);

    SYN_CHECK_EQ(SelectAvatarAttackAnimIndex(true, false, 0u, 23), 0u);
    SYN_CHECK_EQ(SelectAvatarAttackAnimIndex(true, false, 0u, 85), 4u);
    const std::array<std::uint8_t, 2> list{7u, 11u};
    SYN_CHECK(CheckWildcardOrListMatch(false, list, 11u));
    SYN_CHECK(!CheckWildcardOrListMatch(false, list, 5u));
}

SYN_TEST(Wave11Avatar, DefenseEvasionAbsorbPtAndEquipStealthChecks)
{
    // sub_0041A210, sub_0041A360, sub_0041A480, sub_0041BEC0
    AvatarDefenseStatsInput defIn{};
    defIn.isPlayerOrMonster = false;
    defIn.unitBaseDefense = 100u;
    defIn.unitDefBonus = 20.0f;
    defIn.hasPromoDefBonus = true;
    defIn.hasDefenseMultiplierBuff = true;
    SYN_CHECK_EQ(ComputeAvatarTotalDefense(defIn), 330u); // (100+100+20) * 1.5

    const std::array<float, 5> uniform{10.0f, 10.0f, 10.0f, 10.0f, 10.0f};
    SYN_CHECK(Near(ComputeArmorEvasion(uniform), 100.0f)); // sum(10*w)*10 = 100
    SYN_CHECK(Near(ComputeArmorAbsorb(uniform), 10.0f));   // 100/10 = 10

    AvatarClassSlots classes{};
    SetAvatarClassSlot(classes, 0u, 1);
    SetAvatarClassSlot(classes, 1u, 2);
    const std::array<std::uint8_t, 4> ptTable{60u, 95u, 0u, 0u};
    SYN_CHECK_EQ(ComputeMaxPtCap(classes, ptTable, true), kMaxAvatarPtCap); // 95*1.1 -> cap 99

    // sub_0041D660, sub_0041EB80, sub_004621C0
    EquipAndUseChecksInput eq{};
    eq.equipWeaponSlot6 = true;
    eq.weaponSubtype = 3u;
    eq.hasShieldEquipped = true;
    std::uint32_t err = 0u;
    SYN_CHECK(!CheckTwoHandAndShieldConflict(eq, err));
    SYN_CHECK_EQ(err, kW11MsgTwoHandShieldConflict);

    const StealthStateResult hide = EvaluateStealthModeTransition(2, 0u, 2u);
    SYN_REQUIRE(hide.applied);
    SYN_CHECK_EQ(hide.setFlags, 0x200000u);
    SYN_CHECK_EQ(hide.clearFlags, 0x2000u);

    const std::array<std::uint8_t, 10> buffStatuses{0u, 0u, 2u, 0u};
    SYN_CHECK(HasBuffSlotStatusTwo(buffStatuses));

    // CPlayer checks: sub_0044F810, sub_0044FAC0, sub_0044FD10, sub_004504F0, sub_004510A0
    const PlayerMoveStepResult mv = EvaluatePlayerMoveStep(0x10000001u, 0u, 2u, 45.0f, false, true);
    SYN_CHECK(Near(mv.resolvedMoveYawDeg, 135.0f));
    SYN_CHECK(mv.moved);
    SYN_CHECK(mv.resetEquipSlot10State3);
    SYN_CHECK(CheckPlayerInteractionEligibility(1u, 0u, 0u, 3u));
}

SYN_TEST(Wave11Avatar, ActionQueueSfManagerAppliedSfAndMastery)
{
    // CActionQueue
    ActionQueueState q;
    ActionQueueEntry e{};
    e.queueIndex = 0u;
    e.actorKind = 9u;
    e.actorSerial = 500u;
    e.timestampMs = 1000u;
    e.readyFlag52 = true;
    e.sfCategory = 1u;
    e.remainingTicks = 2u;
    e.totalDamage = 100u;
    e.remainingDamage = 100u;
    e.hitReactionFlag14 = true;
    q.Enqueue(e, true);
    SYN_CHECK_EQ(q.Size(0u), 1u);
    SYN_CHECK_EQ(q.ActiveActorSerial(0u), 500u);

    ActionQueueEntry* ptr = q.FindByActor(0u, 9u, 500u);
    SYN_REQUIRE(ptr != nullptr);
    const ActionExecStepResult execRes = StepActionQueueExecution(*ptr, 200.0f, 100.0f, true, 0u);
    SYN_CHECK(execRes.executed);
    SYN_CHECK(execRes.updatedHp < 200.0f);
    SYN_CHECK_EQ(execRes.emittedHitStateId, 1610612737u);
    SYN_CHECK_EQ(q.PruneExpired(7000u), 1u);
    SYN_CHECK_EQ(q.TowerResetCount(), 1u);

    // CSF_Manager
    ExtendedSfManager sfMgr;
    ClassSkillSlot cs{};
    cs.effectId = 77u;
    cs.sfCategory = 2u;
    cs.totalDurationMs = 30000u;
    SYN_CHECK_EQ(sfMgr.UpsertClassSkill(cs), 1);
    SYN_CHECK_EQ(sfMgr.UpsertClassSkill(cs), 2);
    SYN_CHECK_EQ(sfMgr.QueryClassSkillRemainingMs(77u), 30000u);
    SYN_CHECK(sfMgr.RemoveClassSkillByEffectId(77u));

    // CAppliedSF
    AppliedSfStatState applied{};
    const std::array<ItemStatModEntry, 2> mods{{{1u, 33u, 0.0f}, {2u, 7u, 25.0f}}};
    ApplyItemStatModifiers(applied, mods, true, false, 10.0f, 20.0f, 5.0f);
    SYN_CHECK(applied.stealthRequested);
    SYN_CHECK(Near(applied.defenseBonus, 25.0f));
    SYN_CHECK(Near(applied.maxAttack[0], 20.0f));

    // CSFItem
    SYN_CHECK_EQ(ComputeForceIconKey(1073741826u, 2u, 4u), (2 * 16) | 4);
    SYN_CHECK_EQ(ComputeSkillIconKey(805306370u, 3u, 2u), (3 << 8) | 8);
    const SfMasteryResult mastery = ComputeSfMasteryLevelAndProgress(99999u, 1.0f);
    SYN_CHECK_EQ(mastery.level, kSfMaxMasteryLevel);
    SYN_CHECK(Near(mastery.progressPercent, kSfMaxProgressPercent));
}
} // namespace synaptix::world::tests
