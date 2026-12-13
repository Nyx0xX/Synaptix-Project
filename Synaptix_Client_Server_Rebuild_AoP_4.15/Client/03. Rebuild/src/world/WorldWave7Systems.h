#pragma once

#include "core/MathTypes.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/RpgSystems.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace synaptix::world
{
enum class ChatSlashKind : std::uint8_t
{
    Local = 0,
    Party = 1,            // /p (sub_4341A0)
    Guild = 2,            // /g (sub_434250)
    Race = 3,             // /r (sub_434300)
    All = 4,              // /all (sub_434840)
    Trade = 5,            // /t (sub_4348F0)
    Map = 6,              // /map (sub_434510)
    Whisper = 7,          // /w <name> <msg> (sub_434F50 / sub_435150)
    LastWhisper = 8,      // /re <msg> (sub_435250)
    RaceOrder = 9,        // /order (sub_434440)
    RaceBoss = 10,        // /boss (sub_4345F0)
    GuildSenate = 11,     // /senate (sub_4346B0)
    Representative = 12,  // /rep (sub_434790)
    GmNotice = 13,        // /notice (sub_434B10)
    Vote = 14,            // /vote (sub_4343A0)
    PartyRemoteInvite = 15, // /invite <name> (sub_434C60)
    Reprimand = 16,       // /reprimand <1..3> <target> (sub_434D10)
    CheckTime = 17,       // /time (sub_435310)
    Cheat = 18
};

struct ChatRouterContext
{
    std::string selfName;
    std::uint8_t playerLevel = 1;
    bool inParty = false;
    bool inGuild = false;
    std::uint8_t guildSenateRank = 0; // 0=none, >=1 senate check
    std::uint8_t councilRank = 0;     // >=2 boss/council
    bool isGm = false;
    std::uint32_t serverUptimeSec = 0;
};

struct ChatRouteResult
{
    bool valid = false;
    ChatSlashKind kind = ChatSlashKind::Local;
    std::string targetName;
    std::string body;
    std::string systemOutput;
    std::uint8_t sanctionType = 0; // 1..3 for /reprimand
    std::uint32_t errorStringId = 0;
};

// Routes all native RF 4.15 slash commands (ChatSystem::*ChatAction sub_434090..sub_435310).
class ChatCommandRouter
{
public:
    void SetLastWhisperSender(std::string_view senderName);
    [[nodiscard]] const std::string& LastWhisperSender() const noexcept { return lastWhisperSender_; }
    [[nodiscard]] ChatRouteResult ParseAndValidate(std::string_view input, const ChatRouterContext& ctx) const;

private:
    std::string lastWhisperSender_;
};

// Native CMacroChattingProcessor (sub_4F1080 / sub_4F1180 / sub_4F1280):
// 5-line auto-chat cycle @ 10.0s interval + 30.0s cooldown on stop.
class AutoChatMacroRunner
{
public:
    static constexpr std::size_t kLineCount = 5;
    static constexpr float kIntervalSec = 10.0f;
    static constexpr float kStopCooldownSec = 30.0f;

    void SetLines(const std::array<std::string, kLineCount>& lines);
    [[nodiscard]] const std::array<std::string, kLineCount>& Lines() const noexcept { return lines_; }

    bool Start() noexcept;
    void Stop() noexcept;
    [[nodiscard]] bool IsActive() const noexcept { return active_; }
    [[nodiscard]] float StopCooldownRemaining() const noexcept { return stopCooldownSec_; }
    [[nodiscard]] std::size_t CurrentLineIndex() const noexcept { return nextIndex_; }

    [[nodiscard]] std::string Step(float dtSeconds);

private:
    std::array<std::string, kLineCount> lines_{};
    bool active_ = false;
    std::size_t nextIndex_ = 0;
    float elapsedSinceEmitSec_ = kIntervalSec;
    float stopCooldownSec_ = 0.0f;
};

enum class ActionCategory : std::uint8_t
{
    Idle = 0,
    Move = 1,
    Attack = 2,
    Skill = 3,
    Force = 4,
    Die = 5,
    Damage = 6,
    Knockback = 7,
    Sit = 8,
    Gesture = 9,
    Special = 10
};

struct ActorActionRuntime
{
    std::uint32_t actionId = 0; // Top nibble 1..10, 0x50000000 -> 0x50000001 -> Idle
    float actionTimerSec = 0.0f;
    std::uint8_t auraFadeMode = 0; // 0=none, 1=fadeOut, 2=fadeIn (sub_453CE0 0.7s)
    float auraAlpha = 0.0f;
};

struct NpcRuntimeBehavior
{
    std::uint32_t npcSerial = 0;
    core::Vec3 homePosition{};
    float corpseAlpha = 1.0f; // -0.01/frame in 0x50000001 (sub_460820)
    bool inCorpseState = false;
    bool questBeaconActive = false;
    bool leashedReturning = false;
};

enum class ExpRecoveryBoardState : std::uint8_t
{
    Uninit = 0,
    Closed = 1,
    WaitingConfirm = 2,
    Requested = 3,
    Applied = 4
};

struct ExpRecoveryState
{
    ExpRecoveryBoardState state = ExpRecoveryBoardState::Closed;
    std::uint16_t capsuleSerial = 0;
    std::uint64_t recoverableExp = 0;
    std::uint32_t errorCount = 0;
};

struct PvpResetState
{
    std::uint16_t resetItemSerial = 0;
    std::uint8_t availableCharges = 0;
    std::uint8_t lastErrorCode = 0;
    std::uint32_t resetCount = 0;
};

// Wave-7 runtime systems anchored in NetWorldSync::Wave7().
class WorldWave7Systems
{
public:
    static constexpr std::uint32_t kActionDieStart = 0x50000000u;
    static constexpr std::uint32_t kActionCorpse = 0x50000001u;
    static constexpr float kNpcLeashDistance = 50.0f;

    // 1. Chat Slash Router + AutoChatMacroRunner
    [[nodiscard]] ChatCommandRouter& ChatRouter() noexcept { return chatRouter_; }
    [[nodiscard]] const ChatCommandRouter& ChatRouter() const noexcept { return chatRouter_; }
    [[nodiscard]] AutoChatMacroRunner& AutoChatMacro() noexcept { return autoChat_; }
    [[nodiscard]] const AutoChatMacroRunner& AutoChatMacro() const noexcept { return autoChat_; }

    // 2. Native Movement Speed (sub_451230 / sub_4531B0) & Action-ID State Machine (sub_4401F0 / sub_44F760 / sub_4500A0)
    [[nodiscard]] static float ComputeFrameMoveStep(float baseSpeed, float speedBuff, float dtSeconds,
                                                    bool combatMode, bool mountedMau, float mauSpeed,
                                                    bool isTeleport = false) noexcept;
    [[nodiscard]] static ActionCategory ActionCategoryOf(std::uint32_t actionId) noexcept;

    void SetActorAction(std::uint32_t serial, std::uint32_t actionId, float durationSec = 0.5f);
    void TriggerActorAuraFade(std::uint32_t serial, bool fadeIn) noexcept;
    [[nodiscard]] ActorActionRuntime GetActorAction(std::uint32_t serial) const noexcept;

    // NPC Corpse fade (-0.01/frame), Quest Beacon, and Leash > 50.0 (sub_460820 / sub_460BD0)
    void UpsertNpcBehavior(std::uint32_t npcSerial, const core::Vec3& homePos, bool questBeacon);
    void MarkNpcCorpse(std::uint32_t npcSerial, bool isCorpse);
    void StepNpcFrame(std::uint32_t npcSerial, const core::Vec3& ownerOrAnchorPos);
    [[nodiscard]] NpcRuntimeBehavior GetNpcBehavior(std::uint32_t npcSerial) const noexcept;

    // 3. Emotes/Gestures (sub_4E89D0/sub_4E8BC0), EXP Recovery (sub_483090/483650), PvP Reset (sub_50D220/50CCB0),
    //    Safe-Zone/Chaos PvP Guard (sub_451490), and Buff-Expiry Sync (sub_415AE0)
    bool TryPerformGesture(std::uint32_t localSerial, std::uint8_t gestureId, bool mountedMau,
                           float durationSec = 1.5f);
    [[nodiscard]] std::uint8_t LastGestureId() const noexcept { return lastGestureId_; }

    void OpenExpRecovery(std::uint16_t capsuleSerial, std::uint64_t recoverableExp) noexcept;
    bool ConfirmExpRecovery(bool accept) noexcept;
    void ApplyExpRecoveryResult(bool success) noexcept;
    [[nodiscard]] const ExpRecoveryState& ExpRecovery() const noexcept { return expRecovery_; }

    void PreparePvpReset(std::uint16_t itemSerial, std::uint8_t charges) noexcept;
    bool RequestPvpReset(std::uint8_t chargesToConsume, bool isSafeZoneOk) noexcept;
    void ApplyPvpResetResult(std::uint8_t errCode) noexcept;
    [[nodiscard]] const PvpResetState& PvpReset() const noexcept { return pvpReset_; }

    [[nodiscard]] static bool CanTargetActorPvp(bool targetIsPlayer, bool inSafeZone, bool chaosMode,
                                                std::uint8_t selfRace, std::uint8_t targetRace,
                                                std::uint32_t* outErrorStringId = nullptr) noexcept;

    static bool SyncExpiredBuff(CombatSystem& combat, std::uint32_t actorSerial, std::uint8_t effectCode,
                                std::uint16_t effectIndex);

    void Step(float dtSeconds);

private:
    ChatCommandRouter chatRouter_{};
    AutoChatMacroRunner autoChat_{};
    std::unordered_map<std::uint32_t, ActorActionRuntime> actorActions_;
    std::unordered_map<std::uint32_t, NpcRuntimeBehavior> npcBehaviors_;
    std::uint8_t lastGestureId_ = 0;
    ExpRecoveryState expRecovery_{};
    PvpResetState pvpReset_{};
};
} // namespace synaptix::world
