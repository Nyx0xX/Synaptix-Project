#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstdint>
#include <span>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// Native RF Online 4.15 CAvatar combat constants (IDA RF_Online_415.bin.c)
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t kCombatFlagCanTurnState = 0x10000000u;     // sub_4097A0 (.c:136060)
inline constexpr std::uint32_t kCombatFlagMovingState = 0x10000001u;      // 268435457: sub_40F8D0 / sub_4126E0
inline constexpr std::uint32_t kCombatFlagRestrictedState = 0x70000004u;  // 1879048196: sub_40F580 / sub_4131B0
inline constexpr std::uint32_t kCombatFlagActionLock = 0x00200000u;       // sub_4097A0 / sub_411710
inline constexpr std::uint32_t kCombatFlagAttackReady = 0x00008000u;      // sub_411710 (.c:140903)
inline constexpr std::uint32_t kCombatFlagTargetUnapproachable = 0x20000u;// sub_413880 (.c:142181)

inline constexpr std::uint8_t kItemTableTypeMax = 0x25u;                  // sub_41D210 (.c:147366): valid 0..0x25 (< 0x26)
inline constexpr std::uint8_t kItemTableTypeAnimusSpecial = 0x1Bu;        // 27: sub_41D210 / sub_41E540
inline constexpr std::uint8_t kItemTableTypeRangeScale = 0x23u;           // 35: sub_41E540 (.c:148045)
inline constexpr std::uint8_t kWeaponEquipSlotIndex = 6u;                 // sub_411710 / sub_413690 / sub_414550
inline constexpr std::uint8_t kShieldEquipSlotIndex = 7u;                 // sub_413690 (.c:142101)
inline constexpr std::uint8_t kSiegeKitEquipSlotIndex = 27u;              // sub_413880 (.c:142164)
inline constexpr std::uint8_t kUnitWeaponSlotCode = 0x29u;                // sub_411710 (.c:140920)

inline constexpr std::uint32_t kPeriodicCombatTickIntervalMs = 1000u;     // 0x3E8: sub_40F180 (.c:139484)
inline constexpr float kAvatarTargetInteractRange = 15.0f;                // sub_40F8D0 (.c:139714)
inline constexpr float kAvatarApproachPadding = 2.0f;                     // sub_40F8D0 (.c:139740) / sub_413880 (.c:142193)
inline constexpr float kAvatarMountedTurnScale = 0.75f;                   // sub_4097A0 (.c:136087)
inline constexpr float kAvatarPeriodicStepDistDefault = 40.0f;            // sub_40F180 (.c:139527)
inline constexpr float kAvatarPeriodicStepDistBoosted = 53.0f;            // sub_40F180 (.c:139529)
inline constexpr float kAvatarPeriodicMinMoveDelta = 2.0f;                // sub_40F180 (.c:139538)

// Localized failure / notification codes from sub_5DE430(dword_27BD4C0, code):
inline constexpr std::uint32_t kCombatMsgNone = 0u;
inline constexpr std::uint32_t kCombatMsgRestrictedInteract = 0x75u;      // sub_40F580 (.c:139599)
inline constexpr std::uint32_t kCombatMsgNoInteractCapability = 0x78u;    // sub_40F8D0 (.c:139758)
inline constexpr std::uint32_t kCombatMsgCannotBuffTarget = 0x84u;        // sub_412ED0 (.c:141829)
inline constexpr std::uint32_t kCombatMsgCannotDebuffTarget = 0x85u;      // sub_412ED0 (.c:141831)
inline constexpr std::uint32_t kCombatMsgStunned = 0x86u;                 // sub_4131B0 (.c:141877)
inline constexpr std::uint32_t kCombatMsgCannotAct = 0x87u;               // sub_4131B0 (.c:141935)
inline constexpr std::uint32_t kCombatMsgMountedUnitBlocked = 0x88u;      // sub_4131B0 (.c:141885)
inline constexpr std::uint32_t kCombatMsgRestrictedState = 0x89u;         // sub_4131B0 (.c:141891)
inline constexpr std::uint32_t kCombatMsgRequiresCombatMode = 0x8Au;      // sub_413340 (.c:141980)
inline constexpr std::uint32_t kCombatMsgActionClassRestricted = 0x8Bu;   // sub_413340 (.c:141961)
inline constexpr std::uint32_t kCombatMsgMissingRequiredBuff = 0x8Cu;     // sub_413340 (.c:141973)
inline constexpr std::uint32_t kCombatMsgInsufficientHp = 0x8Du;          // sub_413480 (.c:142022)
inline constexpr std::uint32_t kCombatMsgInsufficientFp = 0x8Eu;          // sub_413480 (.c:142015)
inline constexpr std::uint32_t kCombatMsgInsufficientSp = 0x8Fu;          // sub_413480 (.c:142008)
inline constexpr std::uint32_t kCombatMsgWrongWeaponType = 0x90u;         // sub_413690 (.c:142092)
inline constexpr std::uint32_t kCombatMsgMissingWeapon = 0x91u;           // sub_413690 (.c:142086)
inline constexpr std::uint32_t kCombatMsgMissingShield = 0x92u;           // sub_413690 (.c:142103)
inline constexpr std::uint32_t kCombatMsgItemEffectNotice = 0xA7u;        // sub_41E540 (.c:148066, 148085)
inline constexpr std::uint32_t kCombatMsgSelfResourceFull = 0x506u;       // sub_413570 (.c:142044)
inline constexpr std::uint32_t kCombatMsgItemTableMissing = 0x563u;       // sub_41E540 (.c:148041)
inline constexpr std::uint32_t kCombatMsgOutOfSiegeRange = 0x5F6u;        // sub_413880 (.c:142172)
inline constexpr std::uint32_t kCombatMsgInteractCancelAuto = 0x7E6u;     // sub_40F8D0 (.c:139727)
inline constexpr std::uint32_t kCombatMsgTargetOutOfReach = 0x7ECu;       // sub_413880 (.c:142185)
inline constexpr std::uint32_t kCombatMsgPvpTargetProtected = 0x8E5u;     // sub_412ED0 (.c:141834)
inline constexpr std::uint32_t kCombatMsgPvpCannotBuff = 0x8E6u;          // sub_412ED0 (.c:141819)
inline constexpr std::uint32_t kCombatMsgPvpCannotDebuff = 0x8E7u;        // sub_412ED0 (.c:141821)
inline constexpr std::uint32_t kCombatMsgInvalidActionSlot = 0xBFEu;      // sub_40B370 (.c:137178)
inline constexpr std::uint32_t kCombatMsgSpecialEffect55 = 0xE98u;        // sub_41E540 (.c:148106)
inline constexpr std::uint32_t kCombatMsgSpecialEffect56 = 0xE99u;        // sub_41E540 (.c:148111)

// ---------------------------------------------------------------------------
// 1. CAvatar shortest-360° yaw turn (sub_4097A0 .c:136038)
// ---------------------------------------------------------------------------
struct AvatarYawTurnInput
{
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    float currentYawDeg = 0.0f;
    float turnRateDegPerSec = 360.0f;
    float dtSeconds = 0.0f;
    std::uint32_t avatarStateFlags = kCombatFlagCanTurnState;
    bool hasActionLock0x200000 = false;
    bool inMountedUnit = false;
};

struct AvatarYawTurnResult
{
    bool allowed = false;
    float targetYawDeg = 0.0f;
    float targetYawRad = 0.0f;
    float shortestDeltaDeg = 0.0f;
    float shortestDeltaRad = 0.0f;
    float updatedYawDeg = 0.0f;
    float updatedYawRad = 0.0f;
    float remainingErrorDeg = 0.0f;
    float remainingErrorRad = 0.0f;
    float turnScale = 1.0f;
};

[[nodiscard]] float NormalizeYawDegrees(float yawDeg) noexcept;
[[nodiscard]] float DegreesToRadians(float deg) noexcept;
[[nodiscard]] float ComputeShortestYawDeltaDegrees(float currentYawDeg, float targetYawDeg) noexcept;
[[nodiscard]] float ComputeTargetYawDegrees(const core::Vec3& fromPos, const core::Vec3& targetPos,
                                            float fallbackYawDeg) noexcept;
[[nodiscard]] AvatarYawTurnResult StepAvatarYawTurn(const AvatarYawTurnInput& input) noexcept;

// ---------------------------------------------------------------------------
// 2. CAvatar equipment/monster/table requirements (sub_41D210 & sub_41E540)
// ---------------------------------------------------------------------------
struct AvatarEquipmentReqInput
{
    bool hasItemData = true;
    bool hasTableRecord = true;
    std::uint8_t itemTableType = 0u;           // 0..0x25 valid (< 0x26)
    std::uint32_t avatarLevel = 1u;
    std::uint32_t requiredLevel = 1u;
    std::uint32_t avatarRaceClassMask = 0xFFFFFFFFu;
    std::uint32_t requiredRaceClassMask = 0u;  // 0 = unrestricted
    std::uint32_t currentHp = 100u;
    std::uint32_t maxHp = 100u;
    std::uint32_t currentFp = 100u;
    std::uint32_t maxFp = 100u;
    std::uint32_t currentSp = 100u;
    std::uint32_t maxSp = 100u;
    bool hasActiveAnimusOrBuff = false;
    std::uint8_t currentSkillLevel = 0u;
    float recordMaxSkillLevel = 0.0f;
    std::uint8_t recordSpecialCode = 0u;       // 55 or 56 in sub_41D210 / sub_41E540
    std::int32_t activeSpecialType = 0;        // 52 for code 55, 53 for code 56
    std::uint32_t recordDurationOrScale = 0u;  // *(uint32*)(v21 + 424)
    bool hasActiveRangeScaleOverride = false;
    bool isRestrictedGrade8Or9 = false;
    bool mapAllowsGrade8Or9 = true;
    std::uint8_t zoneRestrictionMode = 0u;     // 3 triggers 0xA7 block in sub_41E540
    std::uint8_t activePotionSlotCount = 0u;
    std::uint8_t maxPotionSlots = 2u;
    std::uint32_t nowMs = 0u;
};

struct AvatarEquipmentReqResult
{
    bool passed = false;
    bool attackRangeScaleUpdated = false;
    float updatedAttackRangeScale = 0.0f;
    bool appliedTimedEffect = false;
    std::uint8_t assignedSlot = 0xFFu;
    std::uint32_t effectExpiryMs = 0u;
    std::uint32_t messageCode = kCombatMsgNone; // 0x563, 0xA7, 0xE98, 0xE99
};

// Mirrors sub_41D210 (.c:147346) item table 0..0x25 requirement check.
[[nodiscard]] bool CheckAvatarItemTableRequirement(const AvatarEquipmentReqInput& input) noexcept;

// Mirrors sub_41E540 (.c:148010) & sub_41D210 (.c:147346) combined dispatch, range/scale update, and 0x563/0xA7 emission.
[[nodiscard]] AvatarEquipmentReqResult EvaluateAvatarEquipmentAndTableEffect(
    const AvatarEquipmentReqInput& input) noexcept;

// ---------------------------------------------------------------------------
// 3. CAvatar attack/skill/range/restriction gates & dispatch
// ---------------------------------------------------------------------------
enum class AttackInitiationPath : std::uint8_t
{
    Blocked = 0,
    NormalAttack = 1,
    WeaponSkillAttack = 2,
    SkillOrForceAttack = 3
};

struct AttackInitiationInput
{
    std::uint8_t actionType = 4u; // 4 = normal attack, else SF/skill
    bool hasActionLock0x200000 = false;
    bool globalCombatLock = false;
    bool hasAttackReady0x8000 = true;
    bool hasTarget = false;
    std::uint32_t targetSerial = 0u;
    bool targetIsUnitOrTower = false;
    bool avatarInPvpOrSiegeMode = false;
    std::uint8_t avatarRideMode = 0u;       // 2 = mounted unit (MAU)
    bool unitHasWeaponSlot0x29 = false;
    std::uint32_t unitWeaponSkillId = 0xFFFFFFFFu;
    bool hasWeaponSlot6 = false;
    std::uint8_t weaponSubtype = 0u;        // 6 (bow/gun) or 11 (launcher)
    bool weaponAmmoSkillReady = false;
    std::uint32_t weaponAmmoSkillId = 0xFFFFFFFFu;
    std::int32_t downstreamResult = 2;      // 2 = success, 1 = soft-fail, 0 = abort/move
};

struct AttackInitiationResult
{
    std::int32_t resultCode = 0;            // 0 = blocked/abort, 1 = soft fail, 2 = succeeded
    AttackInitiationPath path = AttackInitiationPath::Blocked;
    bool targetUpdated = false;
    std::uint32_t resolvedSkillId = 0xFFFFFFFFu;
    bool clearedPendingFlag = false;        // sub_41EE10(this, 0) when result == 2
};

// Mirrors sub_411710 (.c:140884).
[[nodiscard]] AttackInitiationResult EvaluateAttackInitiation(const AttackInitiationInput& input) noexcept;

struct CastRestrictionInput
{
    bool isStunned = false;
    bool canAct = true;
    bool inMountedUnit = false;
    bool unitWeaponRestricted0x28 = false;
    std::uint32_t avatarStateFlags = 0u;    // 0x70000004 (1879048196) -> 0x89
    bool isAttackSkill = false;
    bool inCombatMode = true;
    std::uint8_t actionClass = 0u;          // 0..3 (2,3 fold to 0 per sub_413340)
    std::array<bool, 8> actionClassRestrictionMatrix{};
    std::uint8_t skillSubMask = 0u;         // bits 0..3 tested against restriction matrix
    std::uint8_t requiredBuffId = 0xFFu;    // 0xFF = none
    bool hasRequiredBuff = false;
    bool hasActiveCastLock = false;
    std::uint32_t costHp = 0u;
    std::uint32_t costFp = 0u;
    float fpCostScale = 1.0f;
    std::uint32_t costSp = 0u;
    std::uint32_t currentHp = 100u;
    std::uint32_t maxHp = 100u;
    std::uint32_t currentFp = 100u;
    std::uint32_t maxFp = 100u;
    std::uint32_t currentSp = 100u;
    std::uint32_t maxSp = 100u;
    bool targetIsSelf = false;
    bool skillRestoresHp = false;
    bool skillRestoresFp = false;
    bool skillRestoresSp = false;
    bool requiresSpecificWeapon = false;
    bool hasWeaponSlot6 = false;
    std::uint16_t allowedWeaponTypeMask = 0u;
    std::uint8_t equippedWeaponType = 0u;
    bool requiresShield = false;
    bool hasShieldSlot7 = false;
};

struct CastRestrictionResult
{
    bool allowed = false;
    std::uint32_t failureCode = kCombatMsgNone;
};

// Mirrors sub_4131B0 (.c:141866) including sub_413340 / sub_413480 / sub_413570 / sub_413690.
[[nodiscard]] CastRestrictionResult CheckCombatCastRestrictions(const CastRestrictionInput& input) noexcept;

enum class SkillRangeStatus : std::uint8_t
{
    InRange = 0,
    NeedsApproach = 1,
    OutOfSiegeRange = 2,
    TargetUnreachable = 3
};

struct SkillRangeCheckInput
{
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    bool selfOnlyOrGlobal = false;
    bool targetIsSelf = false;
    bool hasTargetActor = true;
    bool targetHasFlag0x20000 = false;
    bool hasSiegeKitSlot27 = false;
    float siegeMinRange = 0.0f;
    float weaponBaseRange = 20.0f;
    float skillBonusRange = 0.0f;
    float targetRadius = 0.0f;
};

struct SkillRangeCheckResult
{
    SkillRangeStatus status = SkillRangeStatus::InRange;
    float distance = 0.0f;
    float effectiveMaxRange = 0.0f;
    float approachDistance = 0.0f;
    std::uint32_t failureCode = kCombatMsgNone; // 0x5F6 or 0x7EC
};

// Mirrors sub_413880 (.c:142133) & range bonus aggregation from sub_413F00 (.c:142385).
[[nodiscard]] SkillRangeCheckResult CheckSkillRange(const SkillRangeCheckInput& input) noexcept;

struct AttackDelayInput
{
    std::int32_t baseDelayMs = 1000;
    std::uint8_t actionType = 4u;           // 0/2 = skill, 1 = force, 3/4 = normal/unit attack
    bool inMountedUnit = false;
    bool hasWeaponSlot6 = false;
    std::uint8_t weaponType = 0u;           // 5,6,8 = ranged; 7,11 = staff/launcher; other = melee
    std::int32_t skillDelayModMelee = 0;    // +1400
    std::int32_t skillDelayModRanged = 0;   // +1404
    std::int32_t skillDelayModSpecial = 0;  // +1408
    std::int32_t forceDelayMod = 0;         // +1412
    std::int32_t attackDelayModMelee = 0;   // +1416
    std::int32_t attackDelayModRanged = 0;  // +1420
    std::int32_t attackDelayModSpecial = 0; // +1424
    std::int32_t launcherDelayMod = 0;      // +1428
    std::int32_t globalAttackSpeedMod = 0;  // +1660
};

// Mirrors sub_414550 (.c:142597).
[[nodiscard]] std::int32_t ComputeAttackDelayMs(const AttackDelayInput& input) noexcept;

struct SkillTargetEligibilityInput
{
    bool targetIsPlayerOrSelf = true; // sub_407050(a2, 0) || sub_407050(a2, 15)
    std::uint8_t casterRaceCode = 0u; // Bellato 0/1, Cora 2/3, Accretia 4/5 (race >> 1)
    std::uint8_t targetRaceCode = 0u;
    bool isFriendlySkill = false;     // a3 != 0
    bool casterPvpMode = false;       // sub_403110(this)
    bool targetPvpMode = false;       // sub_403110(a2)
    std::uint8_t casterAllianceId = 0u;
    std::uint8_t targetAllianceId = 0u;
    bool casterChaosModeDisabled = true; // sub_413160(this, 0)
    bool targetIsChaosOrEnemy = false;   // sub_413190(a2)
};

struct SkillTargetEligibilityResult
{
    bool eligible = false;
    std::uint32_t failureCode = kCombatMsgNone; // 0x84, 0x85, 0x8E5, 0x8E6, 0x8E7
};

// Mirrors sub_412ED0 (.c:141753).
[[nodiscard]] SkillTargetEligibilityResult ValidateSkillTargetEligibility(
    const SkillTargetEligibilityInput& input) noexcept;

enum class ActionDispatchKind : std::uint8_t
{
    None = 0,
    SpecialObjectAttack = 1,
    CastSkillSupport = 2,
    CastClassSkillSupport = 3,
    CastUnitSkillSupport = 4,
    CastBulletSkillSupport = 5,
    CastForceSupport = 6,
    CastForceAttack = 7,
    CastSkillAttack = 8
};

struct ActionDispatchInput
{
    bool hasAction = true;
    std::uint32_t avatarStateFlags = 0u;
    bool isGlobalSkill = false;
    bool targetIsSpecialObject = false;
    std::uint8_t sfClass = 0u;         // 0=Skill, 1=Force, 2=ClassSkill, 3=Bullet/Unit
    bool isAttackSkill = false;
    bool inMountedUnit = false;
    bool autoAttackEnabled = false;
};

struct ActionDispatchResult
{
    ActionDispatchKind kind = ActionDispatchKind::None;
    bool stopMovementSent = false;
    bool clearPendingAction = false;
};

// Mirrors sub_4126E0 (.c:141455).
[[nodiscard]] ActionDispatchResult DispatchValidatedAction(const ActionDispatchInput& input) noexcept;

enum class HotbarSlotWindowTarget : std::uint8_t
{
    None = 0,
    NpcShopWindow9 = 9,
    TrunkWindow12 = 12,
    TradeWindow13 = 13,
    UpgradeWindow27 = 27,
    ProcessWindow28 = 28,
    SpecialDialogWindow = 250
};

struct HotbarSlotResolveInput
{
    bool hasTargetActor = true;
    std::uint8_t slotIndex = 0u;
    std::array<std::uint8_t, 16> slotMapping{};
    std::array<std::uint8_t, 10> activeStateTable{};
    bool shopDataCached = true;
    bool shopActorFound = true;
};

struct HotbarSlotResolveResult
{
    bool resolved = false;
    std::uint8_t matchedActionCode = 0u;
    HotbarSlotWindowTarget targetWindow = HotbarSlotWindowTarget::None;
    bool requestedShopRefresh = false;
    std::uint32_t failureCode = kCombatMsgNone; // 0xBFE on failure
};

// Mirrors sub_40B370 (.c:137112).
[[nodiscard]] HotbarSlotResolveResult ResolveAvatarHotbarSlot(const HotbarSlotResolveInput& input) noexcept;

// ---------------------------------------------------------------------------
// 4. CAvatar 1000ms periodic combat tick (sub_40F180) & 15.0u interaction (sub_40F8D0)
// ---------------------------------------------------------------------------
struct PeriodicCombatTickState
{
    bool initialized = false;
    std::uint32_t lastTickMs = 0u;
};

struct PeriodicCombatTickInput
{
    std::uint32_t nowMs = 0u;
    bool isDead = false;
    bool canAct = true;
    bool inNormalMode = true;
    bool isFirstPerson = false;
    std::uint8_t directionMask = 0u;       // 1,2,4,5,6,8,9,10 for movement; 0 = combat target tick
    float cameraYawDeg = 0.0f;
    bool hasMoveSpeedBoost = false;
    core::Vec3 avatarPos{};
    float currentYawDeg = 0.0f;
    bool hasCombatTarget = false;
    bool targetAlive = true;
    core::Vec3 targetPos{};
    float turnRateDegPerSec = 360.0f;
    std::uint32_t avatarStateFlags = kCombatFlagCanTurnState;
    bool hasAttackReady0x8000 = true;
};

struct PeriodicCombatTickResult
{
    bool ticked = false;
    bool turnedTowardTarget = false;
    bool triggeredAttack = false;
    bool triggeredMoveStep = false;
    float updatedYawDeg = 0.0f;
    core::Vec3 projectedMoveTarget{};
};

// Mirrors sub_40F180 (.c:139464) 1000ms periodic gate + target facing / attack trigger & directional step.
[[nodiscard]] PeriodicCombatTickResult TickPeriodicCombat(PeriodicCombatTickState& state,
                                                          const PeriodicCombatTickInput& input) noexcept;

enum class TargetInteractionKind : std::uint8_t
{
    Npc = 0,
    GroundItem = 1,
    Player = 2
};

enum class TargetInteractionStatus : std::uint8_t
{
    NoTarget = 0,
    BlockedByStateFlag = 1,
    BlockedByCapability = 2,
    BlockedByAvatarState = 3,
    NeedsApproach = 4,
    Interacted = 5
};

struct TargetInteractionInput
{
    bool hasTarget = false;
    TargetInteractionKind targetKind = TargetInteractionKind::Npc;
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    std::uint32_t avatarStateFlags = 0u;      // 0x70000004 (1879048196) or 0x10000001 (268435457)
    bool hasInteractCapability = true;        // sub_414770(this, 1)
    bool canAct = true;                       // sub_414A70
    bool inNormalMode = true;                 // sub_4090B0(this, 0)
    std::uint8_t combatMode = 0u;             // 0=peace, 1=combat, 2=siege/unit
    bool isRunning = false;
    bool hasAutoActionActive = false;         // triggers 0x7E6 cancel
};

struct TargetInteractionResult
{
    TargetInteractionStatus status = TargetInteractionStatus::NoTarget;
    TargetInteractionKind dispatchedKind = TargetInteractionKind::Npc;
    float distance = 0.0f;
    float approachDistance = 0.0f;
    std::uint8_t savedCombatMode = 0u;
    bool exitedCombatMode = false;
    bool exitedRunMode = false;
    bool cancelledAutoAction = false;
    float faceTargetYawDeg = 0.0f;
    std::uint32_t messageCode = kCombatMsgNone; // 0x75, 0x78, 0x7E6
};

// Mirrors sub_40F8D0 (.c:139688) 15.0u target interaction + sub_40F580 (.c:139597) 0x70000004 gate.
[[nodiscard]] TargetInteractionResult EvaluateTargetInteraction(const TargetInteractionInput& input) noexcept;

} // namespace synaptix::world
