#include "assets/Wave8AssetParity.h"

#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace synaptix::assets
{
namespace
{
core::Vec3 NormalizeSafe(const core::Vec3& v, const core::Vec3& fallback) noexcept
{
    const float lenSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!std::isfinite(lenSq) || lenSq <= 1e-12f)
    {
        return fallback;
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

float DotVec(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 CrossVec(const core::Vec3& a, const core::Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
} // namespace

// Native R3Engine::CCharacterMgr::sub_923AD0 (RF_Online_415.bin.c:809535): per-triangle UV-space TBN basis.
TriangleTbnBasis ComputeTriangleTbnBasis(const core::Vec3& p0, const std::array<float, 2>& uv0, const core::Vec3& p1,
                                         const std::array<float, 2>& uv1, const core::Vec3& p2,
                                         const std::array<float, 2>& uv2) noexcept
{
    TriangleTbnBasis out{};
    const core::Vec3 e1{p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    const core::Vec3 e2{p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
    const core::Vec3 rawN = CrossVec(e1, e2);
    if (DotVec(rawN, rawN) <= 1e-12f)
    {
        return out;
    }
    out.normal = NormalizeSafe(rawN, {0.0f, 1.0f, 0.0f});

    const float du1 = uv1[0] - uv0[0];
    const float dv1 = uv1[1] - uv0[1];
    const float du2 = uv2[0] - uv0[0];
    const float dv2 = uv2[1] - uv0[1];
    const float det = du1 * dv2 - du2 * dv1;
    if (std::fabs(det) <= 1e-8f)
    {
        // Degenerate UV fallback: construct orthonormal basis from normal.
        const core::Vec3 up = (std::fabs(out.normal.y) < 0.9f) ? core::Vec3{0.0f, 1.0f, 0.0f} : core::Vec3{1.0f, 0.0f, 0.0f};
        out.tangent = NormalizeSafe(CrossVec(up, out.normal), {1.0f, 0.0f, 0.0f});
        out.bitangent = NormalizeSafe(CrossVec(out.normal, out.tangent), {0.0f, 1.0f, 0.0f});
        out.valid = true;
        return out;
    }

    const float invDet = 1.0f / det;
    const core::Vec3 rawT{
        (dv2 * e1.x - dv1 * e2.x) * invDet,
        (dv2 * e1.y - dv1 * e2.y) * invDet,
        (dv2 * e1.z - dv1 * e2.z) * invDet,
    };
    const core::Vec3 rawB{
        (-du2 * e1.x + du1 * e2.x) * invDet,
        (-du2 * e1.y + du1 * e2.y) * invDet,
        (-du2 * e1.z + du1 * e2.z) * invDet,
    };

    // Gram-Schmidt orthogonalize T against N, preserving handedness for B.
    const float ndt = DotVec(out.normal, rawT);
    const core::Vec3 orthoT{rawT.x - out.normal.x * ndt, rawT.y - out.normal.y * ndt, rawT.z - out.normal.z * ndt};
    out.tangent = NormalizeSafe(orthoT, {1.0f, 0.0f, 0.0f});
    const core::Vec3 crossNT = CrossVec(out.normal, out.tangent);
    const float handedness = (DotVec(crossNT, rawB) < 0.0f) ? -1.0f : 1.0f;
    out.bitangent = NormalizeSafe({crossNT.x * handedness, crossNT.y * handedness, crossNT.z * handedness},
                                  {0.0f, 1.0f, 0.0f});
    out.valid = true;
    return out;
}

std::vector<TriangleTbnBasis> ComputeMeshVertexTbnBases(const MeshObject& mesh)
{
    const std::size_t vCount = mesh.vertices.size();
    std::vector<core::Vec3> sumT(vCount, {0.0f, 0.0f, 0.0f});
    std::vector<core::Vec3> sumB(vCount, {0.0f, 0.0f, 0.0f});
    std::vector<core::Vec3> sumN(vCount, {0.0f, 0.0f, 0.0f});
    std::vector<std::uint32_t> hits(vCount, 0u);

    for (std::size_t i = 0; i + 2u < mesh.indices.size(); i += 3u)
    {
        const std::uint32_t i0 = mesh.indices[i + 0u];
        const std::uint32_t i1 = mesh.indices[i + 1u];
        const std::uint32_t i2 = mesh.indices[i + 2u];
        if (i0 >= vCount || i1 >= vCount || i2 >= vCount) continue;
        const SkinnedVertex& v0 = mesh.vertices[i0];
        const SkinnedVertex& v1 = mesh.vertices[i1];
        const SkinnedVertex& v2 = mesh.vertices[i2];
        const TriangleTbnBasis tri =
            ComputeTriangleTbnBasis(v0.position, {v0.u, v0.v}, v1.position, {v1.u, v1.v}, v2.position, {v2.u, v2.v});
        if (!tri.valid) continue;
        for (const std::uint32_t idx : {i0, i1, i2})
        {
            sumT[idx].x += tri.tangent.x;
            sumT[idx].y += tri.tangent.y;
            sumT[idx].z += tri.tangent.z;
            sumB[idx].x += tri.bitangent.x;
            sumB[idx].y += tri.bitangent.y;
            sumB[idx].z += tri.bitangent.z;
            sumN[idx].x += tri.normal.x;
            sumN[idx].y += tri.normal.y;
            sumN[idx].z += tri.normal.z;
            ++hits[idx];
        }
    }

    std::vector<TriangleTbnBasis> out(vCount);
    for (std::size_t v = 0; v < vCount; ++v)
    {
        if (hits[v] == 0u) continue;
        out[v].normal = NormalizeSafe(sumN[v], NormalizeSafe(mesh.vertices[v].normal, {0.0f, 1.0f, 0.0f}));
        const float ndt = DotVec(out[v].normal, sumT[v]);
        const core::Vec3 orthoT{sumT[v].x - out[v].normal.x * ndt, sumT[v].y - out[v].normal.y * ndt,
                                sumT[v].z - out[v].normal.z * ndt};
        out[v].tangent = NormalizeSafe(orthoT, {1.0f, 0.0f, 0.0f});
        const core::Vec3 crossNT = CrossVec(out[v].normal, out[v].tangent);
        const float sign = (DotVec(crossNT, sumB[v]) < 0.0f) ? -1.0f : 1.0f;
        out[v].bitangent = NormalizeSafe({crossNT.x * sign, crossNT.y * sign, crossNT.z * sign}, {0.0f, 1.0f, 0.0f});
        out[v].valid = true;
    }
    return out;
}

// Native FindBlendParent cross-skeleton resolution (sub_924030 c:809758, sub_924EF0 c:810497).
CrossSkeletonMapping ResolveCrossSkeletonBlendParents(const Skeleton& sourceSkeleton, const Skeleton& targetSkeleton)
{
    CrossSkeletonMapping mapping{};
    mapping.targetBoneForSource.assign(sourceSkeleton.bones.size(), -1);

    std::unordered_map<std::string, std::int32_t> targetByName;
    targetByName.reserve(targetSkeleton.bones.size());
    for (std::size_t i = 0; i < targetSkeleton.bones.size(); ++i)
    {
        targetByName.try_emplace(core::ToLowerAscii(targetSkeleton.bones[i].record.name), static_cast<std::int32_t>(i));
    }

    for (std::size_t i = 0; i < sourceSkeleton.bones.size(); ++i)
    {
        const std::string key = core::ToLowerAscii(sourceSkeleton.bones[i].record.name);
        if (const auto it = targetByName.find(key); it != targetByName.end())
        {
            mapping.targetBoneForSource[i] = it->second;
            ++mapping.exactMatches;
            continue;
        }

        // Walk ancestor chain to find nearest blend parent present in target skeleton.
        std::int32_t cursor = sourceSkeleton.bones[i].parent;
        for (int depth = 0; depth < 64 && cursor >= 0 && static_cast<std::size_t>(cursor) < sourceSkeleton.bones.size();
             ++depth)
        {
            const std::string ancKey = core::ToLowerAscii(sourceSkeleton.bones[static_cast<std::size_t>(cursor)].record.name);
            if (const auto it = targetByName.find(ancKey); it != targetByName.end())
            {
                mapping.targetBoneForSource[i] = it->second;
                ++mapping.ancestorFallbacks;
                break;
            }
            cursor = sourceSkeleton.bones[static_cast<std::size_t>(cursor)].parent;
        }
    }
    return mapping;
}

// Native 0.2s animation cross-fade/blend-reset state handler (sub_91A3B0, RF_Online_415.bin.c:802598).
void AnimationCrossFadeState::BeginCrossFade(float currentTick, float duration) noexcept
{
    active = true;
    elapsedSec = 0.0f;
    durationSec = (std::isfinite(duration) && duration > 1e-4f) ? duration : kNativeCrossFadeDurationSec;
    fromTick = currentTick;
}

void AnimationCrossFadeState::ResetBlend() noexcept
{
    active = false;
    elapsedSec = 0.0f;
    fromTick = 0.0f;
}

void AnimationCrossFadeState::Step(float dtSeconds) noexcept
{
    if (!active || !std::isfinite(dtSeconds) || dtSeconds <= 0.0f)
    {
        return;
    }
    elapsedSec += dtSeconds;
    if (elapsedSec >= durationSec)
    {
        active = false;
        elapsedSec = durationSec;
    }
}

float AnimationCrossFadeState::BlendAlpha() const noexcept
{
    if (!active || durationSec <= 1e-5f)
    {
        return 1.0f;
    }
    return std::clamp(elapsedSec / durationSec, 0.0f, 1.0f);
}
} // namespace synaptix::assets
