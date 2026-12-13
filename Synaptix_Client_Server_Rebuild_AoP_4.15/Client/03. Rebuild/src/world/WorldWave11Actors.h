#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::world
{
// ===========================================================================
// 1. CPlayerProc & CUnitProc (IDA RF_Online_415.bin.c)
// ===========================================================================
inline constexpr std::size_t kPlayerVisualSlotCount = 11u;
inline constexpr std::size_t kUnitPartSlotCount = 7u;

struct VisualEquipSlotState
{
    bool occupied = false;
    bool renderable = false;
    bool hasMesh = false;
    std::uint8_t itemKind = 0;        // 6=weapon, 7=shield, 8=cloak, 27/10=siege
    std::uint8_t upgradeLevel = 0;
    std::uint8_t subModeByte640 = 0;  // CPlayerProc slot+640 weapon/shield stance
    std::uint32_t itemId = 0;
    std::uint32_t serial = 0;
    std::uint32_t tableId = 0;
    float scale = 1.0f;
    bool boneMatricesSynced = false;
    bool attachedToSkeleton = false;
};

struct PlayerProcState
{
    std::uint8_t raceClass = 0;       // 0..4 (Bellato/Cora M/F, Accretia)
    std::uint8_t gender = 0;          // 0..1
    std::uint8_t raceCode = 0;        // 4 = Accretia (1.5f weapon scale)
    std::uint8_t subPoseMode = 0;     // actor+16438
    std::uint8_t combatStance = 0;    // actor+614
    bool hasAltWeaponPose = false;    // actor+16436
    bool isSpecialGuard = false;      // flag 0x4000
    bool hasAnimMesh = false;
    std::array<VisualEquipSlotState, kPlayerVisualSlotCount> slots{};
    bool slot10SpecialChecked = false;
    std::uint32_t weaponTrailDetachedCount = 0;
    std::uint32_t clearedAnimCount = 0;
};

struct ActorVfxSpawnDesc
{
    std::uint32_t kind = 0;           // 1, 5, 6, 7, 8, 9
    std::uint32_t vfxId = 0xFFFFFFFFu;
    std::uint8_t elementType = 0;     // offset +36
    std::uint8_t hitAttr = 0xFFu;     // offset +37
    float scaleOrSpeed = 1.0f;        // offset +40
    std::uint32_t targetSerial = 0;   // offset +44
    std::uint32_t targetSubFlag = 0;  // offset +48
    std::uint32_t ownerSerial = 0;
    std::uint32_t actorKind = 0;
};

struct SkillWeaponItemContext
{
    bool valid = false;
    bool isForceSkill = false;        // item+24 == 1 (force/skill table) vs 0
    bool isSpecialForce = false;      // item+24 == 3
    bool isNeutralAnim = false;       // item+24 == 2 -> level 1
    bool hasSkillData = false;        // item+16 != 0
    std::uint16_t tableIndex = 0;
    std::uint8_t baseLevel = 1;       // item+32
    std::uint8_t bonusLevel = 0;      // item+33
    std::uint8_t elementType = 0;
    std::uint8_t elementTier = 0;     // 0..3
    std::uint8_t hitAttr = 0xFFu;
    std::uint8_t skillGroup = 0;      // sub_466540 (0..8)
    std::uint8_t weaponSubClass = 3;  // sub_46637E0 (1..4)
    std::uint8_t masterClass = 0;     // sub_4662C0 (0..2)
    bool hasAttackElement = false;    // sub_4663D0
};

struct PlayerTargetHeightContext
{
    bool hasTarget = false;
    float selfY = 0.0f;
    float targetY = 0.0f;
    float selfHalfHeight = 1.0f;
    float targetHalfHeight = 1.0f;
    float targetPitchRatio = 1.0f;    // sub_409B90
    core::Vec3 selfPos{};
    core::Vec3 targetPos{};
    bool targetIdleState0 = true;     // sub_407050(target, 0)
    std::uint8_t selfAttackSubMode = 0; // actor+16473 (1..5)
};

struct PlayerProcAnimLookupInput
{
    std::uint32_t actionId = 0;
    std::uint8_t raceClass = 0;       // 0..4
    std::uint8_t gender = 0;          // 0..1
    std::uint8_t combatStance = 0;    // actor+614
    bool hasAltWeaponPose = false;    // actor+16436
    std::uint8_t subPoseMode = 0;     // actor+16438
    std::uint8_t poseVariant = 0;     // sub_407320 (0..2)
    bool isClass4 = false;            // sub_40EF00(actor, 4)
    std::uint32_t weaponItemCode = 0; // sub_4154E0 -> (code & 0xFF00) >> 8
    bool hasWeapon = false;
    SkillWeaponItemContext activeSkill{};
    PlayerTargetHeightContext heightCtx{};
};

struct PlayerProcAnimLookupResult
{
    bool resolved = false;
    std::uint32_t resolvedAnimId = 0xFFFFFFFFu;
    std::uint32_t mode = 6;
    bool resetMotionFlag = false;
    std::vector<std::uint32_t> candidateIds;
};

struct PlayerEquipItemInput
{
    bool valid = false;
    bool slotOccupiedInWrapper = false;
    std::uint8_t rawSlotKind = 0;     // 0..11 or 27
    std::uint32_t itemId = 0;
    std::uint32_t serial = 0;
    std::uint32_t tableId = 0;
    std::uint8_t upgradeLevel = 0;
    bool allocSucceeded = true;
};

struct UnitProcState
{
    std::uint8_t gender = 0;
    std::uint8_t combatStance = 0;
    std::uint32_t frameId = 0;
    std::uint8_t armSlotKind = 40;    // >= 40
    std::uint8_t armSubType = 0;
    std::array<VisualEquipSlotState, kUnitPartSlotCount> partSlots{};
    bool subMeshReset = false;
};

// CPlayerProc functions
std::size_t ResetPlayerProcEquipSlots(PlayerProcState& proc) noexcept; // sub_004546F0 (.c:177085)
[[nodiscard]] ActorVfxSpawnDesc BuildPlayerAttackVfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId, bool hasTarget,
    std::uint32_t targetSerial, std::uint8_t targetSubFlag) noexcept; // sub_004552D0 (.c:177562)
[[nodiscard]] ActorVfxSpawnDesc BuildPlayerRangeVfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId,
    std::uint32_t weaponCode, std::uint32_t weaponSubVal,
    std::uint32_t innateCode, std::uint32_t innateSubVal) noexcept; // sub_00455400 (.c:177605)
[[nodiscard]] ActorVfxSpawnDesc BuildPlayerAction9VfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId,
    std::uint32_t siegeCode, std::uint32_t siegeSubVal) noexcept; // sub_00455540 (.c:177667)
[[nodiscard]] ActorVfxSpawnDesc BuildPlayerAction10VfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId) noexcept; // sub_00455740 (.c:177746)
[[nodiscard]] std::int32_t BuildForceVfxId(std::uint32_t actionId, const SkillWeaponItemContext& item) noexcept; // sub_00455940 (.c:177816)
[[nodiscard]] std::int32_t BuildSkillVfxId(std::uint32_t actionId, const SkillWeaponItemContext& item) noexcept; // sub_00455A00 (.c:177834)
[[nodiscard]] std::uint8_t ClassifyPlayerTargetHeight(const PlayerTargetHeightContext& ctx) noexcept; // sub_004562B0 (.c:178148)
[[nodiscard]] std::uint32_t BuildPlayerSkillAnimCode(
    std::uint8_t raceClass, std::uint8_t gender, const SkillWeaponItemContext& skill) noexcept; // sub_00456490 (.c:178211)
[[nodiscard]] std::int32_t BuildPlayerForceAnimCandidate(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId,
    const SkillWeaponItemContext& skill, bool useWeaponCode, std::uint32_t weaponCode) noexcept; // sub_00456710 (.c:178305)
[[nodiscard]] std::vector<std::int32_t> BuildPlayerForceAnimCandidates(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId,
    const SkillWeaponItemContext& skill, std::uint32_t weaponCode) noexcept; // sub_00456660 (.c:178276)
[[nodiscard]] std::vector<std::uint32_t> GeneratePlayerAnimCandidates(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId, std::uint32_t mode,
    std::uint8_t weaponTry0, std::uint8_t heightClass); // sub_00456030 / 4560C0 / 456160 / 4561F0
[[nodiscard]] PlayerProcAnimLookupResult ResolvePlayerProcActionAnim(
    const PlayerProcAnimLookupInput& input, std::span<const std::uint32_t> availableAnimIds); // sub_00455EC0 (.c:178016)
bool EquipPlayerVisualSlotById(PlayerProcState& proc, std::uint8_t rawSlotKind,
                               std::uint32_t itemId, bool allocSucceeded = true) noexcept; // sub_00456FE0 (.c:178575)
bool EquipPlayerVisualSlotFromItem(PlayerProcState& proc, const PlayerEquipItemInput& item) noexcept; // sub_00457250 (.c:178652)
bool EquipPlayerVisualSlotIfEmpty(PlayerProcState& proc, const PlayerEquipItemInput& item) noexcept; // sub_00457380 (.c:178685)

// CUnitProc functions
std::size_t ResetUnitProcPartSlots(UnitProcState& unit) noexcept; // sub_00457E30 (.c:178961)
[[nodiscard]] ActorVfxSpawnDesc BuildUnitAction6VfxDesc(
    const UnitProcState& unit, std::uint32_t actionId, bool hasTarget,
    std::uint32_t targetSerial) noexcept; // sub_004584F0 (.c:179188)
[[nodiscard]] std::vector<std::uint32_t> BuildUnitAnimCandidates(
    const UnitProcState& unit, std::uint32_t animMode) noexcept; // sub_00458950 (.c:179389)

// ===========================================================================
// 2. CCharacter & CCharacterMgr (IDA RF_Online_415.bin.c)
// ===========================================================================
struct CharacterMoveStepInput
{
    core::Vec3 position{};
    core::Vec3 targetPos{};
    bool hasTargetMove = false;       // actor+760
    bool isPlayerKind = false;        // kind == 1
    bool isLocalAvatar = false;       // kind == 15
    bool moveStoppedByStep = false;   // true when StepAlongPath returns -1.0f
    float snappedGroundY = 0.0f;
    bool hasGroundSnap = false;
    bool pathWaypointReached = false;
    bool hasSlideFallback = false;
    core::Vec3 slideTargetPos{};
};

struct CharacterMoveStepResult
{
    core::Vec3 position{};
    core::Vec3 targetPos{};
    float turnSpeed = 12.0f;          // 3.0f for player, 12.0f otherwise
    bool startedPathTurn = false;
    bool slidToNextWaypoint = false;
    bool stoppedAtObstacle = false;
    bool stoppedLocalCameraReset = false;
    bool updatedLookTarget = false;
};

struct CharacterSfQueueEntry
{
    std::uint32_t targetSerial = 0;
    bool validTarget = true;
    bool hitNotified = false;
    float sfRemainingTime = 0.0f;
    bool alreadyAppliedOnTarget = false;
    bool targetIsLocalOrSpecial = false; // kind 15 or kind 9
    bool targetIsMoving = false;
    std::uint8_t targetCurrentHitCount = 0;
    float targetDist = 0.0f;
    float targetMaxSpeed = 1.0f;
    float targetCurrentAppliedTime = 0.0f;
    float targetAppliedDistance = 0.0f;
    bool targetKnockbackTriggered = false;
};

struct CharacterSfLoopInput
{
    bool sfQueueEnabled = true;       // sfList+20
    bool comboStepReady = false;      // sub_440BD0
    bool isCasterLocalOrPlayer = false;
    bool isCasterAction4 = false;
    std::uint8_t comboStepIndex = 0;
    float casterYaw = 0.0f;
    float casterRange = 30.0f;
    float comboStepKnockback = 15.0f; // table[1108 + 4*comboStep]
    bool flagA4 = false;
    bool flagA5 = false;
};

struct CharacterSfLoopResult
{
    std::size_t dispatchedCount = 0;
    std::uint8_t modeAppliedCount = 0;
    bool clearedQueue = false;
    std::vector<std::uint8_t> appliedModes; // 1..4 per dispatched entry
};

struct CharacterDeathReviveInput
{
    std::uint32_t actionId = 0;       // 0x50000000 or 0x50000001
    std::uint32_t flags = 0;
    std::uint32_t currentAction = 0;
    std::uint32_t actorType = 2;      // 2 = normal actor
    std::uint32_t currentTimeMs = 0;
    bool hasUiTargetMonitor = true;
};

struct CharacterDeathReviveResult
{
    std::uint32_t flags = 0;
    std::uint32_t currentAction = 0;
    std::uint32_t soundId = 0;
    float animSpeedScale = 1.0f;
    bool clearedMoveSpeedAndSf = false;
    bool clearedSelectionAndTarget = false;
    bool notifiedUiMonitor = false;
    bool revived = false;
    std::uint32_t reviveTimestampMs = 0;
    bool enabledRender = false;
};

struct CharacterEquipCompatInput
{
    bool hasVisualTable = true;
    std::uint8_t actorRaceSex = 0;
    std::uint8_t itemEquipSlotType = 0; // sub_462B50: 5, 7, 9, 10 valid
    std::uint8_t itemKind = 0;          // sub_40FE40: 9 -> slots 9..10, 10 -> slots 7..8
    std::uint32_t itemTableId = 0;
    std::uint32_t targetSlotIndex = 0;  // a5 when itemKind < 9
    std::array<std::uint8_t, 16> raceSexAllowed{};
    std::array<std::uint8_t, 12> slotItemKinds{};
    std::array<std::uint32_t, 12> slotTableIds{};
};

struct CharacterVisualColorState
{
    std::array<float, 7> colorR{};
    std::array<float, 7> colorG{};
    std::array<float, 7> colorB{};
    float alpha = 0.0f;               // +144
    float scaleX = 0.0f;              // +148
    float scaleAll = 0.0f;            // +160
    std::uint8_t dirtyFlag = 1;       // +164
    std::array<std::uint8_t, 3> tintBytes{};
    std::array<std::uint8_t, 15> blendBytes{};
    float primaryFactor = 0.0f;       // +220
    std::array<float, 2> dualScale{}; // +228
    struct AccessorySlot
    {
        std::int32_t id = 0;
        std::uint8_t active = 1;
        std::uint8_t mode = 1;
    };
    std::array<AccessorySlot, 6> accessories{};
    std::array<float, 8> tailBuffer{}; // +284 (+6 = 1.0f)
    std::uint8_t postFlag = 1;        // +316
};

struct ActorCollisionActorInfo
{
    bool valid = true;
    bool hasIgnoreFlag0x1000 = false;
    bool hasBlockFlag0x200000 = false;
    std::uint8_t moveState = 0;       // != 0xFF
    bool isPlayer = false;            // kind 0
    bool isMonster = false;           // kind 3
    std::uint8_t monsterPose = 0;     // 0 or 4
    bool isLocalAvatar = false;       // sub_409060
    std::uint8_t raceCode = 0;
    bool isDead = false;
    std::uint8_t combatStance = 0;    // == 2 -> 0.75f radius scale
    core::Vec3 position{};
    core::Vec3 prevPosition{};
    float bboxDiameter = 2.0f;
    float turnRate = 1.0f;
    float moveSpeed = 1.0f;
    float monsterScale = 1.0f;        // sub_409B90
};

struct ActorCollisionResult
{
    bool eligible = false;
    bool overlapped = false;
    bool resolvedByRollback = false;
    bool triggeredCameraBump = false;
    float localRadiusScale = 1.0f;
    float targetRadiusScale = 1.0f;
};

[[nodiscard]] CharacterMoveStepResult StepCharacterMoveAndSnap(const CharacterMoveStepInput& in) noexcept; // sub_00440550 (.c:166513)
bool ApplyCharacterSfLifecycleMode(std::uint8_t mode, const CharacterSfLoopInput& loopIn,
                                   CharacterSfQueueEntry& entry) noexcept; // sub_00440F80 (.c:166885)
void DispatchCharacterSfEntry(const CharacterSfLoopInput& loopIn, CharacterSfQueueEntry& entry,
                              bool comboStepReady, bool flagA4, bool flagA5,
                              CharacterSfLoopResult& out); // sub_00440D40 (.c:166798)
[[nodiscard]] CharacterSfLoopResult ProcessCharacterActiveSfQueue(
    const CharacterSfLoopInput& loopIn, std::span<CharacterSfQueueEntry> entries); // sub_00440AD0 (.c:166705)
[[nodiscard]] CharacterDeathReviveResult HandleCharacterDeathOrRevive(
    const CharacterDeathReviveInput& in) noexcept; // sub_004418C0 (.c:167238)
[[nodiscard]] ActorVfxSpawnDesc BuildCharacterAttackVfx(
    std::uint32_t actionId, bool hasTarget, std::uint32_t targetKind,
    std::uint32_t targetSerial, std::uint8_t targetSubFlag,
    const SkillWeaponItemContext& skill) noexcept; // sub_00441B80 (.c:167335)
[[nodiscard]] ActorVfxSpawnDesc BuildCharacterHitVfx(
    std::uint32_t actionId, std::uint8_t hitMode, bool hasOwner,
    std::uint32_t ownerKind, std::uint8_t ownerRaceSex,
    std::uint32_t ownerSerial) noexcept; // sub_00441D60 (.c:167406)
[[nodiscard]] bool CheckCharacterEquipVisualCompat(const CharacterEquipCompatInput& in) noexcept; // sub_00443D10 (.c:168369)
void InitCharacterColorScaleAlpha(CharacterVisualColorState& state) noexcept; // sub_00444800 (.c:168687)
void InitCharacterVisualState(CharacterVisualColorState& state) noexcept; // sub_00444760 (.c:168668)
[[nodiscard]] bool IsActorCollisionEligible(
    const ActorCollisionActorInfo& local, const ActorCollisionActorInfo& target) noexcept; // sub_00513DE0 (.c:287113)
[[nodiscard]] ActorCollisionResult ResolveActorCollisionPushApart(
    const ActorCollisionActorInfo& local, const ActorCollisionActorInfo& target,
    bool isCameraFollowMode) noexcept; // sub_00514030 (.c:287175)

// ===========================================================================
// 3. CWeatherTimetable (IDA RF_Online_415.bin.c)
// ===========================================================================
struct WeatherTimetableEntry
{
    std::int32_t recordId = 0;        // -1 = empty/sentinel slot
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint8_t weatherType = 255;   // 255 = invalid/inactive
    std::uint8_t transitionFlag = 0;
};

[[nodiscard]] const WeatherTimetableEntry* FindLatestWeatherEntry(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept; // sub_00774940 (.c:569188)
[[nodiscard]] const WeatherTimetableEntry* FindEarliestWeatherEntry(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept; // sub_00774AC0 (.c:569232)
[[nodiscard]] bool HasActiveWeatherTransitionBefore(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec) noexcept; // sub_00774C20 (.c:569270)
[[nodiscard]] bool FindWeatherTransitionWindow(
    std::span<const WeatherTimetableEntry> entries, float timeOfDaySec, std::uint8_t weatherType,
    float& outPrevSec, float& outNextSec) noexcept; // sub_00774DA0 (.c:569305)

// ===========================================================================
// 4. CTrap / CCrystal / CEventChar / Fixture / UnmannedMiner / CBaseNpc / Misc
// ===========================================================================
struct TrapRenderInput
{
    bool initialized = true;
    std::uint32_t flags = 0x2u;
    bool hasMesh = true;
    std::uint32_t currentAction = 0;
    float scale = 1.0f;
    bool boneSyncSucceeded = true;
};

struct TrapRenderResult
{
    bool rendered = false;
    bool updatedPostStep = false;
    float updatedScale = 1.0f;
    bool tintedRender = false;
    bool restoredScaleToOne = false;
};

struct TrapStateTransitionResult
{
    std::uint32_t flags = 0;
    std::uint32_t soundActionId = 0;
    bool playedSound = false;
};

struct CrystalStateTransitionResult
{
    std::uint32_t flags = 0;
    bool setFlag = false;
    bool clearedFlag = false;
};

struct EventCharTickInput
{
    std::uint32_t actorType = 0;      // 5 or 8
    std::uint32_t currentAction = 0;
    std::uint32_t flags = 0;
    bool isType1 = false;
    bool flag4565 = false;
    bool animPlaying = false;
    std::uint32_t actionStartMs = 0;
    std::uint32_t currentTimeMs = 0;
    float dtSeconds = 0.0f;
    float posY = 0.0f;
    bool hasFollowTarget = false;
    float currentTimeSec = 0.0f;
    float lastFollowMoveSec = 0.0f;
    std::int32_t attachedVfxHandle = -1;
};

struct EventCharTickResult
{
    float posY = 0.0f;
    std::uint32_t addedFlags = 0;
    std::uint32_t triggeredAction = 0;
    bool issuedMoveToTarget = false;
    float lastFollowMoveSec = 0.0f;
    std::int32_t attachedVfxHandle = -1;
    bool clearedAttachedVfx = false;
};

struct EventCharModeInput
{
    bool isDead = false;
    bool isKind5Or6 = false;
    std::uint8_t mode = 0;
    std::int32_t attachedVfxHandle = -1;
};

struct EventCharModeResult
{
    bool applied = false;
    std::uint8_t activeFlag4565 = 0;
    bool resetBoneBlend = false;
    bool enabledRender = false;
    std::uint32_t triggeredAction = 0;
    std::int32_t attachedVfxHandle = -1;
};

struct BaseNpcInitState
{
    std::uint32_t actorKind = 0;
    std::uint32_t meshPtr = 1;
    std::uint32_t recordPtr = 1;
    std::uint8_t variantFlag = 1;
    std::uint32_t dialogId = 1;
    std::uint8_t effectApplied = 1;
    std::array<std::uint8_t, 8> subSlots{1, 1, 1, 1, 1, 1, 1, 1};
    std::uint8_t postFlag = 1;
};

struct FixtureTransitionResult
{
    std::uint32_t mode = 0;
    std::uint32_t flags = 0;
    std::uint32_t soundActionId = 0;
    bool handled = false;
};

struct UnmannedMinerTickInput
{
    std::uint32_t currentAction = 0;
    bool animPlaying = false;
    bool hasBattery0 = false;
    bool hasBattery1 = false;
    std::uint32_t miningDurationMs = 1000;
    float currentTimeSec = 0.0f;
    float miningTimerStartSec = 0.0f;
};

struct UnmannedMinerTickResult
{
    float miningTimerStartSec = 0.0f;
    std::uint32_t nextAction = 0;
    bool triggeredAction = false;
};

inline constexpr std::size_t kMaxFilterListEntries = 5u;

struct NameFilterList
{
    std::array<std::string, kMaxFilterListEntries> entries{};
    std::uint8_t count = 0;
};

struct QueuedVfxEntry
{
    std::uint32_t kind = 0;
    std::uint32_t vfxId = 0;
    std::uint32_t targetKind = 0;
    std::uint32_t targetSerial = 0;
    std::uint32_t ownerSerial = 0;
    std::uint32_t targetSubFlag = 0;
    std::uint8_t elementType = 0;
    bool targetExists = true;
    bool targetHasActiveSf = true;
    bool targetIsKind9 = false;
    bool markedImpact = false;
    bool triggeredAreaNotify = false;
};

struct TutorialGuideEntry
{
    std::uint8_t minLevel = 0;
    std::uint8_t maxLevel = 255;
    std::uint8_t exactLevel = 0;
    std::uint8_t minSubVal = 0;
    std::uint8_t maxWindow = 10;
    std::int32_t soundIdRace = -1;
    std::int32_t soundIdCommon = -1;
    std::string messageRace;
    std::string messageCommon;
};

struct TutorialGuideState
{
    std::uint8_t playerRace = 0;      // 0..2
    std::uint32_t currentIndex = 0;
    std::array<std::vector<TutorialGuideEntry>, 3> raceGuides{};
};

struct TutorialGuideStepResult
{
    bool triggered = false;
    std::int32_t soundId = -1;
    std::string chatMessage;
    std::uint32_t nextIndex = 0;
};

// CTrap
[[nodiscard]] TrapRenderResult StepTrapRenderAndScale(const TrapRenderInput& in) noexcept; // sub_0045AB30 (.c:180535)
[[nodiscard]] ActorVfxSpawnDesc BuildTrapVfxDescriptor(
    std::uint32_t actionId, std::uint32_t trapTypeId, std::uint8_t trapGrade,
    std::uint32_t targetSerial, const SkillWeaponItemContext& skill,
    bool hasTrapTarget, std::uint32_t trapTargetSerial,
    std::uint32_t trapTargetSubFlag, bool hasPlayerAttackVfx,
    const ActorVfxSpawnDesc& baseAttackVfx) noexcept; // sub_0045B1C0 (.c:180739)
[[nodiscard]] TrapStateTransitionResult HandleTrapStateTransition(
    std::uint32_t flags, std::uint32_t actionId) noexcept; // sub_0045C6F0 (.c:181473)
[[nodiscard]] std::uint8_t GetTrapDominantElement(std::span<const std::uint8_t, 5> elements) noexcept; // sub_0045CB20 (.c:181619)

// CCrystal & CEventChar
[[nodiscard]] CrystalStateTransitionResult HandleCrystalStateTransition(
    std::uint32_t flags, std::uint32_t actionId) noexcept; // sub_0045D770 (.c:182033)
[[nodiscard]] EventCharTickResult StepEventCharTick(const EventCharTickInput& in) noexcept; // sub_0045D4A0 (.c:181936)
[[nodiscard]] EventCharModeResult SetEventCharActiveMode(const EventCharModeInput& in) noexcept; // sub_0045DCA0 (.c:182201)

// CBaseNpc & CNpc
void InitBaseNpcDefaults(BaseNpcInitState& state) noexcept; // sub_0045AA20 (.c:180507)
[[nodiscard]] float GetCharacterMoveSpeedByMode(std::span<const float, 3> modeSpeeds,
                                                std::uint8_t mode) noexcept; // sub_004427A0 (.c:167726)
[[nodiscard]] float GetCharacterCurrentMoveSpeed(std::span<const float, 3> modeSpeeds,
                                                 std::uint8_t currentMode) noexcept; // sub_00442800 (.c:167741)

// Fixture & UnmannedMiner
[[nodiscard]] std::uint8_t GetFixtureDominantElement(std::span<const std::uint8_t, 5> elements) noexcept; // sub_0044E430 (.c:173914)
[[nodiscard]] FixtureTransitionResult HandleFixtureStateTransition(
    std::uint32_t currentMode, std::uint32_t flags, std::uint32_t actionId) noexcept; // sub_0044E490 (.c:173927)
[[nodiscard]] std::int32_t MapFixtureActionToAnimIndex(std::uint32_t actionId) noexcept; // sub_0044E560 (.c:173950)
[[nodiscard]] std::int32_t ResolveFixtureOrMinerAnimSlot(std::uint32_t actionId) noexcept; // sub_0044E750 (.c:174028)
[[nodiscard]] UnmannedMinerTickResult StepUnmannedMinerTick(const UnmannedMinerTickInput& in) noexcept; // sub_0044EA60 (.c:174142)

// World commands / guides / lists
bool RemoveNameFromFilterList(NameFilterList& list, std::string_view name) noexcept; // sub_00433C80 (.c:159289)
[[nodiscard]] bool ContainsNameInFilterList(const NameFilterList& list, std::string_view name) noexcept; // sub_00433DC0 (.c:159325)
std::size_t FilterActiveVfxQueue(std::vector<QueuedVfxEntry>& queue); // sub_005C09C0 (.c:372711)
std::size_t ApplyVfxTargetImpact(std::span<QueuedVfxEntry> targetSfEntries) noexcept; // sub_005C0D40 (.c:372840)
[[nodiscard]] TutorialGuideStepResult StepTutorialGuidePrompt(
    TutorialGuideState& state, std::uint8_t level, std::uint8_t subVal, std::uint8_t windowVal,
    bool raceConditionReady, bool specialGuideFlag, bool subWindowAllowed); // sub_005DA480 (.c:386075)
bool SyncTutorialGuideIndexByLevel(TutorialGuideState& state, std::uint8_t level,
                                   std::uint8_t subVal) noexcept; // sub_005DA630 (.c:386144)
[[nodiscard]] bool HasQuestSlotType15(std::span<const std::uint8_t, 3> slotTypes) noexcept; // sub_005E18A0 (.c:389223)
} // namespace synaptix::world
