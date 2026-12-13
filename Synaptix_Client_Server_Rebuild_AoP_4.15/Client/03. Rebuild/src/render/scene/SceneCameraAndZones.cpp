#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render::scene_detail
{
std::string ToLowerAscii(std::string_view text)
{
    std::string out(text);
    for (char& ch : out)
    {
        if (ch >= 'A' && ch <= 'Z')
        {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

std::string StemLower(std::string_view text)
{
    std::string normalized;
    normalized.reserve(text.size());
    for (char c : text)
    {
        normalized.push_back(c == '\\' ? '/' : c);
    }
    const std::size_t slash = normalized.find_last_of('/');
    std::string_view file = (slash == std::string_view::npos) ? std::string_view(normalized) : std::string_view(normalized).substr(slash + 1);
    const std::size_t dot = file.find_last_of('.');
    if (dot != std::string_view::npos)
    {
        file = file.substr(0, dot);
    }
    return ToLowerAscii(file);
}

bool ContainsAsciiICase(std::string_view haystack, std::string_view needle)
{
    const std::string h = ToLowerAscii(haystack);
    const std::string n = ToLowerAscii(needle);
    return h.find(n) != std::string::npos;
}

std::optional<fs::path> FindFileCaseInsensitive(const fs::path& dir, std::string_view filename)
{
    std::error_code ec;
    const fs::path direct = dir / fs::path(filename);
    if (fs::is_regular_file(direct, ec))
    {
        return direct;
    }
    if (!fs::is_directory(dir, ec))
    {
        return std::nullopt;
    }
    const std::string target = ToLowerAscii(filename);
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
    {
        if (!entry.is_regular_file(ec))
        {
            continue;
        }
        if (ToLowerAscii(entry.path().filename().string()) == target)
        {
            return entry.path();
        }
    }
    return std::nullopt;
}

std::optional<CpuTexture> DecodeDdsToCpu(std::span<const std::uint8_t> rawBytes)
{
    auto inspected = assets::InspectDds(rawBytes);
    if (!inspected)
    {
        return std::nullopt;
    }
    const assets::DdsInfo& info = inspected.Value();
    if (info.width == 0 || info.height == 0 || info.dataOffset >= rawBytes.size())
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> unlockedBuffer;
    std::span<const std::uint8_t> bytes = rawBytes;
    if (info.wasLocked)
    {
        unlockedBuffer = assets::UnlockedCopy(rawBytes);
        bytes = unlockedBuffer;
    }
    const std::span<const std::uint8_t> mip0Src = bytes.subspan(info.dataOffset);

    CpuTexture out;
    out.width = info.width;
    out.height = info.height;

    const std::uint32_t mipTotal = (std::max)(1u, info.mipCount);
    std::size_t offset = 0;

    if (info.fourCC != 0)
    {
        sr::PixelFormat pf = sr::PixelFormat::Unknown;
        DXGI_FORMAT dxgi = DXGI_FORMAT_UNKNOWN;
        if (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '1'))
        {
            pf = sr::PixelFormat::BC1_UNORM;
            dxgi = DXGI_FORMAT_BC1_UNORM;
        }
        else if (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '3'))
        {
            pf = sr::PixelFormat::BC2_UNORM;
            dxgi = DXGI_FORMAT_BC2_UNORM;
        }
        else if (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '5'))
        {
            pf = sr::PixelFormat::BC3_UNORM;
            dxgi = DXGI_FORMAT_BC3_UNORM;
        }
        if (dxgi == DXGI_FORMAT_UNKNOWN || (info.width % 4u) != 0 || (info.height % 4u) != 0)
        {
            return std::nullopt;
        }
        out.format = dxgi;
        for (std::uint32_t m = 0; m < mipTotal; ++m)
        {
            const std::uint32_t mw = (std::max)(1u, info.width >> m);
            const std::uint32_t mh = (std::max)(1u, info.height >> m);
            const std::uint32_t pitch = sr::ComputeSourceRowPitch(pf, mw);
            const std::uint32_t slice = sr::ComputeSourceSliceSize(pf, mw, mh);
            if (offset + slice > mip0Src.size())
            {
                if (m == 0u)
                {
                    return std::nullopt;
                }
                break;
            }
            CpuMipLevel mip{};
            mip.width = mw;
            mip.height = mh;
            mip.rowPitch = pitch;
            mip.pixels.assign(mip0Src.begin() + offset, mip0Src.begin() + offset + slice);
            out.mips.push_back(std::move(mip));
            offset += slice;
        }
    }
    else if (info.rgbBitCount == 16)
    {
        sr::PixelFormat pf = sr::PixelFormat::B5G5R5X1_UNORM;
        if (info.gMask == 0x07E0u)
        {
            pf = sr::PixelFormat::B5G6R5_UNORM;
        }
        else if (info.aMask == 0xF000u)
        {
            pf = sr::PixelFormat::B4G4R4A4_UNORM;
        }
        else if (info.aMask == 0x8000u)
        {
            pf = sr::PixelFormat::B5G5R5A1_UNORM;
        }
        out.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        for (std::uint32_t m = 0; m < mipTotal; ++m)
        {
            const std::uint32_t mw = (std::max)(1u, info.width >> m);
            const std::uint32_t mh = (std::max)(1u, info.height >> m);
            const std::uint32_t srcPitch = mw * 2u;
            const std::size_t srcBytes = static_cast<std::size_t>(srcPitch) * mh;
            if (offset + srcBytes > mip0Src.size())
            {
                if (m == 0u)
                {
                    return std::nullopt;
                }
                break;
            }
            CpuMipLevel mip{};
            mip.width = mw;
            mip.height = mh;
            if (!sr::UnpackSourceRowsToBgra8(pf, mip0Src.data() + offset, srcPitch, mw, mh, mip.pixels, mip.rowPitch))
            {
                if (m == 0u)
                {
                    return std::nullopt;
                }
                break;
            }
            out.mips.push_back(std::move(mip));
            offset += srcBytes;
        }
    }
    else if (info.rgbBitCount == 24)
    {
        out.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        for (std::uint32_t m = 0; m < mipTotal; ++m)
        {
            const std::uint32_t mw = (std::max)(1u, info.width >> m);
            const std::uint32_t mh = (std::max)(1u, info.height >> m);
            const std::size_t pixelCount = static_cast<std::size_t>(mw) * mh;
            const std::size_t srcBytes = pixelCount * 3u;
            if (offset + srcBytes > mip0Src.size())
            {
                if (m == 0u)
                {
                    return std::nullopt;
                }
                break;
            }
            CpuMipLevel mip{};
            mip.width = mw;
            mip.height = mh;
            mip.rowPitch = mw * 4u;
            mip.pixels.resize(static_cast<std::size_t>(mip.rowPitch) * mh);
            const std::uint8_t* src = mip0Src.data() + offset;
            for (std::size_t i = 0; i < pixelCount; ++i)
            {
                mip.pixels[i * 4 + 0] = src[i * 3 + 0];
                mip.pixels[i * 4 + 1] = src[i * 3 + 1];
                mip.pixels[i * 4 + 2] = src[i * 3 + 2];
                mip.pixels[i * 4 + 3] = 255u;
            }
            out.mips.push_back(std::move(mip));
            offset += srcBytes;
        }
    }
    else if (info.rgbBitCount == 32)
    {
        out.format = (info.rMask == 0x000000FFu) ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        for (std::uint32_t m = 0; m < mipTotal; ++m)
        {
            const std::uint32_t mw = (std::max)(1u, info.width >> m);
            const std::uint32_t mh = (std::max)(1u, info.height >> m);
            const std::size_t srcBytes = static_cast<std::size_t>(mw) * mh * 4u;
            if (offset + srcBytes > mip0Src.size())
            {
                if (m == 0u)
                {
                    return std::nullopt;
                }
                break;
            }
            CpuMipLevel mip{};
            mip.width = mw;
            mip.height = mh;
            mip.rowPitch = mw * 4u;
            mip.pixels.assign(mip0Src.begin() + offset, mip0Src.begin() + offset + srcBytes);
            if (info.aMask == 0)
            {
                for (std::size_t i = 3; i < mip.pixels.size(); i += 4)
                {
                    mip.pixels[i] = 255u;
                }
            }
            out.mips.push_back(std::move(mip));
            offset += srcBytes;
        }
    }
    else
    {
        return std::nullopt;
    }

    if (out.mips.empty())
    {
        return std::nullopt;
    }
    out.pixels = out.mips[0].pixels;
    out.rowPitch = out.mips[0].rowPitch;
    return out;
}

CpuTexture MakeSolidTexture(std::uint8_t b, std::uint8_t g, std::uint8_t r, std::uint8_t a)
{
    CpuTexture t;
    t.width = 1;
    t.height = 1;
    t.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    t.rowPitch = 4;
    t.pixels = {b, g, r, a};
    t.mips.push_back(CpuMipLevel{1u, 1u, 4u, t.pixels});
    return t;
}

core::Result<fs::path> ResolveBspPath(const fs::path& clientRoot, std::string_view spec)
{
    std::error_code ec;
    const fs::path raw(spec);
    if (fs::is_regular_file(raw, ec))
    {
        return raw;
    }
    const fs::path underRoot = clientRoot / raw;
    if (fs::is_regular_file(underRoot, ec))
    {
        return underRoot;
    }
    const fs::path byName = clientRoot / "Map" / spec / (std::string(spec) + ".bsp");
    if (auto found = FindFileCaseInsensitive(byName.parent_path(), byName.filename().string()))
    {
        return *found;
    }
    return core::MakeError(std::format("AssetPreviewScene: cannot locate .bsp '{}'", spec));
}
} // namespace synaptix::render::scene_detail

namespace synaptix::render
{
using namespace scene_detail;

void AssetPreviewScene::Impl::ClearCharacter() noexcept
{
    charVertices.clear();
    charIndices.clear();
    charBatches.clear();
    charMeshCount = 0;
    charTexCount = 0;
    charWorldOffset = {};
    hasCharacter = false;
}

core::Vec3 AssetPreviewScene::Impl::ComputeMapGroundPoint() const noexcept
{
    // Intersect vertical downward ray at map focus center to place character on interior floor (not roof dome).
    const float cx = mapFocusCenter.x;
    const float cz = mapFocusCenter.z;
    float bestFloorY = -(std::numeric_limits<float>::infinity)();
    float minHitY = +(std::numeric_limits<float>::infinity)();
    for (std::size_t i = 0; i + 2 < mapIndices.size(); i += 3)
    {
        const PreviewVertex& a = mapVertices[mapIndices[i]];
        const PreviewVertex& b = mapVertices[mapIndices[i + 1]];
        const PreviewVertex& c = mapVertices[mapIndices[i + 2]];
        const float minX = (std::min)({a.px, b.px, c.px});
        const float maxX = (std::max)({a.px, b.px, c.px});
        const float minZ = (std::min)({a.pz, b.pz, c.pz});
        const float maxZ = (std::max)({a.pz, b.pz, c.pz});
        if (cx < minX || cx > maxX || cz < minZ || cz > maxZ)
        {
            continue;
        }
        const float det = (b.pz - c.pz) * (a.px - c.px) + (c.px - b.px) * (a.pz - c.pz);
        if (std::abs(det) < 1e-6f)
        {
            continue;
        }
        const float w0 = ((b.pz - c.pz) * (cx - c.px) + (c.px - b.px) * (cz - c.pz)) / det;
        const float w1 = ((c.pz - a.pz) * (cx - c.px) + (a.px - c.px) * (cz - c.pz)) / det;
        const float w2 = 1.0f - w0 - w1;
        if (w0 >= -1e-4f && w1 >= -1e-4f && w2 >= -1e-4f)
        {
            const float y = w0 * a.py + w1 * b.py + w2 * c.py;
            if (y <= mapFocusCenter.y && y > bestFloorY)
            {
                bestFloorY = y;
            }
            if (y < minHitY)
            {
                minHitY = y;
            }
        }
    }
    float groundY = mapFocusCenter.y;
    if (std::isfinite(bestFloorY))
    {
        groundY = bestFloorY;
    }
    else if (std::isfinite(minHitY))
    {
        groundY = minHitY;
    }
    return {cx, groundY, cz};
}

void AssetPreviewScene::Impl::UpdateCombinedPlacement()
{
    if (!hasMap || !hasCharacter)
    {
        charWorldOffset = {};
        return;
    }
    const core::Vec3 ground = ComputeMapGroundPoint();
    charWorldOffset = {ground.x, ground.y - charMin.y, ground.z};
}

core::Vec3 AssetPreviewScene::MapGroundFocusPoint() const noexcept
{
    return impl_->hasMap ? impl_->ComputeMapGroundPoint() : core::Vec3{};
}

core::Result<void> AssetPreviewScene::LoadCameraTrack(const fs::path& camPath)
{
    auto mapped = core::MappedFile::Open(camPath);
    if (!mapped)
    {
        return mapped.GetError();
    }
    auto parsed = assets::ParseCam(mapped.Value().Bytes());
    if (!parsed)
    {
        return parsed.GetError();
    }
    impl_->camFile = std::move(parsed).TakeValue();
    return {};
}

bool AssetPreviewScene::HasCameraTrack() const noexcept
{
    return !impl_->camFile.cameras.empty();
}

std::uint32_t AssetPreviewScene::CameraTrackCount() const noexcept
{
    return static_cast<std::uint32_t>(impl_->camFile.cameras.size());
}

std::optional<std::size_t> AssetPreviewScene::FindCameraTrackIndex(std::string_view name) const noexcept
{
    if (impl_->camFile.cameras.empty() || name.empty())
    {
        return std::nullopt;
    }
    const std::string target = ToLowerAscii(name);
    for (std::size_t i = 0; i < impl_->camFile.cameras.size(); ++i)
    {
        if (ToLowerAscii(impl_->camFile.cameras[i].name) == target)
        {
            return i;
        }
    }
    for (std::size_t i = 0; i < impl_->camFile.cameras.size(); ++i)
    {
        const std::string camName = ToLowerAscii(impl_->camFile.cameras[i].name);
        if (camName.size() >= target.size() && camName.compare(0, target.size(), target) == 0)
        {
            return i;
        }
    }
    return std::nullopt;
}

bool AssetPreviewScene::EvaluateCameraTrack(double elapsedSeconds, float aspect, core::Mat4& outViewProj,
                                            core::Vec3& outEye, std::size_t cameraIndex) const noexcept
{
    core::Vec3 unusedForward{};
    return EvaluateCameraTrackWithForward(elapsedSeconds, aspect, outViewProj, outEye, unusedForward, cameraIndex,
                                          false);
}

bool AssetPreviewScene::EvaluateCameraTrackWithForward(double elapsedSeconds, float aspect, core::Mat4& outViewProj,
                                                       core::Vec3& outEye, core::Vec3& outForward,
                                                       std::size_t cameraIndex,
                                                       bool freezeAtStartFrame) const noexcept
{
    if (impl_->camFile.cameras.empty())
    {
        return false;
    }
    const assets::CamTrack& cam = impl_->camFile.cameras[cameraIndex % impl_->camFile.cameras.size()];
    if (cam.nodes.empty())
    {
        return false;
    }

    const float startF = static_cast<float>(impl_->camFile.startFrame);
    float frame30 = startF;
    if (!freezeAtStartFrame)
    {
        frame30 = static_cast<float>((std::max)(0.0, elapsedSeconds)) * 30.0f;
        const float endF = static_cast<float>(impl_->camFile.endFrame);
        const float span = endF - startF;
        if (span > 1e-3f)
        {
            frame30 = startF + std::fmod(frame30, span);
        }
    }

    core::Mat4 world = IdentityMat();
    for (const assets::CamNode& node : cam.nodes)
    {
        AnimatedTrackNode tn{};
        tn.frames = static_cast<std::int32_t>(impl_->camFile.endFrame);
        tn.pos = {node.pos.x, node.pos.y, node.pos.z};
        tn.quat = node.quat;
        tn.posKeys = node.posKeys;
        tn.rotKeys = node.rotKeys;
        const core::Mat4 nodeMat = EvaluateSingleAniNode(tn, frame30);
        world = core::Multiply(nodeMat, world);
    }

    world = SwapMaxColumns1And2(world);
    outEye = {world.m[12], world.m[13], world.m[14]};
    core::Mat4 viewMat{};
    if (!InvertMatrix(world, viewMat))
    {
        return false;
    }
    viewMat.m[2] = -viewMat.m[2];
    viewMat.m[6] = -viewMat.m[6];
    viewMat.m[10] = -viewMat.m[10];
    viewMat.m[14] = -viewMat.m[14];

    const float fwdLenSq = viewMat.m[2] * viewMat.m[2] + viewMat.m[6] * viewMat.m[6] + viewMat.m[10] * viewMat.m[10];
    if (fwdLenSq > 1.0e-8f)
    {
        const float invLen = 1.0f / std::sqrt(fwdLenSq);
        outForward = {viewMat.m[2] * invLen, viewMat.m[6] * invLen, viewMat.m[10] * invLen};
    }
    else
    {
        outForward = {0.0f, 0.0f, 1.0f};
    }

    const float safeAspect = (aspect > 0.05f) ? aspect : (16.0f / 9.0f);
    const float fov = ((cam.fov > 0.05f && cam.fov < 3.05f) ? cam.fov : 0.95f) * 0.788f;
    const float zFar = (std::max)(20000.0f, impl_->mapFocusRadius * 12.0f);
    outViewProj = core::Multiply(viewMat, core::PerspectiveFovLH(fov, safeAspect, 2.0f, zFar));
    return true;
}

void AssetPreviewScene::SetDynamicPointLights(std::span<const DynamicPointLight> lights) noexcept
{
    const std::size_t count = (std::min)(lights.size(), kMaxDynamicPointLights);
    impl_->dynamicLightCount = static_cast<std::uint32_t>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        impl_->dynamicLights[i] = lights[i];
    }
    impl_->pointLightsDirty = true;
}

void AssetPreviewScene::SetElapsedSeconds(float seconds) noexcept
{
    impl_->elapsedSeconds = seconds;
}

void AssetPreviewScene::SetMapHelpers(assets::MapHelperSpt helpers)
{
    impl_->mapHelpers = std::move(helpers);
    impl_->inInteriorZone = false;
}

void AssetPreviewScene::UpdateMapHelperZone(const core::Vec3& playerPos, float dtSeconds) noexcept
{
    bool insideInterior = false;
    bool foundFogZone = false;
    std::array<float, 3> targetRgb = impl_->baseFogRgb;
    float targetStart = impl_->baseFogStart;
    float targetEnd = impl_->baseFogEnd;

    for (const assets::MapHelperRecord& rec : impl_->mapHelpers.records)
    {
        if (!rec.ContainsPoint(playerPos))
        {
            continue;
        }
        if ((rec.flags & assets::kMapHelperInterior) != 0u)
        {
            insideInterior = true;
        }
        if (!foundFogZone && (rec.flags & assets::kMapHelperFogColor) != 0u)
        {
            foundFogZone = true;
            targetRgb = {
                static_cast<float>((rec.fogColor >> 16) & 0xFFu) / 255.0f,
                static_cast<float>((rec.fogColor >> 8) & 0xFFu) / 255.0f,
                static_cast<float>(rec.fogColor & 0xFFu) / 255.0f,
            };
            targetStart = (rec.fogEnd > rec.fogStart && rec.fogStart >= 0.0f) ? rec.fogStart : impl_->baseFogStart;
            targetEnd = (rec.fogEnd > targetStart + 10.0f) ? rec.fogEnd : impl_->baseFogEnd;
        }
    }

    impl_->inInteriorZone = insideInterior;
    if (!foundFogZone && !impl_->hasBaseFog)
    {
        return;
    }
    impl_->hasFog = true;

    const float alpha = (dtSeconds > 0.0f) ? std::clamp(dtSeconds * 2.5f, 0.0f, 1.0f) : 0.0f;
    if (alpha <= 0.0f)
    {
        return;
    }

    for (std::size_t c = 0; c < 3; ++c)
    {
        impl_->fogRgb[c] += (targetRgb[c] - impl_->fogRgb[c]) * alpha;
    }
    impl_->fogStart += (targetStart - impl_->fogStart) * alpha;
    if (std::abs(impl_->fogStart - targetStart) < 2.0f)
    {
        impl_->fogStart = targetStart;
    }
    impl_->fogEnd += (targetEnd - impl_->fogEnd) * alpha;
    if (std::abs(impl_->fogEnd - targetEnd) < 2.0f)
    {
        impl_->fogEnd = targetEnd;
    }
}

void AssetPreviewScene::Impl::SortMapBatchesForStateOrder()
{
    const std::size_t count = mapBatches.size();
    if (count <= 1u)
    {
        return;
    }
    std::vector<std::uint32_t> order(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        order[i] = static_cast<std::uint32_t>(i);
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](std::uint32_t ia, std::uint32_t ib)
                     {
                         const DrawBatch& a = mapBatches[ia];
                         const DrawBatch& b = mapBatches[ib];
                         if (a.transparent != b.transparent) return !a.transparent;
                         if (a.anim.isOverlayLayer != b.anim.isOverlayLayer) return !a.anim.isOverlayLayer;
                         const bool aCb = a.anim.NeedsMaterialCb();
                         const bool bCb = b.anim.NeedsMaterialCb();
                         if (aCb != bCb) return !aCb;
                         const std::uint32_t aBlend = a.anim.alphaType & 0x0Fu;
                         const std::uint32_t bBlend = b.anim.alphaType & 0x0Fu;
                         if (aBlend != bBlend) return aBlend < bBlend;
                         if (a.diffuseTex != b.diffuseTex) return a.diffuseTex < b.diffuseTex;
                         return a.lightmapTex < b.lightmapTex;
                     });
    std::vector<DrawBatch> sorted;
    sorted.reserve(count);
    std::vector<std::uint32_t> oldToNew(count, 0u);
    for (std::size_t newIdx = 0; newIdx < count; ++newIdx)
    {
        oldToNew[order[newIdx]] = static_cast<std::uint32_t>(newIdx);
        sorted.push_back(mapBatches[order[newIdx]]);
    }
    mapBatches.swap(sorted);
    for (auto& vec : bspMatGroupToBatches)
    {
        for (std::uint32_t& bIdx : vec)
        {
            if (bIdx < count)
            {
                bIdx = oldToNew[bIdx];
            }
        }
    }
}

const EnvironmentTintResult& AssetPreviewScene::Impl::GetCachedEnvTint() noexcept
{
    const bool effInterior = envLighting.inInterior || inInteriorZone;
    if (!hasCachedEnvTint || cachedEffectiveInterior != effInterior ||
        cachedEnvLighting.enabled != envLighting.enabled ||
        cachedEnvLighting.dayPhase != envLighting.dayPhase ||
        cachedEnvLighting.weatherIntensity != envLighting.weatherIntensity ||
        cachedEnvLighting.weather != envLighting.weather ||
        cachedEnvLighting.inInterior != envLighting.inInterior)
    {
        EnvironmentLightingState effectiveEnv = envLighting;
        effectiveEnv.inInterior = effInterior;
        cachedEnvLighting = envLighting;
        cachedEffectiveInterior = effInterior;
        cachedEnvTint = ComputeEnvironmentTint(effectiveEnv);
        if (hasSkyAtmosphere && skyAtmosphere.enabled && !effInterior)
        {
            const SkyHemisphereResult sky = ComputeSkyHemisphereAndAmbient(skyAtmosphere);
            cachedEnvTint.sunDir = sky.sunDirection;
            cachedEnvTint.sunTint = sky.sunColor;
            cachedEnvTint.ambientTint = {0.5f * cachedEnvTint.ambientTint.x + 0.5f * sky.hemisphereAmbient.x,
                                         0.5f * cachedEnvTint.ambientTint.y + 0.5f * sky.hemisphereAmbient.y,
                                         0.5f * cachedEnvTint.ambientTint.z + 0.5f * sky.hemisphereAmbient.z};
            cachedEnvTint.skyTint = sky.hemisphereAmbient;
            cachedEnvTint.fogTint = sky.fogColor;
        }
        hasCachedEnvTint = true;
    }
    return cachedEnvTint;
}

void AssetPreviewScene::SetEnvironmentLighting(const EnvironmentLightingState& state) noexcept
{
    impl_->envLighting = state;
    impl_->hasCachedEnvTint = false;
}

void AssetPreviewScene::SetSkyAtmosphereParams(const SkyAtmosphereParams& params) noexcept
{
    impl_->skyAtmosphere = params;
    impl_->hasSkyAtmosphere = true;
    impl_->hasCachedEnvTint = false;
}

SkyHemisphereResult AssetPreviewScene::SkyAtmosphereResult() const noexcept
{
    SkyAtmosphereParams p = impl_->skyAtmosphere;
    if (!impl_->hasSkyAtmosphere)
    {
        p.enabled = impl_->envLighting.enabled;
        p.dayTimeHours = (impl_->envLighting.dayPhase - std::floor(impl_->envLighting.dayPhase)) * 24.0f;
    }
    return ComputeSkyHemisphereAndAmbient(p);
}

EnvironmentLightingState AssetPreviewScene::EnvironmentLighting() const noexcept
{
    return impl_->envLighting;
}

std::uint32_t AssetPreviewScene::MapHelperCount() const noexcept
{
    return static_cast<std::uint32_t>(impl_->mapHelpers.records.size());
}

bool AssetPreviewScene::IsInsideInteriorZone() const noexcept
{
    return impl_->inInteriorZone;
}

void AssetPreviewScene::SetFrustumCullingEnabled(bool enabled) noexcept
{
    impl_->frustumCullingEnabled = enabled;
}

bool AssetPreviewScene::IsFrustumCullingEnabled() const noexcept
{
    return impl_->frustumCullingEnabled;
}

std::uint32_t AssetPreviewScene::ActivePointLightCount() const noexcept
{
    return impl_->dynamicLightCount;
}

PreviewSceneStats AssetPreviewScene::Stats() const noexcept
{
    PreviewSceneStats stats;
    stats.mapVertices = static_cast<std::uint32_t>(impl_->mapVertices.size());
    stats.mapIndices = static_cast<std::uint32_t>(impl_->mapIndices.size());
    stats.mapDiffuseTextures = impl_->mapDiffuseCount;
    stats.mapLightmapTextures = impl_->mapLightmapCount;
    stats.characterMeshes = impl_->charMeshCount;
    stats.characterVertices = static_cast<std::uint32_t>(impl_->charVertices.size());
    stats.characterIndices = static_cast<std::uint32_t>(impl_->charIndices.size());
    stats.characterTextures = impl_->charTexCount;
    stats.ebpPropsLoaded = impl_->ebpPropsLoaded;
    stats.skyboxVertices = static_cast<std::uint32_t>(impl_->skyVertices.size());
    stats.animatedMaterialBatches = impl_->animatedMaterialCount;
    stats.multiLayerOverlayBatches = impl_->overlayBatchCount;
    std::uint32_t animObjCount = 0;
    for (const AnimatedR3eDraw& ad : impl_->animDraws)
    {
        if (!ad.batch.anim.isOverlayLayer)
        {
            ++animObjCount;
        }
    }
    stats.animatedR3eObjects = animObjCount;
    stats.cameraTrackCount = static_cast<std::uint32_t>(impl_->camFile.cameras.size());
    stats.mapHelperCount = static_cast<std::uint32_t>(impl_->mapHelpers.records.size());
    stats.visibleDrawBatches = impl_->lastVisibleDrawBatches;
    stats.culledDrawBatches = impl_->lastCulledDrawBatches;
    stats.visibleBspLeaves = impl_->lastVisibleBspLeaves;
    stats.effectR3eDraws = impl_->lastEffectR3eDraws;
    stats.activePointLights = impl_->dynamicLightCount;
    stats.inInteriorZone = impl_->inInteriorZone;
    stats.hasFog = impl_->hasFog;
    stats.fogR = impl_->fogRgb[0];
    stats.fogG = impl_->fogRgb[1];
    stats.fogB = impl_->fogRgb[2];
    stats.fogStart = impl_->fogStart;
    stats.fogEnd = impl_->fogEnd;
    stats.hasMap = impl_->hasMap;
    stats.hasCharacter = impl_->hasCharacter;
    return stats;
}

std::uint32_t EvaluateRayleighMieSkySample(const core::Vec3& viewRay, const SkyAtmosphereParams& params) noexcept
{
    // 1:1 CR3Sky atmospheric single-scattering formula (sub_89AC00, RF_Online_415.bin.c:713345-713650).
    constexpr float kPi = 3.14159265f;
    constexpr float kInvLn2 = 1.44269504f; // 1.0 / log(2.0)

    const float lenSq = viewRay.x * viewRay.x + viewRay.y * viewRay.y + viewRay.z * viewRay.z;
    const core::Vec3 dir = (lenSq > 1.0e-6f)
                               ? core::Vec3{viewRay.x / std::sqrt(lenSq), viewRay.y / std::sqrt(lenSq),
                                            viewRay.z / std::sqrt(lenSq)}
                               : core::Vec3{0.0f, 1.0f, 0.0f};

    const float wrappedHour = std::fmod((std::max)(0.0f, params.dayTimeHours), 24.0f);
    const float sunPhase = std::clamp((wrappedHour - 6.0f) / 13.0f, 0.0f, 1.0f);
    const float sunElevSin = std::sin(sunPhase * kPi);
    const core::Vec3 sunDirRaw{-0.55f * std::cos(sunPhase * kPi), -(0.12f + 0.85f * sunElevSin), 0.45f};
    const float sunLen = std::sqrt(sunDirRaw.x * sunDirRaw.x + sunDirRaw.y * sunDirRaw.y + sunDirRaw.z * sunDirRaw.z);
    const core::Vec3 toSun{-sunDirRaw.x / sunLen, -sunDirRaw.y / sunLen, -sunDirRaw.z / sunLen};

    const float betaR[3] = {0.0058f * params.betaRayleighScale, 0.0135f * params.betaRayleighScale,
                            0.0331f * params.betaRayleighScale};
    const float betaM = 0.0210f * params.betaMieScale;
    const float g = std::clamp(params.mieAnisotropyG, -0.92f, 0.92f);
    const float g2 = g * g;

    const float cosTheta = std::clamp(dir.x * toSun.x + dir.y * toSun.y + dir.z * toSun.z, -1.0f, 1.0f);
    const float rayleighPhase = 0.75f * (1.0f + cosTheta * cosTheta);
    const float mieDenom = (std::max)(1.0e-3f, 1.0f + g2 - 2.0f * g * cosTheta);
    const float miePhase = ((1.0f - g2) / (mieDenom * std::sqrt(mieDenom)));

    // Optical path length through atmosphere layer (sub_89AC00 pow(2.0, -dist * (betaR + betaM) / ln2))
    const float opticalDepth = 18.0f / (0.18f + (std::max)(0.04f, std::abs(dir.y)));
    const float solarWeight = 0.25f + 0.75f * sunElevSin;
    float rgb[3]{};
    for (int ch = 0; ch < 3; ++ch)
    {
        const float betaTotal = (std::max)(1.0e-5f, betaR[ch] + betaM);
        const float trans = std::pow(2.0f, -opticalDepth * betaTotal * kInvLn2);
        const float scatterR = betaR[ch] * 0.22f * rayleighPhase;
        const float scatterM = betaM * 0.065f * miePhase;
        const float inScatter = ((scatterR + scatterM) / betaTotal) * (1.0f - trans);
        const float sunBloom = (ch == 0 ? 1.02f : (ch == 1 ? 0.94f : 0.84f)) * params.exposure * solarWeight;
        rgb[ch] = std::clamp(inScatter * sunBloom + (ch == 2 ? 0.09f : 0.04f) * (1.0f - solarWeight), 0.0f, 1.0f);
    }
    const std::uint32_t r8 = static_cast<std::uint32_t>(rgb[0] * 255.0f) & 0xFFu;
    const std::uint32_t g8 = static_cast<std::uint32_t>(rgb[1] * 255.0f) & 0xFFu;
    const std::uint32_t b8 = static_cast<std::uint32_t>(rgb[2] * 255.0f) & 0xFFu;
    return 0xFF000000u | (r8 << 16u) | (g8 << 8u) | b8;
}

SkyHemisphereResult ComputeSkyHemisphereAndAmbient(const SkyAtmosphereParams& params) noexcept
{
    // 1:1 sub_89AC00 + sub_8B3270 + sub_8B3620: evaluate 17x17 upper hemisphere grid and integrate ambient/fog.
    SkyHemisphereResult out{};
    constexpr float kPi = 3.14159265f;
    const float wrappedHour = std::fmod((std::max)(0.0f, params.dayTimeHours), 24.0f);
    const float sunPhase = std::clamp((wrappedHour - 6.0f) / 13.0f, 0.0f, 1.0f);
    const float elev = std::sin(sunPhase * kPi);
    const core::Vec3 rawSun{-0.55f * std::cos(sunPhase * kPi), -(0.12f + 0.85f * elev), 0.45f};
    const float sunLen = std::sqrt(rawSun.x * rawSun.x + rawSun.y * rawSun.y + rawSun.z * rawSun.z);
    out.sunDirection = {rawSun.x / sunLen, rawSun.y / sunLen, rawSun.z / sunLen};

    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;
    double horzR = 0.0;
    double horzG = 0.0;
    double horzB = 0.0;
    int horzSamples = 0;

    for (int gy = 0; gy < 17; ++gy)
    {
        const float fy = static_cast<float>(gy - 8) / 8.0f;
        for (int gx = 0; gx < 17; ++gx)
        {
            const float fx = static_cast<float>(gx - 8) / 8.0f;
            const float r2 = fx * fx + fy * fy;
            const float upY = (r2 < 1.0f) ? std::sqrt(1.0f - r2) : 0.04f;
            const core::Vec3 ray{fx, upY, fy};
            const std::uint32_t argb = EvaluateRayleighMieSkySample(ray, params);
            out.hemisphereLutArgb[static_cast<std::size_t>(gy) * 17u + static_cast<std::size_t>(gx)] = argb;
            const float r = static_cast<float>((argb >> 16u) & 0xFFu) / 255.0f;
            const float g = static_cast<float>((argb >> 8u) & 0xFFu) / 255.0f;
            const float b = static_cast<float>(argb & 0xFFu) / 255.0f;
            sumR += r;
            sumG += g;
            sumB += b;
            if (r2 >= 0.72f)
            {
                horzR += r;
                horzG += g;
                horzB += b;
                ++horzSamples;
            }
        }
    }

    constexpr double kInvTotal = 1.0 / 289.0;
    out.hemisphereAmbient = {static_cast<float>(sumR * kInvTotal), static_cast<float>(sumG * kInvTotal),
                             static_cast<float>(sumB * kInvTotal)};
    const double invHorz = (horzSamples > 0) ? (1.0 / static_cast<double>(horzSamples)) : kInvTotal;
    out.fogColor = {static_cast<float>(horzR * invHorz), static_cast<float>(horzG * invHorz),
                    static_cast<float>(horzB * invHorz)};
    const float warmth = 0.45f + 0.55f * elev;
    out.sunColor = {std::clamp(0.68f + 0.36f * warmth, 0.0f, 1.15f),
                    std::clamp(0.56f + 0.44f * warmth, 0.0f, 1.10f),
                    std::clamp(0.46f + 0.48f * elev, 0.0f, 1.05f)};
    return out;
}
} // namespace synaptix::render
