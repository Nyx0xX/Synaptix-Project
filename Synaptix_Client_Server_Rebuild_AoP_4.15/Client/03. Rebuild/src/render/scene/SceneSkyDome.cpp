#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render
{
using namespace scene_detail;

void AssetPreviewScene::Impl::BuildSkyDomeGeometry()
{
    constexpr std::uint32_t kSlices = 32u;
    constexpr std::uint32_t kStacks = 12u;
    constexpr float kRadius = 1000.0f;
    constexpr float kPi = 3.14159265f;
    constexpr float kDegToRad = kPi / 180.0f;

    skyDomeVertices.clear();
    skyDomeIndices.clear();
    skyDomeVertices.reserve(static_cast<std::size_t>(kSlices + 1u) * static_cast<std::size_t>(kStacks + 1u));
    skyDomeIndices.reserve(static_cast<std::size_t>(kSlices) * static_cast<std::size_t>(kStacks) * 6u);

    for (std::uint32_t iy = 0; iy <= kStacks; ++iy)
    {
        const float t = static_cast<float>(iy) / static_cast<float>(kStacks);
        const float pitch = (-15.0f + 105.0f * t) * kDegToRad;
        const float cosP = std::cos(pitch);
        const float sinP = std::sin(pitch);

        for (std::uint32_t ix = 0; ix <= kSlices; ++ix)
        {
            const float u = static_cast<float>(ix) / static_cast<float>(kSlices);
            const float yaw = u * 2.0f * kPi;
            const core::Vec3 dir{cosP * std::cos(yaw), sinP, cosP * std::sin(yaw)};

            PreviewVertex pv{};
            pv.px = dir.x * kRadius;
            pv.py = dir.y * kRadius;
            pv.pz = dir.z * kRadius;
            pv.nx = -dir.x;
            pv.ny = -dir.y;
            pv.nz = -dir.z;
            pv.u = u;
            pv.v = 1.0f - t;
            pv.lu = 0.5f;
            pv.lv = 0.5f;
            pv.color = EvaluateRayleighMieSkySample(dir, skyAtmosphere);
            skyDomeVertices.push_back(pv);
        }
    }

    const std::uint32_t stride = kSlices + 1u;
    for (std::uint32_t iy = 0; iy < kStacks; ++iy)
    {
        for (std::uint32_t ix = 0; ix < kSlices; ++ix)
        {
            const std::uint32_t i00 = iy * stride + ix;
            const std::uint32_t i10 = i00 + 1u;
            const std::uint32_t i01 = (iy + 1u) * stride + ix;
            const std::uint32_t i11 = i01 + 1u;
            skyDomeIndices.push_back(i00);
            skyDomeIndices.push_back(i10);
            skyDomeIndices.push_back(i11);
            skyDomeIndices.push_back(i00);
            skyDomeIndices.push_back(i11);
            skyDomeIndices.push_back(i01);
        }
    }
}

void AssetPreviewScene::Gpu::RenderSkyDome(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                                           const core::Vec3& cameraPos, float elapsedSec)
{
    if (skyDomeVb == nullptr || skyDomeIb == nullptr || impl.skyDomeIndices.empty() || srvs.empty())
    {
        return;
    }

    core::Mat4 skyWorld = IdentityMat();
    skyWorld.m[12] = cameraPos.x;
    skyWorld.m[13] = cameraPos.y;
    skyWorld.m[14] = cameraPos.z;

    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            return;
        }
        const EnvironmentTintResult& envTint = impl.GetCachedEnvTint();
        PreviewConstants pc{};
        std::memcpy(pc.viewProjection, viewProj.m, sizeof(pc.viewProjection));
        std::memcpy(pc.world, skyWorld.m, sizeof(pc.world));
        pc.lightDir[0] = envTint.sunDir.x;
        pc.lightDir[1] = envTint.sunDir.y;
        pc.lightDir[2] = envTint.sunDir.z;
        pc.params[0] = 2.0f;
        pc.params[1] = 1.0f;
        pc.params[2] = kAlphaTestRefNative;
        pc.fogColor[0] = impl.fogRgb[0] * envTint.fogTint.x;
        pc.fogColor[1] = impl.fogRgb[1] * envTint.fogTint.y;
        pc.fogColor[2] = impl.fogRgb[2] * envTint.fogTint.z;
        pc.fogColor[3] = impl.hasFog ? 1.0f : 0.0f;
        pc.fogParams[0] = impl.fogStart;
        pc.fogParams[1] = impl.fogEnd;
        pc.cameraPos[0] = cameraPos.x;
        pc.cameraPos[1] = cameraPos.y;
        pc.cameraPos[2] = cameraPos.z;
        pc.envSunTint[0] = envTint.sunTint.x;
        pc.envSunTint[1] = envTint.sunTint.y;
        pc.envSunTint[2] = envTint.sunTint.z;
        pc.envSunTint[3] = envTint.sunIntensity;
        pc.envSkyTint[0] = envTint.skyTint.x;
        pc.envSkyTint[1] = envTint.skyTint.y;
        pc.envSkyTint[2] = envTint.skyTint.z;
        pc.envSkyTint[3] = impl.envLighting.enabled ? 1.0f : 0.0f;
        impl.FillTimeConstants(pc, elapsedSec);
        std::memcpy(mapped.pData, &pc, sizeof(pc));
        context->Unmap(constants.Get(), 0);
    }

    if (materialAnimCb != nullptr)
    {
        D3D11_MAPPED_SUBRESOURCE mcMapped{};
        if (SUCCEEDED(context->Map(materialAnimCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mcMapped)))
        {
            const MaterialAnimConstants mc{};
            std::memcpy(mcMapped.pData, &mc, sizeof(mc));
            context->Unmap(materialAnimCb.Get(), 0);
        }
    }

    sr::DepthStencilStateDesc depth{};
    depth.depthEnable = false;
    depth.depthWriteEnable = false;
    depth.depthFunc = sr::CompareFunc::LessEqual;
    states.ApplyDepthStencilState(context, depth);
    states.ApplyBlendState(context, MakeBlendStateForAlphaType(false, 0u));

    sr::RasterStateDesc raster{};
    raster.cullMode = sr::CullMode::None;
    states.ApplyRasterState(context, raster);

    ID3D11ShaderResourceView* diffSrv = srvs[0].Get();
    ID3D11ShaderResourceView* lgtSrv = (srvs.size() > 1u) ? srvs[1].Get() : diffSrv;
    ID3D11ShaderResourceView* views[3] = {diffSrv, lgtSrv, diffSrv};
    context->PSSetShaderResources(0, 3, views);

    const UINT stride = sizeof(PreviewVertex);
    const UINT offset = 0u;
    context->IASetVertexBuffers(0, 1, skyDomeVb.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(skyDomeIb.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->DrawIndexed(static_cast<UINT>(impl.skyDomeIndices.size()), 0, 0);
}
} // namespace synaptix::render
