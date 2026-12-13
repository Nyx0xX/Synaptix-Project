#include "assets/MiscAssets.h"

#include "assets/DdsFile.h"
#include "core/ByteReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
namespace
{
std::optional<std::size_t> MinimumSprPixelBytes(std::uint32_t format, std::uint32_t width, std::uint32_t height) noexcept
{
    std::size_t pixels = 0;
    if (!core::CheckedMul(width, height, pixels))
    {
        return std::nullopt;
    }
    if (format == 21u || format == 22u) // D3DFMT_A8R8G8B8 / X8R8G8B8
    {
        std::size_t bytes = 0;
        return core::CheckedMul(pixels, 4u, bytes) ? std::optional<std::size_t>(bytes) : std::nullopt;
    }
    if (format == 23u || format == 25u || format == 26u) // D3DFMT_R5G6B5 / A1R5G5B5 / A4R4G4B4
    {
        std::size_t bytes = 0;
        return core::CheckedMul(pixels, 2u, bytes) ? std::optional<std::size_t>(bytes) : std::nullopt;
    }
    if (format == MakeFourCC('D', 'X', 'T', '1') || format == MakeFourCC('D', 'X', 'T', '3') ||
        format == MakeFourCC('D', 'X', 'T', '5'))
    {
        const std::size_t bw = std::max<std::size_t>(1, (static_cast<std::size_t>(width) + 3) / 4);
        const std::size_t bh = std::max<std::size_t>(1, (static_cast<std::size_t>(height) + 3) / 4);
        const std::size_t blockBytes = format == MakeFourCC('D', 'X', 'T', '1') ? 8u : 16u;
        std::size_t blocks = 0;
        std::size_t bytes = 0;
        if (!core::CheckedMul(bw, bh, blocks) || !core::CheckedMul(blocks, blockBytes, bytes))
        {
            return std::nullopt;
        }
        return bytes;
    }
    return std::nullopt;
}

} // namespace

std::span<const std::uint8_t> SprFile::FramePixels(std::span<const std::uint8_t> file, std::size_t actionIndex,
                                                   std::size_t frameIndex) const noexcept
{
    if (actionIndex >= actions.size() || frameIndex >= actions[actionIndex].frames.size())
    {
        return {};
    }
    const SprFrame& frame = actions[actionIndex].frames[frameIndex];
    if (static_cast<std::size_t>(frame.offset) + frame.size > file.size())
    {
        return {};
    }
    return file.subspan(frame.offset, frame.size);
}

core::Result<SprFile> ParseSpr(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    const std::span<const std::uint8_t> verBytes = reader.ReadBytes(4);
    const std::uint32_t actionCount = reader.ReadOr<std::uint32_t>();
    if (reader.Failed())
    {
        return core::MakeError("SPR: file shorter than 8-byte header");
    }

    float verFloat = 0.0f;
    std::uint32_t verUint = 0;
    std::memcpy(&verFloat, verBytes.data(), 4);
    std::memcpy(&verUint, verBytes.data(), 4);

    const bool isNative = std::fabs(verFloat - 1.1f) < 0.01f;
    const bool isRadar = verUint == 1u;
    if (!isNative && !isRadar)
    {
        return core::MakeError(std::format("SPR: invalid version (float {:.2f}, uint {})", verFloat, verUint));
    }
    if (actionCount == 0 || actionCount > kSprMaxActions)
    {
        return core::MakeError(std::format("SPR: invalid actionCount {} (must be 1..{})", actionCount, kSprMaxActions));
    }

    SprFile spr;
    spr.version = isNative ? verFloat : 1.0f;
    spr.synaptixRadarFormat = isRadar;
    spr.actions.resize(actionCount);

    for (std::uint32_t a = 0; a < actionCount; ++a)
    {
        const std::uint32_t frameCount = reader.ReadOr<std::uint32_t>();
        if (reader.Failed() || frameCount > 4096)
        {
            return core::MakeError(std::format("SPR: action {} invalid frameCount {}", a, frameCount));
        }
        spr.actions[a].frames.resize(frameCount);
        for (std::uint32_t f = 0; f < frameCount; ++f)
        {
            SprFrame& frame = spr.actions[a].frames[f];
            frame.format = reader.ReadOr<std::uint32_t>();
            frame.xs = reader.ReadOr<std::uint32_t>();
            frame.ys = reader.ReadOr<std::uint32_t>();
            frame.xl = reader.ReadOr<std::uint32_t>();
            frame.yl = reader.ReadOr<std::uint32_t>();
            frame.size = reader.ReadOr<std::uint32_t>();
            const std::size_t pixelOff = reader.Position();
            (void)reader.ReadBytes(frame.size);
            if (reader.Failed())
            {
                return core::MakeError(
                    std::format("SPR: action {} frame {} ({} B) exceeds file size", a, f, frame.size));
            }
            const std::optional<std::size_t> minBytes = MinimumSprPixelBytes(frame.format, frame.xl, frame.yl);
            if (!minBytes.has_value())
            {
                return core::MakeError(
                    std::format("SPR: action {} frame {} unsupported format 0x{:08X}", a, f, frame.format));
            }
            if (frame.size < *minBytes)
            {
                return core::MakeError(
                    std::format("SPR: action {} frame {} size {} < required {}", a, f, frame.size, *minBytes));
            }
            frame.offset = static_cast<std::uint32_t>(pixelOff);
        }
    }

    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("SPR: {} trailing bytes", reader.Remaining()));
    }
    return spr;
}

namespace
{
std::uint16_t ReadLe16(const std::uint8_t* ptr) noexcept
{
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(ptr[0]) |
                                      (static_cast<std::uint16_t>(ptr[1]) << 8u));
}

std::uint32_t ReadLe32(const std::uint8_t* ptr) noexcept
{
    return static_cast<std::uint32_t>(ptr[0]) | (static_cast<std::uint32_t>(ptr[1]) << 8u) |
           (static_cast<std::uint32_t>(ptr[2]) << 16u) | (static_cast<std::uint32_t>(ptr[3]) << 24u);
}

std::array<std::uint8_t, 4> DecodeRgb565ToRgba(std::uint16_t v) noexcept
{
    const std::uint8_t r5 = static_cast<std::uint8_t>((v >> 11u) & 0x1Fu);
    const std::uint8_t g6 = static_cast<std::uint8_t>((v >> 5u) & 0x3Fu);
    const std::uint8_t b5 = static_cast<std::uint8_t>(v & 0x1Fu);
    return {
        static_cast<std::uint8_t>((r5 << 3u) | (r5 >> 2u)),
        static_cast<std::uint8_t>((g6 << 2u) | (g6 >> 4u)),
        static_cast<std::uint8_t>((b5 << 3u) | (b5 >> 2u)),
        255u,
    };
}

void DecodeDxtColorPalette(const std::uint8_t* colorBlock, bool allowPunchThroughAlpha,
                           std::array<std::array<std::uint8_t, 4>, 4>& outPalette) noexcept
{
    const std::uint16_t c0 = ReadLe16(colorBlock);
    const std::uint16_t c1 = ReadLe16(colorBlock + 2);
    outPalette[0] = DecodeRgb565ToRgba(c0);
    outPalette[1] = DecodeRgb565ToRgba(c1);

    if (!allowPunchThroughAlpha || c0 > c1)
    {
        for (std::size_t ch = 0; ch < 3; ++ch)
        {
            outPalette[2][ch] =
                static_cast<std::uint8_t>((2u * outPalette[0][ch] + outPalette[1][ch]) / 3u);
            outPalette[3][ch] =
                static_cast<std::uint8_t>((outPalette[0][ch] + 2u * outPalette[1][ch]) / 3u);
        }
        outPalette[2][3] = 255u;
        outPalette[3][3] = 255u;
    }
    else
    {
        for (std::size_t ch = 0; ch < 3; ++ch)
        {
            outPalette[2][ch] =
                static_cast<std::uint8_t>((static_cast<std::uint32_t>(outPalette[0][ch]) + outPalette[1][ch]) / 2u);
        }
        outPalette[2][3] = 255u;
        outPalette[3] = {0u, 0u, 0u, 0u};
    }
}

void DecodeDxtBlockToRgba8(std::uint32_t format, const std::uint8_t* block, std::uint32_t blockX, std::uint32_t blockY,
                           std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t>& rgba8) noexcept
{
    constexpr std::uint32_t kDxt1 = MakeFourCC('D', 'X', 'T', '1');
    constexpr std::uint32_t kDxt3 = MakeFourCC('D', 'X', 'T', '3');

    const bool isDxt1 = (format == kDxt1);
    const bool isDxt3 = (format == kDxt3);
    const std::uint8_t* colorBlock = isDxt1 ? block : (block + 8);

    std::array<std::array<std::uint8_t, 4>, 4> palette{};
    DecodeDxtColorPalette(colorBlock, isDxt1, palette);
    const std::uint32_t colorBits = ReadLe32(colorBlock + 4);

    std::uint64_t alphaBits = 0;
    std::array<std::uint8_t, 8> dxt5Alpha{};
    if (isDxt3)
    {
        for (std::size_t i = 0; i < 8; ++i)
        {
            alphaBits |= static_cast<std::uint64_t>(block[i]) << (i * 8u);
        }
    }
    else if (!isDxt1) // DXT5
    {
        const std::uint8_t a0 = block[0];
        const std::uint8_t a1 = block[1];
        dxt5Alpha[0] = a0;
        dxt5Alpha[1] = a1;
        if (a0 > a1)
        {
            dxt5Alpha[2] = static_cast<std::uint8_t>((6u * a0 + 1u * a1) / 7u);
            dxt5Alpha[3] = static_cast<std::uint8_t>((5u * a0 + 2u * a1) / 7u);
            dxt5Alpha[4] = static_cast<std::uint8_t>((4u * a0 + 3u * a1) / 7u);
            dxt5Alpha[5] = static_cast<std::uint8_t>((3u * a0 + 4u * a1) / 7u);
            dxt5Alpha[6] = static_cast<std::uint8_t>((2u * a0 + 5u * a1) / 7u);
            dxt5Alpha[7] = static_cast<std::uint8_t>((1u * a0 + 6u * a1) / 7u);
        }
        else
        {
            dxt5Alpha[2] = static_cast<std::uint8_t>((4u * a0 + 1u * a1) / 5u);
            dxt5Alpha[3] = static_cast<std::uint8_t>((3u * a0 + 2u * a1) / 5u);
            dxt5Alpha[4] = static_cast<std::uint8_t>((2u * a0 + 3u * a1) / 5u);
            dxt5Alpha[5] = static_cast<std::uint8_t>((1u * a0 + 4u * a1) / 5u);
            dxt5Alpha[6] = 0u;
            dxt5Alpha[7] = 255u;
        }
        for (std::size_t i = 0; i < 6; ++i)
        {
            alphaBits |= static_cast<std::uint64_t>(block[2 + i]) << (i * 8u);
        }
    }

    for (std::uint32_t py = 0; py < 4u; ++py)
    {
        const std::uint32_t y = blockY * 4u + py;
        if (y >= height)
        {
            continue;
        }
        for (std::uint32_t px = 0; px < 4u; ++px)
        {
            const std::uint32_t x = blockX * 4u + px;
            if (x >= width)
            {
                continue;
            }
            const std::uint32_t texelIdx = py * 4u + px;
            const std::uint32_t colorCode = (colorBits >> (texelIdx * 2u)) & 0x3u;
            std::array<std::uint8_t, 4> pxRgba = palette[colorCode];
            if (isDxt3)
            {
                const std::uint8_t a4 = static_cast<std::uint8_t>((alphaBits >> (texelIdx * 4u)) & 0xFu);
                pxRgba[3] = static_cast<std::uint8_t>(a4 * 17u);
            }
            else if (!isDxt1)
            {
                const std::uint32_t aCode = static_cast<std::uint32_t>((alphaBits >> (texelIdx * 3u)) & 0x7u);
                pxRgba[3] = dxt5Alpha[aCode];
            }

            const std::size_t dst = (static_cast<std::size_t>(y) * width + x) * 4u;
            rgba8[dst + 0u] = pxRgba[0];
            rgba8[dst + 1u] = pxRgba[1];
            rgba8[dst + 2u] = pxRgba[2];
            rgba8[dst + 3u] = pxRgba[3];
        }
    }
}
} // namespace

core::Result<DecodedSprImage> DecodeSprFrameToRgba8(const SprFile& spr, std::span<const std::uint8_t> file,
                                                    std::size_t actionIndex, std::size_t frameIndex)
{
    if (actionIndex >= spr.actions.size())
    {
        return core::MakeError(
            std::format("SPR decode: action index {} out of range ({})", actionIndex, spr.actions.size()));
    }
    const SprAction& action = spr.actions[actionIndex];
    if (frameIndex >= action.frames.size())
    {
        return core::MakeError(
            std::format("SPR decode: frame index {} out of range ({})", frameIndex, action.frames.size()));
    }

    const SprFrame& frame = action.frames[frameIndex];
    if (frame.xl == 0u || frame.yl == 0u)
    {
        return core::MakeError(std::format("SPR decode: invalid dimensions {}x{}", frame.xl, frame.yl));
    }

    std::size_t pixelCount = 0;
    std::size_t outBytes = 0;
    if (!core::CheckedMul(frame.xl, frame.yl, pixelCount) || !core::CheckedMul(pixelCount, 4u, outBytes))
    {
        return core::MakeError("SPR decode: output buffer size overflow");
    }

    const std::optional<std::size_t> minBytes = MinimumSprPixelBytes(frame.format, frame.xl, frame.yl);
    if (!minBytes.has_value())
    {
        return core::MakeError(std::format("SPR decode: unsupported format 0x{:08X}", frame.format));
    }

    const std::span<const std::uint8_t> raw = spr.FramePixels(file, actionIndex, frameIndex);
    if (raw.size() < *minBytes)
    {
        return core::MakeError(
            std::format("SPR decode: pixel span {} < required {}", raw.size(), *minBytes));
    }

    DecodedSprImage out;
    out.width = frame.xl;
    out.height = frame.yl;
    out.displayWidth = frame.xs;
    out.displayHeight = frame.ys;
    out.rgba8.resize(outBytes);

    constexpr std::uint32_t kDxt1 = MakeFourCC('D', 'X', 'T', '1');
    constexpr std::uint32_t kDxt3 = MakeFourCC('D', 'X', 'T', '3');
    constexpr std::uint32_t kDxt5 = MakeFourCC('D', 'X', 'T', '5');

    if (frame.format == 21u || frame.format == 22u) // D3DFMT_A8R8G8B8 / X8R8G8B8
    {
        const bool opaque = (frame.format == 22u);
        for (std::size_t i = 0; i < pixelCount; ++i)
        {
            const std::size_t off = i * 4u;
            out.rgba8[off + 0u] = raw[off + 2u];
            out.rgba8[off + 1u] = raw[off + 1u];
            out.rgba8[off + 2u] = raw[off + 0u];
            out.rgba8[off + 3u] = opaque ? 255u : raw[off + 3u];
        }
    }
    else if (frame.format == 23u) // D3DFMT_R5G6B5
    {
        for (std::size_t i = 0; i < pixelCount; ++i)
        {
            const std::array<std::uint8_t, 4> px = DecodeRgb565ToRgba(ReadLe16(raw.data() + i * 2u));
            const std::size_t off = i * 4u;
            out.rgba8[off + 0u] = px[0];
            out.rgba8[off + 1u] = px[1];
            out.rgba8[off + 2u] = px[2];
            out.rgba8[off + 3u] = 255u;
        }
    }
    else if (frame.format == 25u) // D3DFMT_A1R5G5B5
    {
        for (std::size_t i = 0; i < pixelCount; ++i)
        {
            const std::uint16_t v = ReadLe16(raw.data() + i * 2u);
            const std::uint8_t r5 = static_cast<std::uint8_t>((v >> 10u) & 0x1Fu);
            const std::uint8_t g5 = static_cast<std::uint8_t>((v >> 5u) & 0x1Fu);
            const std::uint8_t b5 = static_cast<std::uint8_t>(v & 0x1Fu);
            const std::size_t off = i * 4u;
            out.rgba8[off + 0u] = static_cast<std::uint8_t>((r5 << 3u) | (r5 >> 2u));
            out.rgba8[off + 1u] = static_cast<std::uint8_t>((g5 << 3u) | (g5 >> 2u));
            out.rgba8[off + 2u] = static_cast<std::uint8_t>((b5 << 3u) | (b5 >> 2u));
            out.rgba8[off + 3u] = ((v & 0x8000u) != 0u) ? 255u : 0u;
        }
    }
    else if (frame.format == 26u) // D3DFMT_A4R4G4B4
    {
        for (std::size_t i = 0; i < pixelCount; ++i)
        {
            const std::uint16_t v = ReadLe16(raw.data() + i * 2u);
            const std::size_t off = i * 4u;
            out.rgba8[off + 0u] = static_cast<std::uint8_t>(((v >> 8u) & 0x0Fu) * 17u);
            out.rgba8[off + 1u] = static_cast<std::uint8_t>(((v >> 4u) & 0x0Fu) * 17u);
            out.rgba8[off + 2u] = static_cast<std::uint8_t>((v & 0x0Fu) * 17u);
            out.rgba8[off + 3u] = static_cast<std::uint8_t>(((v >> 12u) & 0x0Fu) * 17u);
        }
    }
    else if (frame.format == kDxt1 || frame.format == kDxt3 || frame.format == kDxt5)
    {
        const std::uint32_t blocksX = std::max<std::uint32_t>(1u, (frame.xl + 3u) / 4u);
        const std::uint32_t blocksY = std::max<std::uint32_t>(1u, (frame.yl + 3u) / 4u);
        const std::size_t blockStride = (frame.format == kDxt1) ? 8u : 16u;
        for (std::uint32_t by = 0; by < blocksY; ++by)
        {
            for (std::uint32_t bx = 0; bx < blocksX; ++bx)
            {
                const std::size_t blockOffset = (static_cast<std::size_t>(by) * blocksX + bx) * blockStride;
                DecodeDxtBlockToRgba8(frame.format, raw.data() + blockOffset, bx, by, frame.xl, frame.yl, out.rgba8);
            }
        }
    }
    else
    {
        return core::MakeError(std::format("SPR decode: unsupported format 0x{:08X}", frame.format));
    }

    return out;
}

std::vector<SprActionSequenceInfo> BuildSprActionSequences(const SprFile& spr, float fps)
{
    const float safeFps = (std::isfinite(fps) && fps > 1e-4f) ? fps : kDefaultSprFps;
    const float frameDur = 1.0f / safeFps;

    std::vector<SprActionSequenceInfo> out;
    out.reserve(spr.actions.size());
    std::size_t globalCursor = 0;
    for (std::size_t a = 0; a < spr.actions.size(); ++a)
    {
        const std::size_t count = spr.actions[a].frames.size();
        SprActionSequenceInfo info{};
        info.actionIndex = a;
        info.firstGlobalFrameIndex = globalCursor;
        info.frameCount = count;
        info.frameDurationSec = frameDur;
        info.totalDurationSec = static_cast<float>(count) * frameDur;
        out.push_back(info);
        globalCursor += count;
    }
    return out;
}

SprSampledFrame SampleSprActionFrame(const SprFile& spr, std::size_t actionIndex, float elapsedSec, float fps,
                                     bool loop) noexcept
{
    SprSampledFrame out{};
    if (actionIndex >= spr.actions.size())
    {
        return out;
    }
    const std::size_t frameCount = spr.actions[actionIndex].frames.size();
    if (frameCount == 0u)
    {
        return out;
    }

    std::size_t globalOffset = 0;
    for (std::size_t a = 0; a < actionIndex; ++a)
    {
        globalOffset += spr.actions[a].frames.size();
    }

    const float safeFps = (std::isfinite(fps) && fps > 1e-4f) ? fps : kDefaultSprFps;
    const float safeElapsed = (std::isfinite(elapsedSec) && elapsedSec > 0.0f) ? elapsedSec : 0.0f;
    const float totalDur = static_cast<float>(frameCount) / safeFps;

    float effectiveTime = safeElapsed;
    if (totalDur > 0.0f)
    {
        if (loop)
        {
            effectiveTime = std::fmod(safeElapsed, totalDur);
        }
        else if (effectiveTime > totalDur)
        {
            effectiveTime = totalDur;
        }
    }

    const std::size_t rawIndex = static_cast<std::size_t>(std::floor(effectiveTime * safeFps));
    const std::size_t clampedIndex = (rawIndex >= frameCount) ? (frameCount - 1u) : rawIndex;

    out.actionIndex = actionIndex;
    out.frameIndex = clampedIndex;
    out.globalFrameIndex = globalOffset + clampedIndex;
    out.normalizedProgress = (totalDur > 0.0f) ? std::clamp(effectiveTime / totalDur, 0.0f, 1.0f) : 0.0f;
    out.valid = true;
    return out;
}

std::filesystem::path ResolveSpriteImagePath(const std::filesystem::path& assetRoot, std::string_view relativeName)
{
    if (assetRoot.empty() || relativeName.empty())
    {
        return {};
    }

    std::string normalized(relativeName);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    while (normalized.starts_with("./"))
    {
        normalized.erase(0, 2);
    }
    while (!normalized.empty() && normalized.front() == '/')
    {
        normalized.erase(0, 1);
    }
    if (normalized.empty())
    {
        return {};
    }

    const std::filesystem::path relPath(normalized);
    const std::filesystem::path spriteRoot = assetRoot / "SpriteImage";
    const std::array<std::filesystem::path, 4> candidates = {
        spriteRoot / "en-ph" / relPath,
        spriteRoot / "common" / "common" / relPath,
        spriteRoot / "common" / relPath,
        spriteRoot / relPath,
    };

    for (const std::filesystem::path& candidate : candidates)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec) && !ec)
        {
            return candidate;
        }
    }
    return {};
}

} // namespace synaptix::assets
