#pragma once

#include "assets/MapFiles.h"
#include "assets/MiscAssets.h"
#include "assets/ModelFiles.h"
#include "assets/MstMaterialParser.h"
#include "assets/SkeletalPose.h"
#include "core/MathTypes.h"
#include "core/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Wave 8 native RF Online 4.15 asset parity systems grounded in Tier-1 IDA decompilation
// (see 03. Rebuild/docs/research/IDA_WAVE8_FULL_SWEEP.md).
namespace synaptix::assets
{
// ---------------------------------------------------------------------------
// 1. Exact Per-Point BSP Face Lightmap & Vertex-Color Barycentric Sampler
//    (sub_8A0EF0, sub_89F770, sub_89FEB0, sub_8E1DB0)
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t kDefaultGroundLightArgb = 0xFF808080u; // Native -8355712 fallback

struct BspPointLightSample
{
    bool hit = false;
    std::int32_t leafIndex = -1;
    std::uint16_t matGroupIndex = 0;
    std::int16_t lightmapId = -1;
    float surfaceY = 0.0f;
    std::array<float, 2> lightmapUv{0.0f, 0.0f}; // Barycentric lgtUv (sub_89F770)
    core::Vec3 surfaceNormal{0.0f, 1.0f, 0.0f};
    std::uint32_t rawVertexArgb = kDefaultGroundLightArgb; // Barycentric vertex color (sub_89FEB0)
    std::uint32_t bakedEntityArgb = kDefaultGroundLightArgb; // 0.65 * rgb + 25.5 ground bake (sub_8A0EF0 / sub_8E1DB0)
};

[[nodiscard]] std::uint32_t BakeEntityGroundLightArgb(std::uint32_t rawRgb) noexcept;

// Projects `worldPos` onto the closest floor triangle within `probeHeight` (native sub_8A0EF0), computing
// barycentric lightmap UVs (sub_89F770), interpolated vertex color (sub_89FEB0), and baked entity ground color.
// Retries at 2x `probeHeight` when `retryDoubleRange == true` (matches sub_8E1DB0 30u -> 60u).
[[nodiscard]] BspPointLightSample SampleBspPointLight(const BspFile& bsp, const core::Vec3& worldPos,
                                                      float probeHeight = 30.0f,
                                                      bool retryDoubleRange = true) noexcept;

// ---------------------------------------------------------------------------
// 2. BSP/EBP MapTable Parity Validation & Zone TOD Clock Sync
//    (sub_75A130, sub_75A510)
// ---------------------------------------------------------------------------
struct BspMapParityReport
{
    bool valid = true;
    std::string mismatchReason;
};

[[nodiscard]] BspMapParityReport ValidateBspMapTableParity(const BspFile& bsp, const EbpFile* ebp,
                                                           std::size_t expectedLeafCount,
                                                           std::size_t expectedNodeCount);

// Computes normalized [0.0f, 1.0f) map time-of-day from server clock + tick delta (sub_75A510).
[[nodiscard]] float ComputeZoneTimeOfDayNormalized(std::uint32_t hour, std::uint32_t minute, std::uint32_t second,
                                                   std::uint32_t elapsedMs, double timeScale = 1.0) noexcept;

// ---------------------------------------------------------------------------
// 3. RTMovie .cam Actor / Sub-Track / Effect1 / Effect2 / Sound-Cue Orchestration
//    (sub_8BEF40, sub_8BDA70, sub_8BE550)
// ---------------------------------------------------------------------------
enum class RtMovieCueKind : std::uint8_t
{
    Effect1 = 0,
    Effect2 = 1,
    Sound = 2,
    SubTrack = 3,
    CameraCut = 4,
};

struct RtMovieActorTrack
{
    std::string actorName;
    std::string attachBone{"Bip01"}; // e.g. "BODY" / "Bip01" (sub_8BEF40)
    std::string dummyName;
    std::int32_t dummyIndex = -1;
    float startFrame = 0.0f;
    float endFrame = 0.0f;
};

struct RtMovieCue
{
    RtMovieCueKind kind = RtMovieCueKind::Effect1;
    float triggerFrame = 0.0f;
    std::uint32_t resourceId = 0;
    std::string targetName;
    core::Vec3 localOffset{};
};

struct RtMovieScript
{
    std::string cameraName;
    std::vector<RtMovieActorTrack> actors;
    std::vector<RtMovieCue> cues;
};

struct RtMovieActorPose
{
    std::size_t actorIndex = 0;
    std::string_view actorName;
    std::string_view attachBone;
    core::Vec3 position{};
    core::Mat4 worldMatrix{};
    bool active = false;
};

struct RtMovieFrameState
{
    float frame = 0.0f;
    CamPoseSample cameraPose{};
    std::vector<RtMovieActorPose> activeActors;
    std::vector<std::size_t> triggeredCueIndices;
};

[[nodiscard]] core::Result<RtMovieScript> ParseRtMovieScript(std::span<const std::uint8_t> bytes);
void BindRtMovieActorsToCam(RtMovieScript& script, const CamFile& cam) noexcept;
[[nodiscard]] RtMovieFrameState StepRtMovieOrchestration(const RtMovieScript& script, const CamFile& cam,
                                                         float prevFrame, float currFrame);

// ---------------------------------------------------------------------------
// 4. PARTICLE_INFO, ENTITY_INFO, MeshEffect & CEffectEntityMaterial
//    (sub_8F5EE0, sub_8F6240, sub_755570, sub_913AC0, sub_9137B0, sub_915180,
//     sub_778F50, sub_778E10)
// ---------------------------------------------------------------------------
struct ParticleInfoEntry
{
    std::uint32_t index = 0;
    std::string scriptPath;
    core::Vec3 scale{1.0f, 1.0f, 1.0f};
    bool absAxis = true;
};

struct EntityInfoEntry
{
    std::uint32_t index = 0;
    std::string entityPath;
    core::Vec3 scale{1.0f, 1.0f, 1.0f};
    core::Vec3 rotationDeg{0.0f, 0.0f, 0.0f};
    bool absAxis = true;
};

[[nodiscard]] core::Result<std::vector<ParticleInfoEntry>> ParseParticleInfoIni(std::span<const std::uint8_t> bytes);
[[nodiscard]] core::Result<std::vector<EntityInfoEntry>> ParseEntityInfoIni(std::span<const std::uint8_t> bytes);

enum class MeshEffectWaveMode : std::uint8_t
{
    None = 0,
    Scroll = 1,
    Env = 2,
    EnvWave = 3,
    Bump = 4,
    Detail = 5,
};

struct MeshEffectDescriptor
{
    std::string effectName;
    std::string objectName;
    std::string texturePath;
    std::string texture1;
    std::string texture2;
    bool envEffect = false;
    bool glassEffect = false;
    bool swapTexture = false;
    bool mainTextureAlpha = false;
    MeshEffectWaveMode wave1Mode = MeshEffectWaveMode::None;
    bool wave1Enabled = false;
    MeshEffectWaveMode wave2Mode = MeshEffectWaveMode::None;
    bool wave2Enabled = false;
    std::uint32_t blendSrc = 0;
    std::uint32_t blendDst = 0;
};

[[nodiscard]] core::Result<std::vector<MeshEffectDescriptor>> ParseMeshEffectScript(
    std::span<const std::uint8_t> bytes);
[[nodiscard]] core::Result<std::vector<MeshEffectDescriptor>> ParseMeshEffectExportBinary(
    std::span<const std::uint8_t> bytes);

struct EffectEntityMaterialLayer
{
    std::uint32_t layerIndex = 0;
    std::string mapName;
    float uvScrollU = 0.0f;
    float uvScrollV = 0.0f;
    float uvScaleStart = 1.0f;
    float uvScaleEnd = 1.0f;
    float uvScaleSpeed = 0.0f;
};

struct EffectEntityUvSample
{
    float offsetU = 0.0f;
    float offsetV = 0.0f;
    float scale = 1.0f;
};

[[nodiscard]] core::Result<std::vector<EffectEntityMaterialLayer>> ParseEffectEntityMaterialScript(
    std::span<const std::uint8_t> bytes);
[[nodiscard]] EffectEntityUvSample EvaluateEffectEntityMaterialUv(const EffectEntityMaterialLayer& layer,
                                                                  float elapsedSec) noexcept;

// ---------------------------------------------------------------------------
// 5. Per-Triangle TBN Basis & Cross-Skeleton Blend Parent + 0.2s Cross-Fade
//    (sub_923AD0, sub_924030, sub_924EF0, sub_91A3B0)
// ---------------------------------------------------------------------------
struct TriangleTbnBasis
{
    core::Vec3 tangent{1.0f, 0.0f, 0.0f};
    core::Vec3 bitangent{0.0f, 1.0f, 0.0f};
    core::Vec3 normal{0.0f, 0.0f, 1.0f};
    bool valid = false;
};

[[nodiscard]] TriangleTbnBasis ComputeTriangleTbnBasis(const core::Vec3& p0, const std::array<float, 2>& uv0,
                                                       const core::Vec3& p1, const std::array<float, 2>& uv1,
                                                       const core::Vec3& p2, const std::array<float, 2>& uv2) noexcept;
[[nodiscard]] std::vector<TriangleTbnBasis> ComputeMeshVertexTbnBases(const MeshObject& mesh);

struct CrossSkeletonMapping
{
    std::vector<std::int32_t> targetBoneForSource; // -1 if no match or ancestor found
    std::size_t exactMatches = 0;
    std::size_t ancestorFallbacks = 0;
};

// Resolves cross-skeleton parent bone links matching native FindBlendParent (sub_924030 / sub_924EF0).
[[nodiscard]] CrossSkeletonMapping ResolveCrossSkeletonBlendParents(const Skeleton& sourceSkeleton,
                                                                    const Skeleton& targetSkeleton);

inline constexpr float kNativeCrossFadeDurationSec = 0.2f; // Native sub_91A3B0 0.2s animation cross-fade

struct AnimationCrossFadeState
{
    bool active = false;
    float elapsedSec = 0.0f;
    float durationSec = kNativeCrossFadeDurationSec;
    float fromTick = 0.0f;

    void BeginCrossFade(float currentTick, float duration = kNativeCrossFadeDurationSec) noexcept;
    void ResetBlend() noexcept;
    void Step(float dtSeconds) noexcept;
    [[nodiscard]] float BlendAlpha() const noexcept;
};
} // namespace synaptix::assets
