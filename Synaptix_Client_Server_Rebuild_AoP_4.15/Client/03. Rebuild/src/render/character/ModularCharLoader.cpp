#include "render/character/ModularCharInternal.h"

#include "render/RenderDeviceNative.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synaptix::render
{
namespace char_detail
{
std::string ToLowerAscii(std::string_view s)
{
    std::string out(s);
    for (char& ch : out)
    {
        if (ch >= 'A' && ch <= 'Z')
        {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

bool EqualsIgnoreCaseAscii(std::string_view candidate, std::string_view lowerTarget) noexcept
{
    if (candidate.size() != lowerTarget.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < candidate.size(); ++i)
    {
        char c = candidate[i];
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != lowerTarget[i])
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
} // namespace char_detail

ModularCharacterRenderer::Impl::Impl()
{
    char_detail::CpuTextureData white{};
    white.width = 1;
    white.height = 1;
    white.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    white.pixels = {255, 255, 255, 255};
    white.rowPitch = 4;
    textures.push_back(std::move(white));
    lod0BonePalette.resize(static_cast<std::size_t>(kMaxLod0Characters) * kMaxBonesPerSkeleton,
                           assets::IdentityMat4());
    poseJobs.reserve(kMaxLod0Characters);
    lod0Candidates.reserve(256);
}

void ModularCharacterRenderer::Impl::RebuildSharedPoseCache()
{
    constexpr std::size_t kSharedSlots = kMaxActorCategories * kMaxAnimStates * kLodPhaseBuckets;
    sharedBonePalette.assign(kSharedSlots * kMaxBonesPerSkeleton, assets::IdentityMat4());
    std::vector<core::Mat4> scratch(kMaxBonesPerSkeleton);
    for (std::uint32_t r = 0; r < kMaxActorCategories; ++r)
    {
        const char_detail::RaceRuntime& rt = races[r];
        if (!rt.valid)
        {
            continue;
        }
        const std::size_t boneCount =
            std::min<std::size_t>(rt.boundSkeleton.parentIndices.size(), kMaxBonesPerSkeleton);
        if (boneCount == 0)
        {
            continue;
        }
        for (std::size_t a = 0; a < kMaxAnimStates; ++a)
        {
            const std::uint8_t srcAnim = rt.animAlias[a];
            if (srcAnim < a)
            {
                const std::size_t srcBase = (static_cast<std::size_t>(r) * kMaxAnimStates + srcAnim) *
                                            kLodPhaseBuckets * kMaxBonesPerSkeleton;
                const std::size_t dstBase = (static_cast<std::size_t>(r) * kMaxAnimStates + a) *
                                            kLodPhaseBuckets * kMaxBonesPerSkeleton;
                std::memcpy(&sharedBonePalette[dstBase], &sharedBonePalette[srcBase],
                            static_cast<std::size_t>(kLodPhaseBuckets) * kMaxBonesPerSkeleton * sizeof(core::Mat4));
                continue;
            }
            const float maxTick = std::max(160.0f, rt.boundAnimations[srcAnim].maxTick);
            for (std::uint32_t b = 0; b < kLodPhaseBuckets; ++b)
            {
                const float tick = (static_cast<float>(b) / static_cast<float>(kLodPhaseBuckets)) * maxTick;
                const std::size_t slot =
                    (static_cast<std::size_t>(r) * kMaxAnimStates + a) * kLodPhaseBuckets + b;
                std::span<core::Mat4> outSpan(&sharedBonePalette[slot * kMaxBonesPerSkeleton],
                                              kMaxBonesPerSkeleton);
                assets::EvaluateSkeletonSkinMatrices(rt.boundSkeleton, &rt.animations[srcAnim],
                                                     &rt.boundAnimations[srcAnim], tick,
                                                     std::span<core::Mat4>(scratch.data(), boneCount),
                                                     outSpan.subspan(0, boneCount));
            }
        }
    }
    sharedPoseCacheDirty = false;
    sharedBoneGpuDirty = true;
}

ModularCharacterRenderer::ModularCharacterRenderer(RenderDevice& device)
    : device_(device), registry_(device.Native().registry), impl_(std::make_unique<Impl>()),
      gpu_(std::make_unique<Gpu>())
{
    registry_->Register(this);
}

ModularCharacterRenderer::~ModularCharacterRenderer()
{
    if (registry_ != nullptr)
    {
        registry_->Unregister(this);
    }
}

core::Result<void> ModularCharacterRenderer::Initialize()
{
    if (const core::Result<void> r = CreateShadersAndStates(); !r)
    {
        return r;
    }
    if (!UploadGpuMeshesAndBuffers())
    {
        return core::MakeError("ModularCharacterRenderer: failed to upload GPU meshes");
    }
    return {};
}

void ModularCharacterRenderer::RegisterRace(std::uint8_t raceCode, ModularRaceAsset asset)
{
    if (raceCode >= impl_->races.size())
    {
        return;
    }
    char_detail::RaceRuntime& rt = impl_->races[raceCode];
    rt = char_detail::RaceRuntime{};
    rt.valid = !asset.skeleton.bones.empty();
    impl_->sharedPoseCacheDirty = true;
    impl_->sharedBoneGpuDirty = true;
    rt.boundSkeleton = assets::BuildBoundSkeleton(asset.skeleton);
    const std::size_t trackedBoneCount =
        (std::min)(asset.skeleton.bones.size(), static_cast<std::size_t>(kMaxBonesPerSkeleton));
    rt.boneNamesLower.reserve(trackedBoneCount);
    for (std::size_t bi = 0; bi < trackedBoneCount; ++bi)
    {
        rt.boneNamesLower.push_back(char_detail::ToLowerAscii(asset.skeleton.bones[bi].record.name));
    }
    for (std::size_t a = 0; a < kMaxAnimStates; ++a)
    {
        rt.animations[a] = std::move(asset.animations[a]);
        rt.boundAnimations[a] = assets::BindAnimationToSkeleton(asset.skeleton, rt.animations[a]);
    }
    const std::uint8_t idleFallback = 0u;
    const std::uint8_t moveFallback = rt.animations[1].tracks.empty() ? idleFallback : 1u;
    const std::uint8_t atkFallback = rt.animations[2].tracks.empty() ? idleFallback : 2u;
    rt.animAlias[0] = 0u;
    rt.animAlias[1] = moveFallback;
    rt.animAlias[2] = atkFallback;
    rt.animAlias[3] = rt.animations[3].tracks.empty() ? atkFallback : 3u;
    rt.animAlias[4] = rt.animations[4].tracks.empty() ? atkFallback : 4u;
    rt.animAlias[5] = rt.animations[5].tracks.empty() ? idleFallback : 5u;
    rt.animAlias[6] = rt.animations[6].tracks.empty() ? idleFallback : 6u;
    rt.animAlias[7] = rt.animations[7].tracks.empty() ? moveFallback : 7u;
    rt.animAlias[8] = rt.animations[8].tracks.empty() ? idleFallback : 8u;

    for (std::size_t pIdx = 0; pIdx < asset.parts.size(); ++pIdx)
    {
        const ModularPartAsset& part = asset.parts[pIdx];
        if (part.mesh.objects.empty())
        {
            continue;
        }
        char_detail::CpuMeshBatch batch;
        batch.raceCode = raceCode;
        batch.slot = part.slot;
        batch.itemId = part.itemId;
        if (part.texWidth > 0 && part.texHeight > 0 && !part.texRgba8.empty())
        {
            char_detail::CpuTextureData td{};
            td.width = part.texWidth;
            td.height = part.texHeight;
            td.format = static_cast<DXGI_FORMAT>(part.texDxgiFormat != 0 ? part.texDxgiFormat : 28u);
            td.pixels = part.texRgba8;
            td.rowPitch = (part.texRowPitch != 0) ? part.texRowPitch : (td.width * 4u);
            batch.textureIndex = static_cast<std::uint32_t>(impl_->textures.size());
            impl_->textures.push_back(std::move(td));
        }

        for (const assets::MeshObject& obj : part.mesh.objects)
        {
            const assets::BoundMeshBones meshBones = assets::BindMeshToSkeleton(asset.skeleton, obj);
            bool hasSkinWeights = false;
            if (obj.skinned)
            {
                for (const assets::SkinnedVertex& sv : obj.vertices)
                {
                    if (sv.weight[0] > 1e-5f || sv.weight[1] > 1e-5f ||
                        sv.weight[2] > 1e-5f || sv.weight[3] > 1e-5f)
                    {
                        hasSkinWeights = true;
                        break;
                    }
                }
            }

            core::Mat4 bakeMat = meshBones.meshBindWorld;
            std::uint8_t rigidAttachBone = 0u;
            if (!hasSkinWeights)
            {
                core::Mat4 chainLocal = char_detail::MatFromArray(obj.record.localMatrix);
                std::string curParent = obj.record.parentName;
                for (int hop = 0; hop < 8 && !curParent.empty(); ++hop)
                {
                    const std::string curParentLower = char_detail::ToLowerAscii(curParent);
                    bool matchedParent = false;
                    for (const assets::MeshObject& other : part.mesh.objects)
                    {
                        if (char_detail::EqualsIgnoreCaseAscii(other.record.name, curParentLower))
                        {
                            chainLocal = core::Multiply(chainLocal, char_detail::MatFromArray(other.record.localMatrix));
                            curParent = other.record.parentName;
                            matchedParent = true;
                            break;
                        }
                    }
                    if (!matchedParent)
                    {
                        break;
                    }
                }
                const std::int32_t resolvedBone = ResolveBoneIndexForSlot(raceCode, part.slot, curParent);
                rigidAttachBone =
                    (resolvedBone >= 0 && static_cast<std::uint32_t>(resolvedBone) < kMaxBonesPerSkeleton)
                        ? static_cast<std::uint8_t>(resolvedBone)
                        : static_cast<std::uint8_t>(0);
                if (static_cast<std::size_t>(rigidAttachBone) < rt.boundSkeleton.bindWorld.size())
                {
                    bakeMat = core::Multiply(chainLocal, rt.boundSkeleton.bindWorld[rigidAttachBone]);
                }
            }
            else
            {
                const std::int32_t resolvedBone = ResolveBoneIndexForSlot(raceCode, part.slot, obj.record.parentName);
                rigidAttachBone =
                    (resolvedBone >= 0 && static_cast<std::uint32_t>(resolvedBone) < kMaxBonesPerSkeleton)
                        ? static_cast<std::uint8_t>(resolvedBone)
                        : static_cast<std::uint8_t>(0);
            }

            const std::uint32_t vOffset = static_cast<std::uint32_t>(batch.vertices.size());
            for (const assets::SkinnedVertex& sv : obj.vertices)
            {
                char_detail::SkinnedVertexGpu gv{};
                const core::Mat4& mw = bakeMat;
                gv.x = sv.position.x * mw.m[0] + sv.position.y * mw.m[4] + sv.position.z * mw.m[8] + mw.m[12];
                gv.y = sv.position.x * mw.m[1] + sv.position.y * mw.m[5] + sv.position.z * mw.m[9] + mw.m[13];
                gv.z = sv.position.x * mw.m[2] + sv.position.y * mw.m[6] + sv.position.z * mw.m[10] + mw.m[14];
                gv.nx = sv.normal.x * mw.m[0] + sv.normal.y * mw.m[4] + sv.normal.z * mw.m[8];
                gv.ny = sv.normal.x * mw.m[1] + sv.normal.y * mw.m[5] + sv.normal.z * mw.m[9];
                gv.nz = sv.normal.x * mw.m[2] + sv.normal.y * mw.m[6] + sv.normal.z * mw.m[10];
                gv.u = sv.u;
                gv.v = part.mesh.mesh08 ? sv.v : (1.0f - sv.v);
                if (!hasSkinWeights)
                {
                    gv.bones[0] = rigidAttachBone;
                    gv.weights[0] = 1.0f;
                }
                else
                {
                    float wSum = 0.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        std::uint8_t boneIdx = 0;
                        if (sv.bone[k] < meshBones.skeletonBoneIndices.size())
                        {
                            const std::int32_t sb = meshBones.skeletonBoneIndices[sv.bone[k]];
                            if (sb >= 0 && static_cast<std::uint32_t>(sb) < kMaxBonesPerSkeleton)
                            {
                                boneIdx = static_cast<std::uint8_t>(sb);
                            }
                        }
                        gv.bones[k] = boneIdx;
                        gv.weights[k] = sv.weight[k];
                        wSum += gv.weights[k];
                    }
                    if (wSum <= 1e-5f)
                    {
                        gv.bones[0] = rigidAttachBone;
                        gv.weights[0] = 1.0f;
                    }
                    else if (std::abs(wSum - 1.0f) > 1e-3f)
                    {
                        const float inv = 1.0f / wSum;
                        for (int k = 0; k < 4; ++k)
                        {
                            gv.weights[k] *= inv;
                        }
                    }
                }
                batch.vertices.push_back(gv);
            }
            for (const std::uint32_t idx : obj.indices)
            {
                batch.indices.push_back(vOffset + idx);
            }
        }
        if (batch.indices.empty())
        {
            continue;
        }
        const std::uint32_t batchIndex = static_cast<std::uint32_t>(impl_->batches.size());
        if (part.slot < kMaxModularSlots)
        {
            rt.slotItemBatchLookup[part.slot][part.itemId] = batchIndex;
        }
        rt.itemBatchLookup[part.itemId] = batchIndex;
        for (std::size_t s = 0; s < kMaxModularSlots; ++s)
        {
            if (asset.defaultPartIndices[s] == static_cast<std::int32_t>(pIdx))
            {
                rt.defaultBatchIndices[s] = static_cast<std::int32_t>(batchIndex);
            }
        }
        impl_->batches.push_back(std::move(batch));
    }
}

void ModularCharacterRenderer::RegisterSyntheticTestRace(std::uint8_t raceCode)
{
    ModularRaceAsset asset;
    asset.name = "SyntheticRace";
    assets::Bone root{};
    root.record.name = "Bip01";
    root.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    root.record.worldMatrix = root.record.localMatrix;
    root.parent = -1;
    asset.skeleton.bones.push_back(std::move(root));

    ModularPartAsset body{};
    body.itemId = 1;
    body.slot = 0;
    assets::MeshObject obj{};
    obj.record.localMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    obj.record.worldMatrix = obj.record.localMatrix;
    obj.boneNames.push_back("Bip01");
    obj.vertices = {
        {{-5.0f, 0.0f, -5.0f}, {0, 1, 0}, 0, 0, {0, 0, 0, 0}, {1, 0, 0, 0}},
        {{5.0f, 0.0f, -5.0f}, {0, 1, 0}, 1, 0, {0, 0, 0, 0}, {1, 0, 0, 0}},
        {{0.0f, 0.0f, 18.0f}, {0, 1, 0}, 0.5f, 1, {0, 0, 0, 0}, {1, 0, 0, 0}},
    };
    obj.indices = {0, 1, 2};
    body.mesh.objects.push_back(std::move(obj));
    asset.parts.push_back(std::move(body));
    asset.defaultPartIndices[0] = 0;
    RegisterRace(raceCode, std::move(asset));
    if (raceCode < kMaxActorCategories)
    {
        impl_->races[raceCode].isSynthetic = true;
    }
}

core::Result<void> ModularCharacterRenderer::UploadRegisteredAssets()
{
    for (char_detail::RaceRuntime& rt : impl_->races)
    {
        if (!rt.valid || rt.coalescedLodBatch >= 0)
        {
            continue;
        }
        std::array<std::int32_t, 5> bodyBatches{};
        std::uint32_t bestTex = 0;
        std::uint32_t bestCount = 0;
        for (std::uint8_t s = 0; s < 5u; ++s)
        {
            const std::int32_t bi = rt.defaultBatchIndices[s];
            bodyBatches[s] = bi;
            if (bi < 0 || static_cast<std::size_t>(bi) >= impl_->batches.size())
            {
                continue;
            }
            const std::uint32_t texIdx = impl_->batches[static_cast<std::size_t>(bi)].textureIndex;
            std::uint32_t count = 0;
            for (std::uint8_t s2 = 0; s2 < 5u; ++s2)
            {
                const std::int32_t b2 = rt.defaultBatchIndices[s2];
                if (b2 >= 0 && static_cast<std::size_t>(b2) < impl_->batches.size() &&
                    impl_->batches[static_cast<std::size_t>(b2)].textureIndex == texIdx)
                {
                    ++count;
                }
            }
            if (count > bestCount)
            {
                bestCount = count;
                bestTex = texIdx;
            }
        }
        if (bestCount >= 2u)
        {
            char_detail::CpuMeshBatch coalesced{};
            coalesced.textureIndex = bestTex;
            std::uint8_t slotMask = 0;
            for (std::uint8_t s = 0; s < 5u; ++s)
            {
                const std::int32_t bi = bodyBatches[s];
                if (bi < 0 || static_cast<std::size_t>(bi) >= impl_->batches.size())
                {
                    continue;
                }
                const char_detail::CpuMeshBatch& src = impl_->batches[static_cast<std::size_t>(bi)];
                if (src.textureIndex != bestTex || src.indices.empty())
                {
                    continue;
                }
                const std::uint32_t vOff = static_cast<std::uint32_t>(coalesced.vertices.size());
                coalesced.vertices.insert(coalesced.vertices.end(), src.vertices.begin(), src.vertices.end());
                coalesced.indices.reserve(coalesced.indices.size() + src.indices.size());
                for (const std::uint32_t idx : src.indices)
                {
                    coalesced.indices.push_back(vOff + idx);
                }
                slotMask |= static_cast<std::uint8_t>(1u << s);
            }
            if (!coalesced.indices.empty())
            {
                rt.coalescedLodBatch = static_cast<std::int32_t>(impl_->batches.size());
                rt.coalescedSlotMask = slotMask;
                impl_->batches.push_back(std::move(coalesced));
            }
        }
    }

    impl_->mergedVertices.clear();
    impl_->mergedIndices.clear();
    for (char_detail::CpuMeshBatch& b : impl_->batches)
    {
        b.baseVertex = static_cast<std::uint32_t>(impl_->mergedVertices.size());
        b.startIndex = static_cast<std::uint32_t>(impl_->mergedIndices.size());
        b.indexCount = static_cast<std::uint32_t>(b.indices.size());
        impl_->mergedVertices.insert(impl_->mergedVertices.end(), b.vertices.begin(), b.vertices.end());
        impl_->mergedIndices.insert(impl_->mergedIndices.end(), b.indices.begin(), b.indices.end());
    }
    impl_->drawOrderByTexture.resize(impl_->batches.size());
    for (std::size_t i = 0; i < impl_->batches.size(); ++i)
    {
        impl_->drawOrderByTexture[i] = static_cast<std::uint32_t>(i);
    }
    std::stable_sort(impl_->drawOrderByTexture.begin(), impl_->drawOrderByTexture.end(),
                     [&](std::uint32_t a, std::uint32_t b)
                     { return impl_->batches[a].textureIndex < impl_->batches[b].textureIndex; });
    impl_->batchInstances.resize(impl_->batches.size());
    for (auto& vec : impl_->batchInstances)
    {
        if (vec.capacity() < 64u)
        {
            vec.reserve(64u);
        }
    }
    impl_->RebuildSharedPoseCache();
    if (!UploadGpuMeshesAndBuffers())
    {
        return core::MakeError("ModularCharacterRenderer: GPU mesh upload failed");
    }
    return {};
}

std::uint32_t ModularCharacterRenderer::RegisteredRaceCount() const noexcept
{
    std::uint32_t count = 0;
    for (const char_detail::RaceRuntime& rt : impl_->races)
    {
        if (rt.valid)
        {
            ++count;
        }
    }
    return count;
}

std::uint32_t ModularCharacterRenderer::LoadedTextureCount() const noexcept
{
    return (impl_->textures.size() > 1u) ? static_cast<std::uint32_t>(impl_->textures.size() - 1u) : 0u;
}

bool ModularCharacterRenderer::IsRealRaceRegistered(std::uint8_t raceCode) const noexcept
{
    return raceCode < kMaxActorCategories && impl_->races[raceCode].valid && !impl_->races[raceCode].isSynthetic;
}

std::int32_t ModularCharacterRenderer::ResolvePartForItemId(std::uint8_t raceCode, std::uint8_t slot,
                                                            std::uint16_t itemId) const noexcept
{
    if (raceCode >= kMaxActorCategories || slot >= kMaxModularSlots)
    {
        return -1;
    }
    const char_detail::RaceRuntime& rt = impl_->races[raceCode];
    if (!rt.valid)
    {
        return -1;
    }
    if (itemId != 0xFFFFu)
    {
        const auto sit = rt.slotItemBatchLookup[slot].find(itemId);
        if (sit != rt.slotItemBatchLookup[slot].end())
        {
            return static_cast<std::int32_t>(sit->second);
        }
        const auto it = rt.itemBatchLookup.find(itemId);
        if (it != rt.itemBatchLookup.end())
        {
            return static_cast<std::int32_t>(it->second);
        }
    }
    return rt.defaultBatchIndices[slot];
}

std::int32_t ModularCharacterRenderer::ResolveBoneIndexForSlot(std::uint8_t raceCode, std::uint8_t slot,
                                                               std::string_view explicitParentName) const noexcept
{
    if (raceCode >= kMaxActorCategories)
    {
        return -1;
    }
    const char_detail::RaceRuntime& rt = impl_->races[raceCode];
    if (!rt.valid || rt.boneNamesLower.empty())
    {
        return -1;
    }

    const auto findBone = [&](std::string_view name) noexcept -> std::int32_t
    {
        for (std::size_t bi = 0; bi < rt.boneNamesLower.size(); ++bi)
        {
            if (char_detail::EqualsIgnoreCaseAscii(name, rt.boneNamesLower[bi]))
            {
                return static_cast<std::int32_t>(bi);
            }
        }
        return -1;
    };

    if (!explicitParentName.empty())
    {
        if (const std::int32_t matched = findBone(explicitParentName); matched >= 0)
        {
            return matched;
        }
    }

    if (slot == 6u)
    {
        constexpr std::array<std::string_view, 4> kCloakBones{
            "Bip01 Spine1", "Bip01 Spine2", "Bip01 Spine", "Bip01 Neck"};
        for (const std::string_view candidate : kCloakBones)
        {
            if (const std::int32_t matched = findBone(candidate); matched >= 0)
            {
                return matched;
            }
        }
    }
    else if (slot == 7u)
    {
        constexpr std::array<std::string_view, 3> kShieldBones{
            "Bip01 L Forearm", "Bip01 L Hand", "Bip01 L UpperArm"};
        for (const std::string_view candidate : kShieldBones)
        {
            if (const std::int32_t matched = findBone(candidate); matched >= 0)
            {
                return matched;
            }
        }
    }
    else if (slot == 5u)
    {
        constexpr std::array<std::string_view, 3> kWeaponBones{
            "Bip01 R Finger0", "Bip01 R Hand", "Bip01 R Forearm"};
        for (const std::string_view candidate : kWeaponBones)
        {
            if (const std::int32_t matched = findBone(candidate); matched >= 0)
            {
                return matched;
            }
        }
    }
    else if (slot == 4u || slot == 8u || slot == 9u)
    {
        constexpr std::array<std::string_view, 2> kHeadBones{
            "Bip01 Head", "Bip01 Neck"};
        for (const std::string_view candidate : kHeadBones)
        {
            if (const std::int32_t matched = findBone(candidate); matched >= 0)
            {
                return matched;
            }
        }
    }

    return 0;
}
} // namespace synaptix::render
