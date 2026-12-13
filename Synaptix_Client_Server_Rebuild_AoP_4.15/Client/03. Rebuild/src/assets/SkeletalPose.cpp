#include "assets/SkeletalPose.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

namespace synaptix::assets
{
namespace
{
bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto lower = [](char c) noexcept -> char
        { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

core::Mat4 MatFromArray(const std::array<float, 16>& a) noexcept
{
    core::Mat4 m{};
    std::memcpy(m.m, a.data(), sizeof(m.m));
    return m;
}

core::Mat4 RotationMatrixFromQuaternion(float x, float y, float z, float w) noexcept
{
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float wx = w * x;
    const float wy = w * y;
    const float wz = w * z;

    core::Mat4 r = IdentityMat4();
    r.m[0] = 1.0f - 2.0f * (yy + zz);
    r.m[1] = 2.0f * (xy + wz);
    r.m[2] = 2.0f * (xz - wy);
    r.m[4] = 2.0f * (xy - wz);
    r.m[5] = 1.0f - 2.0f * (xx + zz);
    r.m[6] = 2.0f * (yz + wx);
    r.m[8] = 2.0f * (xz + wy);
    r.m[9] = 2.0f * (yz - wx);
    r.m[10] = 1.0f - 2.0f * (xx + yy);
    return r;
}

RotationKey SampleRotation(std::span<const RotationKey> keys, float tick) noexcept
{
    if (keys.size() == 1)
    {
        return keys[0];
    }
    if (tick <= static_cast<float>(keys.front().tick))
    {
        return keys.front();
    }
    if (tick >= static_cast<float>(keys.back().tick))
    {
        return keys.back();
    }
    std::size_t lo = 0;
    std::size_t hi = keys.size() - 1;
    while (lo + 1 < hi)
    {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (static_cast<float>(keys[mid].tick) <= tick)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    const RotationKey& a = keys[lo];
    const RotationKey& b = keys[hi];
    const float span = static_cast<float>(b.tick - a.tick);
    const float alpha = span > 0.0f ? (tick - static_cast<float>(a.tick)) / span : 0.0f;

    float bx = b.x;
    float by = b.y;
    float bz = b.z;
    float bw = b.w;
    const float dot = a.x * bx + a.y * by + a.z * bz + a.w * bw;
    if (dot < 0.0f)
    {
        bx = -bx;
        by = -by;
        bz = -bz;
        bw = -bw;
    }
    RotationKey out{};
    out.x = a.x + (bx - a.x) * alpha;
    out.y = a.y + (by - a.y) * alpha;
    out.z = a.z + (bz - a.z) * alpha;
    out.w = a.w + (bw - a.w) * alpha;
    const float len = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z + out.w * out.w);
    if (len > 1e-6f)
    {
        const float inv = 1.0f / len;
        out.x *= inv;
        out.y *= inv;
        out.z *= inv;
        out.w *= inv;
    }
    else
    {
        out = {0.0f, 0.0f, 0.0f, 1.0f, a.tick};
    }
    return out;
}

VectorKey SampleVector(std::span<const VectorKey> keys, float tick) noexcept
{
    if (keys.size() == 1)
    {
        return keys[0];
    }
    if (tick <= static_cast<float>(keys.front().tick))
    {
        return keys.front();
    }
    if (tick >= static_cast<float>(keys.back().tick))
    {
        return keys.back();
    }
    std::size_t lo = 0;
    std::size_t hi = keys.size() - 1;
    while (lo + 1 < hi)
    {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (static_cast<float>(keys[mid].tick) <= tick)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    const VectorKey& a = keys[lo];
    const VectorKey& b = keys[hi];
    const float span = static_cast<float>(b.tick - a.tick);
    const float alpha = span > 0.0f ? (tick - static_cast<float>(a.tick)) / span : 0.0f;
    return {a.x + (b.x - a.x) * alpha, a.y + (b.y - a.y) * alpha, a.z + (b.z - a.z) * alpha, a.tick};
}

struct Quat
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct LocalPose
{
    Quat rot{};
    core::Vec3 scale{1.0f, 1.0f, 1.0f};
    core::Vec3 pos{};
};

Quat NormalizeQuat(Quat q) noexcept
{
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len > 1e-6f)
    {
        const float inv = 1.0f / len;
        return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
    }
    return {0.0f, 0.0f, 0.0f, 1.0f};
}

// Extracts unit quaternion matching RotationMatrixFromQuaternion's row-vector convention.
Quat QuaternionFromRotationMatrix(const core::Mat4& m) noexcept
{
    const float trace = m.m[0] + m.m[5] + m.m[10];
    Quat q{};
    if (trace > 0.0f)
    {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m.m[6] - m.m[9]) / s;
        q.y = (m.m[8] - m.m[2]) / s;
        q.z = (m.m[1] - m.m[4]) / s;
    }
    else if (m.m[0] > m.m[5] && m.m[0] > m.m[10])
    {
        const float s = std::sqrt(std::max(1e-12f, 1.0f + m.m[0] - m.m[5] - m.m[10])) * 2.0f;
        q.w = (m.m[6] - m.m[9]) / s;
        q.x = 0.25f * s;
        q.y = (m.m[1] + m.m[4]) / s;
        q.z = (m.m[8] + m.m[2]) / s;
    }
    else if (m.m[5] > m.m[10])
    {
        const float s = std::sqrt(std::max(1e-12f, 1.0f + m.m[5] - m.m[0] - m.m[10])) * 2.0f;
        q.w = (m.m[8] - m.m[2]) / s;
        q.x = (m.m[1] + m.m[4]) / s;
        q.y = 0.25f * s;
        q.z = (m.m[6] + m.m[9]) / s;
    }
    else
    {
        const float s = std::sqrt(std::max(1e-12f, 1.0f + m.m[10] - m.m[0] - m.m[5])) * 2.0f;
        q.w = (m.m[1] - m.m[4]) / s;
        q.x = (m.m[8] + m.m[2]) / s;
        q.y = (m.m[6] + m.m[9]) / s;
        q.z = 0.25f * s;
    }
    return NormalizeQuat(q);
}

LocalPose DecomposeBindLocal(const core::Mat4& local) noexcept
{
    LocalPose pose{};
    pose.pos = {local.m[12], local.m[13], local.m[14]};
    float sx = std::sqrt(local.m[0] * local.m[0] + local.m[1] * local.m[1] + local.m[2] * local.m[2]);
    const float sy = std::sqrt(local.m[4] * local.m[4] + local.m[5] * local.m[5] + local.m[6] * local.m[6]);
    const float sz = std::sqrt(local.m[8] * local.m[8] + local.m[9] * local.m[9] + local.m[10] * local.m[10]);

    const float det = local.m[0] * (local.m[5] * local.m[10] - local.m[6] * local.m[9]) -
                      local.m[1] * (local.m[4] * local.m[10] - local.m[6] * local.m[8]) +
                      local.m[2] * (local.m[4] * local.m[9] - local.m[5] * local.m[8]);
    if (det < 0.0f)
    {
        sx = -sx;
    }
    pose.scale = {sx, sy, sz};

    core::Mat4 rot = IdentityMat4();
    if (std::abs(sx) > 1e-6f)
    {
        const float inv = 1.0f / sx;
        rot.m[0] = local.m[0] * inv;
        rot.m[1] = local.m[1] * inv;
        rot.m[2] = local.m[2] * inv;
    }
    if (sy > 1e-6f)
    {
        const float inv = 1.0f / sy;
        rot.m[4] = local.m[4] * inv;
        rot.m[5] = local.m[5] * inv;
        rot.m[6] = local.m[6] * inv;
    }
    if (sz > 1e-6f)
    {
        const float inv = 1.0f / sz;
        rot.m[8] = local.m[8] * inv;
        rot.m[9] = local.m[9] * inv;
        rot.m[10] = local.m[10] * inv;
    }
    pose.rot = QuaternionFromRotationMatrix(rot);
    return pose;
}

Quat SlerpQuat(const Quat& a, const Quat& b, float alpha) noexcept
{
    float bx = b.x;
    float by = b.y;
    float bz = b.z;
    float bw = b.w;
    float dot = a.x * bx + a.y * by + a.z * bz + a.w * bw;
    if (dot < 0.0f)
    {
        dot = -dot;
        bx = -bx;
        by = -by;
        bz = -bz;
        bw = -bw;
    }
    Quat out{};
    if (dot > 0.9995f)
    {
        out.x = a.x + (bx - a.x) * alpha;
        out.y = a.y + (by - a.y) * alpha;
        out.z = a.z + (bz - a.z) * alpha;
        out.w = a.w + (bw - a.w) * alpha;
    }
    else
    {
        const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
        const float sinTheta = std::sin(theta);
        const float wA = std::sin((1.0f - alpha) * theta) / sinTheta;
        const float wB = std::sin(alpha * theta) / sinTheta;
        out.x = wA * a.x + wB * bx;
        out.y = wA * a.y + wB * by;
        out.z = wA * a.z + wB * bz;
        out.w = wA * a.w + wB * bw;
    }
    return NormalizeQuat(out);
}

const AnimationTrack* ResolveBoneTrack(const AnimationFile* anim, const BoundAnimation* boundAnim,
                                       std::size_t boneIndex) noexcept
{
    if (anim == nullptr || boundAnim == nullptr || boneIndex >= boundAnim->trackIndexPerBone.size())
    {
        return nullptr;
    }
    const std::int32_t tIdx = boundAnim->trackIndexPerBone[boneIndex];
    if (tIdx < 0 || static_cast<std::size_t>(tIdx) >= anim->tracks.size())
    {
        return nullptr;
    }
    return &anim->tracks[static_cast<std::size_t>(tIdx)];
}

LocalPose SampleBoneLocalPose(const LocalPose& bindPose, const AnimationTrack* track, float wrappedTick) noexcept
{
    LocalPose pose = bindPose;
    if (track == nullptr)
    {
        return pose;
    }
    if (!track->rotation.empty())
    {
        const RotationKey rk = SampleRotation(track->rotation, wrappedTick);
        // Native sub_9064C0 negates W before D3DXMatrixRotationQuaternion (RF_Online_415.bin.c:788332).
        pose.rot = NormalizeQuat({rk.x, rk.y, rk.z, -rk.w});
        // When a track supplies rotation without explicit scale, EvaluateSkeletonSkinMatrices replaces the 3x3
        // directly (effectively unit scale unless track->scale overrides it).
        pose.scale = {1.0f, 1.0f, 1.0f};
    }
    if (!track->scale.empty())
    {
        const VectorKey sk = SampleVector(track->scale, wrappedTick);
        pose.scale.x *= sk.x;
        pose.scale.y *= sk.y;
        pose.scale.z *= sk.z;
    }
    if (!track->position.empty())
    {
        const VectorKey pk = SampleVector(track->position, wrappedTick);
        pose.pos = {pk.x, pk.y, pk.z};
    }
    return pose;
}

bool IsNonIdentityThirdMatrix(const core::Mat4& tm) noexcept
{
    const float diagSum = std::fabs(tm.m[0]) + std::fabs(tm.m[5]) + std::fabs(tm.m[10]);
    if (diagSum <= 1e-4f)
    {
        return false;
    }
    const core::Mat4 id = IdentityMat4();
    float diff = 0.0f;
    for (int k = 0; k < 16; ++k)
    {
        diff += std::fabs(tm.m[k] - id.m[k]);
    }
    return diff > 1e-4f;
}

float WrapNativeAnimTick(float tick, float maxTick) noexcept
{
    if (maxTick > 160.0f && tick >= 160.0f)
    {
        return 160.0f + std::fmod(tick - 160.0f, maxTick - 160.0f);
    }
    if (maxTick > 0.0f)
    {
        return std::fmod((std::max)(0.0f, tick), maxTick);
    }
    return tick;
}

core::Mat4 MultiplyUpper3x3(const core::Mat4& a, const core::Mat4& b) noexcept
{
    core::Mat4 out = b;
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 3; ++c)
        {
            out.m[r * 4 + c] = a.m[r * 4 + 0] * b.m[0 * 4 + c] + a.m[r * 4 + 1] * b.m[1 * 4 + c] +
                               a.m[r * 4 + 2] * b.m[2 * 4 + c];
        }
    }
    return out;
}

LocalPose ApplyThirdMatrixToLocalPose(const LocalPose& pose, const core::Mat4& thirdMatrix) noexcept
{
    core::Mat4 m = RotationMatrixFromQuaternion(pose.rot.x, pose.rot.y, pose.rot.z, pose.rot.w);
    m.m[0] *= pose.scale.x;
    m.m[1] *= pose.scale.x;
    m.m[2] *= pose.scale.x;
    m.m[4] *= pose.scale.y;
    m.m[5] *= pose.scale.y;
    m.m[6] *= pose.scale.y;
    m.m[8] *= pose.scale.z;
    m.m[9] *= pose.scale.z;
    m.m[10] *= pose.scale.z;
    m = MultiplyUpper3x3(thirdMatrix, m);
    LocalPose out = DecomposeBindLocal(m);
    out.pos = pose.pos;
    return out;
}
} // namespace

core::Mat4 IdentityMat4() noexcept
{
    core::Mat4 m{};
    m.m[0] = 1.0f;
    m.m[5] = 1.0f;
    m.m[10] = 1.0f;
    m.m[15] = 1.0f;
    return m;
}

core::Mat4 InvertRigidOrAffine(const core::Mat4& in) noexcept
{
    // General 4x4 Gauss-Jordan inverse with partial pivoting; falls back to Identity if singular.
    double aug[4][8]{};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            aug[r][c] = static_cast<double>(in.m[r * 4 + c]);
        }
        aug[r][4 + r] = 1.0;
    }
    for (int col = 0; col < 4; ++col)
    {
        int pivot = col;
        double best = std::abs(aug[col][col]);
        for (int r = col + 1; r < 4; ++r)
        {
            const double cand = std::abs(aug[r][col]);
            if (cand > best)
            {
                best = cand;
                pivot = r;
            }
        }
        if (best < 1e-12)
        {
            return IdentityMat4();
        }
        if (pivot != col)
        {
            for (int k = 0; k < 8; ++k)
            {
                std::swap(aug[col][k], aug[pivot][k]);
            }
        }
        const double inv = 1.0 / aug[col][col];
        for (int k = 0; k < 8; ++k)
        {
            aug[col][k] *= inv;
        }
        for (int r = 0; r < 4; ++r)
        {
            if (r == col)
            {
                continue;
            }
            const double factor = aug[r][col];
            if (factor != 0.0)
            {
                for (int k = 0; k < 8; ++k)
                {
                    aug[r][k] -= factor * aug[col][k];
                }
            }
        }
    }
    core::Mat4 out{};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            out.m[r * 4 + c] = static_cast<float>(aug[r][4 + c]);
        }
    }
    return out;
}

BoundSkeleton BuildBoundSkeleton(const Skeleton& skeleton)
{
    BoundSkeleton out;
    const std::size_t n = skeleton.bones.size();
    out.parentIndices.resize(n);
    out.bindLocal.resize(n);
    out.bindWorld.resize(n);
    out.invBindWorld.resize(n);
    out.thirdMatrix.resize(n);
    out.hasThirdMatrix.resize(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        out.parentIndices[i] = skeleton.bones[i].parent;
        out.bindLocal[i] = MatFromArray(skeleton.bones[i].record.localMatrix);
        out.bindWorld[i] = MatFromArray(skeleton.bones[i].record.worldMatrix);
        out.invBindWorld[i] = InvertRigidOrAffine(out.bindWorld[i]);
        const core::Mat4 tm = MatFromArray(skeleton.bones[i].record.thirdMatrix);
        out.thirdMatrix[i] = tm;
        out.hasThirdMatrix[i] = IsNonIdentityThirdMatrix(tm) ? 1u : 0u;
    }
    return out;
}

BoundAnimation BindAnimationToSkeleton(const Skeleton& skeleton, const AnimationFile& anim)
{
    BoundAnimation out;
    out.trackIndexPerBone.assign(skeleton.bones.size(), -1);
    std::uint16_t maxT = 0;
    for (const AnimationTrack& t : anim.tracks)
    {
        maxT = std::max(maxT, t.maxTick);
    }
    out.maxTick = static_cast<float>(maxT);
    for (std::size_t b = 0; b < skeleton.bones.size(); ++b)
    {
        for (std::size_t t = 0; t < anim.tracks.size(); ++t)
        {
            if (anim.storedTrackCount > 0u && anim.tracks[t].bindGate == 0u)
            {
                continue;
            }
            if (EqualsIgnoreCase(skeleton.bones[b].record.name, anim.tracks[t].name))
            {
                out.trackIndexPerBone[b] = static_cast<std::int32_t>(t);
                break;
            }
        }
    }
    return out;
}

BoundMeshBones BindMeshToSkeleton(const Skeleton& skeleton, const MeshObject& mesh)
{
    BoundMeshBones out;
    out.meshBindWorld = MatFromArray(mesh.record.worldMatrix);
    out.skeletonBoneIndices.assign(mesh.boneNames.size(), -1);
    for (std::size_t i = 0; i < mesh.boneNames.size(); ++i)
    {
        for (std::size_t b = 0; b < skeleton.bones.size(); ++b)
        {
            if (EqualsIgnoreCase(mesh.boneNames[i], skeleton.bones[b].record.name))
            {
                out.skeletonBoneIndices[i] = static_cast<std::int32_t>(b);
                break;
            }
        }
    }
    return out;
}

void EvaluateSkeletonSkinMatrices(const BoundSkeleton& boundSkeleton, const AnimationFile* anim,
                                  const BoundAnimation* boundAnim, float tick, std::span<core::Mat4> scratchWorld,
                                  std::span<core::Mat4> outBoneSkins) noexcept
{
    const std::size_t n = boundSkeleton.parentIndices.size();
    if (scratchWorld.size() < n || outBoneSkins.size() < n)
    {
        return;
    }
    const float wrappedTick = (boundAnim != nullptr) ? WrapNativeAnimTick(tick, boundAnim->maxTick) : tick;

    for (std::size_t i = 0; i < n; ++i)
    {
        core::Mat4 local = boundSkeleton.bindLocal[i];
        if (anim != nullptr && boundAnim != nullptr && i < boundAnim->trackIndexPerBone.size())
        {
            const std::int32_t tIdx = boundAnim->trackIndexPerBone[i];
            if (tIdx >= 0 && static_cast<std::size_t>(tIdx) < anim->tracks.size())
            {
                const AnimationTrack& track = anim->tracks[static_cast<std::size_t>(tIdx)];
                if (!track.rotation.empty())
                {
                    const RotationKey rk = SampleRotation(track.rotation, wrappedTick);
                    // Native sub_9064C0 negates W before D3DXMatrixRotationQuaternion (RF_Online_415.bin.c:788332).
                    const core::Mat4 rot = RotationMatrixFromQuaternion(rk.x, rk.y, rk.z, -rk.w);
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int c = 0; c < 3; ++c)
                        {
                            local.m[r * 4 + c] = rot.m[r * 4 + c];
                        }
                    }
                }
                if (!track.scale.empty())
                {
                    const VectorKey sk = SampleVector(track.scale, wrappedTick);
                    local.m[0] *= sk.x;
                    local.m[1] *= sk.x;
                    local.m[2] *= sk.x;
                    local.m[4] *= sk.y;
                    local.m[5] *= sk.y;
                    local.m[6] *= sk.y;
                    local.m[8] *= sk.z;
                    local.m[9] *= sk.z;
                    local.m[10] *= sk.z;
                }
                else if (i < boundSkeleton.hasThirdMatrix.size() && boundSkeleton.hasThirdMatrix[i] != 0u)
                {
                    local = MultiplyUpper3x3(boundSkeleton.thirdMatrix[i], local);
                }
                if (!track.position.empty())
                {
                    const VectorKey pk = SampleVector(track.position, wrappedTick);
                    local.m[12] = pk.x;
                    local.m[13] = pk.y;
                    local.m[14] = pk.z;
                }
            }
        }
        const std::int32_t parent = boundSkeleton.parentIndices[i];
        if (parent >= 0 && static_cast<std::size_t>(parent) < i)
        {
            scratchWorld[i] = core::Multiply(local, scratchWorld[static_cast<std::size_t>(parent)]);
        }
        else
        {
            scratchWorld[i] = local;
        }
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        outBoneSkins[i] = core::Multiply(boundSkeleton.invBindWorld[i], scratchWorld[i]);
    }
}

void EvaluateBlendedSkeletonSkinMatrices(const BoundSkeleton& boundSkeleton, const AnimationFile* animA,
                                         const BoundAnimation* boundA, float tickA, const AnimationFile* animB,
                                         const BoundAnimation* boundB, float tickB, float blendAlpha,
                                         std::span<core::Mat4> scratchWorld,
                                         std::span<core::Mat4> outBoneSkins) noexcept
{
    const std::size_t n = boundSkeleton.parentIndices.size();
    if (scratchWorld.size() < n || outBoneSkins.size() < n)
    {
        return;
    }

    const float alpha = std::clamp(blendAlpha, 0.0f, 1.0f);
    if (alpha <= 1e-5f)
    {
        EvaluateSkeletonSkinMatrices(boundSkeleton, animA, boundA, tickA, scratchWorld, outBoneSkins);
        return;
    }
    if (alpha >= 1.0f - 1e-5f)
    {
        EvaluateSkeletonSkinMatrices(boundSkeleton, animB, boundB, tickB, scratchWorld, outBoneSkins);
        return;
    }
    if (animA == animB && boundA == boundB && std::abs(tickA - tickB) <= 1e-5f)
    {
        EvaluateSkeletonSkinMatrices(boundSkeleton, animA, boundA, tickA, scratchWorld, outBoneSkins);
        return;
    }

    const float wrappedA = (boundA != nullptr) ? WrapNativeAnimTick(tickA, boundA->maxTick) : tickA;
    const float wrappedB = (boundB != nullptr) ? WrapNativeAnimTick(tickB, boundB->maxTick) : tickB;

    for (std::size_t i = 0; i < n; ++i)
    {
        const AnimationTrack* trackA = ResolveBoneTrack(animA, boundA, i);
        const AnimationTrack* trackB = ResolveBoneTrack(animB, boundB, i);

        core::Mat4 local = boundSkeleton.bindLocal[i];
        if (trackA != nullptr || trackB != nullptr)
        {
            const LocalPose bindPose = DecomposeBindLocal(boundSkeleton.bindLocal[i]);
            LocalPose poseA = SampleBoneLocalPose(bindPose, trackA, wrappedA);
            LocalPose poseB = SampleBoneLocalPose(bindPose, trackB, wrappedB);
            const bool useThirdMatrix = i < boundSkeleton.hasThirdMatrix.size() && boundSkeleton.hasThirdMatrix[i] != 0u;
            if (useThirdMatrix && trackA != nullptr && trackA->scale.empty())
            {
                poseA = ApplyThirdMatrixToLocalPose(poseA, boundSkeleton.thirdMatrix[i]);
            }
            if (useThirdMatrix && trackB != nullptr && trackB->scale.empty())
            {
                poseB = ApplyThirdMatrixToLocalPose(poseB, boundSkeleton.thirdMatrix[i]);
            }

            const Quat blendedRot = SlerpQuat(poseA.rot, poseB.rot, alpha);
            const float sx = poseA.scale.x + (poseB.scale.x - poseA.scale.x) * alpha;
            const float sy = poseA.scale.y + (poseB.scale.y - poseA.scale.y) * alpha;
            const float sz = poseA.scale.z + (poseB.scale.z - poseA.scale.z) * alpha;

            local = RotationMatrixFromQuaternion(blendedRot.x, blendedRot.y, blendedRot.z, blendedRot.w);
            local.m[0] *= sx;
            local.m[1] *= sx;
            local.m[2] *= sx;
            local.m[4] *= sy;
            local.m[5] *= sy;
            local.m[6] *= sy;
            local.m[8] *= sz;
            local.m[9] *= sz;
            local.m[10] *= sz;
            local.m[12] = poseA.pos.x + (poseB.pos.x - poseA.pos.x) * alpha;
            local.m[13] = poseA.pos.y + (poseB.pos.y - poseA.pos.y) * alpha;
            local.m[14] = poseA.pos.z + (poseB.pos.z - poseA.pos.z) * alpha;
        }

        const std::int32_t parent = boundSkeleton.parentIndices[i];
        if (parent >= 0 && static_cast<std::size_t>(parent) < i)
        {
            scratchWorld[i] = core::Multiply(local, scratchWorld[static_cast<std::size_t>(parent)]);
        }
        else
        {
            scratchWorld[i] = local;
        }
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        outBoneSkins[i] = core::Multiply(boundSkeleton.invBindWorld[i], scratchWorld[i]);
    }
}

void BuildMeshSkinPalette(const BoundMeshBones& meshBones, std::span<const core::Mat4> skeletonSkins,
                          std::span<core::Mat4> outMeshPalette) noexcept
{
    const std::size_t count = std::min(meshBones.skeletonBoneIndices.size(), outMeshPalette.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::int32_t skelIdx = meshBones.skeletonBoneIndices[i];
        if (skelIdx >= 0 && static_cast<std::size_t>(skelIdx) < skeletonSkins.size())
        {
            outMeshPalette[i] = core::Multiply(meshBones.meshBindWorld, skeletonSkins[static_cast<std::size_t>(skelIdx)]);
        }
        else
        {
            outMeshPalette[i] = IdentityMat4();
        }
    }
}

float EvaluateTrackAlpha(const AnimationTrack& track, float tick) noexcept
{
    if (track.alpha.empty())
    {
        return 1.0f;
    }
    const auto& keys = track.alpha;
    if (keys.size() == 1u)
    {
        return std::clamp(keys[0].value, 0.0f, 1.0f);
    }
    float wrappedTick = tick;
    if (track.maxTick > 0u)
    {
        wrappedTick = std::fmod(std::max(0.0f, tick), static_cast<float>(track.maxTick));
    }
    if (wrappedTick <= static_cast<float>(keys.front().tick))
    {
        return std::clamp(keys.front().value, 0.0f, 1.0f);
    }
    if (wrappedTick >= static_cast<float>(keys.back().tick))
    {
        return std::clamp(keys.back().value, 0.0f, 1.0f);
    }
    std::size_t lo = 0;
    std::size_t hi = keys.size() - 1u;
    while (lo + 1u < hi)
    {
        const std::size_t mid = lo + (hi - lo) / 2u;
        if (static_cast<float>(keys[mid].tick) <= wrappedTick)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    const ScalarKey& a = keys[lo];
    const ScalarKey& b = keys[hi];
    const float span = static_cast<float>(b.tick - a.tick);
    const float alpha = (span > 0.0f) ? ((wrappedTick - static_cast<float>(a.tick)) / span) : 0.0f;
    return std::clamp(a.value + (b.value - a.value) * alpha, 0.0f, 1.0f);
}

void CollectTriggeredAnimationEvents(float prevTick, float currTick, float maxTick,
                                     std::span<const float> eventTicks,
                                     std::vector<std::size_t>& outTriggeredIndices)
{
    outTriggeredIndices.clear();
    if (eventTicks.empty())
    {
        return;
    }

    if (currTick >= prevTick)
    {
        for (std::size_t i = 0; i < eventTicks.size(); ++i)
        {
            const float t = eventTicks[i];
            if (t > prevTick && t <= currTick)
            {
                outTriggeredIndices.push_back(i);
            }
        }
        return;
    }

    // Loop wrap-around: [prevTick -> maxTick] followed by [0 -> currTick].
    const float effectiveMax = (maxTick > prevTick) ? maxTick : prevTick;
    for (std::size_t i = 0; i < eventTicks.size(); ++i)
    {
        const float t = eventTicks[i];
        if ((t > prevTick && t <= effectiveMax) || (t >= 0.0f && t <= currTick))
        {
            outTriggeredIndices.push_back(i);
        }
    }
}
} // namespace synaptix::assets
