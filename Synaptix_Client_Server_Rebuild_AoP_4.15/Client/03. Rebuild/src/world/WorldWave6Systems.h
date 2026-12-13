#pragma once

#include "core/MacroConfig.h"
#include "core/MathTypes.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/WorldWave5Parity.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace synaptix::world
{
struct RemoteInterpolationConfig
{
    float posResponsiveness = 12.0f;
    float yawResponsiveness = 14.0f;
    float snapThresholdDist = 250.0f;
    float minArrivalDist = 0.05f;
};

struct AssistTargetResult
{
    EntityId entityId{};
    std::uint32_t targetSerial = 0;
    bool fromPartyLeader = false;
};

enum class MacroCommandKind : std::uint8_t
{
    AutoPotionHp = 0,
    AutoPotionFp = 1,
    AutoPotionSp = 2,
    SlotSkillOrBuff = 3,
    SlotChat = 4,
    SlotPotion = 5
};

struct MacroExecutionCommand
{
    MacroCommandKind kind = MacroCommandKind::AutoPotionHp;
    std::uint8_t slotIndex = 0xFFu;
    std::uint16_t abilityId = 0;
    std::string chatCommand;
};

struct PlayerVitalsSnapshot
{
    std::uint32_t hp = 0;
    std::uint32_t maxHp = 0;
    std::uint32_t fp = 0;
    std::uint32_t maxFp = 0;
    std::uint32_t sp = 0;
    std::uint32_t maxSp = 0;
};

// Evaluates core::MacroConfig auto-potion HP/FP/SP thresholds (respecting WorldWave5Parity cooldowns)
// and timed F1..F10 skill/buff/chat/potion slots.
class MacroRunner
{
public:
    void SetConfig(const core::MacroConfig& config);
    [[nodiscard]] const core::MacroConfig& Config() const noexcept { return config_; }

    void SetRunning(bool running) noexcept { running_ = running; }
    [[nodiscard]] bool IsRunning() const noexcept { return running_; }
    void SetSlotTriggeredImmediate(std::size_t slotIndex) noexcept;
    void ResetTimers() noexcept;

    [[nodiscard]] std::vector<MacroExecutionCommand> Step(float dtSeconds, const PlayerVitalsSnapshot& vitals,
                                                          WorldWave5Parity& wave5, bool actorCanAct = true);

private:
    core::MacroConfig config_{};
    bool running_ = false;
    std::array<float, core::kMacroSlotCount> slotElapsedSec_{};
};

// Wave-6 gameplay helpers: remote entity interpolation, assist-leader/auto-target selection, and MacroRunner.
class WorldWave6Systems
{
public:
    [[nodiscard]] static float NormalizeAngleRad(float angleRad) noexcept;
    [[nodiscard]] static float ShortestAngleDeltaRad(float fromYawRad, float toYawRad) noexcept;

    // Exponentially interpolates non-local, alive entities toward (targetX, targetZ) and movement yaw.
    // Returns number of entities interpolated or snapped this step.
    static std::uint32_t StepRemoteEntityInterpolation(EntityStore& store, float dtSeconds,
                                                       const RemoteInterpolationConfig& cfg = {});

    void SetPartyMemberTarget(std::uint32_t memberSerial, std::uint32_t targetSerial);
    void ClearPartyMemberTarget(std::uint32_t memberSerial) noexcept;
    void ClearAllPartyMemberTargets() noexcept { partyMemberTargets_.clear(); }

    // Resolves party leader's tracked target first, otherwise nearest alive Monster within assistRadius.
    [[nodiscard]] AssistTargetResult AcquireAssistTarget(const EntityStore& store, const EndgameSystems& endgame,
                                                         const core::Vec3& playerPos, std::uint32_t localSerial,
                                                         float assistRadius = 250.0f) const noexcept;

    [[nodiscard]] static AssistTargetResult AcquireAssistTarget(
        const EntityStore& store, const EndgameSystems& endgame, const core::Vec3& playerPos,
        std::uint32_t localSerial, float assistRadius,
        const std::unordered_map<std::uint32_t, std::uint32_t>* memberTargets) noexcept;

    [[nodiscard]] MacroRunner& Macro() noexcept { return macroRunner_; }
    [[nodiscard]] const MacroRunner& Macro() const noexcept { return macroRunner_; }

private:
    std::unordered_map<std::uint32_t, std::uint32_t> partyMemberTargets_;
    MacroRunner macroRunner_{};
};
} // namespace synaptix::world
