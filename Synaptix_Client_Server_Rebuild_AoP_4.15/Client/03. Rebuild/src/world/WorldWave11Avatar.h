#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// Native RF Online 4.15 CAvatar / CPlayer / SF / ActionQueue constants
// ---------------------------------------------------------------------------
inline constexpr float kAvatarRearCheckThreshold = 50.0f;           // sub_00409A50 (.c:136202)
inline constexpr float kAvatarRearArcMinDeg = 170.0f;               // sub_00409A50 (.c:136226)
inline constexpr float kAvatarRearArcMaxDeg = 190.0f;               // sub_00409A50 (.c:136226)
inline constexpr float kAvatarKnockbackStepDistance = 20.0f;        // sub_0040EF30 (.c:139414, 139418)
inline constexpr float kAvatarPeaceCombatCooldownSec = 10.0f;       // sub_004101C0 (.c:140097)
inline constexpr float kAvatarPeaceSkillCooldownSec = 15.0f;        // sub_004101C0 (.c:140098)
inline constexpr std::uint32_t kAvatarGcdBaseMs = 1000u;            // sub_004141D0 (.c:142511)
inline constexpr std::uint32_t kActionQueueEntryTimeoutMs = 5000u;  // sub_0044A6B0 (.c:171734)
inline constexpr std::uint32_t kActionQueuePollTimeoutMs = 4000u;   // sub_0044B340 (.c:172171)
inline constexpr std::uint32_t kSpecialLauncherItemCode = 0x00A11107u; // sub_00415320 (.c:143051)
inline constexpr std::uint8_t kMaxAvatarPtCap = 99u;                // sub_0041BEC0 (.c:146629)
inline constexpr std::uint8_t kSfMaxMasteryLevel = 7u;              // sub_00465F70 (.c:186675)
inline constexpr float kSfMaxProgressPercent = 99.989998f;          // sub_00465F70 (.c:186681, 186695)

// Localized error / UI message codes cited across CAvatar & CSFItem
inline constexpr std::uint32_t kW11MsgCannotActMode = 0x79u;        // sub_004101C0 (.c:140082)
inline constexpr std::uint32_t kW11MsgCannotAttackTarget = 0x80u;   // sub_00411D30 (.c:141129)
inline constexpr std::uint32_t kW11MsgSfFriendlyOnly = 0x81u;       // sub_004123D0 (.c:141363)
inline constexpr std::uint32_t kW11MsgSfTargetMaskZero = 0x82u;     // sub_004123D0 (.c:141369)
inline constexpr std::uint32_t kW11MsgSfCooldownNotReady = 0x93u;   // sub_00413B40 (.c:142261)
inline constexpr std::uint32_t kW11MsgSfGlobalDelayBusy = 0x94u;   // sub_00413B40 (.c:142263)
inline constexpr std::uint32_t kW11MsgSfStrongerBuffActive = 0x95u; // sub_00413C30 (.c:142305)
inline constexpr std::uint32_t kW11MsgAmmoIncompatible = 0x97u;     // sub_00415320 (.c:143078)
inline constexpr std::uint32_t kW11MsgMauInsufficientFee = 0x98u;   // sub_00415510 (.c:143132)
inline constexpr std::uint32_t kW11MsgMauLowDurability = 0x99u;     // sub_00415510 (.c:143120)
inline constexpr std::uint32_t kW11MsgScrollLevelTooLow = 0x9Bu;    // sub_0041C990 (.c:147033)
inline constexpr std::uint32_t kW11MsgPotionRecoveryBlocked = 0x9Eu;// sub_0041CF30 (.c:147250)
inline constexpr std::uint32_t kW11MsgPotionCooldownActive = 0x9Fu; // sub_0041D040 (.c:147288)
inline constexpr std::uint32_t kW11MsgPotionReqFailed = 0xA0u;      // sub_0041D040 (.c:147317)
inline constexpr std::uint32_t kW11MsgUnitKeyPtTooLow = 0xA4u;      // sub_0041CD90 (.c:147211)
inline constexpr std::uint32_t kW11MsgTwoHandShieldConflict = 0xA5u;// sub_0041D660 (.c:147534)
inline constexpr std::uint32_t kW11MsgShieldTwoHandConflict = 0xA6u;// sub_0041D660 (.c:147543)
inline constexpr std::uint32_t kW11MsgPromoTierFull = 0x4D3u;       // sub_0041D490 (.c:147464)
inline constexpr std::uint32_t kW11MsgUnitKeyClassMismatch = 0x507u;// sub_0041D550 (.c:147485)
inline constexpr std::uint32_t kW11MsgOutOfSiegeRange = 0x5F6u;     // sub_00411EA0 (.c:141197)
inline constexpr std::uint32_t kW11MsgSiegeSfRequired = 0x5F7u;     // sub_004123D0 (.c:141398)
inline constexpr std::uint32_t kW11MsgInvalidNormalTarget = 0x6BFu; // sub_00411C30 (.c:141097)
inline constexpr std::uint32_t kW11MsgPotionPartyBlocked = 0x75Bu;  // sub_0041CF30 (.c:147239)
inline constexpr std::uint32_t kW11MsgInvalidTargetMask = 0x791u;   // sub_00412A70 (.c:141642)
inline constexpr std::uint32_t kW11MsgSiegeAmmoMismatch = 0x7EBu;    // sub_004123D0 (.c:141391)
inline constexpr std::uint32_t kW11MsgStealthCastBlocked = 0x803u;  // sub_004123D0 (.c:141380)
inline constexpr std::uint32_t kW11MsgPeaceCooldownActive = 0x8C5u; // sub_004101C0 (.c:140100)
inline constexpr std::uint32_t kW11MsgUseDeadOrFalling = 0x8C7u;    // sub_0041C990 (.c:147010)
inline constexpr std::uint32_t kW11MsgUseChaosBlocked = 0x8EBu;     // sub_0041C990 (.c:147022)
inline constexpr std::uint32_t kW11MsgClassTier8Req = 0x96Cu;       // sub_0041C5A0 (.c:146884)
inline constexpr std::uint32_t kW11MsgClassTier10Req = 0x997u;      // sub_0041C5A0 (.c:146894)
inline constexpr std::uint32_t kW11MsgClassTier9Req = 0x998u;       // sub_0041C5A0 (.c:146889)
inline constexpr std::uint32_t kW11MsgUseBattleBlocked = 0x99Fu;    // sub_0041C990 (.c:147016)
inline constexpr std::uint32_t kW11MsgInvalidSfCategory = 0xBFFu;   // sub_004123D0 (.c:141405)
inline constexpr std::uint32_t kW11MsgLauncherAmmoSlot13 = 0xC00u;  // sub_00415320 (.c:143057)
inline constexpr std::uint32_t kW11MsgCannotSelfCast = 0xC19u;      // sub_00464760 (.c:185814)
inline constexpr std::uint32_t kW11MsgUnitKeyLevelGap = 0xDF0u;     // sub_0041CD90 (.c:147219)
inline constexpr std::uint32_t kW11MsgAnimusHpFull = 0xE96u;        // sub_0041D040 (.c:147312)
inline constexpr std::uint32_t kW11MsgAnimusEffectReq = 0xE97u;     // sub_0041D040 (.c:147310)

// ---------------------------------------------------------------------------
// 1. CAvatar spatial rear check & 20.0u knockback (sub_00409A50, sub_0040EF30)
// ---------------------------------------------------------------------------
struct SpatialAabb
{
    core::Vec3 min{};
    core::Vec3 max{};
};

struct SpatialNodeCandidate
{
    bool enabled = true;
    core::Vec3 position{};
    float yawDeg = 0.0f;
    float radius = 10.0f;
};

struct SpatialRearCheckInput
{
    SpatialAabb primaryBox{};
    SpatialAabb secondaryBox{};
    float attackYawDeg = 0.0f;
    float threshold = 50.0f;
    float radiusScale = 1.0f;
    std::span<const SpatialNodeCandidate> candidates{};
};

struct SpatialRearCheckResult
{
    std::int32_t result = -1; // -1=no node hit, 0=false, 1=true (rear arc or secondary AABB)
    std::int32_t matchedIndex = -1;
    float yawDeltaDeg = 0.0f;
};

[[nodiscard]] SpatialRearCheckResult EvaluateSpatialActorRearCheck(const SpatialRearCheckInput& input) noexcept;

struct AvatarKnockbackInput
{
    core::Vec3 avatarPos{};
    core::Vec3 targetMovePos{};
    float yawDeg = 0.0f;
    bool worldMoveBlocked = false;    // sub_40F040(world, 0)
    bool hasBlockingState2 = false;   // sub_408820(this, 2)
    bool destinationBlocked = false;  // sub_50DF10 == 0 means navigable
};

struct AvatarKnockbackResult
{
    bool cancelledMovement = false;
    bool issuedMoveTo = false;
    core::Vec3 destination{};
};

[[nodiscard]] AvatarKnockbackResult ComputeAvatarKnockbackStep(const AvatarKnockbackInput& input) noexcept;

// ---------------------------------------------------------------------------
// 2. CAvatar combat/peace mode & class slot system
// ---------------------------------------------------------------------------
struct CombatModeToggleInput
{
    std::uint8_t mountState = 0u; // 2 = ignore
    bool canAct = true;
    std::uint8_t targetMode = 0u; // 0 = peace, 1 = combat
    float nowSeconds = 0.0f;
    float lastAttackSec = 0.0f;
    float lastSkillSec = 0.0f;
    std::uint32_t avatarStateFlags = 1u; // 1 or 0x70000004 broadcasts
};

struct CombatModeToggleResult
{
    bool applied = false;
    bool enteredCombat = false;
    bool enteredPeace = false;
    bool resetTimers = false;
    bool broadcastedPacket = false;
    std::uint32_t errorCode = 0u; // 0x79 or 0x8C5
};

[[nodiscard]] CombatModeToggleResult EvaluateCombatModeToggle(const CombatModeToggleInput& input) noexcept;

struct AvatarClassSlots
{
    std::array<std::int32_t, 4> slots{-1, -1, -1, -1};
    std::array<std::uint8_t, 4> slotClassTypes{0u, 0u, 0u, 0u}; // 3 = Specialist
    std::array<std::uint8_t, 4> slotMaxTiers{0u, 0u, 0u, 0u};
    std::uint8_t usedPromotions = 0u;
    bool classEquipAllowed = true; // sub_414770(this, 2)
};

void SetAvatarClassSlot(AvatarClassSlots& state, std::uint8_t slotIndex, std::int32_t classId,
                        std::uint8_t classType = 0u, std::uint8_t maxTier = 0u) noexcept;
[[nodiscard]] std::uint8_t CountPromotedClassSlots(const AvatarClassSlots& state) noexcept;
[[nodiscard]] bool HasAvatarClassId(const AvatarClassSlots& state, std::int32_t classId) noexcept;
[[nodiscard]] std::uint32_t ResolveClassTierErrorCode(std::uint32_t requiredClassTier) noexcept;
[[nodiscard]] bool CheckPromotionTierAvailable(const AvatarClassSlots& state, std::uint32_t& outErrorCode) noexcept;
[[nodiscard]] bool CheckSpecialistClassGate(const AvatarClassSlots& state, std::uint32_t itemEquipKind,
                                            std::uint32_t& outErrorCode) noexcept;

// ---------------------------------------------------------------------------
// 3. CAvatar attack/SF cast orchestrator, target masks, cooldown & GCD
// ---------------------------------------------------------------------------
[[nodiscard]] std::int8_t MapHotbarCastCategory(std::uint8_t inputCategory) noexcept;

struct SfTargetMaskInput
{
    bool hasTarget = false;
    bool targetIsAlive = true;
    bool targetAllowedByFaction = true;
    bool targetIsMonsterOrTower = false;
    bool targetIsPlayerOrSelf = false;
    std::uint8_t sfCategory = 0u;   // 3 = forced
    bool isValidSfCategory = true;
    bool isFriendlySupportOnly = false;
    bool sfTargetMaskZero = false;
    bool requiresSiegeMode = false;
    bool inSiegeMode = false;
    std::uint8_t siegeSubMode = 0u;
    std::uint32_t sfEffectId = 0u;  // 266476 / 266479
    bool isStealthBlockedSf = false;
    bool isStealthedOrHidden = false;
    bool isReviveSf = false;
    bool maskSelfPos = false;       // a2[461]
    bool maskAoeTerrain = false;    // a2[465]
    bool maskMonster = false;       // a2[464]
    bool maskFriendly = false;      // a2[462]
    bool maskHostile = false;       // a2[463]
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    core::Vec3 terrainPickPos{};
};

struct SfTargetMaskResult
{
    bool allowed = false;
    bool usedSelfPos = false;
    bool usedTerrainAoe = false;
    bool moveTowardTerrain = false;
    core::Vec3 resolvedCastPos{};
    std::uint32_t errorCode = 0u; // 0x81, 0x82, 0x5F7, 0x7EB, 0x803, 0xBFF, 0x791
};

[[nodiscard]] SfTargetMaskResult EvaluateSfPreCastAndTargetMask(const SfTargetMaskInput& input) noexcept;

struct SfCooldownGateInput
{
    std::uint32_t nowMs = 0u;
    std::uint8_t actionType = 0u; // 3/4 = normal/unit, 0/1/2 = SF
    std::uint32_t lastNormalAttackMs = 0u;
    std::uint32_t lastNormalDelayMs = 0u;
    std::uint32_t lastSkillMs = 0u;
    std::uint32_t lastSfItemCastMs = 0u;
    std::uint32_t sfItemDelayMs = 0u;
    bool sfQueueBusy = false;
    bool sameSfLocked = false;
    bool gmBypass = false;
    bool isPlayerTarget = false;
    bool isBuffOrDebuff = false;
    std::uint32_t activeRemainingDurationMs = 0u;
    std::uint32_t newSfTotalDurationMs = 0u;
};

struct SfCooldownGateResult
{
    std::int32_t gateState = 1; // 1=ready, 0=GCD/busy, -1=skill cooldown
    bool allowed = false;
    std::uint32_t errorCode = 0u; // 0x93, 0x94, 0x95
};

[[nodiscard]] SfCooldownGateResult EvaluateSfCooldownAndBuffGate(const SfCooldownGateInput& input) noexcept;

struct SfPostCastInput
{
    bool isForceCategory = false;
    bool autoAttackEnabled = false;
    bool targetMatchesLastAuto = false;
    bool hasRangeCheck = true;
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    float effectiveRange = 20.0f;
    bool isAutoSkillCast = false;
};

struct SfPostCastResult
{
    bool continueAutoAttack = false;
    bool clearedCastQueue = true;
    bool resetAutoSkillFlags = false;
};

[[nodiscard]] SfPostCastResult EvaluateSfPostCastContinuation(const SfPostCastInput& input) noexcept;

struct SfCastTimestamps
{
    std::uint32_t lastNormalAttackMs = 0u;
    std::uint32_t lastNormalDelayMs = 0u;
    std::uint32_t lastSkillMs = 0u;
    std::uint32_t lastSkillDelayMs = 0u;
    std::uint32_t lastSfItemCastMs = 0u;
    bool clearedTargetCache = false;
};

void CommitSfCastCooldown(SfCastTimestamps& state, std::uint32_t nowMs, std::uint8_t actionType,
                          std::uint32_t computedDelayMs, bool resetTargetCacheOnType21) noexcept;

struct NormalAttackCheckInput
{
    bool hasTarget = false;
    bool targetIsAlive = true;
    bool targetIsMonster = false;
    bool freePvpEnabled = false;   // 0xFF
    bool inCombatMode = true;
    bool canAct = true;
    bool hasSiegeKit = false;
    core::Vec3 avatarPos{};
    core::Vec3 targetPos{};
    float attackRange = 20.0f;
    float siegeMinRange = 10.0f;
    bool cooldownReady = true;
};

struct NormalAttackCheckResult
{
    std::int32_t status = 1; // 0=approach, 1=blocked/fail, 2=execute attack
    float approachDist = 0.0f;
    std::uint32_t errorCode = 0u; // 0x6BF, 0x80, 0x5F6
};

[[nodiscard]] NormalAttackCheckResult EvaluateNormalAttackCheck(const NormalAttackCheckInput& input) noexcept;

// ---------------------------------------------------------------------------
// 4. Ranged ammo, MAU mount, anim selector, defense/evasion/absorb/PT, equip
// ---------------------------------------------------------------------------
struct RangedAmmoCompatInput
{
    bool hasWeapon = false;
    bool raceCompatible = true;
    bool weaponRequiresAmmo = false; // 5, 6, 7, 11
    std::uint32_t weaponItemCode = 0u; // 0x00A11107 = special launcher
    struct AmmoSlot
    {
        bool present = false;
        std::uint32_t ammoSubtype = 0u; // 20 = special launcher ammo
        bool compatibleWithWeapon = false;
        std::uint32_t itemSerial = 0u;
    };
    std::array<AmmoSlot, 2> ammoSlots{}; // slots 12 & 13
};

struct RangedAmmoCompatResult
{
    bool allowed = false;
    std::uint8_t selectedSlot = 0xFFu; // 12 or 13
    std::uint32_t selectedAmmoSerial = 0u;
    std::uint32_t errorCode = 0u; // 0xC00, 0x97
};

[[nodiscard]] RangedAmmoCompatResult EvaluateRangedAmmoCompat(const RangedAmmoCompatInput& input) noexcept;

struct MauMountGateInput
{
    bool hasUnitKey = true;
    bool unitKeyValid = true;
    std::uint32_t keyErrorCode = 0u;
    std::uint32_t avatarDalant = 0u;
    std::uint32_t requiredFee = 0u;
    std::uint32_t pilotGrade = 3u;
    bool hasLicenseBypass = false;
    std::uint32_t unitHp = 100u;
    std::uint32_t unitMaxHp = 100u;
};

struct MauMountGateResult
{
    bool allowed = false;
    std::uint32_t errorCode = 0u; // 0x98, 0x99, or keyErrorCode
};

[[nodiscard]] MauMountGateResult EvaluateMauMountGate(const MauMountGateInput& input) noexcept;
[[nodiscard]] std::uint8_t SelectAvatarAttackAnimIndex(bool hasTargetPlayer, bool hasOverride,
                                                       std::uint8_t overrideIndex, int roll0To99) noexcept;
[[nodiscard]] bool CheckWildcardOrListMatch(bool wildcardFlag, std::span<const std::uint8_t> allowedValues,
                                            std::uint8_t candidate) noexcept;

struct AvatarDefenseStatsInput
{
    bool isPlayerOrMonster = true;
    std::uint32_t baseDefense = 0u;
    std::uint32_t unitBaseDefense = 0u;
    float unitDefBonus = 0.0f;
    bool hasPromoDefBonus = false; // class slot 49 & promoted
    bool hasDefenseMultiplierBuff = false; // sub_451830 (* 1.5)
    std::array<float, 5> armorEvasionValues{}; // helm, upper, lower, gloves, boots
    std::array<float, 5> armorAbsorbValues{};
};

[[nodiscard]] std::uint32_t ComputeAvatarTotalDefense(const AvatarDefenseStatsInput& input) noexcept;
[[nodiscard]] float ComputeArmorEvasion(const std::array<float, 5>& slotEvasion) noexcept;
[[nodiscard]] float ComputeArmorAbsorb(const std::array<float, 5>& slotAbsorb) noexcept;
[[nodiscard]] std::uint8_t ComputeMaxPtCap(const AvatarClassSlots& classes,
                                           std::span<const std::uint8_t> perClassMaxPt,
                                           bool hasDoublePromoSameBase) noexcept;

struct EquipAndUseChecksInput
{
    std::uint8_t avatarRace = 0u;
    std::uint32_t itemRaceMask = 0u;
    std::array<std::uint8_t, 5> raceCompatRow{};
    bool isDeadOrFalling = false;
    bool inSiegeMode = false;
    bool hasSiegeFlag = false;
    std::uint8_t pvpMode = 0u;
    std::uint32_t avatarLevel = 1u;
    std::uint32_t requiredScrollLevel = 1u;
    bool equipWeaponSlot6 = false;
    bool equipShieldSlot7 = false;
    std::uint8_t weaponSubtype = 0u; // 3 or 4 = 2-handed
    bool hasShieldEquipped = false;
    bool hasWeaponEquipped = false;
    std::uint8_t equippedWeaponSubtype = 0u;
    bool shieldBlockedByDebuff6 = false;
    bool potionTargetBlocked = false;
    bool potionRecoveryFlagBlocked = false;
    bool potionCooldownActive = false;
    bool potionReqPassed = true;
    bool potionIsAnimusType = false;
    bool potionHasActiveAnimus = false;
};

[[nodiscard]] bool CheckAvatarRaceCompat(std::uint32_t itemRaceMask, std::span<const std::uint8_t, 5> compatRow) noexcept;
[[nodiscard]] bool CheckSpecialUse0x16Or0x17(bool isType0x16, bool isDeadOrFalling, bool siegeRestricted,
                                            std::uint8_t pvpMode, std::uint32_t avatarLevel,
                                            std::uint32_t requiredLevel, std::uint32_t& outErrorCode) noexcept;
[[nodiscard]] bool CheckUnitKeyEligibility(bool hasClassFlag2, bool keyGradeGe4, std::uint8_t baseClassType,
                                           std::uint32_t unitPt, std::uint32_t requiredPt,
                                           std::uint32_t keyLevel, std::uint32_t avatarLevel,
                                           std::uint32_t& outErrorCode) noexcept;
[[nodiscard]] bool CheckPotionUseGate(const EquipAndUseChecksInput& input, std::uint32_t& outErrorCode) noexcept;
[[nodiscard]] bool CheckTwoHandAndShieldConflict(const EquipAndUseChecksInput& input, std::uint32_t& outErrorCode) noexcept;

struct StealthStateResult
{
    bool applied = false;
    std::uint32_t setFlags = 0u;
    std::uint32_t clearFlags = 0u;
    float posXOffset = 0.0f;
    std::uint8_t newStealthMode = 0u;
};

[[nodiscard]] StealthStateResult EvaluateStealthModeTransition(std::int32_t stealthGrade, std::uint8_t currentMode,
                                                               std::uint8_t targetMode) noexcept;
[[nodiscard]] bool HasBuffSlotStatusTwo(std::span<const std::uint8_t> slotStatuses) noexcept;

// ---------------------------------------------------------------------------
// 5. CPlayer movement yaw, emotes/warps, equip step, action & interaction
// ---------------------------------------------------------------------------
struct PlayerMoveStepResult
{
    bool clearedMountReady2304 = false;
    float resolvedMoveYawDeg = 0.0f;
    bool moved = false;
    bool resetEquipSlot10State3 = false;
};

[[nodiscard]] PlayerMoveStepResult EvaluatePlayerMoveStep(std::uint32_t stateFlags, std::uint8_t mountState,
                                                          std::uint8_t moveDirCode, float baseYawDeg,
                                                          bool isLocalPlayer, bool equipSlot10Idle) noexcept;
[[nodiscard]] std::uint32_t ResolveEmoteWarpCompletion(std::uint32_t currentActionId, bool animIdle,
                                                       std::uint32_t& outClearFlags,
                                                       bool& outDispatchEquip27) noexcept;
[[nodiscard]] bool CheckPlayerEquipStepTrigger(std::uint8_t equipType, std::uint8_t equipAnimState,
                                               bool animIdle) noexcept;
[[nodiscard]] std::uint8_t DispatchPlayerActionCategory(std::uint32_t actionId) noexcept;
[[nodiscard]] bool CheckPlayerInteractionEligibility(std::uint8_t actorKind, std::uint8_t localRace,
                                                     std::uint8_t targetRace, std::uint8_t targetSubRace) noexcept;

// ---------------------------------------------------------------------------
// 6. CActionQueue, CSF_Manager, CAppliedSF, CSFItem (WorldWave11SfQueue.cpp)
// ---------------------------------------------------------------------------
struct ActionQueueEntry
{
    std::uint8_t queueIndex = 0u;      // 0 = primary, 1 = secondary
    std::uint32_t actorKind = 0u;
    std::uint32_t actorSerial = 0u;
    std::uint32_t timestampMs = 0u;
    std::uint8_t actionType = 0u;      // 0 = attack/skill, 1 = wait-ready
    std::uint8_t sfCategory = 0u;      // 0..4
    bool processedFlag53 = false;
    bool readyFlag52 = false;
    bool executedFlag50 = false;
    bool hitReactionFlag14 = false;
    bool isCriticalFlag229 = false;
    std::uint8_t remainingTicks = 0u;  // +228
    std::uint32_t totalDamage = 0u;    // +54
    std::uint32_t appliedDamage = 0u;  // +55
    std::uint32_t remainingDamage = 0u;// +56
    std::uint32_t castMode51 = 0u;     // +51
};

class ActionQueueState
{
public:
    void Enqueue(const ActionQueueEntry& entry, bool setActive);
    bool RemoveByActor(std::uint8_t queueIndex, std::uint32_t actorKind, std::uint32_t actorSerial);
    void ClearQueue(std::uint8_t queueIndex);
    [[nodiscard]] const ActionQueueEntry* GetAt(std::uint8_t queueIndex, std::size_t index) const noexcept;
    [[nodiscard]] ActionQueueEntry* FindByActor(std::uint8_t queueIndex, std::uint32_t actorKind,
                                                std::uint32_t actorSerial) noexcept;
    void SyncCrossQueueFlags(std::uint8_t queueIndex) noexcept;
    void RemoveOwnerEntries(std::uint32_t ownerKind, std::uint32_t ownerSerial);
    std::size_t PruneExpired(std::uint32_t nowMs);
    std::size_t SweepProcessedZeroTicks();
    [[nodiscard]] std::size_t Size(std::uint8_t queueIndex) const noexcept;
    [[nodiscard]] std::uint32_t ActiveActorSerial(std::uint8_t queueIndex) const noexcept;
    [[nodiscard]] std::uint32_t TowerResetCount() const noexcept { return towerResetCount_; }

private:
    std::array<std::vector<ActionQueueEntry>, 2> queues_{};
    std::array<std::uint32_t, 2> activeSerials_{0u, 0u};
    std::uint32_t towerResetCount_ = 0u;
};

struct ActionExecStepResult
{
    bool executed = false;
    bool enteredIdle = false;
    float updatedHp = 0.0f;
    std::uint32_t emittedStateId = 0u;
    std::uint32_t emittedHitStateId = 0u;
};

[[nodiscard]] ActionExecStepResult StepActionQueueExecution(ActionQueueEntry& entry, float currentHp,
                                                            float targetHp, bool sfAllowed,
                                                            std::uint32_t hitRollParity) noexcept;
[[nodiscard]] std::uint32_t ComputeKnockbackDecayDurationMs(std::int32_t knockbackTier) noexcept;
[[nodiscard]] float StepKnockbackDecaySpeed(float speed, std::uint32_t elapsedMs, std::int32_t tier,
                                            bool& outFinished) noexcept;

struct ClassSkillSlot
{
    std::uint32_t effectId = 0u;
    std::uint8_t level = 1u;
    std::uint32_t startTimeMs = 0u;
    std::uint32_t totalDurationMs = 0u;
    std::uint32_t remainingMs = 0u;
    std::uint8_t effectTypeByte = 0u;
    std::uint8_t sfCategory = 0u; // 0=skill, 1=force, 2=classSkill
};

class ExtendedSfManager
{
public:
    static constexpr std::size_t kMaxClassSkills = 2; // sub_00447A30 (.c:170400)

    int UpsertClassSkill(const ClassSkillSlot& slot);
    [[nodiscard]] const ClassSkillSlot* FindClassSkillByEffectId(std::uint32_t effectId) const noexcept;
    bool RemoveClassSkillByEffectId(std::uint32_t effectId);
    bool RemoveClassSkillAt(std::size_t index);
    [[nodiscard]] std::uint32_t QueryClassSkillRemainingMs(std::uint32_t effectId) const noexcept;

    void UpsertTimedSlot(std::uint8_t subCategory, const ClassSkillSlot& slot);
    bool RemoveTimedSlot(std::uint8_t subCategory, std::uint32_t effectId);
    [[nodiscard]] const ClassSkillSlot* FindByEffectType(std::uint8_t effectTypeByte) const noexcept;
    [[nodiscard]] const ClassSkillSlot* FindByCategoryAndId(std::uint8_t sfCategory,
                                                            std::uint32_t effectId) const noexcept;
    [[nodiscard]] std::uint32_t QueryTimedRemainingMs(std::uint32_t effectId) const noexcept;
    void ClearAll() noexcept;
    [[nodiscard]] std::size_t ClassSkillCount() const noexcept { return classSkills_.size(); }

private:
    std::vector<ClassSkillSlot> classSkills_;
    std::array<std::vector<ClassSkillSlot>, 2> timedSlots_{}; // 0=buff(2), 1=debuff(3)
};

struct AppliedSfStatState
{
    std::array<float, 7> elementalResist{};
    std::array<float, 7> minAttack{};
    std::array<float, 7> maxAttack{};
    float defenseBonus = 0.0f;
    std::array<std::int32_t, 6> activeSetIds{-1, -1, -1, -1, -1, -1};
    bool stealthRequested = false;
    bool detectRequested = false;
    bool forceKillRequested = false;
};

struct ItemStatModEntry
{
    std::uint8_t modCategory = 0u; // 1=special opcode, 2..3=stat delta
    std::uint8_t modCode = 0u;
    float value = 0.0f;
};

void ApplySpecialSfOpcode(AppliedSfStatState& state, std::uint8_t opcode, bool isLocalPlayer) noexcept;
void ApplyItemStatModifiers(AppliedSfStatState& state, std::span<const ItemStatModEntry> entries, bool equip,
                            bool isWeapon, float weaponMinAtk, float weaponMaxAtk, float armorDef) noexcept;
[[nodiscard]] std::int32_t FindSetSlotIndexById(const AppliedSfStatState& state, std::int32_t setId) noexcept;

[[nodiscard]] std::int32_t ComputeForceIconKey(std::uint32_t actionId, std::uint32_t effectId,
                                               std::uint8_t level) noexcept;
[[nodiscard]] std::int32_t ComputeSkillIconKey(std::uint32_t actionId, std::uint32_t effectId,
                                               std::uint8_t level) noexcept;

struct SfTargetMaskFlags
{
    bool allowSelf = false;
    bool allowSameRace = false;
    bool allowOtherRace = false;
    bool allowMonster = false;
};

[[nodiscard]] bool CheckSfItemTargetMask(const SfTargetMaskFlags& mask, bool hasTarget, bool targetIsSelf,
                                         bool targetIsPlayer, std::uint8_t casterRace, std::uint8_t targetRace,
                                         bool targetIsMonster, std::uint32_t& outErrorCode) noexcept;

struct SfMasteryResult
{
    std::uint8_t level = 1u; // 1..7
    float progressPercent = 0.0f; // capped at 99.989998f
};

[[nodiscard]] SfMasteryResult ComputeSfMasteryLevelAndProgress(std::uint32_t hitCount,
                                                               float classCoeff = 1.0f) noexcept;

} // namespace synaptix::world
