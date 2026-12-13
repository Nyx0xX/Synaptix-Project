#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render
{
using namespace scene_detail;

void AssetPreviewScene::Gpu::RenderScene(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                                         const core::Vec3& cameraPos, float elapsedSec, bool includeCharacter)
{
    if (impl.pointLightsDirty && pointLightCb != nullptr)
    {
        D3D11_MAPPED_SUBRESOURCE plMapped{};
        if (SUCCEEDED(context->Map(pointLightCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &plMapped)))
        {
            const PointLightCBConstants plCb = BuildPointLightCBConstants(
                std::span<const DynamicPointLight>(impl.dynamicLights.data(), impl.dynamicLightCount));
            std::memcpy(plMapped.pData, &plCb, sizeof(plCb));
            context->Unmap(pointLightCb.Get(), 0);
            impl.pointLightsDirty = false;
        }
    }

    if (impl.dirtyEffectGpu)
    {
        effectVb.Reset();
        effectIb.Reset();
        Microsoft::WRL::ComPtr<ID3D11Device> dev;
        context->GetDevice(&dev);
        const auto createImm = [&](const void* data, std::size_t bytes, UINT bindFlag,
                                   Microsoft::WRL::ComPtr<ID3D11Buffer>& out) -> bool
        {
            if (bytes == 0 || dev == nullptr)
            {
                return true;
            }
            D3D11_BUFFER_DESC bd{};
            bd.Usage = D3D11_USAGE_IMMUTABLE;
            bd.ByteWidth = static_cast<UINT>(bytes);
            bd.BindFlags = bindFlag;
            D3D11_SUBRESOURCE_DATA init{};
            init.pSysMem = data;
            return SUCCEEDED(dev->CreateBuffer(&bd, &init, &out));
        };
        if (createImm(impl.effectVertices.data(), impl.effectVertices.size() * sizeof(PreviewVertex),
                      D3D11_BIND_VERTEX_BUFFER, effectVb) &&
            createImm(impl.effectIndices.data(), impl.effectIndices.size() * sizeof(std::uint32_t),
                      D3D11_BIND_INDEX_BUFFER, effectIb))
        {
            while (textures.size() < impl.textures.size() && dev != nullptr)
            {
                const CpuTexture& cpu = impl.textures[textures.size()];
                Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
                Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
                if (!CreateTexture2DWithMips(dev.Get(), cpu, tex, srv))
                {
                    break;
                }
                textures.push_back(std::move(tex));
                srvs.push_back(std::move(srv));
            }
            impl.dirtyEffectGpu = false;
        }
    }

    context->IASetInputLayout(inputLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->PSSetShader(ps.Get(), nullptr, 0);
    ID3D11Buffer* cbs[3] = {constants.Get(), materialAnimCb.Get(), pointLightCb.Get()};
    context->VSSetConstantBuffers(0, 2, cbs);
    context->PSSetConstantBuffers(0, 3, cbs);

    sr::SamplerStateDesc wrapSampler;
    wrapSampler.addressU = sr::TextureAddress::Wrap;
    wrapSampler.addressV = sr::TextureAddress::Wrap;
    wrapSampler.addressW = sr::TextureAddress::Wrap;
    wrapSampler.magFilter = sr::TextureFilter::Anisotropic;
    wrapSampler.minFilter = sr::TextureFilter::Anisotropic;
    wrapSampler.mipFilter = sr::TextureFilter::Linear;
    wrapSampler.maxAnisotropy = 8u;

    sr::SamplerStateDesc clampSampler = wrapSampler;
    clampSampler.addressU = sr::TextureAddress::Clamp;
    clampSampler.addressV = sr::TextureAddress::Clamp;
    clampSampler.addressW = sr::TextureAddress::Clamp;
    const sr::SamplerStateDesc samplers[2] = {wrapSampler, clampSampler};
    states.ApplySamplerStates(context, 0, 2, samplers, 0x3u);

    sr::RasterStateDesc raster;
    raster.cullMode = sr::CullMode::None;
    states.ApplyRasterState(context, raster);

    const auto uploadMatAnim = [&](const MaterialAnimConstants& mc)
    {
        if (materialAnimCb == nullptr)
        {
            return;
        }
        D3D11_MAPPED_SUBRESOURCE mcMapped{};
        if (SUCCEEDED(context->Map(materialAnimCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mcMapped)))
        {
            std::memcpy(mcMapped.pData, &mc, sizeof(mc));
            context->Unmap(materialAnimCb.Get(), 0);
        }
    };
    const EnvironmentTintResult& envTint = impl.GetCachedEnvTint();
    const bool envEnabled = impl.envLighting.enabled;
    bool hasCachedSceneCb = false;
    core::Mat4 lastSceneWorld{};
    float lastSceneMode = -1.0f;
    float lastSceneLgtScale = -1.0f;
    const auto uploadSceneCb = [&](const core::Mat4& world, float mode, float lightmapScale) -> bool
    {
        if (hasCachedSceneCb && mode == lastSceneMode && lightmapScale == lastSceneLgtScale &&
            std::memcmp(world.m, lastSceneWorld.m, sizeof(world.m)) == 0)
        {
            return true;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            return false;
        }

        PreviewConstants pc{};
        std::memcpy(pc.viewProjection, viewProj.m, sizeof(pc.viewProjection));
        std::memcpy(pc.world, world.m, sizeof(pc.world));
        pc.lightDir[0] = envTint.sunDir.x;
        pc.lightDir[1] = envTint.sunDir.y;
        pc.lightDir[2] = envTint.sunDir.z;
        pc.params[0] = mode;
        pc.params[1] = lightmapScale;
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
        pc.envSkyTint[3] = envEnabled ? 1.0f : 0.0f;
        impl.FillTimeConstants(pc, elapsedSec);
        std::memcpy(mapped.pData, &pc, sizeof(pc));
        context->Unmap(constants.Get(), 0);
        lastSceneWorld = world;
        lastSceneMode = mode;
        lastSceneLgtScale = lightmapScale;
        hasCachedSceneCb = true;
        return true;
    };

    const bool cullChanged = !impl.hasCachedCullState ||
                             std::memcmp(viewProj.m, impl.cachedCullViewProj.m, sizeof(viewProj.m)) != 0 ||
                             cameraPos.x != impl.cachedCullCamPos.x || cameraPos.y != impl.cachedCullCamPos.y ||
                             cameraPos.z != impl.cachedCullCamPos.z;
    if (cullChanged)
    {
        impl.cachedCullViewProj = viewProj;
        impl.cachedCullCamPos = cameraPos;
        impl.cachedCullFrustum = core::FrustumFromViewProjection(viewProj);
    }
    const core::Frustum& frustum = impl.cachedCullFrustum;
    std::uint32_t visibleCount = 0;
    std::uint32_t culledCount = 0;
    std::uint32_t visLeaves = 0;
    std::uint32_t effectDraws = 0;

    const bool useBspLeaves = impl.frustumCullingEnabled && impl.cullBsp.nodes.size() > 1u &&
                              !impl.cullBsp.leaves.empty() && !impl.mapBatches.empty();
    if (useBspLeaves)
    {
        if (cullChanged || impl.visibleBatchMarkScratch.size() != impl.mapBatches.size())
        {
            impl.visibleLeavesScratch.clear();
            assets::CollectVisibleBspLeaves(impl.cullBsp, cameraPos, frustum, impl.visibleLeavesScratch);
            impl.cachedVisLeavesCount = static_cast<std::uint32_t>(impl.visibleLeavesScratch.size());
            impl.visibleBatchMarkScratch.assign(impl.mapBatches.size(), 0u);
            for (const std::uint16_t leafIdx : impl.visibleLeavesScratch)
            {
                if (leafIdx >= impl.cullBsp.leaves.size())
                {
                    continue;
                }
                const assets::BspLeaf& leaf = impl.cullBsp.leaves[leafIdx];
                const std::size_t endId = (std::min)(static_cast<std::size_t>(leaf.matGroupStartId) + leaf.matGroupNum,
                                                     impl.cullBsp.matListInLeaf.size());
                for (std::size_t p = leaf.matGroupStartId; p < endId; ++p)
                {
                    const std::uint16_t mgIdx = impl.cullBsp.matListInLeaf[p];
                    if (mgIdx >= impl.bspMatGroupToBatches.size())
                    {
                        continue;
                    }
                    for (const std::uint32_t bIdx : impl.bspMatGroupToBatches[mgIdx])
                    {
                        if (bIdx < impl.visibleBatchMarkScratch.size())
                        {
                            impl.visibleBatchMarkScratch[bIdx] = 1u;
                        }
                    }
                }
            }
        }
        visLeaves = impl.cachedVisLeavesCount;
    }
    impl.hasCachedCullState = true;

    bool hasStateCache = false;
    bool cachedDepthEnable = true;
    bool cachedDepthWrite = true;
    bool cachedTransparent = false;
    std::uint32_t cachedAlphaType = 0;
    MaterialAnimConstants lastMc{};
    ID3D11ShaderResourceView* cachedDiffSrv = nullptr;
    ID3D11ShaderResourceView* cachedLgtSrv = nullptr;
    ID3D11ShaderResourceView* cachedDetailSrv = nullptr;

    const auto drawBatch = [&](const DrawBatch& batch, float mode, bool allowDepthWrite)
    {
        if (batch.indexCount == 0)
        {
            return;
        }
        const MaterialAnimConstants mc = ComputeMaterialAnimConstants(
            batch.anim, elapsedSec, batch.useLightmap, batch.detailTex >= 2u, batch.detailScale);
        if (!hasStateCache || std::memcmp(&mc, &lastMc, sizeof(mc)) != 0)
        {
            uploadMatAnim(mc);
            lastMc = mc;
        }

        const bool depthEnable = (mode < 1.5f);
        const bool depthWrite =
            depthEnable && allowDepthWrite && ((!batch.transparent && !batch.anim.isOverlayLayer) || batch.anim.zWrite);
        if (!hasStateCache || depthEnable != cachedDepthEnable || depthWrite != cachedDepthWrite)
        {
            sr::DepthStencilStateDesc depth;
            depth.depthEnable = depthEnable;
            depth.depthWriteEnable = depthWrite;
            depth.depthFunc = sr::CompareFunc::LessEqual;
            states.ApplyDepthStencilState(context, depth);
            cachedDepthEnable = depthEnable;
            cachedDepthWrite = depthWrite;
        }

        if (!hasStateCache || batch.transparent != cachedTransparent || batch.anim.alphaType != cachedAlphaType)
        {
            states.ApplyBlendState(context, MakeBlendStateForAlphaType(batch.transparent, batch.anim.alphaType));
            cachedTransparent = batch.transparent;
            cachedAlphaType = batch.anim.alphaType;
        }

        ID3D11ShaderResourceView* views[3] = {
            batch.diffuseTex < srvs.size() ? srvs[batch.diffuseTex].Get() : srvs[0].Get(),
            batch.lightmapTex < srvs.size() ? srvs[batch.lightmapTex].Get() : srvs[1].Get(),
            batch.detailTex < srvs.size() ? srvs[batch.detailTex].Get() : srvs[0].Get(),
        };
        if (!hasStateCache || views[0] != cachedDiffSrv || views[1] != cachedLgtSrv || views[2] != cachedDetailSrv)
        {
            context->PSSetShaderResources(0, 3, views);
            cachedDiffSrv = views[0];
            cachedLgtSrv = views[1];
            cachedDetailSrv = views[2];
        }
        hasStateCache = true;
        context->DrawIndexed(batch.indexCount, batch.indexStart, 0);
    };

    const auto drawList = [&](ID3D11Buffer* vb, ID3D11Buffer* ib, std::span<const DrawBatch> batches,
                              const core::Mat4& world, float mode, float lightmapScale, bool cullMap)
    {
        if (vb == nullptr || ib == nullptr || batches.empty())
        {
            return;
        }
        const UINT stride = sizeof(PreviewVertex);
        const UINT offset = 0;
        context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        context->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
        if (!uploadSceneCb(world, mode, lightmapScale))
        {
            return;
        }
        for (std::size_t bi = 0; bi < batches.size(); ++bi)
        {
            const DrawBatch& batch = batches[bi];
            if (batch.indexCount == 0)
            {
                continue;
            }
            if (cullMap && impl.frustumCullingEnabled)
            {
                if (batch.hasBounds && !AabbInFrustum(frustum, batch.boundsMin, batch.boundsMax))
                {
                    ++culledCount;
                    continue;
                }
                if (useBspLeaves && !batch.isEbpProp && batch.hasBspLeafLink &&
                    bi < impl.visibleBatchMarkScratch.size() && impl.visibleBatchMarkScratch[bi] == 0u)
                {
                    ++culledCount;
                    continue;
                }
            }
            if (cullMap)
            {
                ++visibleCount;
            }
            drawBatch(batch, mode, true);
        }
    };

    const auto drawAnimList = [&](bool skyOnly, const core::Mat4& skyWorld, float mode, float lightmapScale)
    {
        if (animVb == nullptr || animIb == nullptr || impl.animDraws.empty())
        {
            return;
        }
        bool boundBuffers = false;
        const float frame30 = elapsedSec * 30.0f;
        for (const AnimatedR3eDraw& ad : impl.animDraws)
        {
            if (ad.isSky != skyOnly || ad.batch.indexCount == 0 || ad.trackSetIdx >= impl.animTrackSets.size())
            {
                continue;
            }
            if (!skyOnly && impl.frustumCullingEnabled && ad.hasBounds &&
                !AabbInFrustum(frustum, ad.boundsMin, ad.boundsMax))
            {
                ++culledCount;
                continue;
            }
            if (!boundBuffers)
            {
                const UINT stride = sizeof(PreviewVertex);
                const UINT offset = 0;
                context->IASetVertexBuffers(0, 1, animVb.GetAddressOf(), &stride, &offset);
                context->IASetIndexBuffer(animIb.Get(), DXGI_FORMAT_R32_UINT, 0);
                boundBuffers = true;
            }
            const core::Mat4 animMat =
                EvaluateR3eObjectMatrix(impl.animTrackSets[ad.trackSetIdx].nodes, ad.objectId, frame30);
            core::Mat4 world = core::Multiply(animMat, ad.placementWorld);
            if (skyOnly)
            {
                world = core::Multiply(world, skyWorld);
            }
            else
            {
                ++visibleCount;
            }
            if (uploadSceneCb(world, mode, lightmapScale))
            {
                drawBatch(ad.batch, mode, true);
            }
        }
    };

    const auto drawEffects = [&]()
    {
        if (effectVb == nullptr || effectIb == nullptr || impl.activeEffects.empty())
        {
            return;
        }
        bool boundBuffers = false;
        // 1:1 sub_8CE170: depth-sort active effect entities back-to-front (opaque before radial/multi-pass alpha).
        std::vector<std::size_t> drawOrder;
        drawOrder.reserve(impl.activeEffects.size());
        for (std::size_t idx = 0; idx < impl.activeEffects.size(); ++idx)
        {
            const EffectEntityInstance& inst = impl.activeEffects[idx];
            if (inst.handle < impl.effectMeshes.size() && inst.alpha > 0.01f)
            {
                drawOrder.push_back(idx);
            }
        }
        std::stable_sort(drawOrder.begin(), drawOrder.end(),
                         [&](std::size_t ia, std::size_t ib)
                         {
                             const EffectEntityInstance& a = impl.activeEffects[ia];
                             const EffectEntityInstance& b = impl.activeEffects[ib];
                             const bool aTrans = (a.entityFlags & kEntityFlagMultiPass) != 0u || a.alpha < 0.99f;
                             const bool bTrans = (b.entityFlags & kEntityFlagMultiPass) != 0u || b.alpha < 0.99f;
                             if (aTrans != bTrans) return !aTrans;
                             const float da = (a.worldPos.x - cameraPos.x) * (a.worldPos.x - cameraPos.x) +
                                              (a.worldPos.y - cameraPos.y) * (a.worldPos.y - cameraPos.y) +
                                              (a.worldPos.z - cameraPos.z) * (a.worldPos.z - cameraPos.z);
                             const float db = (b.worldPos.x - cameraPos.x) * (b.worldPos.x - cameraPos.x) +
                                              (b.worldPos.y - cameraPos.y) * (b.worldPos.y - cameraPos.y) +
                                              (b.worldPos.z - cameraPos.z) * (b.worldPos.z - cameraPos.z);
                             return da > db;
                         });

        for (const std::size_t idx : drawOrder)
        {
            const EffectEntityInstance& inst = impl.activeEffects[idx];
            const float instFrame30 = ((inst.elapsedSeconds > 0.0f) ? inst.elapsedSeconds : elapsedSec) * 30.0f;
            const EffectMeshAsset& asset = impl.effectMeshes[inst.handle];
            const float s = (inst.scale > 0.01f) ? inst.scale : 1.0f;
            const float cosY = std::cos(inst.yawRad);
            const float sinY = std::sin(inst.yawRad);
            core::Mat4 baseWorld = IdentityMat();
            baseWorld.m[0] = s * cosY;
            baseWorld.m[2] = -s * sinY;
            baseWorld.m[5] = s;
            baseWorld.m[8] = s * sinY;
            baseWorld.m[10] = s * cosY;
            baseWorld.m[12] = inst.worldPos.x;
            baseWorld.m[13] = inst.worldPos.y;
            baseWorld.m[14] = inst.worldPos.z;
            baseWorld = ComposeEntityBoneWorld(baseWorld, inst.hasBoneMatrix ? &inst.boneWorldMatrix : nullptr,
                                               inst.entityFlags);

            if (impl.frustumCullingEnabled && asset.hasBounds)
            {
                core::Vec3 wMin{};
                core::Vec3 wMax{};
                bool wHas = false;
                for (int corner = 0; corner < 8; ++corner)
                {
                    const core::Vec3 lp{
                        (corner & 1) ? asset.boundsMax.x : asset.boundsMin.x,
                        (corner & 2) ? asset.boundsMax.y : asset.boundsMin.y,
                        (corner & 4) ? asset.boundsMax.z : asset.boundsMin.z,
                    };
                    ExpandAabb(wMin, wMax, wHas, TransformPoint(lp, baseWorld));
                }
                if (wHas && !AabbInFrustum(frustum, wMin, wMax))
                {
                    ++culledCount;
                    continue;
                }
            }

            if (!boundBuffers)
            {
                const UINT stride = sizeof(PreviewVertex);
                const UINT offset = 0;
                context->IASetVertexBuffers(0, 1, effectVb.GetAddressOf(), &stride, &offset);
                context->IASetIndexBuffer(effectIb.Get(), DXGI_FORMAT_R32_UINT, 0);
                boundBuffers = true;
            }

            const std::uint32_t effTint = ComputeEntityMultiPassTint(
                inst.entityFlags, inst.tintArgb, inst.worldPos, cameraPos, asset.boundsMin, asset.boundsMax);
            const float tintAlpha =
                (static_cast<float>((effTint >> 24u) & 0xFFu) / 255.0f) * std::clamp(inst.alpha, 0.0f, 1.0f);

            for (const EffectMeshGroup& grp : asset.groups)
            {
                if (grp.batch.indexCount == 0 || tintAlpha <= 0.005f)
                {
                    continue;
                }
                core::Mat4 world = baseWorld;
                if (grp.animated && grp.objectId > 0 && !asset.trackSet.nodes.empty())
                {
                    const core::Mat4 animMat = EvaluateR3eObjectMatrix(asset.trackSet.nodes, grp.objectId, instFrame30);
                    world = core::Multiply(animMat, baseWorld);
                }
                if (uploadSceneCb(world, 0.0f, 1.0f))
                {
                    drawBatch(grp.batch, 0.0f, (inst.entityFlags & kEntityFlagMultiPass) == 0u);
                    ++effectDraws;
                    ++visibleCount;
                }
            }
        }
    };

    core::Mat4 skyWorld = IdentityMat();
    skyWorld.m[12] = cameraPos.x;
    skyWorld.m[13] = cameraPos.y;
    skyWorld.m[14] = cameraPos.z;

    if (impl.hasMap)
    {
        if (impl.hasSky2)
        {
            RenderSkyDome(impl, context, viewProj, cameraPos, elapsedSec);
            hasStateCache = false;
            hasCachedSceneCb = false;
        }
        drawList(skyVb.Get(), skyIb.Get(), impl.skyBatches, skyWorld, 2.0f, 1.0f, false);
        drawAnimList(true, skyWorld, 2.0f, 1.0f);
        drawList(mapVb.Get(), mapIb.Get(), impl.mapBatches, IdentityMat(), 0.0f, 2.0f, true);
        RenderEbpInstanced(impl, context, viewProj, cameraPos, frustum, useBspLeaves, elapsedSec, visibleCount,
                           culledCount);
        hasStateCache = false;
        hasCachedSceneCb = false;
        drawAnimList(false, IdentityMat(), 0.0f, 2.0f);
    }
    if (includeCharacter && impl.hasCharacter)
    {
        core::Mat4 charWorld = IdentityMat();
        charWorld.m[12] = impl.charWorldOffset.x;
        charWorld.m[13] = impl.charWorldOffset.y;
        charWorld.m[14] = impl.charWorldOffset.z;
        drawList(charVb.Get(), charIb.Get(), impl.charBatches, charWorld, 1.0f, 1.0f, false);
    }
    drawEffects();

    impl.lastVisibleDrawBatches = visibleCount;
    impl.lastCulledDrawBatches = culledCount;
    impl.lastVisibleBspLeaves = visLeaves;
    impl.lastEffectR3eDraws = effectDraws;

    ID3D11ShaderResourceView* nullViews[3] = {nullptr, nullptr, nullptr};
    context->PSSetShaderResources(0, 3, nullViews);
}

core::Result<void> AssetPreviewScene::LoadCharacter(const fs::path& clientRoot, std::string_view charSpec)
{
    impl_->ClearCharacter();
    impl_->EnsureDefaultTextures();

    struct LoadedMeshInput
    {
        assets::MeshFile mesh;
    };
    std::vector<LoadedMeshInput> meshes;
    std::optional<assets::Skeleton> skeleton;
    std::unordered_map<std::string, std::uint32_t> stemToTex;

    const auto registerLooseTex = [&](const fs::path& texPath)
    {
        if (auto f = core::MappedFile::Open(texPath))
        {
            const std::uint32_t id = impl_->AddTexture(DecodeDdsToCpu(f.Value().Bytes()), 0);
            if (id >= 2)
            {
                stemToTex.emplace(StemLower(texPath.filename().string()), id);
                ++impl_->charTexCount;
            }
        }
    };

    const auto registerRfsTex = [&](const fs::path& rfsPath)
    {
        if (auto arch = assets::RfsArchive::Open(rfsPath))
        {
            const auto& rfs = arch.Value();
            for (std::size_t i = 0; i < rfs.EntryCount(); ++i)
            {
                const assets::RfsEntry entry = rfs.Entry(i);
                const std::uint32_t id = impl_->AddTexture(DecodeDdsToCpu(rfs.Data(i)), 0);
                if (id >= 2)
                {
                    stemToTex.emplace(StemLower(entry.name), id);
                    ++impl_->charTexCount;
                }
            }
        }
    };

    const std::string lowerSpec = ToLowerAscii(charSpec);
    if (lowerSpec == "belmale")
    {
        const fs::path playerDir = clientRoot / "Character" / "Player";
        if (auto bnPath = FindFileCaseInsensitive(playerDir / "Bone", "BelMale.bn"))
        {
            if (auto f = core::MappedFile::Open(*bnPath))
            {
                if (auto skel = assets::ParseSkeleton(f.Value().Bytes()))
                {
                    skeleton = std::move(skel).TakeValue();
                }
            }
        }
        if (auto p = FindFileCaseInsensitive(playerDir / "Tex", "DEFAULTBM.RFS"))
        {
            registerRfsTex(*p);
        }
        if (auto p = FindFileCaseInsensitive(playerDir / "Tex", "BMW00.RFS"))
        {
            registerRfsTex(*p);
        }
        const auto addFromRfs = [&](std::string_view rfsName, std::initializer_list<std::string_view> prefixes)
        {
            auto rfsPath = FindFileCaseInsensitive(playerDir / "Mesh", rfsName);
            if (!rfsPath)
            {
                return;
            }
            auto arch = assets::RfsArchive::Open(*rfsPath);
            if (!arch)
            {
                return;
            }
            for (std::string_view wanted : prefixes)
            {
                for (std::size_t i = 0; i < arch.Value().EntryCount(); ++i)
                {
                    const auto entry = arch.Value().Entry(i);
                    if (ContainsAsciiICase(entry.name, wanted))
                    {
                        if (auto parsed = assets::ParseMesh(arch.Value().Data(i)))
                        {
                            meshes.push_back({std::move(parsed).TakeValue()});
                        }
                        break;
                    }
                }
            }
        };
        addFromRfs("DEFAULTBM.RFS", {"DEFAULT_FACE_000", "DEFAULT_HELMET_000"});
        addFromRfs("BMW00.RFS", {"ARMOR_UPPER_000", "ARMOR_LOWER_000", "ARMOR_GLOVES_000", "ARMOR_SHOES_000"});
        if (meshes.empty())
        {
            return core::MakeError("AssetPreviewScene: failed to locate BelMale meshes");
        }
    }
    else if (lowerSpec == "bluepig")
    {
        const fs::path monDir = clientRoot / "Character" / "Monster";
        if (auto bnPath = FindFileCaseInsensitive(monDir / "Bone", "BLUEPIG.bn"))
        {
            if (auto f = core::MappedFile::Open(*bnPath))
            {
                if (auto skel = assets::ParseSkeleton(f.Value().Bytes()))
                {
                    skeleton = std::move(skel).TakeValue();
                }
            }
        }
        if (auto texPath = FindFileCaseInsensitive(monDir / "Tex", "BLUEPIG.RFT"))
        {
            registerLooseTex(*texPath);
        }
        auto mshPath = FindFileCaseInsensitive(monDir / "Mesh", "BLUEPIG.msh");
        if (!mshPath)
        {
            return core::MakeError("AssetPreviewScene: BLUEPIG.msh not found");
        }
        auto f = core::MappedFile::Open(*mshPath);
        if (!f)
        {
            return f.GetError();
        }
        auto msh = assets::ParseMesh(f.Value().Bytes());
        if (!msh)
        {
            return msh.GetError();
        }
        meshes.push_back({std::move(msh).TakeValue()});
    }
    else
    {
        std::error_code ec;
        fs::path mshPath(charSpec);
        if (!fs::is_regular_file(mshPath, ec))
        {
            mshPath = clientRoot / mshPath;
        }
        if (!fs::is_regular_file(mshPath, ec))
        {
            return core::MakeError(std::format("AssetPreviewScene: mesh '{}' not found", charSpec));
        }
        auto f = core::MappedFile::Open(mshPath);
        if (!f)
        {
            return f.GetError();
        }
        auto msh = assets::ParseMesh(f.Value().Bytes());
        if (!msh)
        {
            return msh.GetError();
        }
        meshes.push_back({std::move(msh).TakeValue()});
        const fs::path texDir = mshPath.parent_path().parent_path() / "Tex";
        if (fs::is_directory(texDir, ec))
        {
            for (const auto& texName : {mshPath.stem().string() + ".RFT", mshPath.stem().string() + ".DDS"})
            {
                if (auto p = FindFileCaseInsensitive(texDir, texName))
                {
                    registerLooseTex(*p);
                }
            }
        }
    }

    std::unordered_map<std::string, core::Mat4> boneBind;
    if (skeleton)
    {
        for (const assets::Bone& bone : skeleton->bones)
        {
            boneBind.emplace(ToLowerAscii(bone.record.name), MatFromArray(bone.record.worldMatrix));
        }
    }

    core::Vec3 minP{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    core::Vec3 maxP{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};

    for (const LoadedMeshInput& item : meshes)
    {
        for (const assets::MeshObject& obj : item.mesh.objects)
        {
            if (obj.vertices.empty() || obj.indices.empty())
            {
                continue;
            }
            ++impl_->charMeshCount;

            std::uint32_t texId = 0;
            const std::string wantedStem = StemLower(obj.record.texturePath);
            if (!wantedStem.empty())
            {
                if (auto it = stemToTex.find(wantedStem); it != stemToTex.end())
                {
                    texId = it->second;
                }
            }
            if (texId == 0 && !stemToTex.empty())
            {
                texId = stemToTex.begin()->second;
            }

            const core::Mat4 objWorld = MatFromArray(obj.record.worldMatrix);
            std::vector<core::Mat4> skinMatrices;
            skinMatrices.reserve(obj.boneNames.size());
            for (const std::string& bName : obj.boneNames)
            {
                // sub_90BF70: tmp = meshBindWorld * inv(boneBindWorld); boneSkin = tmp * boneCurrentWorld
                // In bind pose boneCurrentWorld == boneBindWorld, so inv(boneBindWorld) * boneCurrentWorld == Identity.
                core::Mat4 boneBindMat = IdentityMat();
                if (auto it = boneBind.find(ToLowerAscii(bName)); it != boneBind.end())
                {
                    boneBindMat = it->second;
                }
                core::Mat4 invBind{};
                InvertMatrix(boneBindMat, invBind);
                const core::Mat4 skin = core::Multiply(core::Multiply(objWorld, invBind), boneBindMat);
                skinMatrices.push_back(skin);
            }

            DrawBatch batch;
            batch.indexStart = static_cast<std::uint32_t>(impl_->charIndices.size());
            batch.diffuseTex = texId;
            batch.lightmapTex = 1;
            batch.transparent = false;
            batch.isCharacter = true;

            const auto baseVertex = static_cast<std::uint32_t>(impl_->charVertices.size());
            for (const assets::SkinnedVertex& sv : obj.vertices)
            {
                core::Vec3 pos{};
                core::Vec3 nrm{};
                if (obj.skinned && !skinMatrices.empty())
                {
                    float wSum = 0.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        const float w = sv.weight[static_cast<std::size_t>(k)];
                        if (w <= 0.0f)
                        {
                            continue;
                        }
                        const std::uint16_t bIdx = sv.bone[static_cast<std::size_t>(k)];
                        const core::Mat4& m = (bIdx < skinMatrices.size()) ? skinMatrices[bIdx] : objWorld;
                        const core::Vec3 tp = TransformPoint(sv.position, m);
                        const core::Vec3 tn = TransformVector(sv.normal, m);
                        pos.x += tp.x * w;
                        pos.y += tp.y * w;
                        pos.z += tp.z * w;
                        nrm.x += tn.x * w;
                        nrm.y += tn.y * w;
                        nrm.z += tn.z * w;
                        wSum += w;
                    }
                    if (wSum <= 1e-5f)
                    {
                        pos = TransformPoint(sv.position, objWorld);
                        nrm = TransformVector(sv.normal, objWorld);
                    }
                }
                else
                {
                    pos = TransformPoint(sv.position, objWorld);
                    nrm = TransformVector(sv.normal, objWorld);
                }

                nrm = NormalizeSafe(nrm, {0.0f, 0.0f, 1.0f});
                // 3ds Max character exports use +Z up / -Y front; native root basis unk_BD5208 swaps Y<->Z to D3D +Y up.
                std::swap(pos.y, pos.z);
                std::swap(nrm.y, nrm.z);
                PreviewVertex pv{};
                pv.px = pos.x;
                pv.py = pos.y;
                pv.pz = pos.z;
                pv.nx = nrm.x;
                pv.ny = nrm.y;
                pv.nz = nrm.z;
                pv.u = sv.u;
                // MESH08 keeps raw V (sub_90AF30); legacy non-MESH08 flips V = 1 - v (sub_9239E0).
                pv.v = item.mesh.mesh08 ? sv.v : (1.0f - sv.v);
                pv.lu = 0.5f;
                pv.lv = 0.5f;
                pv.color = 0xFFFFFFFFu;
                impl_->charVertices.push_back(pv);

                minP.x = (std::min)(minP.x, pos.x);
                minP.y = (std::min)(minP.y, pos.y);
                minP.z = (std::min)(minP.z, pos.z);
                maxP.x = (std::max)(maxP.x, pos.x);
                maxP.y = (std::max)(maxP.y, pos.y);
                maxP.z = (std::max)(maxP.z, pos.z);
            }

            for (std::uint32_t idx : obj.indices)
            {
                impl_->charIndices.push_back(baseVertex + idx);
                ++batch.indexCount;
            }
            impl_->charBatches.push_back(batch);
        }
    }

    if (impl_->charVertices.empty())
    {
        return core::MakeError(std::format("AssetPreviewScene: '{}' produced no geometry", charSpec));
    }

    impl_->charMin = minP;
    impl_->charMax = maxP;
    impl_->charCenter = {(minP.x + maxP.x) * 0.5f, (minP.y + maxP.y) * 0.5f, (minP.z + maxP.z) * 0.5f};
    const float dx = maxP.x - minP.x;
    const float dy = maxP.y - minP.y;
    const float dz = maxP.z - minP.z;
    impl_->charRadius = (std::max)(5.0f, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz));
    impl_->hasCharacter = true;
    impl_->UpdateCombinedPlacement();
    impl_->dirtyGpu = true;
    if (gpu_ != nullptr && !UploadGpuAssets())
    {
        return core::MakeError("AssetPreviewScene: UploadGpuAssets failed for character");
    }
    return {};
}

void AssetPreviewScene::LoadSyntheticTestScene()
{
    impl_->ClearMap();
    impl_->ClearCharacter();
    impl_->EnsureDefaultTextures();

    CpuTexture checker;
    checker.width = 4;
    checker.height = 4;
    checker.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    checker.rowPitch = 16;
    checker.pixels.resize(64);
    for (std::uint32_t y = 0; y < 4; ++y)
    {
        for (std::uint32_t x = 0; x < 4; ++x)
        {
            const std::size_t off = (static_cast<std::size_t>(y) * 4 + x) * 4;
            const bool hi = ((x + y) & 1u) != 0;
            checker.pixels[off + 0] = hi ? 220u : 60u;
            checker.pixels[off + 1] = hi ? 180u : 120u;
            checker.pixels[off + 2] = hi ? 90u : 220u;
            checker.pixels[off + 3] = 255u;
        }
    }
    const std::uint32_t texId = impl_->AddTexture(std::move(checker), 0);

    impl_->charVertices = {
        {-10.0f, -10.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.5f, 0.5f, 0xFFFFFFFFu},
        {0.0f, 10.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.5f, 0.0f, 0.5f, 0.5f, 0xFFFFFFFFu},
        {10.0f, -10.0f, 0.0f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f, 0.5f, 0.5f, 0xFFFFFFFFu},
    };
    impl_->charIndices = {0, 1, 2};
    impl_->charBatches = {{0, 3, texId, 1, false, true}};
    impl_->charMeshCount = 1;
    impl_->charTexCount = 1;
    impl_->charCenter = {0.0f, 0.0f, 0.0f};
    impl_->charRadius = 15.0f;
    impl_->hasCharacter = true;
    impl_->dirtyGpu = true;
    if (gpu_ != nullptr)
    {
        (void)UploadGpuAssets();
    }
}

void AssetPreviewScene::Draw(SceneTarget& target, double elapsedSeconds, float cameraDistanceOverride)
{
    if (device_.IsDeviceLost() || gpu_ == nullptr)
    {
        return;
    }
    if (impl_->dirtyGpu && !UploadGpuAssets())
    {
        return;
    }
    if (!impl_->hasMap && !impl_->hasCharacter)
    {
        return;
    }

    const float aspect =
        static_cast<float>((std::max)(std::uint32_t(1), target.Width())) /
        static_cast<float>((std::max)(std::uint32_t(1), target.Height()));

    core::Vec3 focus = impl_->mapFocusCenter;
    float dist = impl_->mapFocusRadius * 0.85f;
    if (impl_->hasCharacter && impl_->hasMap)
    {
        focus = {impl_->charCenter.x + impl_->charWorldOffset.x, impl_->charCenter.y + impl_->charWorldOffset.y,
                 impl_->charCenter.z + impl_->charWorldOffset.z};
        dist = impl_->charRadius * 3.0f;
    }
    else if (impl_->hasCharacter)
    {
        focus = impl_->charCenter;
        dist = impl_->charRadius * 2.4f;
    }
    if (cameraDistanceOverride > 0.0f)
    {
        dist = cameraDistanceOverride;
    }

    const float baseOrbit = impl_->hasCharacter ? -1.15f : 0.7f;
    const float pitchScale = impl_->hasCharacter ? 0.22f : 0.42f;
    const float orbit = baseOrbit + static_cast<float>(elapsedSeconds) * 0.35f;
    const core::Vec3 eye{focus.x + dist * std::cos(orbit), focus.y + dist * pitchScale, focus.z + dist * std::sin(orbit)};
    const float zFar = std::clamp((std::max)(20000.0f, impl_->mapFocusRadius * 12.0f + dist * 4.0f), 20000.0f, 250000.0f);
    const float zNear = (std::max)({0.25f, dist * 0.01f, zFar * 1.0e-4f});
    const core::Mat4 viewProj = core::Multiply(core::LookAtLH(eye, focus, {0.0f, 1.0f, 0.0f}),
                                               core::PerspectiveFovLH(1.0471976f, aspect, zNear, zFar));

    gpu_->RenderScene(*impl_, NativeContext(device_), viewProj, eye, static_cast<float>(elapsedSeconds), true);
}

void AssetPreviewScene::DrawWithViewProjection(SceneTarget& target, const core::Mat4& viewProj,
                                               const core::Vec3& cameraPos)
{
    (void)target;
    if (gpu_ == nullptr || device_.IsDeviceLost())
    {
        return;
    }
    if (impl_->dirtyGpu && !UploadGpuAssets())
    {
        return;
    }
    gpu_->RenderScene(*impl_, NativeContext(device_), viewProj, cameraPos, impl_->elapsedSeconds, false);
}
} // namespace synaptix::render
