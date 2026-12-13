#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render
{
using namespace scene_detail;

namespace
{
struct RpkLocation
{
    fs::path rpkPath;
    std::size_t offset = 0;
    std::size_t size = 0;
};

struct LoadedR3eAsset
{
    assets::R3eFile r3e;
    AnimatedTrackSet trackSet;
    std::vector<std::vector<R3eMaterialLayerGpu>> matLayers;
};

struct AnimSubMeshTemplate
{
    std::uint16_t objectId = 0;
    core::Vec3 localMin{}, localMax{};
    bool hasBounds = false;
    DrawBatch batch{};
};

std::string NormalizeRelLower(std::string_view rawName)
{
    std::string clean(rawName);
    std::replace(clean.begin(), clean.end(), '\\', '/');
    while (clean.size() >= 2 && clean[0] == '.' && clean[1] == '/') clean.erase(0, 2);
    while (!clean.empty() && clean[0] == '/') clean.erase(0, 1);
    return ToLowerAscii(clean);
}

core::Mat4 BuildPlacementMatrix(const core::Vec3& pos, float rotXDeg, float rotYDeg, float scale) noexcept
{
    const float rx = rotXDeg * 0.0174532925f, ry = rotYDeg * 0.0174532925f;
    const float cosY = std::cos(ry), sinY = std::sin(ry), cosX = std::cos(rx), sinX = std::sin(rx);
    return core::Mat4{{
        scale * cosY, 0.0f, -scale * sinY, 0.0f,
        scale * sinX * sinY, scale * cosX, scale * sinX * cosY, 0.0f,
        scale * cosX * sinY, -scale * sinX, scale * cosX * cosY, 0.0f,
        pos.x, pos.y, pos.z, 1.0f,
    }};
}

void ExpandTransformedAabb(const core::Vec3& lMin, const core::Vec3& lMax, const core::Mat4& world,
                           core::Vec3& wMin, core::Vec3& wMax, bool& wHas) noexcept
{
    for (int c = 0; c < 8; ++c)
    {
        const core::Vec3 lp{(c & 1) ? lMax.x : lMin.x, (c & 2) ? lMax.y : lMin.y, (c & 4) ? lMax.z : lMin.z};
        ExpandAabb(wMin, wMax, wHas, TransformPoint(lp, world));
    }
}

std::uint32_t AppendMatGroupGeometry(const assets::R3eFile& r3e, const assets::R3eMatGroup& g,
                                     std::vector<PreviewVertex>& dstVerts, std::vector<std::uint32_t>& dstIndices,
                                     core::Vec3& grpMin, core::Vec3& grpMax, bool& grpHasBounds,
                                     core::Vec3& defMin, core::Vec3& defMax, bool& defHasBounds)
{
    const auto idxStart = static_cast<std::uint32_t>(dstIndices.size());
    for (std::uint16_t f = 0; f < g.faceNum; ++f)
    {
        const std::size_t fidPos = static_cast<std::size_t>(g.faceStartId) + f;
        if (fidPos >= r3e.faceIds.size()) continue;
        const std::uint16_t fid = r3e.faceIds[fidPos];
        if (fid >= r3e.faces.size()) continue;
        const assets::BspFace& face = r3e.faces[fid];
        if (face.vertexCount < 3 || static_cast<std::size_t>(face.vertexStartId) + face.vertexCount > r3e.vertexIds.size())
            continue;
        const auto startV = static_cast<std::uint32_t>(dstVerts.size());
        for (std::uint16_t k = 0; k < face.vertexCount; ++k)
        {
            const std::uint32_t vEntry = face.vertexStartId + k;
            const std::uint16_t vid = r3e.vertexIds[vEntry];
            if (vid >= r3e.vertices.size()) continue;
            const core::Vec3& lp = r3e.vertices[vid];
            PreviewVertex pv{lp.x, lp.y, lp.z, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0xFFFFFFFFu};
            if (vEntry < r3e.uvs.size()) { pv.u = r3e.uvs[vEntry][0]; pv.v = r3e.uvs[vEntry][1]; }
            if (vid < r3e.vColors.size()) pv.color = r3e.vColors[vid];
            dstVerts.push_back(pv);
            ExpandAabb(grpMin, grpMax, grpHasBounds, lp);
            ExpandAabb(defMin, defMax, defHasBounds, lp);
        }
        for (std::uint16_t k = 0; k + 2 < face.vertexCount; ++k)
        {
            dstIndices.push_back(startV);
            dstIndices.push_back(startV + k + 1);
            dstIndices.push_back(startV + k + 2);
        }
    }
    return static_cast<std::uint32_t>(dstIndices.size()) - idxStart;
}
} // namespace

void AssetPreviewScene::Impl::LoadMapEbpInstanced(const assets::BspFile& bsp, const fs::path& clientRoot,
                                                  const fs::path& dir, const std::string& stem)
{
    if (auto ebpPath = FindFileCaseInsensitive(dir, stem + ".ebp"))
    {
        auto f = core::MappedFile::Open(*ebpPath);
        auto parsed = f ? assets::ParseEbp(f.Value().Bytes()) : core::Result<assets::EbpFile>(core::MakeError("open"));
        if (!parsed)
        {
            return;
        }
        cullEbp = std::move(parsed).TakeValue();
    }
    else
    {
        return;
    }

    std::unordered_map<std::string, fs::path> entityStemIndex;
    std::unordered_map<std::string, RpkLocation> rpkIndex;
    std::unordered_map<std::string, std::string> rpkStemIndex;
    std::unordered_map<std::string, std::optional<core::MappedFile>> rpkMappedCache;
    std::error_code ec;
    if (const fs::path entRoot = clientRoot / "Map" / "Entity"; fs::is_directory(entRoot, ec))
    {
        for (const auto& entry :
             fs::recursive_directory_iterator(entRoot, fs::directory_options::skip_permission_denied, ec))
        {
            if (!entry.is_regular_file(ec)) continue;
            const std::string ext = ToLowerAscii(entry.path().extension().string());
            if (ext == ".r3e")
                entityStemIndex.try_emplace(StemLower(entry.path().filename().string()), entry.path());
            else if (ext == ".rpk")
                if (auto mapped = core::MappedFile::Open(entry.path()))
                    if (auto parsed = assets::ParseRpk(mapped.Value().Bytes()))
                        for (const assets::RpkEntry& re : parsed.Value().files)
                        {
                            rpkIndex.try_emplace(re.path, RpkLocation{entry.path(), re.offset, re.size});
                            if (re.path.ends_with(".r3e")) rpkStemIndex.try_emplace(StemLower(re.path), re.path);
                        }
        }
    }

    const auto sliceRpk = [&](const RpkLocation& loc) -> std::span<const std::uint8_t>
    {
        const std::string key = loc.rpkPath.string();
        auto it = rpkMappedCache.find(key);
        if (it == rpkMappedCache.end())
        {
            std::optional<core::MappedFile> opened;
            if (auto f = core::MappedFile::Open(loc.rpkPath)) opened = std::move(f).TakeValue();
            it = rpkMappedCache.emplace(key, std::move(opened)).first;
        }
        if (!it->second.has_value()) return {};
        const auto bytes = it->second->Bytes();
        return (loc.offset <= bytes.size() && loc.size <= bytes.size() - loc.offset)
                   ? bytes.subspan(loc.offset, loc.size)
                   : std::span<const std::uint8_t>{};
    };

    const auto loadFromBytes = [&](std::span<const std::uint8_t> r3eBytes, std::span<const std::uint8_t> r3mBytes,
                                   std::span<const std::uint8_t> r3tBytes) -> std::optional<LoadedR3eAsset>
    {
        auto parsedR3e = assets::ParseR3e(r3eBytes);
        if (!parsedR3e) return std::nullopt;
        LoadedR3eAsset out;
        out.r3e = std::move(parsedR3e).TakeValue();
        out.trackSet = ParseR3eTrackNodes(out.r3e);
        std::uint32_t unusedFirstTex = 0u;
        out.matLayers = DecodeR3eMaterialLayers(r3mBytes, r3tBytes, unusedFirstTex);
        return out;
    };

    const auto loadLooseR3e = [&](const fs::path& r3ePath) -> std::optional<LoadedR3eAsset>
    {
        auto r3eFile = core::MappedFile::Open(r3ePath);
        if (!r3eFile) return std::nullopt;
        const fs::path r3eDir = r3ePath.parent_path();
        const std::string r3eStem = r3ePath.stem().string();
        std::optional<core::MappedFile> r3tFile, r3mFile;
        if (auto p = FindFileCaseInsensitive(r3eDir, r3eStem + ".r3t"))
            if (auto f = core::MappedFile::Open(*p)) r3tFile = std::move(f).TakeValue();
        if (auto p = FindFileCaseInsensitive(r3eDir, r3eStem + ".r3m"))
            if (auto f = core::MappedFile::Open(*p)) r3mFile = std::move(f).TakeValue();
        return loadFromBytes(r3eFile.Value().Bytes(), r3mFile ? r3mFile->Bytes() : std::span<const std::uint8_t>{},
                             r3tFile ? r3tFile->Bytes() : std::span<const std::uint8_t>{});
    };

    const auto loadFromRpk = [&](const std::string& r3eLowerPath) -> std::optional<LoadedR3eAsset>
    {
        const auto itE = rpkIndex.find(r3eLowerPath);
        if (itE == rpkIndex.end()) return std::nullopt;
        const std::span<const std::uint8_t> r3eBytes = sliceRpk(itE->second);
        if (r3eBytes.empty()) return std::nullopt;
        std::string base = r3eLowerPath;
        if (base.size() >= 4 && base.ends_with(".r3e")) base.resize(base.size() - 4);
        std::span<const std::uint8_t> r3mBytes, r3tBytes;
        if (const auto itM = rpkIndex.find(base + ".r3m"); itM != rpkIndex.end()) r3mBytes = sliceRpk(itM->second);
        if (const auto itT = rpkIndex.find(base + ".r3t"); itT != rpkIndex.end()) r3tBytes = sliceRpk(itT->second);
        return loadFromBytes(r3eBytes, r3mBytes, r3tBytes);
    };

    const auto resolveAndLoad = [&](std::string_view rawName) -> std::optional<LoadedR3eAsset>
    {
        const std::string clean = NormalizeRelLower(rawName);
        if (clean.empty()) return std::nullopt;
        const std::array<fs::path, 5> candidates{
            dir / clean, dir / "Entity" / clean, dir / "Sky" / clean,
            clientRoot / clean, clientRoot / "Map" / "Entity" / clean,
        };
        for (const fs::path& cand : candidates)
        {
            if (fs::is_regular_file(cand, ec))
                if (auto loaded = loadLooseR3e(cand)) return loaded;
            if (auto found = FindFileCaseInsensitive(cand.parent_path(), cand.filename().string()))
                if (auto loaded = loadLooseR3e(*found)) return loaded;
        }
        if (const auto it = entityStemIndex.find(StemLower(clean)); it != entityStemIndex.end())
            if (auto loaded = loadLooseR3e(it->second)) return loaded;
        if (auto loaded = loadFromRpk(clean)) return loaded;
        if (const auto sit = rpkStemIndex.find(StemLower(clean)); sit != rpkStemIndex.end())
            return loadFromRpk(sit->second);
        return std::nullopt;
    };

    ebpDefs.clear();
    ebpDefs.resize(cullEbp.entityDefs.size());
    std::vector<std::vector<AnimSubMeshTemplate>> animTemplates(cullEbp.entityDefs.size());
    static const std::vector<R3eMaterialLayerGpu> kFallbackLayer = {R3eMaterialLayerGpu{}};

    for (std::size_t defIdx = 0; defIdx < cullEbp.entityDefs.size(); ++defIdx)
    {
        const assets::EbpEntityDef& def = cullEbp.entityDefs[defIdx];
        if (def.isParticle != 0 || def.name.empty()) continue;
        auto assetOpt = resolveAndLoad(def.name);
        if (!assetOpt) continue;
        const LoadedR3eAsset& asset = *assetOpt;
        EbpMeshDef& meshDef = ebpDefs[defIdx];
        meshDef.fadeStart = def.fadeStart;
        meshDef.fadeEnd = def.fadeEnd;
        meshDef.flag = def.flag;

        for (const assets::R3eMatGroup& g : asset.r3e.matGroups)
        {
            const std::vector<R3eMaterialLayerGpu>& layers =
                (g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < asset.matLayers.size() &&
                 !asset.matLayers[static_cast<std::size_t>(g.mtlId)].empty())
                    ? asset.matLayers[static_cast<std::size_t>(g.mtlId)]
                    : kFallbackLayer;
            const bool layer0Transparent = (layers[0].anim.alphaType != 0u);
            const bool isAnimObj =
                g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= asset.trackSet.nodes.size() &&
                asset.trackSet.nodes[static_cast<std::size_t>(g.objectId) - 1u].chainAnimated;

            if (isAnimObj)
            {
                if (!meshDef.trackSetIdx.has_value())
                {
                    meshDef.trackSetIdx = static_cast<std::uint32_t>(animTrackSets.size());
                    animTrackSets.push_back(asset.trackSet);
                }
                const auto idxStart = static_cast<std::uint32_t>(animIndices.size());
                core::Vec3 animMin{}, animMax{};
                bool animHasBounds = false;
                const std::uint32_t idxCount = AppendMatGroupGeometry(
                    asset.r3e, g, animVertices, animIndices, animMin, animMax, animHasBounds,
                    meshDef.localMin, meshDef.localMax, meshDef.hasBounds);
                for (std::size_t li = 0; idxCount > 0u && li < layers.size(); ++li)
                {
                    const R3eMaterialLayerGpu& lyr = layers[li];
                    AnimSubMeshTemplate tmpl{g.objectId, animMin, animMax, animHasBounds};
                    tmpl.batch = {idxStart, idxCount, lyr.diffuseTex, 1u, lyr.detailTex, lyr.detailScale,
                                  false, (li > 0) || layer0Transparent, false, true};
                    tmpl.batch.anim = lyr.anim;
                    if (lyr.anim.HasAnimatedUvOrFlicker()) ++animatedMaterialCount;
                    if (li > 0) ++overlayBatchCount;
                    animTemplates[defIdx].push_back(tmpl);
                }
                continue;
            }

            const auto idxStart = static_cast<std::uint32_t>(ebpIndices.size());
            core::Vec3 unusedMin{}, unusedMax{};
            bool unusedHas = false;
            const std::uint32_t idxCount = AppendMatGroupGeometry(
                asset.r3e, g, ebpVertices, ebpIndices, unusedMin, unusedMax, unusedHas,
                meshDef.localMin, meshDef.localMax, meshDef.hasBounds);
            for (std::size_t li = 0; idxCount > 0u && li < layers.size(); ++li)
            {
                const R3eMaterialLayerGpu& lyr = layers[li];
                EbpMeshSubBatch sub{{idxStart, idxCount, lyr.diffuseTex, 1u, lyr.detailTex, lyr.detailScale,
                                     false, (li > 0) || layer0Transparent, false, true},
                                    g.objectId, false};
                sub.batch.anim = lyr.anim;
                if (lyr.anim.HasAnimatedUvOrFlicker()) ++animatedMaterialCount;
                if (li > 0) ++overlayBatchCount;
                meshDef.subBatches.push_back(sub);
            }
        }
        meshDef.valid = !meshDef.subBatches.empty() || meshDef.trackSetIdx.has_value();
    }

    ebpInstances.reserve(cullEbp.placements.size());
    for (const assets::EbpEntityPlacement& pl : cullEbp.placements)
    {
        EbpInstanceRecord rec{pl.entityDefId, {}, {pl.pos[0], pl.pos[1], pl.pos[2]}};
        rec.world = BuildPlacementMatrix(rec.worldPos, pl.rotX, pl.rotY, (pl.scale > 0.01f) ? pl.scale : 1.0f);
        if (pl.entityDefId < ebpDefs.size() && ebpDefs[pl.entityDefId].valid)
        {
            const EbpMeshDef& meshDef = ebpDefs[pl.entityDefId];
            if (meshDef.hasBounds)
                ExpandTransformedAabb(meshDef.localMin, meshDef.localMax, rec.world, rec.boundsMin, rec.boundsMax, rec.hasBounds);
            if (const auto lit = assets::QueryBspLeafLighting(bsp, assets::FindBspLeaf(bsp, rec.worldPos)); lit.sampledVertexCount > 0)
                rec.groundTint = {std::clamp(lit.averageVertexAmbient.x * 1.15f, 0.55f, 1.0f),
                                  std::clamp(lit.averageVertexAmbient.y * 1.15f, 0.55f, 1.0f),
                                  std::clamp(lit.averageVertexAmbient.z * 1.15f, 0.55f, 1.0f), 1.0f};
            ++ebpPropsLoaded;
            if (meshDef.trackSetIdx.has_value())
                for (const AnimSubMeshTemplate& tmpl : animTemplates[pl.entityDefId])
                {
                    AnimatedR3eDraw ad{*meshDef.trackSetIdx, tmpl.objectId, rec.world, false, false};
                    if (tmpl.hasBounds)
                        ExpandTransformedAabb(tmpl.localMin, tmpl.localMax, rec.world, ad.boundsMin, ad.boundsMax, ad.hasBounds);
                    ad.batch = tmpl.batch;
                    animDraws.push_back(ad);
                }
        }
        ebpInstances.push_back(rec);
    }
}

void AssetPreviewScene::Gpu::RenderEbpInstanced(Impl& impl, ID3D11DeviceContext* context, const core::Mat4& viewProj,
                                                const core::Vec3& cameraPos, const core::Frustum& frustum,
                                                bool useBspLeaves, float elapsedSec, std::uint32_t& visibleCount,
                                                std::uint32_t& culledCount)
{
    if (ebpVb == nullptr || ebpIb == nullptr || impl.ebpInstances.empty() || vsInstanced == nullptr ||
        inputLayoutInstanced == nullptr)
        return;

    const bool filterByLeaf = useBspLeaves && !impl.cullEbp.leafEntities.empty();
    if (filterByLeaf)
    {
        impl.visibleEbpMarkScratch.assign(impl.ebpInstances.size(), 0u);
        for (const std::uint16_t leafIdx : impl.visibleLeavesScratch)
        {
            if (leafIdx >= impl.cullEbp.leafEntities.size()) continue;
            const assets::EbpLeafSpan& span = impl.cullEbp.leafEntities[leafIdx];
            const std::size_t endId =
                (std::min)(static_cast<std::size_t>(span.startId) + span.count, impl.cullEbp.entityIds.size());
            for (std::size_t p = span.startId; p < endId; ++p)
            {
                const std::uint16_t plIdx = impl.cullEbp.entityIds[p];
                if (plIdx < impl.visibleEbpMarkScratch.size()) impl.visibleEbpMarkScratch[plIdx] = 1u;
            }
        }
    }

    std::vector<std::vector<EbpInstanceGpu>> buckets(impl.ebpDefs.size());
    std::uint32_t totalVisible = 0;
    for (std::size_t i = 0; i < impl.ebpInstances.size(); ++i)
    {
        const EbpInstanceRecord& rec = impl.ebpInstances[i];
        if (rec.defIndex >= impl.ebpDefs.size() || !impl.ebpDefs[rec.defIndex].valid) continue;
        if (filterByLeaf && impl.visibleEbpMarkScratch[i] == 0u) { ++culledCount; continue; }
        if (impl.frustumCullingEnabled && rec.hasBounds && !AabbInFrustum(frustum, rec.boundsMin, rec.boundsMax))
        { ++culledCount; continue; }
        const float dx = rec.worldPos.x - cameraPos.x, dy = rec.worldPos.y - cameraPos.y, dz = rec.worldPos.z - cameraPos.z;
        const float fadeAlpha = impl.frustumCullingEnabled
            ? assets::EvaluateEbpEntityFadeAlpha(impl.cullEbp.entityDefs[rec.defIndex], std::sqrt(dx * dx + dy * dy + dz * dz))
            : 1.0f;
        if (fadeAlpha <= 0.01f) { ++culledCount; continue; }
        EbpInstanceGpu g{};
        std::memcpy(g.worldRow0, &rec.world.m[0], 16); std::memcpy(g.worldRow1, &rec.world.m[4], 16);
        std::memcpy(g.worldRow2, &rec.world.m[8], 16); std::memcpy(g.worldRow3, &rec.world.m[12], 16);
        g.tintFade[0] = rec.groundTint[0]; g.tintFade[1] = rec.groundTint[1];
        g.tintFade[2] = rec.groundTint[2]; g.tintFade[3] = fadeAlpha;
        buckets[rec.defIndex].push_back(g);
        ++totalVisible;
    }
    if (totalVisible == 0u) return;

    struct DefDrawRange { std::size_t defIndex; UINT startInstance; UINT instanceCount; };
    std::vector<EbpInstanceGpu> gpuInstances;
    gpuInstances.reserve(totalVisible);
    std::vector<DefDrawRange> ranges;
    for (std::size_t d = 0; d < buckets.size(); ++d)
    {
        if (buckets[d].empty() || impl.ebpDefs[d].subBatches.empty()) continue;
        ranges.push_back({d, static_cast<UINT>(gpuInstances.size()), static_cast<UINT>(buckets[d].size())});
        gpuInstances.insert(gpuInstances.end(), buckets[d].begin(), buckets[d].end());
    }
    if (gpuInstances.empty()) return;

    if (ebpInstanceVb == nullptr || ebpInstanceCap < gpuInstances.size())
    {
        ebpInstanceVb.Reset();
        Microsoft::WRL::ComPtr<ID3D11Device> dev;
        context->GetDevice(&dev);
        if (dev == nullptr) return;
        ebpInstanceCap = (std::max)(static_cast<std::uint32_t>(gpuInstances.size()), 256u);
        D3D11_BUFFER_DESC bd{ebpInstanceCap * static_cast<UINT>(sizeof(EbpInstanceGpu)), D3D11_USAGE_DYNAMIC,
                             D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
        if (FAILED(dev->CreateBuffer(&bd, nullptr, &ebpInstanceVb))) { ebpInstanceCap = 0; return; }
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(ebpInstanceVb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, gpuInstances.data(), gpuInstances.size() * sizeof(EbpInstanceGpu));
    context->Unmap(ebpInstanceVb.Get(), 0);

    D3D11_MAPPED_SUBRESOURCE cbMapped{};
    if (FAILED(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMapped))) return;
    const EnvironmentTintResult& envTint = impl.GetCachedEnvTint();
    PreviewConstants pc{};
    std::memcpy(pc.viewProjection, viewProj.m, sizeof(pc.viewProjection));
    const core::Mat4 idMat = IdentityMat();
    std::memcpy(pc.world, idMat.m, sizeof(pc.world));
    pc.lightDir[0] = envTint.sunDir.x; pc.lightDir[1] = envTint.sunDir.y; pc.lightDir[2] = envTint.sunDir.z;
    pc.params[0] = 0.0f; pc.params[1] = 2.0f; pc.params[2] = kAlphaTestRefNative;
    pc.fogColor[0] = impl.fogRgb[0] * envTint.fogTint.x; pc.fogColor[1] = impl.fogRgb[1] * envTint.fogTint.y;
    pc.fogColor[2] = impl.fogRgb[2] * envTint.fogTint.z; pc.fogColor[3] = impl.hasFog ? 1.0f : 0.0f;
    pc.fogParams[0] = impl.fogStart; pc.fogParams[1] = impl.fogEnd;
    pc.cameraPos[0] = cameraPos.x; pc.cameraPos[1] = cameraPos.y; pc.cameraPos[2] = cameraPos.z;
    pc.envSunTint[0] = envTint.sunTint.x; pc.envSunTint[1] = envTint.sunTint.y;
    pc.envSunTint[2] = envTint.sunTint.z; pc.envSunTint[3] = envTint.sunIntensity;
    pc.envSkyTint[0] = envTint.skyTint.x; pc.envSkyTint[1] = envTint.skyTint.y;
    pc.envSkyTint[2] = envTint.skyTint.z; pc.envSkyTint[3] = impl.envLighting.enabled ? 1.0f : 0.0f;
    impl.FillTimeConstants(pc, elapsedSec);
    std::memcpy(cbMapped.pData, &pc, sizeof(pc));
    context->Unmap(constants.Get(), 0);

    context->IASetInputLayout(inputLayoutInstanced.Get());
    context->VSSetShader(vsInstanced.Get(), nullptr, 0);
    ID3D11Buffer* vbs[2] = {ebpVb.Get(), ebpInstanceVb.Get()};
    const UINT strides[2] = {sizeof(PreviewVertex), sizeof(EbpInstanceGpu)}, offsets[2] = {0u, 0u};
    context->IASetVertexBuffers(0, 2, vbs, strides, offsets);
    context->IASetIndexBuffer(ebpIb.Get(), DXGI_FORMAT_R32_UINT, 0);

    bool hasState = false, cachedDepthWrite = true, cachedTransparent = false;
    std::uint32_t cachedAlphaType = 0u;
    MaterialAnimConstants lastMc{};
    ID3D11ShaderResourceView* cachedSrvs[3]{};

    const auto drawPass = [&](bool transparentPass)
    {
        for (const DefDrawRange& dr : ranges)
        {
            for (const EbpMeshSubBatch& sub : impl.ebpDefs[dr.defIndex].subBatches)
            {
                const DrawBatch& batch = sub.batch;
                if (batch.indexCount == 0u || batch.transparent != transparentPass) continue;
                const MaterialAnimConstants mc = ComputeMaterialAnimConstants(
                    batch.anim, elapsedSec, batch.useLightmap, batch.detailTex >= 2u, batch.detailScale);
                if (!hasState || std::memcmp(&mc, &lastMc, sizeof(mc)) != 0)
                {
                    D3D11_MAPPED_SUBRESOURCE mcMapped{};
                    if (materialAnimCb != nullptr &&
                        SUCCEEDED(context->Map(materialAnimCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mcMapped)))
                    {
                        std::memcpy(mcMapped.pData, &mc, sizeof(mc));
                        context->Unmap(materialAnimCb.Get(), 0);
                    }
                    lastMc = mc;
                }
                const bool depthWrite = (!batch.transparent && !batch.anim.isOverlayLayer) || batch.anim.zWrite;
                if (!hasState || depthWrite != cachedDepthWrite)
                {
                    sr::DepthStencilStateDesc depth{true, depthWrite, sr::CompareFunc::LessEqual};
                    states.ApplyDepthStencilState(context, depth);
                    cachedDepthWrite = depthWrite;
                }
                if (!hasState || batch.transparent != cachedTransparent || batch.anim.alphaType != cachedAlphaType)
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
                if (!hasState || views[0] != cachedSrvs[0] || views[1] != cachedSrvs[1] || views[2] != cachedSrvs[2])
                {
                    context->PSSetShaderResources(0, 3, views);
                    std::memcpy(cachedSrvs, views, sizeof(views));
                }
                hasState = true;
                context->DrawIndexedInstanced(batch.indexCount, dr.instanceCount, batch.indexStart, 0, dr.startInstance);
                ++visibleCount;
            }
        }
    };

    drawPass(false);
    drawPass(true);

    context->IASetInputLayout(inputLayout.Get());
    context->VSSetShader(vs.Get(), nullptr, 0);
    ID3D11Buffer* nullVb = nullptr;
    UINT z = 0u;
    context->IASetVertexBuffers(1, 1, &nullVb, &z, &z);
}
} // namespace synaptix::render
