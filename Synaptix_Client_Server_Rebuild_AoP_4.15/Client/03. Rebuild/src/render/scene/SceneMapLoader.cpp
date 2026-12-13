#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render
{
using namespace scene_detail;

namespace
{
struct LoadedR3eAsset
{
    assets::R3eFile r3e;
    AnimatedTrackSet trackSet;
    std::vector<std::vector<R3eMaterialLayerGpu>> matLayers;
    mutable std::optional<std::uint32_t> cachedTrackSetIdx;
};

AnimatedTrackSet BuildBspTrackSet(const assets::BspFile& bsp)
{
    AnimatedTrackSet out;
    out.nodes.resize(bsp.objects.size());
    const std::span<const std::uint8_t> trk = bsp.track;
    auto copyKeys = [&](auto& dstVec, std::int32_t count, std::uint32_t offset)
    {
        if (count <= 0) return;
        using T = typename std::decay_t<decltype(dstVec)>::value_type;
        const std::size_t bytes = static_cast<std::size_t>(count) * sizeof(T);
        if (offset <= trk.size() && bytes <= trk.size() - offset)
        {
            dstVec.resize(static_cast<std::size_t>(count));
            std::memcpy(dstVec.data(), trk.data() + offset, bytes);
        }
    };
    for (std::size_t i = 0; i < bsp.objects.size(); ++i)
    {
        const assets::BspAniObject& src = bsp.objects[i];
        AnimatedTrackNode& dst = out.nodes[i];
        dst.parent = src.parent;
        dst.frames = src.frames;
        dst.scale = src.scale;
        dst.scaleQuat = src.scaleQuat;
        dst.pos = src.pos;
        dst.quat = src.quat;
        copyKeys(dst.posKeys, src.posCount, src.posOffset);
        copyKeys(dst.rotKeys, src.rotCount, src.rotOffset);
        copyKeys(dst.scaleKeys, src.scaleCount, src.scaleOffset);
        dst.hasAnim = !dst.posKeys.empty() || !dst.rotKeys.empty() || !dst.scaleKeys.empty();
    }
    for (std::size_t i = 0; i < out.nodes.size(); ++i)
    {
        bool anim = out.nodes[i].hasAnim;
        std::uint16_t p = out.nodes[i].parent;
        for (int hop = 0; hop < 32 && p > 0u && static_cast<std::size_t>(p) <= out.nodes.size(); ++hop)
        {
            const auto& pn = out.nodes[static_cast<std::size_t>(p) - 1u];
            if (pn.hasAnim) { anim = true; break; }
            if (pn.parent == p) break;
            p = pn.parent;
        }
        out.nodes[i].chainAnimated = anim;
    }
    return out;
}

std::uint32_t EmitBspGroupGeometry(const assets::BspFile& bsp, const assets::BspMatGroup& g, std::uint32_t baseColor,
                                   bool applyObjMat, const core::Mat4& objMat, std::vector<PreviewVertex>& dstVerts,
                                   std::vector<std::uint32_t>& dstIndices, core::Vec3& boundsMin, core::Vec3& boundsMax,
                                   bool& hasBounds, std::vector<float>* xs, std::vector<float>* ys,
                                   std::vector<float>* zs)
{
    std::uint32_t addedIndices = 0;
    for (std::uint16_t f = 0; f < g.faceNum; ++f)
    {
        const std::size_t fIdxPos = static_cast<std::size_t>(g.faceStartId) + f;
        if (fIdxPos >= bsp.faceIds.size()) continue;
        const std::uint32_t fid = bsp.faceIds[fIdxPos];
        if (fid >= bsp.faces.size()) continue;
        const assets::BspFace& face = bsp.faces[fid];
        if (face.vertexCount < 3 ||
            static_cast<std::size_t>(face.vertexStartId) + face.vertexCount > bsp.vertexIds.size())
        {
            continue;
        }
        const auto startV = static_cast<std::uint32_t>(dstVerts.size());
        for (std::uint16_t k = 0; k < face.vertexCount; ++k)
        {
            const std::uint32_t vEntry = face.vertexStartId + k;
            const std::uint32_t vid = bsp.vertexIds[vEntry];
            core::Vec3 pos{};
            if ((g.attr & 0x8000u) != 0 && vid < bsp.bVertices.size())
            {
                pos = {(static_cast<float>(bsp.bVertices[vid][0]) / 127.0f) * g.scale + g.pos[0],
                       (static_cast<float>(bsp.bVertices[vid][1]) / 127.0f) * g.scale + g.pos[1],
                       (static_cast<float>(bsp.bVertices[vid][2]) / 127.0f) * g.scale + g.pos[2]};
            }
            else if ((g.attr & 0x4000u) != 0 && vid < bsp.wVertices.size())
            {
                pos = {(static_cast<float>(bsp.wVertices[vid][0]) / 32767.0f) * g.scale + g.pos[0],
                       (static_cast<float>(bsp.wVertices[vid][1]) / 32767.0f) * g.scale + g.pos[1],
                       (static_cast<float>(bsp.wVertices[vid][2]) / 32767.0f) * g.scale + g.pos[2]};
            }
            else if (vid < bsp.fVertices.size())
            {
                pos = bsp.fVertices[vid];
            }
            if (applyObjMat) pos = TransformPoint(pos, objMat);
            if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) pos = {};

            PreviewVertex pv{};
            pv.px = pos.x; pv.py = pos.y; pv.pz = pos.z; pv.ny = 1.0f;
            if (vEntry < bsp.uvs.size())
            {
                pv.u = std::isfinite(bsp.uvs[vEntry][0]) ? bsp.uvs[vEntry][0] : 0.0f;
                pv.v = std::isfinite(bsp.uvs[vEntry][1]) ? bsp.uvs[vEntry][1] : 0.0f;
            }
            if (vEntry < bsp.lgtUvs.size())
            {
                pv.lu = static_cast<float>(bsp.lgtUvs[vEntry][0]) / 32767.0f;
                pv.lv = static_cast<float>(bsp.lgtUvs[vEntry][1]) / 32767.0f;
            }
            pv.color = (g.lgtId < 0 && vid < bsp.vertexColors.size())
                           ? ((baseColor & 0xFF000000u) | (bsp.vertexColors[vid] & 0x00FFFFFFu))
                           : baseColor;
            dstVerts.push_back(pv);
            ExpandAabb(boundsMin, boundsMax, hasBounds, pos);
            if (xs != nullptr && (dstVerts.size() & 3u) == 1u)
            {
                xs->push_back(pos.x); ys->push_back(pos.y); zs->push_back(pos.z);
            }
        }
        for (std::uint16_t k = 0; k + 2 < face.vertexCount; ++k)
        {
            dstIndices.push_back(startV);
            dstIndices.push_back(startV + k + 1);
            dstIndices.push_back(startV + k + 2);
            addedIndices += 3;
        }
    }
    return addedIndices;
}

std::optional<fs::path> FindSky2R3e(const fs::path& dir, const std::string& stem)
{
    std::error_code ec;
    fs::path sky2Dir;
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
    {
        if (entry.is_directory(ec) && ToLowerAscii(entry.path().filename().string()) == "sky2")
        {
            sky2Dir = entry.path();
            break;
        }
    }
    if (sky2Dir.empty()) return std::nullopt;
    if (auto exact = FindFileCaseInsensitive(sky2Dir, stem + "sky2.r3e")) return exact;
    for (const auto& entry : fs::directory_iterator(sky2Dir, fs::directory_options::skip_permission_denied, ec))
    {
        if (!entry.is_regular_file(ec)) continue;
        const std::string fname = entry.path().filename().string();
        if (ToLowerAscii(entry.path().extension().string()) == ".r3e" && ContainsAsciiICase(fname, "sky2"))
        {
            return entry.path();
        }
    }
    return std::nullopt;
}
} // namespace

core::Result<void> AssetPreviewScene::LoadMap(const fs::path& clientRoot, std::string_view mapSpec)
{
    auto bspPathRes = ResolveBspPath(clientRoot, mapSpec);
    if (!bspPathRes) return bspPathRes.GetError();
    const fs::path& bspPath = bspPathRes.Value();
    const fs::path dir = bspPath.parent_path();
    const std::string stem = bspPath.stem().string();

    auto bspMapRes = core::MappedFile::Open(bspPath);
    if (!bspMapRes) return bspMapRes.GetError();
    auto bspRes = assets::ParseBsp(bspMapRes.Value().Bytes());
    if (!bspRes) return bspRes.GetError();
    const assets::BspFile& bsp = bspRes.Value();

    impl_->ClearMap();
    impl_->EnsureDefaultTextures();

    assets::R3mFile r3m{};
    bool hasR3m = false;
    if (auto p = FindFileCaseInsensitive(dir, stem + ".r3m"))
    {
        if (auto f = core::MappedFile::Open(*p))
        {
            if (auto parsed = assets::ParseR3m(f.Value().Bytes()))
            {
                r3m = std::move(parsed).TakeValue();
                hasR3m = true;
            }
        }
    }

    auto loadR3tPackage = [&](const std::string& filename, assets::R3tPackageMode mode, std::uint32_t fallbackId,
                              std::uint32_t& loadedCounter) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> ids;
        if (auto p = FindFileCaseInsensitive(dir, filename))
        {
            if (auto f = core::MappedFile::Open(*p))
            {
                const std::span<const std::uint8_t> bytes = f.Value().Bytes();
                if (auto parsed = assets::ParseR3t(bytes, mode))
                {
                    ids.reserve(parsed.Value().entries.size());
                    for (std::size_t i = 0; i < parsed.Value().entries.size(); ++i)
                    {
                        const auto id = impl_->AddTexture(DecodeDdsToCpu(parsed.Value().Slice(bytes, i)), fallbackId);
                        ids.push_back(id);
                        if (id >= 2) ++loadedCounter;
                    }
                }
            }
        }
        return ids;
    };
    const std::vector<std::uint32_t> diffuseTexIds =
        loadR3tPackage(stem + ".r3t", assets::R3tPackageMode::Auto, 0u, impl_->mapDiffuseCount);
    const std::vector<std::uint32_t> lgtTexIds =
        loadR3tPackage(stem + "Lgt.r3t", assets::R3tPackageMode::Lightmap, 1u, impl_->mapLightmapCount);

    std::vector<core::Mat4> objMatrices(bsp.objects.size(), IdentityMat());
    std::vector<bool> objDone(bsp.objects.size(), false);
    impl_->aniEventStates.clear();
    for (std::size_t i = 0; i < bsp.objects.size(); ++i)
    {
        objMatrices[i] = SwapMaxColumns1And2(BuildBspObjectWorldMatrix(bsp.objects, i, objMatrices, objDone));
        const assets::BspAniObject& obj = bsp.objects[i];
        if ((obj.flag & 0x2000u) != 0u || obj.frames > 0)
        {
            impl_->aniEventStates.push_back(
                AniObjectEventState{static_cast<std::uint16_t>(i + 1u), static_cast<std::int16_t>(i), obj.flag,
                                    obj.frames, 0.0f, false});
        }
    }

    AnimatedTrackSet bspTrackSet = BuildBspTrackSet(bsp);
    std::optional<std::uint32_t> bspTrackSetIdx;

    struct GroupOrder
    {
        std::size_t index = 0;
        std::uint32_t diffId = 0;
        std::uint32_t lgtId = 1;
        std::uint32_t detailTex = 0;
        float detailScale = 1.0f;
        bool transparent = false;
        R3mLayerAnim layer0Anim{};
    };
    std::vector<GroupOrder> order;
    order.reserve(bsp.matGroups.size());
    for (std::size_t gi = 0; gi < bsp.matGroups.size(); ++gi)
    {
        const assets::BspMatGroup& g = bsp.matGroups[gi];
        std::uint32_t diffIdx = 0;
        std::uint32_t detailTex = 0;
        float detailScale = 1.0f;
        bool transparent = false;
        R3mLayerAnim layer0Anim{};
        if (hasR3m && g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < r3m.materials.size())
        {
            const assets::R3mMaterial& mtl = r3m.materials[static_cast<std::size_t>(g.mtlId)];
            detailTex = ResolveR3mSurfaceTexId(mtl.detailSurface, diffuseTexIds, 0u);
            detailScale = mtl.detailScale;
            if (!mtl.layers.empty())
            {
                diffIdx = ResolveR3mSurfaceTexId(mtl.layers[0].surface, diffuseTexIds, 0u);
                transparent = (mtl.layers[0].alphaType != 0);
                layer0Anim = BuildLayerAnim(mtl.layers[0], false);
            }
        }
        const std::uint32_t lgtIdx =
            (g.lgtId >= 0 && static_cast<std::size_t>(g.lgtId) < lgtTexIds.size())
                ? lgtTexIds[static_cast<std::size_t>(g.lgtId)]
                : 1u;
        order.push_back({gi, diffIdx, lgtIdx, detailTex, detailScale, transparent, layer0Anim});
    }
    std::stable_sort(order.begin(), order.end(), [](const GroupOrder& a, const GroupOrder& b)
    {
        if (a.transparent != b.transparent) return !a.transparent;
        if (a.diffId != b.diffId) return a.diffId < b.diffId;
        return a.lgtId < b.lgtId;
    });

    std::vector<float> xs, ys, zs;
    xs.reserve(bsp.vertexIds.size() / 4 + 16);
    ys.reserve(bsp.vertexIds.size() / 4 + 16);
    zs.reserve(bsp.vertexIds.size() / 4 + 16);

    std::vector<DrawBatch> bspOverlayBatches;
    impl_->cullBsp.planes = bsp.planes;
    impl_->cullBsp.nodes = bsp.nodes;
    impl_->cullBsp.leaves = bsp.leaves;
    impl_->cullBsp.matListInLeaf = bsp.matListInLeaf;
    impl_->bspMatGroupToBatches.assign(bsp.matGroups.size(), {});
    std::vector<std::uint8_t> leafRefGroups(bsp.matGroups.size(), 0u);
    for (const std::uint16_t gid : bsp.matListInLeaf)
    {
        if (gid < leafRefGroups.size()) leafRefGroups[gid] = 1u;
    }

    for (const GroupOrder& entry : order)
    {
        const assets::BspMatGroup& g = bsp.matGroups[entry.index];
        std::uint32_t baseColor = 0xFFFFFFFFu;
        if (hasR3m && g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < r3m.materials.size())
        {
            const auto& mtl = r3m.materials[static_cast<std::size_t>(g.mtlId)];
            if (!mtl.layers.empty()) baseColor = mtl.layers[0].argb;
        }
        const bool useLightmap = (g.lgtId >= 0);
        const bool isAnimBspObj =
            g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= bspTrackSet.nodes.size() &&
            bspTrackSet.nodes[static_cast<std::size_t>(g.objectId) - 1u].chainAnimated;

        if (isAnimBspObj)
        {
            if (!bspTrackSetIdx.has_value())
            {
                bspTrackSetIdx = static_cast<std::uint32_t>(impl_->animTrackSets.size());
                impl_->animTrackSets.push_back(bspTrackSet);
            }
            const auto animIdxStart = static_cast<std::uint32_t>(impl_->animIndices.size());
            core::Vec3 animMin{}, animMax{};
            bool animHasBounds = false;
            const std::uint32_t animIdxCount = EmitBspGroupGeometry(
                bsp, g, baseColor, false, IdentityMat(), impl_->animVertices, impl_->animIndices, animMin, animMax,
                animHasBounds, nullptr, nullptr, nullptr);
            if (animIdxCount > 0)
            {
                AnimatedR3eDraw ad{};
                ad.trackSetIdx = *bspTrackSetIdx;
                ad.objectId = g.objectId;
                ad.placementWorld = IdentityMat();
                ad.isBspObject = true;
                ad.batch.indexStart = animIdxStart;
                ad.batch.indexCount = animIdxCount;
                ad.batch.diffuseTex = entry.diffId;
                ad.batch.lightmapTex = entry.lgtId;
                ad.batch.detailTex = entry.detailTex;
                ad.batch.detailScale = entry.detailScale;
                ad.batch.useLightmap = useLightmap;
                ad.batch.transparent = entry.transparent;
                ad.batch.anim = entry.layer0Anim;
                if (entry.layer0Anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
                impl_->animDraws.push_back(ad);

                if (hasR3m && g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < r3m.materials.size())
                {
                    const auto& mtl = r3m.materials[static_cast<std::size_t>(g.mtlId)];
                    for (std::size_t li = 1; li < mtl.layers.size(); ++li)
                    {
                        const auto& ovLayer = mtl.layers[li];
                        if ((ovLayer.flags & kR3mLayerEnvBump) != 0u) continue;
                        const std::uint32_t ovTex = ResolveR3mSurfaceTexId(ovLayer.surface, diffuseTexIds, 0u);
                        if (ovTex == 0u) continue;
                        AnimatedR3eDraw ovAd = ad;
                        ovAd.batch.diffuseTex = ovTex;
                        ovAd.batch.transparent = true;
                        ovAd.batch.anim = BuildLayerAnim(ovLayer, true);
                        if (ovAd.batch.anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
                        ++impl_->overlayBatchCount;
                        impl_->animDraws.push_back(ovAd);
                    }
                }
            }
            continue;
        }

        const bool hasObjectTransform = g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= objMatrices.size();
        const core::Mat4 objMat = hasObjectTransform ? objMatrices[static_cast<std::size_t>(g.objectId) - 1] : IdentityMat();
        const bool groupHasLeafLink = (entry.index < leafRefGroups.size() && leafRefGroups[entry.index] != 0u);

        const bool canMergePrev =
            !impl_->mapBatches.empty() &&
            impl_->mapBatches.back().diffuseTex == entry.diffId &&
            impl_->mapBatches.back().lightmapTex == entry.lgtId &&
            impl_->mapBatches.back().useLightmap == useLightmap &&
            impl_->mapBatches.back().detailTex == entry.detailTex &&
            impl_->mapBatches.back().transparent == entry.transparent &&
            impl_->mapBatches.back().hasBspLeafLink == groupHasLeafLink &&
            !impl_->mapBatches.back().anim.NeedsMaterialCb() &&
            !entry.layer0Anim.NeedsMaterialCb() &&
            (!impl_->mapBatches.back().hasBounds ||
             AabbMaxExtent(impl_->mapBatches.back().boundsMin, impl_->mapBatches.back().boundsMax) <= 900.0f) &&
            (impl_->mapBatches.back().anim.alphaType & 0x0Fu) == (entry.layer0Anim.alphaType & 0x0Fu);
        if (!canMergePrev)
        {
            DrawBatch batch;
            batch.indexStart = static_cast<std::uint32_t>(impl_->mapIndices.size());
            batch.diffuseTex = entry.diffId;
            batch.lightmapTex = entry.lgtId;
            batch.detailTex = entry.detailTex;
            batch.detailScale = entry.detailScale;
            batch.useLightmap = useLightmap;
            batch.transparent = entry.transparent;
            batch.hasBspLeafLink = groupHasLeafLink;
            batch.anim = entry.layer0Anim;
            impl_->mapBatches.push_back(batch);
        }
        impl_->bspMatGroupToBatches[entry.index].push_back(static_cast<std::uint32_t>(impl_->mapBatches.size() - 1u));
        if (entry.layer0Anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;

        const auto groupIdxStart = static_cast<std::uint32_t>(impl_->mapIndices.size());
        const std::uint32_t groupIdxCount = EmitBspGroupGeometry(
            bsp, g, baseColor, hasObjectTransform, objMat, impl_->mapVertices, impl_->mapIndices,
            impl_->mapBatches.back().boundsMin, impl_->mapBatches.back().boundsMax,
            impl_->mapBatches.back().hasBounds, &xs, &ys, &zs);
        impl_->mapBatches.back().indexCount += groupIdxCount;

        if (groupIdxCount > 0 && hasR3m && g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < r3m.materials.size())
        {
            const auto& mtl = r3m.materials[static_cast<std::size_t>(g.mtlId)];
            for (std::size_t li = 1; li < mtl.layers.size(); ++li)
            {
                const auto& ovLayer = mtl.layers[li];
                if ((ovLayer.flags & kR3mLayerEnvBump) != 0u) continue;
                const std::uint32_t ovTex = ResolveR3mSurfaceTexId(ovLayer.surface, diffuseTexIds, 0u);
                if (ovTex == 0u) continue;
                DrawBatch ovBatch;
                ovBatch.indexStart = groupIdxStart;
                ovBatch.indexCount = groupIdxCount;
                ovBatch.diffuseTex = ovTex;
                ovBatch.lightmapTex = entry.lgtId;
                ovBatch.detailTex = entry.detailTex;
                ovBatch.detailScale = entry.detailScale;
                ovBatch.useLightmap = useLightmap;
                ovBatch.transparent = true;
                ovBatch.hasBounds = impl_->mapBatches.back().hasBounds;
                ovBatch.boundsMin = impl_->mapBatches.back().boundsMin;
                ovBatch.boundsMax = impl_->mapBatches.back().boundsMax;
                ovBatch.anim = BuildLayerAnim(ovLayer, true);
                if (ovBatch.anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
                ++impl_->overlayBatchCount;
                bspOverlayBatches.push_back(ovBatch);
            }
        }
    }

    if (!bspOverlayBatches.empty())
    {
        impl_->mapBatches.insert(impl_->mapBatches.end(), bspOverlayBatches.begin(), bspOverlayBatches.end());
    }

    if (!xs.empty())
    {
        auto percentileRange = [](std::vector<float>& vals) -> std::pair<float, float>
        {
            std::sort(vals.begin(), vals.end());
            return {vals[(vals.size() * 15) / 100], vals[(std::min)(vals.size() - 1, (vals.size() * 85) / 100)]};
        };
        const auto [x0, x1] = percentileRange(xs);
        const auto [y0, y1] = percentileRange(ys);
        const auto [z0, z1] = percentileRange(zs);
        const float cx = 0.5f * (x0 + x1), cy = 0.5f * (y0 + y1), cz = 0.5f * (z0 + z1);
        const float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
        const float rawRadius = 0.5f * std::sqrt((std::max)(0.0f, dx * dx + dy * dy + dz * dz));
        impl_->mapFocusCenter = {std::isfinite(cx) ? cx : 0.0f, std::isfinite(cy) ? cy : 0.0f,
                                 std::isfinite(cz) ? cz : 0.0f};
        impl_->mapFocusRadius = std::isfinite(rawRadius) ? std::clamp(rawRadius, 200.0f, 150000.0f) : 500.0f;
    }

    const auto loadR3eAssetFromBytes = [&](std::span<const std::uint8_t> r3eBytes,
                                           std::span<const std::uint8_t> r3mBytes,
                                           std::span<const std::uint8_t> r3tBytes) -> std::optional<LoadedR3eAsset>
    {
        auto parsedR3e = assets::ParseR3e(r3eBytes);
        if (!parsedR3e) return std::nullopt;
        LoadedR3eAsset out;
        out.r3e = std::move(parsedR3e).TakeValue();
        out.trackSet = ParseR3eTrackNodes(out.r3e);
        std::uint32_t unusedFirstTex = 0u;
        out.matLayers = impl_->DecodeR3eMaterialLayers(r3mBytes, r3tBytes, unusedFirstTex);
        return out;
    };

    const auto loadR3eAsset = [&](const fs::path& r3ePath) -> std::optional<LoadedR3eAsset>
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
        return loadR3eAssetFromBytes(r3eFile.Value().Bytes(),
                                     r3mFile ? r3mFile->Bytes() : std::span<const std::uint8_t>{},
                                     r3tFile ? r3tFile->Bytes() : std::span<const std::uint8_t>{});
    };

    const auto appendR3e = [&](const LoadedR3eAsset& asset, bool isSky, std::vector<PreviewVertex>& dstVerts,
                               std::vector<std::uint32_t>& dstIndices, std::vector<DrawBatch>& dstBatches)
    {
        const core::Mat4 placementMat = IdentityMat();
        std::vector<DrawBatch> localOverlays;

        for (const assets::R3eMatGroup& g : asset.r3e.matGroups)
        {
            static const std::vector<R3eMaterialLayerGpu> kFallbackLayer = {R3eMaterialLayerGpu{}};
            const std::vector<R3eMaterialLayerGpu>& layers =
                (g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < asset.matLayers.size() &&
                 !asset.matLayers[static_cast<std::size_t>(g.mtlId)].empty())
                    ? asset.matLayers[static_cast<std::size_t>(g.mtlId)]
                    : kFallbackLayer;
            const R3eMaterialLayerGpu& layer0 = layers[0];
            const bool layer0Transparent = (layer0.anim.alphaType != 0u);
            const bool isAnimObj =
                g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= asset.trackSet.nodes.size() &&
                asset.trackSet.nodes[static_cast<std::size_t>(g.objectId) - 1u].chainAnimated;

            auto emitR3eGeometry = [&](std::vector<PreviewVertex>& verts, std::vector<std::uint32_t>& indices,
                                       core::Vec3& bMin, core::Vec3& bMax, bool& bHas) -> std::uint32_t
            {
                std::uint32_t count = 0;
                for (std::uint16_t f = 0; f < g.faceNum; ++f)
                {
                    const std::size_t fidPos = static_cast<std::size_t>(g.faceStartId) + f;
                    if (fidPos >= asset.r3e.faceIds.size()) continue;
                    const std::uint16_t fid = asset.r3e.faceIds[fidPos];
                    if (fid >= asset.r3e.faces.size()) continue;
                    const assets::BspFace& face = asset.r3e.faces[fid];
                    if (face.vertexCount < 3 ||
                        static_cast<std::size_t>(face.vertexStartId) + face.vertexCount > asset.r3e.vertexIds.size())
                        continue;
                    const auto startV = static_cast<std::uint32_t>(verts.size());
                    for (std::uint16_t k = 0; k < face.vertexCount; ++k)
                    {
                        const std::uint32_t vEntry = face.vertexStartId + k;
                        const std::uint16_t vid = asset.r3e.vertexIds[vEntry];
                        if (vid >= asset.r3e.vertices.size()) continue;
                        const core::Vec3& lp = asset.r3e.vertices[vid];
                        PreviewVertex pv{};
                        pv.px = lp.x; pv.py = lp.y; pv.pz = lp.z; pv.ny = 1.0f;
                        if (vEntry < asset.r3e.uvs.size())
                        {
                            pv.u = asset.r3e.uvs[vEntry][0];
                            pv.v = asset.r3e.uvs[vEntry][1];
                        }
                        pv.color = (vid < asset.r3e.vColors.size()) ? asset.r3e.vColors[vid] : 0xFFFFFFFFu;
                        verts.push_back(pv);
                        ExpandAabb(bMin, bMax, bHas, lp);
                    }
                    for (std::uint16_t k = 0; k + 2 < face.vertexCount; ++k)
                    {
                        indices.push_back(startV);
                        indices.push_back(startV + k + 1);
                        indices.push_back(startV + k + 2);
                        count += 3;
                    }
                }
                return count;
            };

            if (isAnimObj)
            {
                if (!asset.cachedTrackSetIdx.has_value())
                {
                    asset.cachedTrackSetIdx = static_cast<std::uint32_t>(impl_->animTrackSets.size());
                    impl_->animTrackSets.push_back(asset.trackSet);
                }
                const auto animIdxStart = static_cast<std::uint32_t>(impl_->animIndices.size());
                core::Vec3 animMin{}, animMax{};
                bool animHasBounds = false;
                const std::uint32_t animIdxCount =
                    emitR3eGeometry(impl_->animVertices, impl_->animIndices, animMin, animMax, animHasBounds);
                if (animIdxCount > 0)
                {
                    for (std::size_t li = 0; li < layers.size(); ++li)
                    {
                        const R3eMaterialLayerGpu& lyr = layers[li];
                        AnimatedR3eDraw ad{};
                        ad.trackSetIdx = *asset.cachedTrackSetIdx;
                        ad.objectId = g.objectId;
                        ad.placementWorld = placementMat;
                        ad.isSky = isSky;
                        ad.boundsMin = animMin;
                        ad.boundsMax = animMax;
                        ad.hasBounds = animHasBounds;
                        ad.batch.indexStart = animIdxStart;
                        ad.batch.indexCount = animIdxCount;
                        ad.batch.diffuseTex = lyr.diffuseTex;
                        ad.batch.lightmapTex = 1u;
                        ad.batch.detailTex = lyr.detailTex;
                        ad.batch.detailScale = lyr.detailScale;
                        ad.batch.transparent = (li > 0) || layer0Transparent;
                        ad.batch.anim = lyr.anim;
                        if (isSky) ad.batch.anim.skyOrder = lyr.skyOrder;
                        if (lyr.anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
                        if (li > 0) ++impl_->overlayBatchCount;
                        impl_->animDraws.push_back(ad);
                    }
                }
                continue;
            }

            const bool canMergePrev =
                !dstBatches.empty() &&
                dstBatches.back().diffuseTex == layer0.diffuseTex &&
                dstBatches.back().transparent == layer0Transparent &&
                dstBatches.back().isEbpProp == !isSky &&
                (!isSky || dstBatches.back().anim.skyOrder == layer0.skyOrder) &&
                !dstBatches.back().anim.NeedsMaterialCb() &&
                !layer0.anim.NeedsMaterialCb() &&
                (!dstBatches.back().hasBounds ||
                 AabbMaxExtent(dstBatches.back().boundsMin, dstBatches.back().boundsMax) <= 420.0f) &&
                (dstBatches.back().anim.alphaType & 0x0Fu) == (layer0.anim.alphaType & 0x0Fu);
            if (!canMergePrev)
            {
                DrawBatch batch;
                batch.indexStart = static_cast<std::uint32_t>(dstIndices.size());
                batch.diffuseTex = layer0.diffuseTex;
                batch.lightmapTex = 1u;
                batch.detailTex = layer0.detailTex;
                batch.detailScale = layer0.detailScale;
                batch.transparent = layer0Transparent;
                batch.isEbpProp = !isSky;
                batch.anim = layer0.anim;
                if (isSky) batch.anim.skyOrder = layer0.skyOrder;
                dstBatches.push_back(batch);
            }
            if (layer0.anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
            const auto groupIdxStart = static_cast<std::uint32_t>(dstIndices.size());
            const std::uint32_t groupIdxCount = emitR3eGeometry(
                dstVerts, dstIndices, dstBatches.back().boundsMin, dstBatches.back().boundsMax,
                dstBatches.back().hasBounds);
            dstBatches.back().indexCount += groupIdxCount;

            if (groupIdxCount > 0)
            {
                for (std::size_t li = 1; li < layers.size(); ++li)
                {
                    const R3eMaterialLayerGpu& ovLyr = layers[li];
                    DrawBatch ovBatch;
                    ovBatch.indexStart = groupIdxStart;
                    ovBatch.indexCount = groupIdxCount;
                    ovBatch.diffuseTex = ovLyr.diffuseTex;
                    ovBatch.lightmapTex = 1u;
                    ovBatch.detailTex = ovLyr.detailTex;
                    ovBatch.detailScale = ovLyr.detailScale;
                    ovBatch.transparent = true;
                    ovBatch.isEbpProp = !isSky;
                    ovBatch.hasBounds = dstBatches.back().hasBounds;
                    ovBatch.boundsMin = dstBatches.back().boundsMin;
                    ovBatch.boundsMax = dstBatches.back().boundsMax;
                    ovBatch.anim = ovLyr.anim;
                    if (isSky) ovBatch.anim.skyOrder = ovLyr.skyOrder;
                    if (ovBatch.anim.HasAnimatedUvOrFlicker()) ++impl_->animatedMaterialCount;
                    ++impl_->overlayBatchCount;
                    localOverlays.push_back(ovBatch);
                }
            }
        }
        if (!localOverlays.empty())
        {
            dstBatches.insert(dstBatches.end(), localOverlays.begin(), localOverlays.end());
        }
    };

    const auto resolveSkyEntityR3e = [&](std::string_view rawName) -> std::optional<LoadedR3eAsset>
    {
        std::string clean(rawName);
        std::replace(clean.begin(), clean.end(), '\\', '/');
        while (clean.size() >= 2 && clean[0] == '.' && clean[1] == '/') clean.erase(0, 2);
        while (!clean.empty() && clean[0] == '/') clean.erase(0, 1);
        clean = ToLowerAscii(clean);
        if (clean.empty()) return std::nullopt;
        std::error_code ec;
        const std::array<fs::path, 5> candidates{
            dir / clean, dir / "Entity" / clean, dir / "Sky" / clean, clientRoot / clean,
            clientRoot / "Map" / "Entity" / clean,
        };
        for (const fs::path& cand : candidates)
        {
            if (fs::is_regular_file(cand, ec))
                if (auto loaded = loadR3eAsset(cand)) return loaded;
            if (auto found = FindFileCaseInsensitive(cand.parent_path(), cand.filename().string()))
                if (auto loaded = loadR3eAsset(*found)) return loaded;
        }
        const std::string targetStem = StemLower(clean);
        const fs::path entRoot = clientRoot / "Map" / "Entity";
        if (!fs::is_directory(entRoot, ec)) return std::nullopt;
        for (const auto& entry : fs::recursive_directory_iterator(
                 entRoot, fs::directory_options::skip_permission_denied, ec))
        {
            if (!entry.is_regular_file(ec)) continue;
            const std::string ext = ToLowerAscii(entry.path().extension().string());
            if (ext == ".r3e" && StemLower(entry.path().filename().string()) == targetStem)
            {
                if (auto loaded = loadR3eAsset(entry.path())) return loaded;
            }
            else if (ext == ".rpk")
            {
                auto mapped = core::MappedFile::Open(entry.path());
                if (!mapped) continue;
                auto parsed = assets::ParseRpk(mapped.Value().Bytes());
                if (!parsed) continue;
                const auto rpkBytes = mapped.Value().Bytes();
                std::string matchedPath;
                for (const assets::RpkEntry& re : parsed.Value().files)
                {
                    if (re.path == clean || (re.path.ends_with(".r3e") && StemLower(re.path) == targetStem))
                    {
                        matchedPath = re.path;
                        break;
                    }
                }
                if (matchedPath.empty()) continue;
                auto sliceByPath = [&](std::string_view p) -> std::span<const std::uint8_t>
                {
                    for (const assets::RpkEntry& re : parsed.Value().files)
                        if (re.path == p && re.offset <= rpkBytes.size() && re.size <= rpkBytes.size() - re.offset)
                            return rpkBytes.subspan(re.offset, re.size);
                    return {};
                };
                std::string base = matchedPath;
                if (base.size() >= 4 && base.ends_with(".r3e")) base.resize(base.size() - 4);
                if (auto loaded = loadR3eAssetFromBytes(sliceByPath(matchedPath), sliceByPath(base + ".r3m"),
                                                        sliceByPath(base + ".r3t")))
                    return loaded;
            }
        }
        return std::nullopt;
    };

    std::string envEntityName;
    if (auto p = FindFileCaseInsensitive(dir, stem + ".r3x"))
    {
        if (auto f = core::MappedFile::Open(*p))
        {
            if (auto parsed = assets::ParseR3x(f.Value().Bytes()))
            {
                const assets::R3xFile& r3x = parsed.Value();
                const bool fogEnabled = ((r3x.flag & 0x04u) != 0u) && (r3x.fogEnd > r3x.fogStart + 1.0f);
                impl_->hasFog = fogEnabled;
                impl_->hasBaseFog = fogEnabled;
                if (fogEnabled)
                {
                    impl_->fogStart = (r3x.fogStart >= 0.0f) ? r3x.fogStart : 400.0f;
                    impl_->fogEnd = r3x.fogEnd;
                    impl_->fogRgb = {
                        static_cast<float>((r3x.fogColor >> 16) & 0xFFu) / 255.0f,
                        static_cast<float>((r3x.fogColor >> 8) & 0xFFu) / 255.0f,
                        static_cast<float>(r3x.fogColor & 0xFFu) / 255.0f,
                    };
                    impl_->baseFogStart = impl_->fogStart;
                    impl_->baseFogEnd = impl_->fogEnd;
                    impl_->baseFogRgb = impl_->fogRgb;
                }
                envEntityName = r3x.envEntityName;
            }
        }
    }

    std::optional<LoadedR3eAsset> skyAsset;
    if (auto sky2Path = FindSky2R3e(dir, stem)) skyAsset = loadR3eAsset(*sky2Path);
    if (skyAsset)
    {
        impl_->hasSky2 = true;
        impl_->BuildSkyDomeGeometry();
    }
    else
    {
        impl_->hasSky2 = false;
        if (!envEntityName.empty()) skyAsset = resolveSkyEntityR3e(envEntityName);
        if (!skyAsset)
        {
            if (auto skyPath = FindFileCaseInsensitive(dir / "Sky", stem + "sky.r3e"))
                skyAsset = loadR3eAsset(*skyPath);
        }
    }
    if (skyAsset)
    {
        appendR3e(*skyAsset, true, impl_->skyVertices, impl_->skyIndices, impl_->skyBatches);
        std::stable_sort(impl_->skyBatches.begin(), impl_->skyBatches.end(),
                         [](const DrawBatch& a, const DrawBatch& b) { return a.anim.skyOrder < b.anim.skyOrder; });
        std::stable_sort(impl_->animDraws.begin(), impl_->animDraws.end(),
                         [](const AnimatedR3eDraw& a, const AnimatedR3eDraw& b)
                         {
                             if (a.isSky != b.isSky) return a.isSky;
                             return a.isSky ? (a.batch.anim.skyOrder < b.batch.anim.skyOrder) : false;
                         });
    }

    impl_->LoadMapEbpInstanced(bsp, clientRoot, dir, stem);

    if (auto p = FindFileCaseInsensitive(dir, stem + ".cam")) (void)LoadCameraTrack(*p);
    {
        std::optional<fs::path> sptPath = FindFileCaseInsensitive(dir, stem + "EXT.spt");
        if (!sptPath) sptPath = FindFileCaseInsensitive(dir, stem + "_EXT.spt");
        if (sptPath)
        {
            if (auto f = core::MappedFile::Open(*sptPath))
                if (auto parsed = assets::ParseMapHelperSpt(f.Value().Bytes()))
                    impl_->mapHelpers = std::move(parsed).TakeValue();
        }
    }

    impl_->hasMap = true;
    impl_->SortMapBatchesForStateOrder();
    impl_->UpdateCombinedPlacement();
    impl_->dirtyGpu = true;
    if (gpu_ != nullptr && !UploadGpuAssets())
    {
        return core::MakeError("AssetPreviewScene: UploadGpuAssets failed for map");
    }
    return {};
}

} // namespace synaptix::render
