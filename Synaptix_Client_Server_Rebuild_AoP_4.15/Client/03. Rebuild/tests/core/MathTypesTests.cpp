#include "TestHarness.h"

#include "core/MathTypes.h"

#include <DirectXMath.h>

#include <cmath>
#include <cstdint>

using namespace synaptix::core;

namespace
{
Mat4 ToMat4(const DirectX::XMMATRIX& matrix)
{
    DirectX::XMFLOAT4X4 stored;
    DirectX::XMStoreFloat4x4(&stored, matrix);
    Mat4 result;
    for (int i = 0; i < 16; ++i)
    {
        result.m[i] = stored.m[i / 4][i % 4];
    }
    return result;
}

bool Near(const Mat4& a, const Mat4& b, float tolerance)
{
    for (int i = 0; i < 16; ++i)
    {
        if (std::abs(a.m[i] - b.m[i]) > tolerance * (1.0f + std::abs(b.m[i])))
        {
            return false;
        }
    }
    return true;
}

struct Camera
{
    Mat4 view;
    Mat4 projection;
    Mat4 viewProjection;
    Frustum frustum;
};

Camera MakeCamera()
{
    Camera camera;
    camera.view = LookAtLH({0.0f, 0.0f, -10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    camera.projection = PerspectiveFovLH(DirectX::XM_PIDIV2, 1.0f, 1.0f, 100.0f);
    camera.viewProjection = Multiply(camera.view, camera.projection);
    camera.frustum = FrustumFromViewProjection(camera.viewProjection);
    return camera;
}

std::uint32_t NextRandom(std::uint32_t& state)
{
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

float RandomRange(std::uint32_t& state, float low, float high)
{
    return low + (high - low) * (static_cast<float>(NextRandom(state) & 0xFFFFu) / 65535.0f);
}
} // namespace

SYN_TEST(MathTypes, LookAtMatchesDirectXMath)
{
    const Vec3 eyes[] = {{0, 0, -10}, {30, 50, 70}, {-5, 2, 1}, {100, -20, 40}};
    const Vec3 targets[] = {{0, 0, 0}, {1, 2, 3}, {10, -4, 8}};
    for (const Vec3& eye : eyes)
    {
        for (const Vec3& at : targets)
        {
            const Mat4 ours = LookAtLH(eye, at, {0, 1, 0});
            const Mat4 reference = ToMat4(DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(eye.x, eye.y, eye.z, 0),
                                                                    DirectX::XMVectorSet(at.x, at.y, at.z, 0),
                                                                    DirectX::XMVectorSet(0, 1, 0, 0)));
            SYN_CHECK(Near(ours, reference, 1e-5f));
        }
    }
}

SYN_TEST(MathTypes, PerspectiveMatchesDirectXMath)
{
    const float fovs[] = {0.5f, 1.0471976f, 1.5f};
    const float aspects[] = {1.0f, 16.0f / 9.0f, 0.75f};
    for (const float fov : fovs)
    {
        for (const float aspect : aspects)
        {
            const Mat4 ours = PerspectiveFovLH(fov, aspect, 1.0f, 5000.0f);
            const Mat4 reference = ToMat4(DirectX::XMMatrixPerspectiveFovLH(fov, aspect, 1.0f, 5000.0f));
            SYN_CHECK(Near(ours, reference, 1e-5f));
        }
    }
}

SYN_TEST(MathTypes, MultiplyMatchesDirectXMath)
{
    const Mat4 a = LookAtLH({3, 4, -5}, {0, 1, 0}, {0, 1, 0});
    const Mat4 b = PerspectiveFovLH(1.0f, 1.5f, 0.5f, 200.0f);
    DirectX::XMFLOAT4X4 fa;
    DirectX::XMFLOAT4X4 fb;
    for (int i = 0; i < 16; ++i)
    {
        fa.m[i / 4][i % 4] = a.m[i];
        fb.m[i / 4][i % 4] = b.m[i];
    }
    const Mat4 reference = ToMat4(DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&fa), DirectX::XMLoadFloat4x4(&fb)));
    SYN_CHECK(Near(Multiply(a, b), reference, 1e-5f));
}

SYN_TEST(MathTypes, FrustumPlanesAreNormalised)
{
    const Camera camera = MakeCamera();
    for (const Plane& plane : camera.frustum.planes)
    {
        const float length = std::sqrt(plane.nx * plane.nx + plane.ny * plane.ny + plane.nz * plane.nz);
        SYN_CHECK(std::abs(length - 1.0f) < 1e-5f);
    }
}

SYN_TEST(MathTypes, SpheresInsideAndOutsideEachPlane)
{
    const Camera camera = MakeCamera();
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, 0, 0}, 0.5f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, 0, 50}, 1.0f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {-30, 0, 0}, 0.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {30, 0, 0}, 0.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, -30, 0}, 0.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, 30, 0}, 0.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, 0, -20}, 0.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, 0, 200}, 0.5f));
}

SYN_TEST(MathTypes, SpheresStraddlingAPlane)
{
    const Camera camera = MakeCamera();
    SYN_CHECK(SphereInFrustum(camera.frustum, {11, 0, 0}, 1.0f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {11, 0, 0}, 0.2f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {-11, 0, 0}, 1.0f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, 11, 0}, 1.0f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, -11, 0}, 1.0f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, 0, -9.5f}, 1.0f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, 0, -9.5f}, 0.1f));
    SYN_CHECK(SphereInFrustum(camera.frustum, {0, 0, 91.0f}, 1.5f));
    SYN_CHECK(!SphereInFrustum(camera.frustum, {0, 0, 91.0f}, 0.5f));
}

SYN_TEST(MathTypes, PointsAgreeWithDirectXClipSpace)
{
    const Camera camera = MakeCamera();
    const DirectX::XMMATRIX view = DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(0, 0, -10, 0),
                                                              DirectX::XMVectorSet(0, 0, 0, 0),
                                                              DirectX::XMVectorSet(0, 1, 0, 0));
    const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PIDIV2, 1.0f, 1.0f, 100.0f);
    const DirectX::XMMATRIX viewProjection = DirectX::XMMatrixMultiply(view, projection);

    std::uint32_t state = 12345;
    int inside = 0;
    int outside = 0;
    int disagreements = 0;
    for (int i = 0; i < 20000; ++i)
    {
        const Vec3 point{RandomRange(state, -150, 150), RandomRange(state, -150, 150), RandomRange(state, -30, 130)};
        const DirectX::XMVECTOR clip = DirectX::XMVector4Transform(DirectX::XMVectorSet(point.x, point.y, point.z, 1),
                                                                     viewProjection);
        DirectX::XMFLOAT4 c;
        DirectX::XMStoreFloat4(&c, clip);
        const float margin = std::min({c.w - std::abs(c.x), c.w - std::abs(c.y), c.z, c.w - c.z});
        if (std::abs(margin) < 0.01f)
        {
            continue;
        }
        const bool expected = c.w > 0 && std::abs(c.x) <= c.w && std::abs(c.y) <= c.w && c.z >= 0 && c.z <= c.w;
        const bool actual = SphereInFrustum(camera.frustum, point, 0.0f);
        (expected ? inside : outside)++;
        disagreements += expected != actual ? 1 : 0;
    }
    SYN_CHECK_EQ(disagreements, 0);
    SYN_CHECK(inside > 100);
    SYN_CHECK(outside > 100);
}
