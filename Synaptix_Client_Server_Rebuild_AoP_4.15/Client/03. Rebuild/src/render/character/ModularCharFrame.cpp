#include "render/character/ModularCharInternal.h"

#include "render/RenderDeviceNative.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synaptix::render
{
void ModularCharacterRenderer::SetFogParams(bool enabled, float r, float g, float b, float startDist,
                                            float endDist) noexcept
{
    impl_->fogEnabled = enabled;
    impl_->fogColor[0] = r;
    impl_->fogColor[1] = g;
    impl_->fogColor[2] = b;
    impl_->fogStart = startDist;
    impl_->fogEnd = std::max(startDist + 10.0f, endDist);
}

void ModularCharacterRenderer::SetDynamicPointLights(std::span<const DynamicPointLight> lights) noexcept
{
    const std::size_t count = (std::min)(lights.size(), impl_->dynamicLights.size());
    impl_->dynamicLightCount = static_cast<std::uint32_t>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        impl_->dynamicLights[i] = lights[i];
    }
    impl_->pointLightsDirty = true;
}

void ModularCharacterRenderer::SetEnvironmentLighting(const EnvironmentLightingState& state) noexcept
{
    impl_->envLighting = state;
    impl_->hasCachedEnvTint = false;
}

EnvironmentLightingState ModularCharacterRenderer::EnvironmentLighting() const noexcept
{
    return impl_->envLighting;
}

const EnvironmentTintResult& ModularCharacterRenderer::Impl::GetCachedEnvTint() noexcept
{
    if (!hasCachedEnvTint || cachedEnvLighting.enabled != envLighting.enabled ||
        cachedEnvLighting.dayPhase != envLighting.dayPhase ||
        cachedEnvLighting.weatherIntensity != envLighting.weatherIntensity ||
        cachedEnvLighting.weather != envLighting.weather ||
        cachedEnvLighting.inInterior != envLighting.inInterior)
    {
        cachedEnvLighting = envLighting;
        cachedEnvTint = ComputeEnvironmentTint(envLighting);
        hasCachedEnvTint = true;
    }
    return cachedEnvTint;
}

void ModularCharacterRenderer::PrepareFrame(core::JobSystem& jobs, std::span<const CharacterRenderInput> characters,
                                            float elapsedSeconds)
{
    impl_->elapsedSeconds = elapsedSeconds;
    impl_->lod0UsedCount = 0;
    stats_ = {};
    for (auto& vec : impl_->batchInstances)
    {
        vec.clear();
    }
    if (impl_->batches.empty() || characters.empty())
    {
        return;
    }

    if (impl_->sharedPoseCacheDirty)
    {
        impl_->RebuildSharedPoseCache();
    }

    // Select up to kMaxLod0Characters (32) closest actors within kLod0DistSq with zero heap allocs.
    impl_->poseJobs.clear();
    impl_->lod0Candidates.clear();
    impl_->isLod0Mask.assign(characters.size(), 0u);

    constexpr float kLod0DistSq = 180.0f * 180.0f;
    constexpr float kMidLodDistSq = 260.0f * 260.0f;
    constexpr float kFarLodDistSq = 320.0f * 320.0f;
    constexpr std::array<std::uint8_t, 11> kAllSlots{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    constexpr std::array<std::uint8_t, 8> kMidSlots{0, 1, 4, 5, 6, 7, 8, 9};
    constexpr std::array<std::uint8_t, 3> kCrowdMidSlots{0, 1, 5};
    constexpr std::array<std::uint8_t, 2> kFarTwoSlots{0, 1};
    const bool denseCrowdMode = characters.size() > 64u;

    for (std::size_t i = 0; i < characters.size(); ++i)
    {
        const CharacterRenderInput& ch = characters[i];
        if (ch.distSq <= kLod0DistSq)
        {
            const std::uint8_t race =
                (ch.raceCode < kMaxActorCategories && impl_->races[ch.raceCode].valid) ? ch.raceCode : 0u;
            if (impl_->races[race].valid)
            {
                impl_->lod0Candidates.emplace_back(ch.distSq, static_cast<std::uint32_t>(i));
            }
        }
    }
    if (impl_->lod0Candidates.size() > kMaxLod0Characters)
    {
        std::nth_element(impl_->lod0Candidates.begin(),
                         impl_->lod0Candidates.begin() + static_cast<std::ptrdiff_t>(kMaxLod0Characters),
                         impl_->lod0Candidates.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        impl_->lod0Candidates.resize(kMaxLod0Characters);
    }
    for (const auto& cand : impl_->lod0Candidates)
    {
        impl_->isLod0Mask[cand.second] = 1u;
    }

    std::uint32_t lod0Used = 0;
    const float glowOffset = elapsedSeconds;
    for (std::size_t ci = 0; ci < characters.size(); ++ci)
    {
        const CharacterRenderInput& ch = characters[ci];
        const std::uint8_t race =
            (ch.raceCode < kMaxActorCategories && impl_->races[ch.raceCode].valid) ? ch.raceCode : 0u;
        const char_detail::RaceRuntime& rt = impl_->races[race];
        if (!rt.valid)
        {
            continue;
        }
        const std::uint8_t rawCurr =
            (ch.animState < kMaxAnimStates) ? ch.animState : static_cast<std::uint8_t>(0);
        const std::uint8_t currAnim = rt.animAlias[rawCurr];
        const std::uint8_t rawPrev =
            (ch.prevAnimState < kMaxAnimStates) ? ch.prevAnimState : rawCurr;
        const std::uint8_t prevAnim = rt.animAlias[rawPrev];
        const float speed = (ch.animSpeed > 0.0f) ? ch.animSpeed : 1.0f;
        const float effTime = (std::max)(0.0f, ch.animTime * speed);

        std::uint32_t poseSlot = 0;
        const bool isLod0 = (impl_->isLod0Mask[ci] != 0u);
        if (isLod0)
        {
            poseSlot = lod0Used;
            const float effPrevTime = (std::max)(0.0f, ch.prevAnimTime * speed);
            const float blendAlpha = std::clamp(ch.animBlendAlpha, 0.0f, 1.0f);
            impl_->poseJobs.push_back(
                {poseSlot, race, currAnim, prevAnim, effTime * 5000.0f, effPrevTime * 5000.0f, blendAlpha});
            ++lod0Used;
            ++stats_.lod0Characters;
        }
        else
        {
            ++stats_.lod12Characters;
            float phase = effTime * 1.2f;
            phase -= std::floor(phase);
            const std::uint32_t bucket = (std::min)(
                static_cast<std::uint32_t>(kLodPhaseBuckets - 1u),
                static_cast<std::uint32_t>(phase * kLodPhaseBuckets));
            poseSlot = (static_cast<std::uint32_t>(race) * static_cast<std::uint32_t>(kMaxAnimStates) + currAnim) *
                           kLodPhaseBuckets +
                       bucket;
        }
        ++stats_.charactersSubmitted;

        // RF Online character root orientation: swap Y <-> Z with yaw around world Y.
        const float c = std::cos(ch.yaw) * ch.scale;
        const float s = std::sin(ch.yaw) * ch.scale;
        char_detail::ModularInstanceGpu inst{};
        inst.row0[0] = c;
        inst.row0[1] = -s;
        inst.row0[2] = 0.0f;
        inst.row0[3] = ch.x;
        inst.row1[0] = 0.0f;
        inst.row1[1] = 0.0f;
        inst.row1[2] = ch.scale;
        inst.row1[3] = ch.y;
        inst.row2[0] = s;
        inst.row2[1] = c;
        inst.row2[2] = 0.0f;
        inst.row2[3] = ch.z;
        inst.poseBaseBone = poseSlot * kMaxBonesPerSkeleton;
        inst.upgradeLevel = ch.upgradeLevel;
        inst.glowPhase = glowOffset + ch.animTime * 0.5f;
        std::uint32_t visBits = (0xFFu << 16);
        if (ch.stealthAlpha < 0.995f || ch.hitFlash > 0.005f || ch.auraKind != 0u)
        {
            const std::uint32_t alpha8 = static_cast<std::uint32_t>(std::clamp(ch.stealthAlpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            const std::uint32_t flash8 = static_cast<std::uint32_t>(std::clamp(ch.hitFlash, 0.0f, 1.0f) * 255.0f + 0.5f);
            const std::uint32_t aura2 = static_cast<std::uint32_t>(ch.auraKind & 3u);
            visBits = (alpha8 << 16) | (flash8 << 8) | (aura2 << 3);
        }
        const std::uint32_t baseFlags = (isLod0 ? 1u : 0u) | visBits;
        inst.flags = baseFlags;

        // LOD 0: all 8 parts; crowd LOD-1 (<=260u): upper+lower+weapon; single LOD-1: 6 parts; LOD-2: coalesced/body.
        std::span<const std::uint8_t> slotList;
        if (isLod0)
        {
            slotList = kAllSlots;
        }
        else if (ch.distSq <= kMidLodDistSq)
        {
            slotList = denseCrowdMode ? std::span<const std::uint8_t>(kCrowdMidSlots)
                                      : std::span<const std::uint8_t>(kMidSlots);
        }
        else if (!denseCrowdMode && ch.distSq <= kFarLodDistSq)
        {
            slotList = kFarTwoSlots;
        }
        else
        {
            slotList = std::span<const std::uint8_t>(kFarTwoSlots.data(), 1);
        }

        // Coalesce default body/armor slots into one pre-merged LOD batch (2+ slots in slotList, or LOD-2 crowd reuse).
        std::uint8_t skippedSlotsMask = 0;
        if (!isLod0 && rt.coalescedLodBatch >= 0 &&
            static_cast<std::size_t>(rt.coalescedLodBatch) < impl_->batchInstances.size())
        {
            std::uint8_t hitCount = 0;
            std::uint8_t candidateMask = 0;
            for (const std::uint8_t slotIdx : slotList)
            {
                const std::uint8_t bit = static_cast<std::uint8_t>(1u << slotIdx);
                if (slotIdx < 5u && (rt.coalescedSlotMask & bit) != 0u && ch.equipParts[slotIdx] == 0xFFFFu)
                {
                    candidateMask |= bit;
                    ++hitCount;
                }
            }
            const bool reuseForCrowdLod2 = denseCrowdMode && ch.distSq > kMidLodDistSq && hitCount == 1u;
            if (hitCount >= 2u || reuseForCrowdLod2)
            {
                skippedSlotsMask = candidateMask;
                impl_->batchInstances[static_cast<std::size_t>(rt.coalescedLodBatch)].push_back(inst);
                ++stats_.totalPartInstances;
            }
        }

        for (const std::uint8_t slotIdx : slotList)
        {
            if (slotIdx < 5u && (skippedSlotsMask & static_cast<std::uint8_t>(1u << slotIdx)) != 0u)
            {
                continue;
            }
            if (slotIdx == 8u && ch.equipParts[9] != 0xFFFFu && ch.showHelmet)
            {
                continue;
            }
            if ((slotIdx == 5u || slotIdx == 7u) && !ch.combatMode)
            {
                continue;
            }
            const std::uint16_t itemId = ch.equipParts[slotIdx];
            const std::int32_t batchIdx =
                (itemId == 0xFFFFu) ? rt.defaultBatchIndices[slotIdx] : ResolvePartForItemId(race, slotIdx, itemId);
            if (batchIdx >= 0 && static_cast<std::size_t>(batchIdx) < impl_->batchInstances.size())
            {
                std::uint32_t partFlags = baseFlags;
                if (slotIdx == 6u)
                {
                    partFlags |= 2u; // Cloak / Cape
                }
                else if (slotIdx == 7u)
                {
                    partFlags |= 4u; // Shield
                }
                inst.flags = partFlags;
                impl_->batchInstances[static_cast<std::size_t>(batchIdx)].push_back(inst);
                ++stats_.totalPartInstances;
            }
        }
    }

    impl_->lod0UsedCount = lod0Used;
    const std::uint32_t jobCount = static_cast<std::uint32_t>(impl_->poseJobs.size());
    if (jobCount > 0)
    {
        const std::uint32_t workers = std::max<std::uint32_t>(1u, jobs.ParticipantCount());
        const std::size_t neededScratch = static_cast<std::size_t>(workers) * kMaxBonesPerSkeleton;
        if (impl_->poseScratch.size() < neededScratch)
        {
            impl_->poseScratch.resize(neededScratch);
        }

        jobs.ParallelFor(
            jobCount, 8u,
            [&](std::uint32_t begin, std::uint32_t end, std::uint32_t workerIndex)
            {
                const std::uint32_t w = std::min(workerIndex, workers - 1u);
                std::span<core::Mat4> scratchSpan(
                    &impl_->poseScratch[static_cast<std::size_t>(w) * kMaxBonesPerSkeleton], kMaxBonesPerSkeleton);
                for (std::uint32_t j = begin; j < end; ++j)
                {
                    const char_detail::PoseJob& job = impl_->poseJobs[j];
                    const char_detail::RaceRuntime& rt = impl_->races[job.raceCode];
                    const std::size_t boneCount =
                        (std::min)(rt.boundSkeleton.parentIndices.size(), static_cast<std::size_t>(kMaxBonesPerSkeleton));
                    std::span<core::Mat4> outSpan(
                        &impl_->lod0BonePalette[static_cast<std::size_t>(job.poseSlot) * kMaxBonesPerSkeleton],
                        kMaxBonesPerSkeleton);
                    for (std::size_t k = boneCount; k < kMaxBonesPerSkeleton; ++k)
                    {
                        outSpan[k] = assets::IdentityMat4();
                    }
                    if (boneCount > 0)
                    {
                        if (job.blendAlpha < 0.999f && job.prevAnimState != job.animState)
                        {
                            assets::EvaluateBlendedSkeletonSkinMatrices(
                                rt.boundSkeleton, &rt.animations[job.prevAnimState],
                                &rt.boundAnimations[job.prevAnimState], job.prevTick,
                                &rt.animations[job.animState], &rt.boundAnimations[job.animState], job.tick,
                                job.blendAlpha, scratchSpan.subspan(0, boneCount), outSpan.subspan(0, boneCount));
                        }
                        else
                        {
                            assets::EvaluateSkeletonSkinMatrices(
                                rt.boundSkeleton, &rt.animations[job.animState], &rt.boundAnimations[job.animState],
                                job.tick, scratchSpan.subspan(0, boneCount), outSpan.subspan(0, boneCount));
                        }
                    }
                }
            });
    }
}

void ModularCharacterRenderer::Draw(const core::Mat4& viewProjection, const core::Vec3& cameraPos)
{
    if (stats_.totalPartInstances == 0 || gpu_->vs == nullptr || gpu_->vb == nullptr || gpu_->ib == nullptr ||
        gpu_->frameCb == nullptr || gpu_->pointLightCb == nullptr)
    {
        return;
    }
    ID3D11Device* dev = NativeDevice(device_);
    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (dev == nullptr || ctx == nullptr)
    {
        return;
    }

    // Static shared bone palette: uploaded ONCE when dirty (zero per-frame memcpy/PCIe copy).
    const std::uint32_t requiredSharedBones = static_cast<std::uint32_t>(impl_->sharedBonePalette.size());
    if (requiredSharedBones > gpu_->sharedBoneSlotCapacity || gpu_->sharedBoneSrv == nullptr)
    {
        gpu_->sharedBoneBuffer.Reset();
        gpu_->sharedBoneSrv.Reset();
        gpu_->sharedBoneSlotCapacity = std::max(requiredSharedBones, 1u);
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = gpu_->sharedBoneSlotCapacity * sizeof(core::Mat4);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = sizeof(core::Mat4);
        if (FAILED(dev->CreateBuffer(&bd, nullptr, &gpu_->sharedBoneBuffer)))
        {
            return;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_UNKNOWN;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srvd.Buffer.NumElements = gpu_->sharedBoneSlotCapacity;
        if (FAILED(dev->CreateShaderResourceView(gpu_->sharedBoneBuffer.Get(), &srvd, &gpu_->sharedBoneSrv)))
        {
            return;
        }
        impl_->sharedBoneGpuDirty = true;
    }
    if (impl_->sharedBoneGpuDirty && requiredSharedBones > 0u)
    {
        ctx->UpdateSubresource(gpu_->sharedBoneBuffer.Get(), 0, nullptr, impl_->sharedBonePalette.data(), 0, 0);
        impl_->sharedBoneGpuDirty = false;
    }

    // Dynamic LOD-0 bone palette: max 32 actors * 96 bones (~192 KB) uploaded via WRITE_DISCARD.
    const std::uint32_t lod0Capacity = kMaxLod0Characters * kMaxBonesPerSkeleton;
    if (gpu_->lod0BoneSrv == nullptr || gpu_->lod0BoneSlotCapacity < lod0Capacity)
    {
        gpu_->lod0BoneBuffer.Reset();
        gpu_->lod0BoneSrv.Reset();
        gpu_->lod0BoneSlotCapacity = lod0Capacity;
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = gpu_->lod0BoneSlotCapacity * sizeof(core::Mat4);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = sizeof(core::Mat4);
        if (FAILED(dev->CreateBuffer(&bd, nullptr, &gpu_->lod0BoneBuffer)))
        {
            return;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_UNKNOWN;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srvd.Buffer.NumElements = gpu_->lod0BoneSlotCapacity;
        if (FAILED(dev->CreateShaderResourceView(gpu_->lod0BoneBuffer.Get(), &srvd, &gpu_->lod0BoneSrv)))
        {
            return;
        }
    }
    if (impl_->lod0UsedCount > 0u)
    {
        const std::uint32_t lod0Bones = impl_->lod0UsedCount * kMaxBonesPerSkeleton;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx->Map(gpu_->lod0BoneBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, impl_->lod0BonePalette.data(), lod0Bones * sizeof(core::Mat4));
            ctx->Unmap(gpu_->lod0BoneBuffer.Get(), 0);
        }
    }

    // Copy batch instances directly into mapped dynamic instance buffer (single copy, zero flatInstances alloc).
    const std::uint32_t totalInst = stats_.totalPartInstances;
    if (totalInst > gpu_->instanceCapacity)
    {
        gpu_->instanceBuffer.Reset();
        gpu_->instanceCapacity = std::max(totalInst, 4096u);
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = gpu_->instanceCapacity * sizeof(char_detail::ModularInstanceGpu);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev->CreateBuffer(&bd, nullptr, &gpu_->instanceBuffer)))
        {
            return;
        }
    }
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx->Map(gpu_->instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            auto* dst = static_cast<char_detail::ModularInstanceGpu*>(mapped.pData);
            std::size_t written = 0;
            const bool useTexOrder = (impl_->drawOrderByTexture.size() == impl_->batchInstances.size());
            const std::size_t batchCount = impl_->batchInstances.size();
            for (std::size_t idx = 0; idx < batchCount; ++idx)
            {
                const std::size_t b = useTexOrder ? impl_->drawOrderByTexture[idx] : idx;
                const auto& vec = impl_->batchInstances[b];
                if (!vec.empty())
                {
                    std::memcpy(dst + written, vec.data(), vec.size() * sizeof(char_detail::ModularInstanceGpu));
                    written += vec.size();
                }
            }
            ctx->Unmap(gpu_->instanceBuffer.Get(), 0);
        }
    }
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx->Map(gpu_->frameCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            char_detail::FrameConstantsGpu cb{};
            cb.viewProj = viewProjection;
            cb.elapsedSeconds = impl_->elapsedSeconds;
            cb.fogEnabled = impl_->fogEnabled ? 1.0f : 0.0f;
            cb.fogStart = impl_->fogStart;
            cb.fogEnd = impl_->fogEnd;
            cb.fogColor[0] = impl_->fogColor[0];
            cb.fogColor[1] = impl_->fogColor[1];
            cb.fogColor[2] = impl_->fogColor[2];
            cb.cameraPos[0] = cameraPos.x;
            cb.cameraPos[1] = cameraPos.y;
            cb.cameraPos[2] = cameraPos.z;
            cb.cameraPos[3] = 0.0f;
            if (impl_->envLighting.enabled)
            {
                const EnvironmentTintResult& tint = impl_->GetCachedEnvTint();
                cb.envSunTint[0] = tint.sunTint.x;
                cb.envSunTint[1] = tint.sunTint.y;
                cb.envSunTint[2] = tint.sunTint.z;
                cb.envSunTint[3] = tint.sunIntensity;
                cb.envAmbientTint[0] = tint.ambientTint.x;
                cb.envAmbientTint[1] = tint.ambientTint.y;
                cb.envAmbientTint[2] = tint.ambientTint.z;
                cb.envAmbientTint[3] = 1.0f;
                const float sx = -tint.sunDir.x;
                const float sy = -tint.sunDir.y;
                const float sz = -tint.sunDir.z;
                const float lenSq = sx * sx + sy * sy + sz * sz;
                if (lenSq > 1e-6f)
                {
                    const float invLen = 1.0f / std::sqrt(lenSq);
                    cb.envSunDir[0] = sx * invLen;
                    cb.envSunDir[1] = sy * invLen;
                    cb.envSunDir[2] = sz * invLen;
                }
                cb.envSunDir[3] = tint.weatherBlend;
            }
            std::memcpy(mapped.pData, &cb, sizeof(cb));
            ctx->Unmap(gpu_->frameCb.Get(), 0);
        }
    }
    if (impl_->pointLightsDirty)
    {
        D3D11_MAPPED_SUBRESOURCE mappedPl{};
        if (SUCCEEDED(ctx->Map(gpu_->pointLightCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedPl)))
        {
            const PointLightCBConstants plCb = BuildPointLightCBConstants(
                std::span<const DynamicPointLight>(impl_->dynamicLights.data(), impl_->dynamicLightCount));
            std::memcpy(mappedPl.pData, &plCb, sizeof(plCb));
            ctx->Unmap(gpu_->pointLightCb.Get(), 0);
            impl_->pointLightsDirty = false;
        }
    }

    ctx->IASetInputLayout(gpu_->layout.Get());
    ctx->VSSetShader(gpu_->vs.Get(), nullptr, 0);
    ctx->PSSetShader(gpu_->ps.Get(), nullptr, 0);
    ctx->RSSetState(gpu_->rs.Get());
    ctx->OMSetDepthStencilState(gpu_->dss.Get(), 0);
    ctx->OMSetBlendState(gpu_->bs.Get(), nullptr, 0xFFFFFFFFu);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D11Buffer* vbs[2] = {gpu_->vb.Get(), gpu_->instanceBuffer.Get()};
    UINT strides[2] = {sizeof(char_detail::SkinnedVertexGpu), sizeof(char_detail::ModularInstanceGpu)};
    UINT offsets[2] = {0, 0};
    ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
    ctx->IASetIndexBuffer(gpu_->ib.Get(), DXGI_FORMAT_R32_UINT, 0);

    ID3D11Buffer* cbs[1] = {gpu_->frameCb.Get()};
    ctx->VSSetConstantBuffers(0, 1, cbs);
    ctx->PSSetConstantBuffers(0, 1, cbs);
    ID3D11Buffer* pointCbs[1] = {gpu_->pointLightCb.Get()};
    ctx->PSSetConstantBuffers(2, 1, pointCbs);
    ID3D11ShaderResourceView* boneSrvs[2] = {gpu_->sharedBoneSrv.Get(), gpu_->lod0BoneSrv.Get()};
    ctx->VSSetShaderResources(1, 2, boneSrvs);
    ID3D11SamplerState* smp = gpu_->sampler.Get();
    ctx->PSSetSamplers(0, 1, &smp);

    std::uint32_t instanceOffset = 0;
    ID3D11ShaderResourceView* prevTexSrv = nullptr;
    bool hasBoundTex = false;
    const bool useTexOrder = (impl_->drawOrderByTexture.size() == impl_->batches.size());
    for (std::size_t idx = 0; idx < impl_->batches.size(); ++idx)
    {
        const std::size_t b = useTexOrder ? impl_->drawOrderByTexture[idx] : idx;
        const std::uint32_t instCount = static_cast<std::uint32_t>(impl_->batchInstances[b].size());
        if (instCount == 0)
        {
            continue;
        }
        const char_detail::CpuMeshBatch& batch = impl_->batches[b];
        ID3D11ShaderResourceView* texSrv =
            (batch.textureIndex < gpu_->textureSrvs.size()) ? gpu_->textureSrvs[batch.textureIndex].Get() : nullptr;
        if (!hasBoundTex || texSrv != prevTexSrv)
        {
            ctx->PSSetShaderResources(0, 1, &texSrv);
            prevTexSrv = texSrv;
            hasBoundTex = true;
        }
        ctx->DrawIndexedInstanced(batch.indexCount, instCount, batch.startIndex,
                                  static_cast<INT>(batch.baseVertex), instanceOffset);
        instanceOffset += instCount;
        ++stats_.instancedDrawCalls;
    }

    ID3D11ShaderResourceView* nullSrvs[2] = {nullptr, nullptr};
    ctx->VSSetShaderResources(1, 2, nullSrvs);
    ctx->PSSetShaderResources(0, 1, nullSrvs);
}
} // namespace synaptix::render
