#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "render/RenderDevice.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace synaptix::render
{
inline constexpr std::uint32_t kMaxBatchedVfxInstances = 2048;

enum class VfxVisualKind : std::uint32_t
{
    Projectile = 0,
    HitBurst = 1,
    GroundLight = 2,
    AreaRing = 3,
    Ribbon = 4,
    SwordTrace = 5,
    TargetRing = 6,
    NuclearWarningRing = 7,
    NuclearImpactRing = 8,
    ContactShadow = 9,
    PortalVortex = 10,
    WeatherStreak = 11,
    TalicGlow = 12,
    MauThruster = 13
};

struct VfxQuadInstance
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float size = 6.0f;
    float r = 1.0f;
    float g = 0.7f;
    float b = 0.2f;
    float a = 1.0f;
    std::uint32_t kind = 0;
    float progress = 0.0f;
    float pad0 = 0.0f; // Orientation angleRad for Ribbon/SwordTrace (0 = default unrotated)
    float pad1 = 0.0f; // Length scale along local X for Ribbon/SwordTrace (<= 0.001 = 1.0)
};
static_assert(sizeof(VfxQuadInstance) == 48);

// 1:1 C++20 natural cubic-spline weapon trail matching legacy R3Engine CSwordTrace
// (calcNaturalCubic + Eval + 0.40s decay window, 5 subdivisions per span).
class SwordTraceTrail
{
public:
    static constexpr std::size_t kMaxRealSamples = 10;
    static constexpr std::size_t kMaxInterpolatedPoints = 60;
    static constexpr std::size_t kSubdivisionSteps = 5;
    static constexpr float kDecayWindowSeconds = 0.40f;
    static constexpr float kMaxSegmentJump = 50.0f;

    SwordTraceTrail() = default;

    void SetActive(bool active) noexcept;
    void SetColor(float r, float g, float b, float a = 1.0f) noexcept;
    void PushSample(const core::Vec3& basePos, const core::Vec3& tipPos, float dtSeconds) noexcept;
    void EmitInstances(std::vector<VfxQuadInstance>& out) const;
    void Clear() noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_; }
    [[nodiscard]] std::size_t SegmentCount() const noexcept;

private:
    std::array<core::Vec3, kMaxRealSamples> realBase_{};
    std::array<core::Vec3, kMaxRealSamples> realTip_{};
    std::size_t realCount_ = 0;

    std::array<core::Vec3, kMaxInterpolatedPoints> splineBase_{};
    std::array<core::Vec3, kMaxInterpolatedPoints> splineTip_{};
    std::size_t interpolatedCount_ = 0;

    float colorR_ = 65.0f / 255.0f;
    float colorG_ = 132.0f / 255.0f;
    float colorB_ = 183.0f / 255.0f;
    float colorA_ = 1.0f;

    float lastDtSeconds_ = 1.0f / 60.0f;
    bool active_ = false;
    std::size_t remainingRealTrace_ = 0;
};

struct VfxRenderStats
{
    std::uint32_t instancesDrawn = 0;
    std::uint32_t drawCalls = 0;
};

// Instanced GPU particle/ring/ground-light/contact-shadow renderer (1-2 DrawIndexedInstanced calls per frame).
class BatchedVfxRenderer
{
public:
    BatchedVfxRenderer();
    ~BatchedVfxRenderer();

    BatchedVfxRenderer(const BatchedVfxRenderer&) = delete;
    BatchedVfxRenderer& operator=(const BatchedVfxRenderer&) = delete;

    [[nodiscard]] core::Result<void> Initialize(RenderDevice& device);
    [[nodiscard]] bool LoadParticleTextureFromDds(const std::filesystem::path& ddsPath);
    [[nodiscard]] bool HasParticleTexture() const noexcept;

    [[nodiscard]] core::Result<VfxRenderStats> Draw(RenderDevice& device, const core::Mat4& viewProj,
                                                    const core::Vec3& camRight, const core::Vec3& camUp,
                                                    std::span<const VfxQuadInstance> instances);

    void Shutdown() noexcept;
    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool initialized_ = false;
};

void AppendTargetSelectionRing(std::vector<VfxQuadInstance>& out, const core::Vec3& groundPos, float radius, float r,
                               float g, float b, float phaseProgress);
void AppendNuclearBlastRings(std::vector<VfxQuadInstance>& out, const core::Vec3& centerPos, float radius,
                             float warningProgress, float impactProgress, bool impacted);
void AppendContactShadow(std::vector<VfxQuadInstance>& out, const core::Vec3& groundPos, float radius,
                         float alpha = 0.48f);
void AppendPortalVortex(std::vector<VfxQuadInstance>& out, const core::Vec3& centerPos, float radius, float r, float g,
                        float b, float phaseProgress);
void AppendSwordTrailRibbon(std::vector<VfxQuadInstance>& out, const core::Vec3& basePos, const core::Vec3& tipPos,
                            const core::Vec3& prevBasePos, const core::Vec3& prevTipPos, float r, float g, float b,
                            float alpha = 0.90f, float progress = 0.0f);
void AppendWeatherParticles(std::vector<VfxQuadInstance>& out, const core::Vec3& focusPos, WeatherKind weather,
                            float intensity, float elapsedSeconds, std::uint32_t maxCount = 96u);
void AppendPortalBeaconBeam(std::vector<VfxQuadInstance>& out, const core::Vec3& basePos, float height, float width,
                            float r, float g, float b, float phaseProgress);
// Computes native RF forward cast/projectile muzzle position (sub_4533C0, sin/cos around Y + bbox height).
[[nodiscard]] core::Vec3 ComputeForwardMuzzlePoint(const core::Vec3& actorPos, float yawDegrees, float forwardDistance,
                                                   float heightOffset = 10.0f,
                                                   const core::Vec3* targetPos = nullptr) noexcept;
// Appends weapon-enchant talic glow instances along [gripPos, tipPos] (sub_454800, grade 0..4, subKind 0..7).
void AppendWeaponTalicGlow(std::vector<VfxQuadInstance>& out, const core::Vec3& gripPos, const core::Vec3& tipPos,
                           std::uint32_t talicGrade, std::uint32_t weaponSubKind, float elapsedSeconds,
                           float r = -1.0f, float g = -1.0f, float b = -1.0f);
// Appends MAU chassis core + twin booster/thruster VFX when moving (sub_457F10, 0x11F4/F7/F9 + 0x59310000..07).
void AppendMauChassisAndThrusterVfx(std::vector<VfxQuadInstance>& out, const core::Vec3& chassisPos, float yawDegrees,
                                    std::uint32_t chassisVariant, std::uint32_t thrusterTier, bool moving,
                                    float elapsedSeconds, float chassisRadius = 9.0f);
void ExtractDynamicLightsFromVfx(std::span<const VfxQuadInstance> instances,
                                 std::span<const DynamicPointLight> extraLights,
                                 std::vector<DynamicPointLight>& outLights);

// Wave 8 CParticle runtime emitter & bone-attached 3+1 slot parity (sub_8F6890, sub_8F5070, sub_8F5910, sub_8F7480).
inline constexpr std::uint32_t kParticleFlagBurstOnce = 0x1u;
inline constexpr std::uint32_t kParticleFlagStopped = 0x800u;
inline constexpr std::uint32_t kParticleFlagTimedStop = 0x2000u;
inline constexpr std::uint32_t kParticleFlagWorldTransform = 0x8000u;
inline constexpr std::uint32_t kParticleFlagJitter = 0x20000u;

struct ParticleEmitterDesc
{
    std::uint32_t maxParticles = 32u;
    std::uint32_t flags = kParticleFlagWorldTransform | kParticleFlagJitter;
    std::uint16_t specialMode = 2u; // sub_8F7480: 2=standard emit/step, 4=attractor life span, 5=attractor ray scale
    float lifetimeSec = 1.4f;
    float timeSpeed = 1.0f;
    float emissionRateScale = 0.0f;
    float emitIntervalSec = 0.06f;
    float maxDurationSec = 4.0f;
    float jitterAmplitude = 0.02f;
    core::Vec3 velocityMin{-1.5f, 3.5f, -1.5f};
    core::Vec3 velocityMax{1.5f, 6.5f, 1.5f};
    core::Vec3 gravity{0.0f, -2.0f, 0.0f};
    core::Vec3 attractorPos{};
    float startSize = 1.1f;
    float endSize = 2.0f;
    float colorStart[4]{1.00f, 0.72f, 0.28f, 0.92f};
    float colorEnd[4]{0.92f, 0.26f, 0.08f, 0.0f};
    VfxVisualKind visualKind = VfxVisualKind::HitBurst;
};

struct RuntimeParticleState
{
    core::Vec3 pos{};
    core::Vec3 vel{};
    float ageSec = 0.0f;
    std::uint32_t seed = 0u;
    bool active = false;
};

class ParticleEmitterInstance
{
public:
    void Reset(const ParticleEmitterDesc& desc);
    std::uint32_t Step(float dtSeconds, const core::Vec3& originPos, const core::Mat4* worldTransform = nullptr);
    void AppendInstances(std::vector<VfxQuadInstance>& out) const;

    [[nodiscard]] std::uint32_t ActiveCount() const noexcept { return activeCount_; }
    [[nodiscard]] bool IsStopped() const noexcept { return (desc_.flags & kParticleFlagStopped) != 0u; }
    [[nodiscard]] float ElapsedSeconds() const noexcept { return elapsedSec_; }
    [[nodiscard]] float EffectiveLifetime() const noexcept;

private:
    ParticleEmitterDesc desc_{};
    std::vector<RuntimeParticleState> particles_;
    float elapsedSec_ = 0.0f;
    float emitCooldown_ = 0.0f;
    float jitterOffset_ = 0.0f;
    std::uint32_t activeCount_ = 0u;
    std::uint32_t rngState_ = 0x51A7BEEFu;
};

// Native 3-particle + 1-mesh per character bone attachment slot (sub_8F5070 / sub_8F5910, RF_Online_415.bin.c:775621).
struct BoneParticleAttachmentSlot
{
    std::array<ParticleEmitterInstance, 3> emitters{};
    std::array<bool, 3> emitterEnabled{};
    std::uint32_t meshEffectId = 0u;
    core::Vec3 localOffset{};
    float meshAlpha = 1.0f;
};

std::uint32_t StepBoneAttachedParticles(BoneParticleAttachmentSlot& slot, float dtSeconds, const core::Vec3& actorPos,
                                        float yawDegrees, const core::Mat4& boneTransform,
                                        std::vector<VfxQuadInstance>& outVfx);
} // namespace synaptix::render
