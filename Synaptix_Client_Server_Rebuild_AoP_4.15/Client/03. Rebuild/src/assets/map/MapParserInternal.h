#pragma once

#include "assets/MapFiles.h"
#include "assets/SkeletalPose.h"
#include "core/ByteReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace synaptix::assets::detail
{
inline std::string FixedString(std::span<const std::uint8_t> field)
{
    const void* nul = std::memchr(field.data(), 0, field.size());
    const std::size_t length =
        nul != nullptr ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(nul) - field.data()) : field.size();
    return std::string(reinterpret_cast<const char*>(field.data()), length);
}

template <class T>
core::Result<std::vector<T>> ReadPodArray(std::span<const std::uint8_t> slice, std::string_view label)
{
    static_assert(std::is_trivially_copyable_v<T>);
    if (slice.size() % sizeof(T) != 0)
    {
        return core::MakeError(
            std::format("{}: size {} is not a multiple of {}", label, slice.size(), sizeof(T)));
    }
    std::vector<T> out(slice.size() / sizeof(T));
    if (!slice.empty())
    {
        std::memcpy(out.data(), slice.data(), slice.size());
    }
    return out;
}

inline core::Result<void> ValidateAniObjects(std::span<const BspAniObject> objects, std::size_t trackBytes,
                                      std::string_view label)
{
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        const BspAniObject& obj = objects[i];
        if (obj.parent > objects.size())
        {
            return core::MakeError(
                std::format("{}: object {} parent {} exceeds count {}", label, i, obj.parent, objects.size()));
        }
        if (obj.posCount < 0 || obj.rotCount < 0 || obj.scaleCount < 0)
        {
            return core::MakeError(std::format("{}: object {} negative key count", label, i));
        }
        const auto checkRange = [&](std::int32_t count, std::uint32_t offset, std::size_t stride,
                                    std::string_view kind) -> core::Result<void>
        {
            if (count == 0)
            {
                return {};
            }
            std::size_t bytes = 0;
            std::size_t end = 0;
            if (!core::CheckedMul(static_cast<std::size_t>(count), stride, bytes) ||
                !core::CheckedAdd(static_cast<std::size_t>(offset), bytes, end) || end > trackBytes)
            {
                return core::MakeError(std::format("{}: object {} {} track ({}+{} B) exceeds track size {}", label, i,
                                                   kind, offset, bytes, trackBytes));
            }
            return {};
        };
        if (auto r = checkRange(obj.posCount, obj.posOffset, sizeof(BspPosKey), "pos"); !r)
        {
            return r;
        }
        if (auto r = checkRange(obj.rotCount, obj.rotOffset, sizeof(BspRotKey), "rot"); !r)
        {
            return r;
        }
        if (auto r = checkRange(obj.scaleCount, obj.scaleOffset, sizeof(BspScaleKey), "scale"); !r)
        {
            return r;
        }
    }
    return {};
}

template <class FaceIdxT, class VertIdxT>
core::Result<void> ValidateFacesAndGroups(std::span<const BspFace> faces, std::span<const FaceIdxT> faceIds,
                                          std::span<const VertIdxT> vertexIds, std::size_t vertexCount,
                                          std::string_view label)
{
    for (std::size_t i = 0; i < faces.size(); ++i)
    {
        const BspFace& face = faces[i];
        if (face.vertexCount < 3)
        {
            return core::MakeError(std::format("{}: face {} has {} vertices (< 3)", label, i, face.vertexCount));
        }
        std::size_t end = 0;
        if (!core::CheckedAdd(face.vertexStartId, face.vertexCount, end) || end > vertexIds.size())
        {
            return core::MakeError(
                std::format("{}: face {} vertex range [{}, +{}) exceeds VertexId count {}", label, i,
                            face.vertexStartId, face.vertexCount, vertexIds.size()));
        }
    }
    for (std::size_t i = 0; i < faceIds.size(); ++i)
    {
        if (static_cast<std::size_t>(faceIds[i]) >= faces.size())
        {
            return core::MakeError(
                std::format("{}: FaceId[{}] = {} >= faces {}", label, i, faceIds[i], faces.size()));
        }
    }
    for (std::size_t i = 0; i < vertexIds.size(); ++i)
    {
        if (static_cast<std::size_t>(vertexIds[i]) >= vertexCount)
        {
            return core::MakeError(
                std::format("{}: VertexId[{}] = {} >= vertices {}", label, i, vertexIds[i], vertexCount));
        }
    }
    return {};
}


struct KeyBracket
{
    std::size_t idx0 = 0;
    std::size_t idx1 = 0;
    float alpha = 0.0f;
};

// Matches native sub_8DC730 keyframe bracket search & interpolation ratio.
template <class KeyT>
KeyBracket FindKeyBracket(std::span<const KeyT> keys, float frame) noexcept
{
    if (keys.size() <= 1u)
    {
        return {0u, 0u, 0.0f};
    }
    if (frame <= keys.front().frame)
    {
        return {0u, 0u, 0.0f};
    }
    for (std::size_t i = 0; i + 1u < keys.size(); ++i)
    {
        if (keys[i].frame <= frame && frame < keys[i + 1u].frame)
        {
            const float span = keys[i + 1u].frame - keys[i].frame;
            const float alpha = (span > 1e-6f) ? ((frame - keys[i].frame) / span) : 0.0f;
            return {i, i + 1u, std::clamp(alpha, 0.0f, 1.0f)};
        }
    }
    const std::size_t last = keys.size() - 1u;
    return {last, last, 0.0f};
}

inline std::array<float, 4> SlerpQuat4(const std::array<float, 4>& a, const std::array<float, 4>& b, float alpha) noexcept
{
    float bx = b[0];
    float by = b[1];
    float bz = b[2];
    float bw = b[3];
    float dot = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
    if (dot < 0.0f)
    {
        dot = -dot;
        bx = -bx;
        by = -by;
        bz = -bz;
        bw = -bw;
    }
    std::array<float, 4> out{};
    if (dot > 0.9995f)
    {
        out = {
            a[0] + (bx - a[0]) * alpha,
            a[1] + (by - a[1]) * alpha,
            a[2] + (bz - a[2]) * alpha,
            a[3] + (bw - a[3]) * alpha,
        };
    }
    else
    {
        const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
        const float sinTheta = std::sin(theta);
        const float wA = std::sin((1.0f - alpha) * theta) / sinTheta;
        const float wB = std::sin(alpha * theta) / sinTheta;
        out = {
            wA * a[0] + wB * bx,
            wA * a[1] + wB * by,
            wA * a[2] + wB * bz,
            wA * a[3] + wB * bw,
        };
    }
    const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (len > 1e-6f)
    {
        const float inv = 1.0f / len;
        return {out[0] * inv, out[1] * inv, out[2] * inv, out[3] * inv};
    }
    return {0.0f, 0.0f, 0.0f, 1.0f};
}

inline core::Mat4 RotationMatFromQuat4(const std::array<float, 4>& q) noexcept
{
    const float x = q[0];
    const float y = q[1];
    const float z = q[2];
    const float w = q[3];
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

} // namespace synaptix::assets::detail
