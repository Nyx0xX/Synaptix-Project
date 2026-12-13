#pragma once

#include "core/MathTypes.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 1. CNpc Click Interaction Gatekeeper (sub_460FA0 .c:183914)
// ---------------------------------------------------------------------------
struct NpcClickContext
{
    std::uint32_t npcSerial = 0;
    std::uint8_t npcRaceCode = 0xFFu; // 0xFF = neutral/all-race
    std::uint8_t localRaceMask = 0;   // compared against 2 * npcRaceCode when != 0xFF
    std::uint32_t npcMerchantIndex = 0;
    bool hasBlockingModalUi = false;  // Trade/Trunk/Guild/Upgrade/NpcDialog already open
    bool inGuild = false;
    std::uint8_t guildRank = 0;       // 5 = Guild Master triggers rank packet on case 0x21
    bool subRaceRestricted = false;   // sub_41C580
    bool siegeOrChipWarAllowed = false;
    std::array<std::uint8_t, 10> rawButtonCodes{};
};

struct NpcClickGateResult
{
    bool openedDialog = false;
    std::uint32_t selectedNpcSerial = 0;
    std::uint32_t merchantIndex = 0;
    std::uint32_t errorStringId = 0;      // 0x13C on race mismatch
    bool triggeredGuildMasterSync = false; // case 0x21 + guildRank == 5
    bool triggeredGuildMissingMsg = false; // case 6 / 0x10 without guild
    std::uint8_t buttonCount = 0;
    std::array<std::uint8_t, 10> buttonCodes{};
    std::array<bool, 10> buttonEnabled{};
};

[[nodiscard]] NpcClickGateResult EvaluateNpcClickInteraction(const NpcClickContext& ctx) noexcept;

// ---------------------------------------------------------------------------
// 2. Set-Item Effect Tracker (sub_470E30 .c:192758)
// ---------------------------------------------------------------------------
struct SetItemDef
{
    std::uint32_t setId = 0;
    std::uint8_t requiredPieces = 2;
    std::uint32_t pieceMaskRequired = 0; // bitmask of matching equip kinds
    bool raceCompatible = true;
};

struct ActiveSetSlot
{
    std::uint32_t setId = 0;
    std::uint8_t equippedCount = 0; // capped at 12 (0xC)
    std::uint8_t requiredPieces = 0;
    bool bonusActive = false;
};

class SetItemEffectTracker
{
public:
    static constexpr std::size_t kMaxActiveSets = 6;   // sub_470E30 (.c:192811)
    static constexpr std::uint8_t kMaxPieceCount = 12; // sub_470E30 (.c:192833)

    void RegisterSetDef(const SetItemDef& def);
    std::size_t ApplyEquipChange(std::uint8_t equipSlotKind, std::uint32_t pieceGroupMask, bool equipping);
    [[nodiscard]] const std::vector<ActiveSetSlot>& ActiveSets() const noexcept { return activeSets_; }
    void Clear() noexcept { activeSets_.clear(); }

private:
    std::vector<SetItemDef> defs_;
    std::vector<ActiveSetSlot> activeSets_;
};

// ---------------------------------------------------------------------------
// 3. CUnitProc MAU Model-156 Thruster / Footstep Dust / Siege VFX (sub_764790)
// ---------------------------------------------------------------------------
struct MauModel156Input
{
    std::uint8_t actorKind = 6;     // 6 = HolyStoneKeeper / MAU Unit
    std::uint32_t modelId = 156;    // 156 = MAU frame trigger
    float moveSpeedRatio = 0.0f;    // sub_76D080
    std::array<float, 2> footHeightDelta{2.0f, 2.0f}; // < 1.0f triggers step dust
    std::uint32_t actionState = 0;  // 0x20000001 = siege/attack
    std::uint32_t animElapsedMs = 0;
    std::uint8_t weaponSubMode = 0; // 0..3 -> 5600/5600/5600/4000 ms gate
};

struct MauModel156StepResult
{
    bool thrusterPlaying = false;
    std::uint32_t thrusterSoundId = 0; // 101508
    std::uint32_t startChimeSoundId = 0; // 0x18C84
    std::uint32_t footDustCount = 0;
    std::uint32_t footDustVfxId = 0;   // 0x2F2109CF
    bool siegeAttackFired = false;
    std::uint32_t siegeAttackSoundId = 0;
    std::uint32_t siegePrimaryVfxId = 0;   // (subMode << 24) | 0x201F09C2
    std::uint32_t siegeSecondaryVfxId = 0; // (subMode << 24) | 0x202F09C2
    float screenQuakeStrength = 0.0f;
};

class MauModel156FxState
{
public:
    static constexpr std::uint32_t kThrusterSoundId = 101508u;
    static constexpr std::uint32_t kFootDustVfxId = 0x2F2109CFu;
    static constexpr std::uint32_t kSiegeActionId = 0x20000001u;

    [[nodiscard]] MauModel156StepResult Step(const MauModel156Input& in) noexcept;

private:
    std::uint32_t activeThrusterSound_ = 0;
    std::array<bool, 2> footLatch_{false, false};
    std::uint32_t lastAttackFrameCursor_ = 0;
};

// ---------------------------------------------------------------------------
// 4. CSF_Manager Buff Slot & timeGetTime() Low-Time Blink (sub_447260..448B50)
// ---------------------------------------------------------------------------
struct SfTimedSlot
{
    std::uint8_t category = 0; // 0 = Buff (sub-cat 2), 1 = Debuff (sub-cat 3)
    std::uint8_t effectCode = 0;
    std::uint32_t effectId = 0;
    std::uint8_t level = 0;
    std::uint32_t totalDurationMs = 0;
    std::uint32_t remainingMs = 0;
    bool lowTimeBlink = false; // remainingMs <= totalDurationMs / 10 (sub_448B50)
};

class SfBuffSlotManager
{
public:
    static constexpr std::size_t kMaxSlotsPerCategory = 8; // sub_447260 (.c:170214)

    void Initialize(std::uint32_t nowMs) noexcept;
    // Returns: 0=rejected(lower level/invalid), 1=inserted, 2=refreshed existing
    int UpsertSlot(std::uint8_t category, std::uint8_t effectCode, std::uint32_t effectId, std::uint8_t level,
                   std::uint32_t durationMs, std::uint32_t nowMs);
    // Returns expired effect IDs removed during this tick
    std::vector<std::uint32_t> StepTimers(std::uint32_t nowMs);
    [[nodiscard]] const std::vector<SfTimedSlot>& Slots(std::uint8_t category) const noexcept;
    [[nodiscard]] std::size_t TotalActiveSlots() const noexcept;

private:
    std::array<std::vector<SfTimedSlot>, 2> categories_{};
    std::uint32_t lastTickMs_ = 0;
};

// ---------------------------------------------------------------------------
// 5. CPlanetWar Lgt.R3T / .rvp / EXT.spt Asset Loader (sub_8FA720 .c:779822)
// ---------------------------------------------------------------------------
struct PlanetZoneAuxFiles
{
    std::filesystem::path bspPath;
    std::filesystem::path lightmapPath; // <stem>Lgt.R3T
    std::filesystem::path vertexPresetPath; // <stem>.rvp
    std::filesystem::path extScriptPath; // <stem>EXT.spt
    bool hasBsp = false;
    bool hasLightmap = false;
    bool hasVertexPreset = false;
    bool hasExtScript = false;
};

[[nodiscard]] PlanetZoneAuxFiles ResolvePlanetZoneAuxFiles(const std::filesystem::path& baseMapStem,
                                                           bool checkDisk = true);

// ---------------------------------------------------------------------------
// 6. CGP_MainGame Target Click, Ctrl-Click & Hotbar Execution (sub_5478F0/547B90/548770)
// ---------------------------------------------------------------------------
enum class MainGameClickOutcomeKind : std::uint8_t
{
    None = 0,
    SelectTarget = 1,
    CtrlFollowOrInspect = 2,
    AttackSelectedTarget = 3,
    NpcApproachOrDialog = 4,
    LootItemBox = 5,
    ShowChatNotice = 6
};

struct MainGameTargetClickInput
{
    std::uint8_t actorKind = 0; // 0=Player, 1/10=Monster, 2=Npc, 3=ItemBox, 11=Unit/Special
    std::uint32_t clickedSerial = 0;
    std::uint32_t currentSelectedSerial = 0;
    bool ctrlHeld = false;
    bool localAlive = true;
    bool combatMode = false;
    bool targetAlive = true;
    bool targetFriendly = false;
    float distanceToTarget = 0.0f;
    float npcInteractRadius = 30.0f;
};

struct MainGameTargetClickResult
{
    MainGameClickOutcomeKind kind = MainGameClickOutcomeKind::None;
    std::uint32_t targetSerial = 0;
    float approachStopDist = 0.0f;
    bool enterCombatMode = false;
};

[[nodiscard]] MainGameTargetClickResult EvaluateMainGameTargetClick(const MainGameTargetClickInput& in) noexcept;

struct HotbarSkillSlotInput
{
    bool inGameActive = true;
    bool localAlive = true;
    bool skillCooldownReady = true;
    bool isAttackActionOnly = false;
    std::uint8_t skillSlotIndex = 0;
    std::uint32_t targetSerial = 0;
    bool selfCastAllowed = false;
};

enum class HotbarExecOutcomeKind : std::uint8_t
{
    Blocked = 0,
    AutoAttackTarget = 1,
    CastOnTarget = 2,
    CastOnSelfOrGround = 3,
    RequireTargetPrompt = 4
};

[[nodiscard]] HotbarExecOutcomeKind EvaluateHotbarSkillExecution(const HotbarSkillSlotInput& in) noexcept;

// ---------------------------------------------------------------------------
// 7. CCombat 'Damaged' Hit Feedback (sub_581F20 .c:347880)
// ---------------------------------------------------------------------------
struct CombatDamagedWireEntry
{
    std::uint32_t defenderSerial = 0;
    std::uint16_t rawDamage = 0; // 65534 (0xFFFE) signals critical/special hit with 0 HP delta
    std::uint32_t extraFlag = 0;
    std::uint16_t reflectDamage = 0;
};

struct CombatDamagedFeedback
{
    std::uint32_t defenderSerial = 0;
    std::uint32_t appliedDamage = 0;
    bool criticalMarker = false;
    bool hasReflectDamage = false;
    std::uint16_t reflectDamage = 0;
    std::string feedbackTag; // "Damaged" (sub_581F20 .c:347910)
};

[[nodiscard]] std::vector<CombatDamagedFeedback> ProcessCombatDamagedFeedback(
    std::span<const CombatDamagedWireEntry> entries, std::uint8_t attackTypeCode, bool isSkillOrForce);
} // namespace synaptix::world
