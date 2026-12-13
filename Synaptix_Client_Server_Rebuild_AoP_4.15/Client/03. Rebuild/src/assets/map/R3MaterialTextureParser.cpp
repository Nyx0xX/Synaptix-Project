#include "assets/MapFiles.h"

#include "assets/map/MapParserInternal.h"
#include "core/ByteReader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
using detail::FixedString;

namespace
{
core::Result<R3tFile> TryParseR3tLayout(std::span<const std::uint8_t> file, bool hasNameTable)
{
    core::ByteReader reader(file);
    const float version = reader.ReadOr<float>();
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || version < 1.09f || version > 2.0f)
    {
        return core::MakeError("R3T: invalid header or version");
    }

    std::vector<std::string> names(count);
    if (hasNameTable)
    {
        const std::span<const std::uint8_t> table = reader.ReadArrayBytes(count, 128);
        if (reader.Failed())
        {
            return core::MakeError("R3T: name table runs past end of file");
        }
        for (std::uint32_t i = 0; i < count; ++i)
        {
            names[i] = FixedString(table.subspan(static_cast<std::size_t>(i) * 128, 128));
        }
    }

    R3tFile result;
    result.version = version;
    result.hasNameTable = hasNameTable;
    result.entries.reserve(count);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint32_t blobSize = reader.ReadOr<std::uint32_t>();
        const std::size_t offset = reader.Position();
        const std::span<const std::uint8_t> blob = reader.ReadBytes(blobSize);
        if (reader.Failed())
        {
            return core::MakeError(std::format("R3T: texture {} ({} B) runs past end of file", i, blobSize));
        }
        auto dds = InspectDds(blob);
        if (!dds)
        {
            return core::MakeError(std::format("R3T: texture {} invalid DDS: {}", i, dds.GetError().message));
        }
        R3tEntry entry;
        entry.name = std::move(names[i]);
        entry.offset = static_cast<std::uint32_t>(offset);
        entry.size = blobSize;
        entry.dds = dds.Value();
        result.entries.push_back(std::move(entry));
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("R3T: {} trailing bytes after payload", reader.Remaining()));
    }
    return result;
}
} // namespace

core::Result<R3mFile> ParseR3m(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    const float version = reader.ReadOr<float>();
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || std::fabs(version - 1.1f) > 1e-4f)
    {
        return core::MakeError(std::format("R3M: invalid version {:.3f}", version));
    }

    R3mFile r3m;
    r3m.version = version;
    r3m.materials.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        R3mMaterial& mat = r3m.materials[i];
        const std::uint32_t layerCount = reader.ReadOr<std::uint32_t>();
        mat.flags = reader.ReadOr<std::uint32_t>();
        mat.detailSurface = reader.ReadOr<std::int32_t>();
        mat.detailScale = reader.ReadOr<float>();
        const std::span<const std::uint8_t> nameBytes = reader.ReadBytes(128);
        if (reader.Failed() || layerCount > 16)
        {
            return core::MakeError(
                std::format("R3M: material {} header invalid or layerCount {} > 16", i, layerCount));
        }
        mat.name = FixedString(nameBytes);
        const std::span<const std::uint8_t> layerBytes = reader.ReadArrayBytes(layerCount, sizeof(R3mLayer));
        if (reader.Failed())
        {
            return core::MakeError(std::format("R3M: material {} layers run past end of file", i));
        }
        mat.layers.resize(layerCount);
        if (!layerBytes.empty())
        {
            std::memcpy(mat.layers.data(), layerBytes.data(), layerBytes.size());
        }
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("R3M: {} trailing bytes", reader.Remaining()));
    }
    return r3m;
}

R3mLayerAnimSample EvaluateR3mLayerAnim(const R3mLayer& layer, float elapsedSec) noexcept
{
    constexpr float kFixed88 = 1.0f / 256.0f;
    constexpr float kTwoPi = 6.28318530718f;

    R3mLayerAnimSample out{};
    const float t = std::max(0.0f, elapsedSec);

    if ((layer.flags & kR3mLayerUvScrollU) != 0u)
    {
        out.offsetU = std::fmod(t * (static_cast<float>(layer.scrollU) * kFixed88), 1.0f);
    }
    if ((layer.flags & kR3mLayerUvScrollV) != 0u)
    {
        out.offsetV = std::fmod(t * (static_cast<float>(layer.scrollV) * kFixed88), 1.0f);
    }
    if ((layer.flags & kR3mLayerUvRotate) != 0u)
    {
        out.rotationRad = std::fmod(t * (static_cast<float>(layer.rotate) * kFixed88), kTwoPi);
    }
    if ((layer.flags & kR3mLayerUvScale) != 0u)
    {
        const float startScale = static_cast<float>(layer.scaleStart) * kFixed88;
        const float endScale = static_cast<float>(layer.scaleEnd) * kFixed88;
        const float speed = static_cast<float>(layer.scaleSpeed) * kFixed88;
        if (std::fabs(endScale - startScale) > 1e-4f && std::fabs(speed) > 1e-4f)
        {
            const float wave = 0.5f - 0.5f * std::cos(t * speed * kTwoPi);
            out.scale = startScale + (endScale - startScale) * wave;
        }
        else if (std::fabs(startScale) > 1e-4f)
        {
            out.scale = startScale;
        }
    }
    if ((layer.flags & kR3mLayerAniAlphaFlicker) != 0u)
    {
        const float freq = static_cast<float>(layer.alphaFlicker) * kFixed88;
        const float aStart = static_cast<float>((layer.alphaFlickerRange >> 8u) & 0xFFu) / 255.0f;
        const float aEnd = static_cast<float>(layer.alphaFlickerRange & 0xFFu) / 255.0f;
        const float wave = 0.5f - 0.5f * std::cos(t * freq * kTwoPi);
        out.alphaMultiplier = std::clamp(aStart + (aEnd - aStart) * wave, 0.0f, 1.0f);
    }
    if ((layer.flags & kR3mLayerAniTexFrame) != 0u)
    {
        const float frameCountF = static_cast<float>(layer.aniTexFrame) * kFixed88;
        const float speedF = static_cast<float>(layer.aniTexSpeed) * kFixed88;
        const std::uint32_t totalFrames =
            (frameCountF >= 1.0f) ? static_cast<std::uint32_t>(frameCountF) : 1u;
        const float rawFrame = std::max(0.0f, t * std::max(0.0f, speedF));
        out.frameIndex = static_cast<std::uint32_t>(rawFrame) % totalFrames;
    }
    else if ((layer.flags & kR3mLayerTileAniTex) != 0u && layer.tileAniTexNum > 1)
    {
        const float speedF =
            (layer.aniTexSpeed > 0) ? (static_cast<float>(layer.aniTexSpeed) * kFixed88) : 1.0f;
        out.frameIndex =
            static_cast<std::uint32_t>(std::max(0.0f, t * speedF)) % static_cast<std::uint32_t>(layer.tileAniTexNum);
    }
    return out;
}

std::span<const std::uint8_t> R3tFile::Slice(std::span<const std::uint8_t> file, std::size_t index) const noexcept
{
    if (index >= entries.size())
    {
        return {};
    }
    const R3tEntry& entry = entries[index];
    if (static_cast<std::size_t>(entry.offset) + entry.size > file.size())
    {
        return {};
    }
    return file.subspan(entry.offset, entry.size);
}

core::Result<R3tFile> ParseR3t(std::span<const std::uint8_t> file, R3tPackageMode mode)
{
    if (file.empty())
    {
        return core::MakeError(std::string(kEmptyR3tError));
    }
    if (mode == R3tPackageMode::Named)
    {
        return TryParseR3tLayout(file, true);
    }
    if (mode == R3tPackageMode::Lightmap)
    {
        return TryParseR3tLayout(file, false);
    }
    auto named = TryParseR3tLayout(file, true);
    if (named)
    {
        return named;
    }
    auto lightmap = TryParseR3tLayout(file, false);
    if (lightmap)
    {
        return lightmap;
    }
    return core::MakeError(std::format("R3T: neither named ({}) nor lightmap ({}) layout succeeded",
                                       named.GetError().message, lightmap.GetError().message));
}

core::Result<R3xFile> ParseR3x(std::span<const std::uint8_t> file)
{
    if (file.size() != kR3xSizeShort && file.size() != kR3xSizeFull)
    {
        return core::MakeError(std::format("R3X: unexpected file size {} (expected {} or {})", file.size(),
                                           kR3xSizeShort, kR3xSizeFull));
    }
    core::ByteReader reader(file);
    R3xFile r3x;
    r3x.version = reader.ReadOr<float>();
    if (std::fabs(r3x.version - 1.1f) > 1e-4f)
    {
        return core::MakeError(std::format("R3X: invalid version {:.3f}", r3x.version));
    }
    r3x.flag = reader.ReadOr<std::uint32_t>();
    r3x.fogStart = reader.ReadOr<float>();
    r3x.fogEnd = reader.ReadOr<float>();
    r3x.fogColor = reader.ReadOr<std::uint32_t>();
    r3x.fogStart2 = reader.ReadOr<float>();
    r3x.fogEnd2 = reader.ReadOr<float>();
    r3x.fogColor2 = reader.ReadOr<std::uint32_t>();
    (void)reader.Read(r3x.bbMin2);
    (void)reader.Read(r3x.bbMax2);
    (void)reader.Read(r3x.lensFlareScale);
    r3x.lensTexName = FixedString(reader.ReadBytes(128));
    (void)reader.Read(r3x.lensFlarePos);
    r3x.envEntityName = FixedString(reader.ReadBytes(128));
    r3x.envId = reader.ReadOr<std::uint32_t>();
    if (reader.Failed())
    {
        return core::MakeError("R3X: truncated fields");
    }
    r3x.fileSize = file.size();
    return r3x;
}

} // namespace synaptix::assets
