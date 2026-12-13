#pragma once

#include "assets/ModelFiles.h"
#include "core/MathTypes.h"

#include <cstdint>
#include <span>
#include <vector>

namespace synaptix::assets
{
// Pre-bound mapping from Skeleton bone indices to AnimationFile track indices + inverse bind matrices.
struct BoundSkeleton
{
    std::vector<std::int32_t> parentIndices;
    std::vector<core::Mat4> bindLocal;
    std::vector<core::Mat4> bindWorld;
    std::vector<core::Mat4> invBindWorld;
    std::vector<core::Mat4> thirdMatrix;
    std::vector<std::uint8_t> hasThirdMatrix;
};

struct BoundAnimation
{
    std::vector<std::int32_t> trackIndexPerBone; // -1 when a bone has no animation track
    float maxTick = 0.0f;
};

struct BoundMeshBones
{
    std::vector<std::int32_t> skeletonBoneIndices; // -1 when bone name not found in skeleton
    core::Mat4 meshBindWorld{};
};

[[nodiscard]] core::Mat4 IdentityMat4() noexcept;
[[nodiscard]] core::Mat4 InvertRigidOrAffine(const core::Mat4& m) noexcept;

[[nodiscard]] BoundSkeleton BuildBoundSkeleton(const Skeleton& skeleton);
[[nodiscard]] BoundAnimation BindAnimationToSkeleton(const Skeleton& skeleton, const AnimationFile& anim);
[[nodiscard]] BoundMeshBones BindMeshToSkeleton(const Skeleton& skeleton, const MeshObject& mesh);

// Evaluates per-skeleton-bone skinning matrices (`invBindWorld[b] * worldPose[b]`) at `tick`.
// `scratchWorld` must have length >= `boundSkeleton.parentIndices.size()`.
void EvaluateSkeletonSkinMatrices(const BoundSkeleton& boundSkeleton, const AnimationFile* anim,
                                  const BoundAnimation* boundAnim, float tick, std::span<core::Mat4> scratchWorld,
                                  std::span<core::Mat4> outBoneSkins) noexcept;

// Smoothly crossfades two animation clips per bone (local translation lerp + scale lerp + shortest-arc rotation slerp)
// with `blendAlpha` clamped to [0, 1] (0 = animA, 1 = animB). Null clips fall back to bind pose.
void EvaluateBlendedSkeletonSkinMatrices(const BoundSkeleton& boundSkeleton, const AnimationFile* animA,
                                         const BoundAnimation* boundA, float tickA, const AnimationFile* animB,
                                         const BoundAnimation* boundB, float tickB, float blendAlpha,
                                         std::span<core::Mat4> scratchWorld,
                                         std::span<core::Mat4> outBoneSkins) noexcept;

// Extracts per-mesh skinning matrices (`meshBindWorld * boneSkin[skelBone]`) using pre-evaluated skeleton skins.
void BuildMeshSkinPalette(const BoundMeshBones& meshBones, std::span<const core::Mat4> skeletonSkins,
                          std::span<core::Mat4> outMeshPalette) noexcept;

// Evaluates per-node .ani alpha scalar keyframes at `tick` (native sub_9062F0); returns 1.0f if track has no alpha keys.
[[nodiscard]] float EvaluateTrackAlpha(const AnimationTrack& track, float tick) noexcept;

// Converts a native Resource.edf animation event/sound/trail trigger frame index to .ani tick units.
// Matches native sub_5E4030 (RF_Online_415.bin.c:390505-390557): `tick = 160 * frame + 160`.
[[nodiscard]] constexpr float ConvertAniEventFrameToTick(std::uint32_t eventFrame) noexcept
{
    return static_cast<float>(kAnimationTicksPerFrame) * static_cast<float>(eventFrame + 1u);
}

// Collects indices into `eventTicks` whose trigger ticks are crossed while advancing from `prevTick` to `currTick`.
// Handles both monotonic playback (`prevTick <= currTick`) and loop wrap-around (`currTick < prevTick`).
void CollectTriggeredAnimationEvents(float prevTick, float currTick, float maxTick,
                                     std::span<const float> eventTicks,
                                     std::vector<std::size_t>& outTriggeredIndices);

// Evaluated 3D axis-aligned bounding box for ray picking on characters, monsters, bosses, and MAUs.
struct EntityBoundsSample
{
    core::Vec3 min{};
    core::Vec3 max{};
    core::Vec3 center{};
    core::Vec3 extents{};
    float radius = 0.0f;
    bool fromBbx = false;
    bool animated = false;
    bool valid = false;
};

// Deterministic entity bounding-box evaluator over optional .BBX, .BN Skeleton, and .ANI clip at `tick`
// (matches native sub_919C10 / sub_924380 .BBX load + sub_919F60 .BN fallback + Y/Z swap at RF_Online_415.bin.c:736455).
// Set `convertMaxZUpToD3dYUp = true` (default) to swap Y/Z into D3D Y-up world coordinates.
[[nodiscard]] EntityBoundsSample EvaluateEntityBoundsAtTick(const BoundingBoxFile* bbx, const Skeleton* skeleton,
                                                            const AnimationFile* anim, float tick,
                                                            bool convertMaxZUpToD3dYUp = true,
                                                            const core::Mat4* worldTransform = nullptr);

// Deterministic slab ray-vs-AABB intersection test for 3D entity picking (`outHitDistance >= 0.0f` in `rayDir` units).
[[nodiscard]] bool IntersectRayEntityBounds(const core::Vec3& rayOrigin, const core::Vec3& rayDir,
                                            const EntityBoundsSample& bounds, float& outHitDistance) noexcept;
} // namespace synaptix::assets
