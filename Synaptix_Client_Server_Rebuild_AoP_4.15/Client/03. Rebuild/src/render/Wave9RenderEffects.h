#pragma once

#include "core/MathTypes.h"
#include "render/BatchedVfxRenderer.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::render
{
// 1. CSwordTrace dynamic ribbon trail & normal/UV builder (sub_8C6270 .c:742783, sub_8C5E50 .c:742637)
struct SwordTraceStripVertex
{
    float px = 0.0f;
    float py = 0.0f;
    float pz = 0.0f;
    std::uint32_t argb = 0xFFFFFFFFu;
    float u = 0.0f;
    float v = 0.0f;
};

struct DynamicSwordTraceState
{
    std::uint8_t maxPoints = 32u;
    std::uint8_t activeCount = 0u;
    float decayTimer = 500.0f;
    std::array<core::Vec3, 64> historyPoints{};
    std::vector<SwordTraceStripVertex> outStripVertices;
};

[[nodiscard]] std::uint32_t BuildSwordTraceMeshVertices(const DynamicSwordTraceState& state, float halfWidth,
                                                        const core::Vec3& cameraPos,
                                                        std::vector<SwordTraceStripVertex>& outVerts);

[[nodiscard]] std::uint32_t StepAndBuildSwordTraceRibbon(DynamicSwordTraceState& state, float dtSeconds,
                                                          const core::Vec3& tipWorldPos, float halfWidth,
                                                          const core::Vec3& cameraPos, float r, float g, float b,
                                                          float alpha, std::vector<VfxQuadInstance>& outVfx);

// 2. MakeEdgeNormal shadow-volume / mesh edge-normal plane precomputation (sub_8DF2E0 .c:761542)
struct EdgeNormalPolygon
{
    std::vector<std::uint32_t> vertexIndices;
};

struct EdgePlaneNormal
{
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    float d = 0.0f;
};

void ComputeFaceEdgeNormals(std::span<const core::Vec3> vertices, std::span<const EdgeNormalPolygon> faces,
                            std::vector<EdgePlaneNormal>& outEdgePlanes);

// 3. CGroundItem 3D drop bobbing & loot highlight (sub_46E730 .c:191509, sub_46EC00 .c:191672)
struct GroundDropVisualInput
{
    std::uint32_t itemCategory = 0u; // 1=Weapon/Armor glow, 3=Special/Talic, 0=Consumable/Ore
    std::uint32_t rarityTier = 0u;   // 0=Common, 1=Intense, 2=Relic/Leon, 3=Quest/Unique
    core::Vec3 worldPos{};
    float boundingRadius = 3.0f;
    float yawDegrees = 0.0f;
    std::uint8_t dropEffectType = 0u;
    bool hasSparkleFlag = false;
};

struct GroundDropVisualOutput
{
    core::Vec3 renderPos{};
    float bobPhase = 0.0f;
    float highlightAlpha = 1.0f;
    std::uint32_t lootRingArgb = 0xFFFFFFFFu;
};

void StepGroundDropVisuals(std::span<const GroundDropVisualInput> drops, float dtSeconds, float& inOutBobPhase,
                           std::vector<GroundDropVisualOutput>& outVisuals, std::vector<VfxQuadInstance>& outVfx);

// 4. Equipped-part multi-layer talic/effect shader animator (sub_7532B0 .c:554266)
struct EquippedPartShaderSlot
{
    std::uint32_t partSlot = 0u;
    std::array<std::uint32_t, 3> particleEffectIds{};
    std::uint32_t meshEffectId = 0u;
    core::Vec3 localOffset{};
    float scale = 1.0f;
    float alpha = 1.0f;
    std::uint32_t tintArgb = 0xFFFFFFFFu;
    bool worldSpaceAlign = false;
};

void StepEquippedPartShaderEffects(std::span<const EquippedPartShaderSlot> slots, float dtSeconds,
                                   const core::Vec3& actorPos, float yawDegrees, float& inOutAnimPhase30,
                                   std::vector<VfxQuadInstance>& outVfx,
                                   std::vector<DynamicPointLight>& outLights);

// 5. Magic/skill/projectile effect runtime dispatchers (sub_77A9E0..sub_7731E0)
enum class MagicEffectKind : std::uint8_t
{
    Skill = 1u,
    Force = 2u,
    MonsterSkill = 3u,
    ItemConsume = 4u,
    NormalAttack = 5u,
    SpecialUnitAttack = 6u,
    SiegeOrMauAttack = 7u,
    BuffOrAura = 8u
};

enum class MagicDeliveryMode : std::uint8_t
{
    SelfBurst = 1u,
    ProjectileTrack = 3u,
    BeamTarget = 4u,
    GroundArea = 6u,
    TargetImpact = 7u
};

struct MagicSpawnRequest
{
    MagicEffectKind kind = MagicEffectKind::Skill;
    MagicDeliveryMode delivery = MagicDeliveryMode::ProjectileTrack;
    std::uint32_t rawCode = 0x50F00001u;
    std::uint32_t casterSerial = 0u;
    std::uint32_t targetSerial = 0u;
    std::uint8_t actorRaceLevel = 50u;
    std::uint8_t weaponSubType = 0u;
    core::Vec3 casterPos{};
    core::Vec3 targetPos{};
    float casterYawDeg = 0.0f;
    float projectileSpeed = 220.0f;
    float durationSec = 2.0f;
};

struct MagicCodeResolution
{
    std::uint32_t castEffectId = 0xFFFFFFFFu;
    std::uint32_t trailEffectId = 0xFFFFFFFFu;
    std::uint32_t hitEffectId = 0xFFFFFFFFu;
    std::uint32_t beamEffectId = 0xFFFFFFFFu;
    std::uint32_t resolvedSoundId = 0u;
};

struct DynamicMagicProjectile
{
    std::uint8_t state = 0u; // sub_786EC0 cases 0..10 (0=LingerFade, 1..2=BoneFollow, 3=Arc/Terrain, 4=Homing, 9=SkyBeam)
    MagicEffectKind kind = MagicEffectKind::Skill;
    std::uint32_t effectId = 0u;
    std::uint32_t casterSerial = 0u;
    std::uint32_t targetSerial = 0u;
    core::Vec3 startPos{};
    core::Vec3 currentPos{};
    core::Vec3 targetPos{};
    core::Vec3 forwardDir{0.0f, 0.0f, 1.0f};
    float speed = 220.0f;
    float remainingSec = 2.0f;
    float ageSec = 0.0f;
    float r = 0.35f;
    float g = 0.80f;
    float b = 1.00f;
    float alpha = 1.0f;
    bool useArcSpline = false;
    bool impacted = false;
};

struct ActiveMagicMeshInstance
{
    std::uint32_t mode = 0u;
    std::uint32_t flags = 0x10u; // 0x10=fade mesh, 0x20=particle emitter, 0x100=emissive color
    std::uint32_t effectId = 0u;
    core::Vec3 worldPos{};
    float ageFrame30 = 0.0f;
    float maxFrame30 = 45.0f;
    float fadeStartRatio = 0.0f;
    float scale = 1.0f;
    std::uint32_t tintArgb = 0xFFFFFFFFu;
};

struct MagicGlobalEnvState
{
    std::uint32_t zoneMode = 0u;
    float currentFovDeg = 60.0f;
    float targetFovDeg = 60.0f;
    float flashIntensity = 0.0f;
    float flashDecaySec = 0.0f;
    float quakeStrength = 0.0f;
    float quakeDurationSec = 0.0f;
    core::Vec3 ambientTint{1.0f, 1.0f, 1.0f};
};

class MagicEffectRuntimeManager
{
public:
    // Resolves packed skill/force/weapon VFX & sound IDs (sub_77A640 .c:570959).
    [[nodiscard]] static MagicCodeResolution ResolveMagicEffectCodeAndSound(
        MagicEffectKind kind, std::uint32_t skillCode, std::uint32_t phaseMode, std::uint8_t actorLevel,
        std::uint8_t weaponSubType, std::uint32_t rngSeed = 0u) noexcept;

    // Evaluates parabolic/Bezier trajectory point & tangent frame (sub_785370 .c:575776).
    [[nodiscard]] static core::Vec3 EvaluateEffectArcPoint(const core::Vec3& startPos, const core::Vec3& endPos,
                                                           float progress, float arcHeight) noexcept;

    // Spawns & dispatches skill/force/attack/buff VFX (sub_77A9E0 / sub_77C060 / sub_77F0E0 / sub_780EE0 / sub_782070).
    std::uint32_t DispatchSkillOrForceEffect(const MagicSpawnRequest& req);

    // Advances projectiles, homing missiles, active magic meshes & emitters (sub_786EC0 / sub_76B0E0 / sub_76BAF0 / sub_7893A0).
    void StepAll(float dtSeconds, std::vector<VfxQuadInstance>& outVfx, std::vector<DynamicPointLight>& outLights);

    // Updates global magic/war-zone lighting tint, lightning flash, and camera FOV lerp (sub_7731E0 / sub_774080).
    void StepGlobalEnvAndLighting(float dtSeconds, bool sacredZoneActive, bool flashTriggered, bool cameraZoomActive);

    // Appends spawned mesh/projectile artifacts directly into active pools (used by sub_77ECE0 multi-muzzle dispatch).
    void AppendRuntimeArtifacts(std::span<const ActiveMagicMeshInstance> meshes,
                                std::span<const DynamicMagicProjectile> projectiles,
                                std::uint32_t dispatchIncrement = 1u);

    void Clear() noexcept;

    [[nodiscard]] std::size_t ActiveProjectileCount() const noexcept { return projectiles_.size(); }
    [[nodiscard]] std::size_t ActiveMagicMeshCount() const noexcept { return meshes_.size(); }
    [[nodiscard]] const MagicGlobalEnvState& GlobalEnv() const noexcept { return globalEnv_; }
    [[nodiscard]] std::uint32_t DispatchedTotal() const noexcept { return dispatchedTotal_; }

private:
    std::vector<DynamicMagicProjectile> projectiles_;
    std::vector<ActiveMagicMeshInstance> meshes_;
    MagicGlobalEnvState globalEnv_{};
    std::uint32_t dispatchedTotal_ = 0u;
    std::uint32_t impactTriggeredTotal_ = 0u;
};
} // namespace synaptix::render
