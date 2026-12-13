#pragma once

#include <cmath>

namespace synaptix::core
{
struct Vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Row-major, row-vector convention (v' = v * M); bit-compatible with DirectX::XMFLOAT4X4.
struct Mat4
{
    float m[16];
};

// nx*x + ny*y + nz*z + d >= 0 means inside.
struct Plane
{
    float nx;
    float ny;
    float nz;
    float d;
};

// Order: left, right, bottom, top, near, far. Normals are normalised.
struct Frustum
{
    Plane planes[6];
};

[[nodiscard]] inline Mat4 Multiply(const Mat4& a, const Mat4& b) noexcept
{
    Mat4 result;
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                sum += a.m[row * 4 + k] * b.m[k * 4 + column];
            }
            result.m[row * 4 + column] = sum;
        }
    }
    return result;
}

namespace detail
{
[[nodiscard]] inline Vec3 Cross(const Vec3& a, const Vec3& b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] inline float Dot(const Vec3& a, const Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] inline Vec3 Normalize(const Vec3& v) noexcept
{
    const float length = std::sqrt(Dot(v, v));
    if (length <= 0.0f)
    {
        return {};
    }
    const float inverse = 1.0f / length;
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}
} // namespace detail

[[nodiscard]] inline Mat4 LookAtLH(const Vec3& eye, const Vec3& at, const Vec3& up) noexcept
{
    const Vec3 forward = detail::Normalize({at.x - eye.x, at.y - eye.y, at.z - eye.z});
    const Vec3 right = detail::Normalize(detail::Cross(up, forward));
    const Vec3 upward = detail::Cross(forward, right);
    return Mat4{{right.x, upward.x, forward.x, 0.0f, right.y, upward.y, forward.y, 0.0f, right.z, upward.z, forward.z,
                 0.0f, -detail::Dot(right, eye), -detail::Dot(upward, eye), -detail::Dot(forward, eye), 1.0f}};
}

[[nodiscard]] inline Mat4 PerspectiveFovLH(float fovYRadians, float aspect, float zNear, float zFar) noexcept
{
    const float height = 1.0f / std::tan(fovYRadians * 0.5f);
    const float width = height / aspect;
    const float range = zFar / (zFar - zNear);
    return Mat4{{width, 0.0f, 0.0f, 0.0f, 0.0f, height, 0.0f, 0.0f, 0.0f, 0.0f, range, 1.0f, 0.0f, 0.0f,
                 -range * zNear, 0.0f}};
}

// Direct3D clip space (z in [0, 1]); a point p is inside when 0 <= clip.xyz <= clip.w for clip = (p, 1) * M.
// With the row-vector convention clip.k is the dot product of (p, 1) with column k of M.
[[nodiscard]] inline Frustum FrustumFromViewProjection(const Mat4& viewProjection) noexcept
{
    const auto column = [&viewProjection](int k, int component) { return viewProjection.m[component * 4 + k]; };
    const auto makePlane = [&](int sign, int k, bool addColumnZero) noexcept
    {
        Plane plane;
        const float w0 = column(3, 0);
        const float w1 = column(3, 1);
        const float w2 = column(3, 2);
        const float w3 = column(3, 3);
        if (addColumnZero)
        {
            plane = {w0 + static_cast<float>(sign) * column(k, 0), w1 + static_cast<float>(sign) * column(k, 1),
                     w2 + static_cast<float>(sign) * column(k, 2), w3 + static_cast<float>(sign) * column(k, 3)};
        }
        else
        {
            plane = {column(k, 0), column(k, 1), column(k, 2), column(k, 3)};
        }
        const float length = std::sqrt(plane.nx * plane.nx + plane.ny * plane.ny + plane.nz * plane.nz);
        if (length > 0.0f)
        {
            const float inverse = 1.0f / length;
            plane = {plane.nx * inverse, plane.ny * inverse, plane.nz * inverse, plane.d * inverse};
        }
        return plane;
    };

    Frustum frustum;
    frustum.planes[0] = makePlane(+1, 0, true);  // left:   w + x >= 0
    frustum.planes[1] = makePlane(-1, 0, true);  // right:  w - x >= 0
    frustum.planes[2] = makePlane(+1, 1, true);  // bottom: w + y >= 0
    frustum.planes[3] = makePlane(-1, 1, true);  // top:    w - y >= 0
    frustum.planes[4] = makePlane(0, 2, false);  // near:   z >= 0 (Direct3D)
    frustum.planes[5] = makePlane(-1, 2, true);  // far:    w - z >= 0
    return frustum;
}

[[nodiscard]] inline bool SphereInFrustum(const Frustum& frustum, const Vec3& center, float radius) noexcept
{
    for (const Plane& plane : frustum.planes)
    {
        if (plane.nx * center.x + plane.ny * center.y + plane.nz * center.z + plane.d < -radius)
        {
            return false;
        }
    }
    return true;
}
} // namespace synaptix::core
