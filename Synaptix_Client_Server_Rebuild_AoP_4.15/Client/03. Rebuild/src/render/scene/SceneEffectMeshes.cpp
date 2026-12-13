#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render
{
using namespace scene_detail;

std::vector<std::vector<R3eMaterialLayerGpu>> AssetPreviewScene::Impl::DecodeR3eMaterialLayers(
    std::span<const std::uint8_t> r3mBytes, std::span<const std::uint8_t> r3tBytes, std::uint32_t& outFirstTexId)
{
    EnsureDefaultTextures();
    std::vector<std::uint32_t> localTexIds;
    if (!r3tBytes.empty())
    {
        if (auto parsed = assets::ParseR3t(r3tBytes, assets::R3tPackageMode::Auto))
        {
            localTexIds.reserve(parsed.Value().entries.size());
            for (std::size_t i = 0; i < parsed.Value().entries.size(); ++i)
            {
                localTexIds.push_back(AddTexture(DecodeDdsToCpu(parsed.Value().Slice(r3tBytes, i)), 0));
            }
        }
    }
    outFirstTexId = localTexIds.empty() ? 0u : localTexIds[0];

    std::vector<std::vector<R3eMaterialLayerGpu>> matLayers;
    if (!r3mBytes.empty())
    {
        if (auto parsed = assets::ParseR3m(r3mBytes))
        {
            const auto& mats = parsed.Value().materials;
            matLayers.resize(mats.size());
            for (std::size_t m = 0; m < mats.size(); ++m)
            {
                const std::uint32_t detId = ResolveR3mSurfaceTexId(mats[m].detailSurface, localTexIds, 0u);
                const float detScale = mats[m].detailScale;
                const std::int32_t skyOrd = ParseSkyMaterialOrder(mats[m].name);
                for (std::size_t li = 0; li < mats[m].layers.size(); ++li)
                {
                    const auto& lyr = mats[m].layers[li];
                    if (li > 0 && (lyr.flags & kR3mLayerEnvBump) != 0u)
                    {
                        continue;
                    }
                    const std::uint32_t texId = ResolveR3mSurfaceTexId(lyr.surface, localTexIds, 0u);
                    if (li > 0 && texId == 0u)
                    {
                        continue;
                    }
                    R3mLayerAnim anim = BuildLayerAnim(lyr, li > 0);
                    anim.skyOrder = skyOrd;
                    matLayers[m].push_back(R3eMaterialLayerGpu{texId, detId, detScale, skyOrd, anim});
                }
            }
        }
    }
    return matLayers;
}

core::Result<std::uint32_t> AssetPreviewScene::RegisterEffectEntityR3e(const std::filesystem::path& r3ePath)
{
    auto r3eFile = core::MappedFile::Open(r3ePath);
    if (!r3eFile)
    {
        return r3eFile.GetError();
    }

    const fs::path dir = r3ePath.parent_path();
    const std::string stem = r3ePath.stem().string();
    std::optional<core::MappedFile> r3mFile;
    std::optional<core::MappedFile> r3tFile;
    if (auto p = FindFileCaseInsensitive(dir, stem + ".r3m"))
    {
        if (auto f = core::MappedFile::Open(*p))
        {
            r3mFile = std::move(f).TakeValue();
        }
    }
    if (auto p = FindFileCaseInsensitive(dir, stem + ".r3t"))
    {
        if (auto f = core::MappedFile::Open(*p))
        {
            r3tFile = std::move(f).TakeValue();
        }
    }

    return RegisterEffectEntityBytes(
        r3eFile.Value().Bytes(),
        r3mFile ? r3mFile->Bytes() : std::span<const std::uint8_t>{},
        r3tFile ? r3tFile->Bytes() : std::span<const std::uint8_t>{});
}

core::Result<std::uint32_t> AssetPreviewScene::RegisterEffectEntityBytes(
    std::span<const std::uint8_t> r3eBytes, std::span<const std::uint8_t> r3mBytes,
    std::span<const std::uint8_t> r3tBytes)
{
    auto parsedR3e = assets::ParseR3e(r3eBytes);
    if (!parsedR3e)
    {
        return parsedR3e.GetError();
    }
    const assets::R3eFile& r3e = parsedR3e.Value();

    std::uint32_t defaultTexId = 0u;
    const std::vector<std::vector<R3eMaterialLayerGpu>> matLayers =
        impl_->DecodeR3eMaterialLayers(r3mBytes, r3tBytes, defaultTexId);

    EffectMeshAsset asset;
    asset.trackSet = ParseR3eTrackNodes(r3e);
    const std::vector<R3eMaterialLayerGpu> fallbackLayers = {
        R3eMaterialLayerGpu{defaultTexId, 0u, 1.0f, 0, R3mLayerAnim{}}};

    for (const assets::R3eMatGroup& g : r3e.matGroups)
    {
        const std::vector<R3eMaterialLayerGpu>& layers =
            (g.mtlId >= 0 && static_cast<std::size_t>(g.mtlId) < matLayers.size() &&
             !matLayers[static_cast<std::size_t>(g.mtlId)].empty())
                ? matLayers[static_cast<std::size_t>(g.mtlId)]
                : fallbackLayers;
        const bool isAnimObj = g.objectId > 0 && static_cast<std::size_t>(g.objectId) <= asset.trackSet.nodes.size() &&
                               asset.trackSet.nodes[static_cast<std::size_t>(g.objectId) - 1u].chainAnimated;

        const auto idxStart = static_cast<std::uint32_t>(impl_->effectIndices.size());
        for (std::uint16_t f = 0; f < g.faceNum; ++f)
        {
            const std::size_t fidPos = static_cast<std::size_t>(g.faceStartId) + f;
            if (fidPos >= r3e.faceIds.size())
            {
                continue;
            }
            const std::uint16_t fid = r3e.faceIds[fidPos];
            if (fid >= r3e.faces.size())
            {
                continue;
            }
            const assets::BspFace& face = r3e.faces[fid];
            if (face.vertexCount < 3 ||
                static_cast<std::size_t>(face.vertexStartId) + face.vertexCount > r3e.vertexIds.size())
            {
                continue;
            }
            const auto startV = static_cast<std::uint32_t>(impl_->effectVertices.size());
            for (std::uint16_t k = 0; k < face.vertexCount; ++k)
            {
                const std::uint32_t vEntry = face.vertexStartId + k;
                const std::uint16_t vid = r3e.vertexIds[vEntry];
                if (vid >= r3e.vertices.size())
                {
                    continue;
                }
                const core::Vec3& lp = r3e.vertices[vid];
                PreviewVertex pv{};
                pv.px = lp.x;
                pv.py = lp.y;
                pv.pz = lp.z;
                pv.ny = 1.0f;
                if (vEntry < r3e.uvs.size())
                {
                    pv.u = r3e.uvs[vEntry][0];
                    pv.v = r3e.uvs[vEntry][1];
                }
                pv.color = (vid < r3e.vColors.size()) ? r3e.vColors[vid] : 0xFFFFFFFFu;
                impl_->effectVertices.push_back(pv);
                ExpandAabb(asset.boundsMin, asset.boundsMax, asset.hasBounds, lp);
            }
            for (std::uint16_t k = 0; k + 2 < face.vertexCount; ++k)
            {
                impl_->effectIndices.push_back(startV);
                impl_->effectIndices.push_back(startV + k + 1u);
                impl_->effectIndices.push_back(startV + k + 2u);
            }
        }

        const auto idxCount = static_cast<std::uint32_t>(impl_->effectIndices.size()) - idxStart;
        if (idxCount == 0u)
        {
            continue;
        }
        for (std::size_t li = 0; li < layers.size(); ++li)
        {
            EffectMeshGroup grp{};
            grp.objectId = g.objectId;
            grp.animated = isAnimObj;
            grp.batch.indexStart = idxStart;
            grp.batch.indexCount = idxCount;
            grp.batch.diffuseTex = layers[li].diffuseTex;
            grp.batch.detailTex = layers[li].detailTex;
            grp.batch.detailScale = layers[li].detailScale;
            grp.batch.lightmapTex = 1u;
            grp.batch.transparent = (li > 0) || (layers[0].anim.alphaType != 0u);
            grp.batch.isCharacter = false;
            grp.batch.anim = layers[li].anim;
            asset.groups.push_back(grp);
        }
    }

    if (asset.groups.empty())
    {
        return core::MakeError("AssetPreviewScene: effect R3E contains no drawable geometry");
    }

    const auto assetId = static_cast<std::uint32_t>(impl_->effectMeshes.size());
    impl_->effectMeshes.push_back(std::move(asset));
    impl_->dirtyEffectGpu = true;
    return assetId;
}

void AssetPreviewScene::SetActiveEffectEntities(std::span<const EffectEntityInstance> instances)
{
    impl_->activeEffects.assign(instances.begin(), instances.end());
}

std::uint32_t AssetPreviewScene::RegisteredEffectEntityCount() const noexcept
{
    return static_cast<std::uint32_t>(impl_->effectMeshes.size());
}

std::uint32_t ComputeEntityMultiPassTint(std::uint32_t entityFlags, std::uint32_t tintArgb,
                                         const core::Vec3& entityCenter, const core::Vec3& partWorldPos,
                                         const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept
{
    // 1:1 CEntity::Draw alpha/radial boundary fade + ARGB tint blend (sub_8CE170, RF_Online_415.bin.c:748081-748135).
    std::uint32_t effectiveArgb = tintArgb;
    if ((entityFlags & kEntityFlagRadialFade) != 0u)
    {
        const float halfExtent = (std::max)(1.0e-3f, std::abs((bboxMax.x - bboxMin.x) * 0.5f));
        const float fadeStart = halfExtent - 0.25f * halfExtent;
        const float dx = partWorldPos.x - entityCenter.x;
        const float dz = partWorldPos.z - entityCenter.z;
        const float distXZ = std::sqrt(dx * dx + dz * dz);
        float alphaWeight = 1.0f;
        if (distXZ >= halfExtent)
        {
            alphaWeight = 0.0f;
        }
        else if (distXZ > fadeStart)
        {
            alphaWeight = std::clamp(1.0f - (distXZ - fadeStart) / (halfExtent - fadeStart), 0.0f, 1.0f);
        }
        const std::uint32_t baseA = (effectiveArgb >> 24u) & 0xFFu;
        const std::uint32_t scaledA =
            static_cast<std::uint32_t>(static_cast<float>(baseA) * alphaWeight) & 0xFFu;
        effectiveArgb = (effectiveArgb & 0x00FFFFFFu) | (scaledA << 24u);
    }
    return effectiveArgb;
}

core::Mat4 ComposeEntityBoneWorld(const core::Mat4& localWorld, const core::Mat4* boneWorldMatrix,
                                  std::uint32_t entityFlags) noexcept
{
    // 1:1 CEntity bone attachment transform (sub_8CE170 .c:747907-747916 & :748155-748163).
    if ((entityFlags & kEntityFlagBoneAttach) == 0u || boneWorldMatrix == nullptr)
    {
        return localWorld;
    }
    return core::Multiply(localWorld, *boneWorldMatrix);
}
} // namespace synaptix::render
