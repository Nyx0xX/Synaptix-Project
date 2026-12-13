#pragma once

#include "core/MathTypes.h"
#include "net/PacketCodecs.h"
#include "world/EntityStore.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace synaptix::world
{
enum class VfxSignificance : std::uint8_t
{
    CriticalLocalOrTarget = 0,
    NearCamera = 1,
    MidRange = 2,
    Culled = 3
};

enum class VfxKind : std::uint8_t
{
    Projectile = 0,
    HitBurst = 1,
    GroundLight = 2,
    AreaRing = 3,
    Ribbon = 4
};

struct NativeEffectDef
{
    std::uint32_t effectId = 0;
    std::string name;
    std::array<float, 4> tint{1.0f, 0.75f, 0.30f, 0.95f};
    float size = 12.0f;
    float lifeSec = 0.65f;
    std::uint8_t burstCount = 6;
    VfxKind primaryKind = VfxKind::HitBurst;
    bool emitRibbon = false;
    bool emitGroundLight = false;
    std::vector<std::pair<float, std::uint32_t>> childSpawns;
};

struct ScheduledEffectSpawn
{
    float remainingSec = 0.0f;
    std::uint32_t effectId = 0;
    core::Vec3 origin{};
    core::Vec3 target{};
    std::uint32_t attackerSerial = 0;
    std::uint32_t targetSerial = 0;
};

struct VfxBudgetConfig
{
    std::uint32_t maxProjectiles = 256;
    std::uint32_t maxBursts = 512;
    std::uint32_t maxGroundLights = 24;
    std::uint32_t maxDamagePopups = 64;
    std::uint32_t maxSpawnsPerFrame = 32;
    float nearRadius = 140.0f;
    float midRadius = 340.0f;
};

struct ActiveVfxParticle
{
    core::Vec3 position{};
    core::Vec3 velocity{};
    std::array<float, 4> color{1.0f, 0.7f, 0.2f, 1.0f};
    float size = 6.0f;
    float ageSec = 0.0f;
    float lifeSec = 0.4f;
    VfxKind kind = VfxKind::HitBurst;
    VfxSignificance significance = VfxSignificance::NearCamera;
};

struct FloatingDamagePopup
{
    core::Vec3 worldPos{};
    std::uint32_t damage = 0;
    bool critical = false;
    float ageSec = 0.0f;
    float lifeSec = 0.9f;
};

struct ActiveBuffEntry
{
    std::uint8_t effectCode = 0;
    std::uint16_t effectIndex = 0;
    float remainingSec = 0.0f;
    std::uint32_t actorSerial = 0;
};

// CMagicTrackRuntime (sub_76F3C0) per-actor weapon glow / aura effect slot
struct MagicTrackSlot
{
    std::uint32_t actorSerial = 0;
    std::uint8_t trackSlot = 0; // 0..2 (up to 3 attached aura/weapon slots)
    std::uint32_t effectId = 0;
    float remainingSec = 0.0f;
    bool persistent = false;
};

enum class TutorialAttackKind : std::uint8_t
{
    Normal = 1, // sub_555610 case 1: 200..209 dmg
    Skill = 2,  // sub_555610 case 2: 300..349 dmg
    Force = 3   // sub_555610 case 3
};

struct TutorialCombatResult
{
    bool triggered = false;
    bool targetKilled = false;
    std::uint32_t damage = 0;
    std::uint32_t targetRemainingHp = 0;
    std::uint32_t tutorialStep = 0;
};

struct CastState
{
    bool active = false;
    std::uint16_t abilityId = 0;
    bool isForce = false;
    float elapsedSec = 0.0f;
    float durationSec = 0.0f;
    EntityId target{};
};

struct AbilitySpec
{
    std::uint32_t fpCost = 0;
    std::uint32_t spCost = 0;
    float maxRange = 65.0f; // <= 0.0f means self-cast / no target range limit
    float cooldownSec = 1.5f;
    float castDurationSec = 0.2f;
    bool isForce = false;
};

struct AbilityGateResult
{
    bool allowed = false;
    std::string reason;
};

struct VfxTelemetry
{
    std::uint64_t totalSpawned = 0;
    std::uint64_t totalCulledByDistance = 0;
    std::uint64_t totalCulledByBudget = 0;
    std::uint32_t activeParticles = 0;
    std::uint32_t activeLights = 0;
    std::uint32_t activeDamagePopups = 0;
};

// Manages 3D/Tab targeting, castbar, cooldowns, active buffs, corpse states, and significance-budgeted VFX queues.
class CombatSystem
{
public:
    explicit CombatSystem(VfxBudgetConfig budget = {}) noexcept;

    void SetLocalSerial(std::uint32_t serial) noexcept { localSerial_ = serial; }
    void SetCameraPosition(const core::Vec3& pos) noexcept { cameraPos_ = pos; }

    // 3D ray picking against alive, non-corpse entities.
    [[nodiscard]] EntityId PickTargetByRay(const EntityStore& store, const core::Vec3& rayOrigin,
                                           const core::Vec3& rayDir, float maxDist = 400.0f,
                                           EntityId excludeId = {}) const noexcept;

    // Tab-target cycling matching native RF cone priority and corpse exclusion.
    [[nodiscard]] EntityId CycleTabTarget(const EntityStore& store, const core::Vec3& playerPos, float playerYaw,
                                          EntityId currentTarget, float maxDist = 250.0f);

    void SelectTarget(EntityId id, std::uint32_t serial = 0) noexcept;
    [[nodiscard]] EntityId SelectedTarget() const noexcept { return selectedTarget_; }
    [[nodiscard]] std::uint32_t SelectedTargetSerial() const noexcept { return selectedTargetSerial_; }

    void SetAutoAttack(bool enabled) noexcept { autoAttack_ = enabled; }
    [[nodiscard]] bool IsAutoAttacking() const noexcept { return autoAttack_; }

    // Computes next XZ step toward targetPos (up to maxStepDist), stopping at attackRange.
    // Returns true if movement is needed (XZ distance > attackRange); false if already in range.
    [[nodiscard]] static bool ComputeApproachMove(const core::Vec3& selfPos, const core::Vec3& targetPos,
                                                  float attackRange, float maxStepDist,
                                                  core::Vec3& outNextPos) noexcept;

    // Returns a clean, readable skill/ability description string for hotbar hover tooltips.
    [[nodiscard]] static std::string FormatAbilityTooltip(std::uint16_t abilityId);

    void RegisterAbilitySpec(std::uint16_t abilityId, const AbilitySpec& spec);
    [[nodiscard]] AbilitySpec ResolveAbilitySpec(std::uint16_t abilityId) const noexcept;
    [[nodiscard]] AbilityGateResult CanExecuteAbility(std::uint16_t abilityId, std::uint32_t currentFp,
                                                      std::uint32_t currentSp, float distanceToTarget) const;

    bool BeginCast(std::uint16_t abilityId, bool isForce, float castDurationSec, float cooldownSec, EntityId target);
    [[nodiscard]] float CooldownRemaining(std::uint16_t abilityId) const noexcept;
    [[nodiscard]] const CastState& CurrentCast() const noexcept { return cast_; }

    void OnAttackGen(const net::AttackGenResult& ev, const EntityStore& store);
    void OnAttackSkill(const net::AttackSkillResult& ev, const EntityStore& store);
    void OnAttackForce(const net::AttackForceResult& ev, const EntityStore& store);
    void NotifyCounterAttack(std::uint32_t attackerSerial, std::uint32_t targetSerial, const EntityStore& store);
    void OnActorDie(std::uint32_t serial, EntityStore& store);
    void OnBuffEvent(const net::BuffStateEvent& ev);
    void ClearActorBuffs(std::uint32_t actorSerial);
    [[nodiscard]] std::uint32_t CounterAttackCount() const noexcept { return counterAttackCount_; }

    // CMagicTrackRuntime aura/weapon-glow playback sync (sub_76F3C0) & TutorialCombat (sub_555610)
    static constexpr std::uint8_t kMaxActorMagicTracks = 3;
    bool AttachMagicTrack(std::uint32_t actorSerial, std::uint8_t trackSlot, std::uint32_t effectId,
                          float durationSec = 0.0f);
    void DetachMagicTrack(std::uint32_t actorSerial, std::uint8_t trackSlot) noexcept;
    void ClearActorMagicTracks(std::uint32_t actorSerial) noexcept;
    void StepMagicTracks(float dtSeconds);
    [[nodiscard]] const std::vector<MagicTrackSlot>& ActiveMagicTracks() const noexcept { return magicTracks_; }

    void SetTutorialTarget(std::uint32_t targetSerial, std::uint32_t hp) noexcept;
    [[nodiscard]] TutorialCombatResult ExecuteTutorialCombat(TutorialAttackKind kind, std::uint32_t attackerSerial,
                                                             std::uint32_t seedRoll, EntityStore& store);
    [[nodiscard]] std::uint32_t TutorialStepCount() const noexcept { return tutorialStepCount_; }

    void RegisterNativeEffect(NativeEffectDef def);
    std::size_t LoadNativeEffectsFromInstall(const std::filesystem::path& clientRoot);
    [[nodiscard]] std::size_t NativeEffectCount() const noexcept { return nativeEffects_.size(); }
    void EmitNativeEffect(std::uint32_t effectId, const core::Vec3& origin, const core::Vec3& target,
                          std::uint32_t attackerSerial, std::uint32_t targetSerial);

    void Step(float dtSeconds);
    void Clear() noexcept;

    [[nodiscard]] VfxSignificance ClassifySignificance(std::uint32_t attackerSerial, std::uint32_t targetSerial,
                                                       const core::Vec3& worldPos) const noexcept;
    [[nodiscard]] const std::vector<ActiveVfxParticle>& ActiveParticles() const noexcept { return particles_; }
    [[nodiscard]] const std::vector<ActiveVfxParticle>& ActiveGroundLights() const noexcept { return groundLights_; }
    [[nodiscard]] const std::vector<FloatingDamagePopup>& DamagePopups() const noexcept { return damagePopups_; }
    [[nodiscard]] const std::vector<ActiveBuffEntry>& ActiveBuffs() const noexcept { return buffs_; }
    [[nodiscard]] VfxTelemetry Telemetry() const noexcept;

private:
    [[nodiscard]] core::Vec3 ResolveEntityPos(const EntityStore& store, std::uint32_t serial,
                                              const core::Vec3& fallback) const noexcept;
    void EnqueueAttackVfx(std::uint32_t attackerSerial, VfxKind primaryKind, const std::array<float, 4>& color,
                          bool critical, const core::Vec3& areaOverride, bool hasArea,
                          const std::vector<net::AttackDamageEntry>& damages, const EntityStore& store);
    void TrySpawnParticle(const ActiveVfxParticle& p);
    void TrySpawnGroundLight(const ActiveVfxParticle& light);
    void TrySpawnDamagePopup(const core::Vec3& pos, std::uint32_t damage, bool critical);

    VfxBudgetConfig budget_{};
    std::uint32_t localSerial_ = 0;
    core::Vec3 cameraPos_{};
    EntityId selectedTarget_{};
    std::uint32_t selectedTargetSerial_ = 0;
    bool autoAttack_ = false;
    CastState cast_{};
    std::unordered_map<std::uint16_t, float> cooldowns_;
    std::unordered_map<std::uint16_t, AbilitySpec> abilitySpecs_;
    std::vector<ActiveBuffEntry> buffs_;
    std::vector<EntityId> recentTabHistory_;

    std::vector<ActiveVfxParticle> particles_;
    std::vector<ActiveVfxParticle> groundLights_;
    std::vector<FloatingDamagePopup> damagePopups_;
    std::unordered_map<std::uint32_t, NativeEffectDef> nativeEffects_;
    std::vector<ScheduledEffectSpawn> scheduledSpawns_;
    std::vector<MagicTrackSlot> magicTracks_;

    std::uint32_t spawnsThisFrame_ = 0;
    std::uint32_t counterAttackCount_ = 0;
    std::uint32_t tutorialTargetSerial_ = 0;
    std::uint32_t tutorialTargetHp_ = 0;
    std::uint32_t tutorialStepCount_ = 0;
    std::uint64_t totalSpawned_ = 0;
    std::uint64_t totalCulledByDistance_ = 0;
    std::uint64_t totalCulledByBudget_ = 0;
};
} // namespace synaptix::world
