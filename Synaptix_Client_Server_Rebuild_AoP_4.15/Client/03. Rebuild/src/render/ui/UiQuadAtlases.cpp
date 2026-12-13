#include "render/ui/UiQuadInternal.h"

#include "assets/DdsFile.h"
#include "core/File.h"
#include "renderer/D3D11Formats.h"

#include <algorithm>
#include <cstring>
#include <string>

using Microsoft::WRL::ComPtr;

namespace synaptix::render
{
std::vector<std::uint8_t> DecodeSprFrameRgba8(const assets::SprFrame& fr, std::span<const std::uint8_t> raw)
{
    const std::uint32_t w = std::max<std::uint32_t>(1u, fr.xl);
    const std::uint32_t h = std::max<std::uint32_t>(1u, fr.yl);
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4u, 0u);
    const std::size_t pxCount = static_cast<std::size_t>(w) * h;
    if ((fr.format == 21u || fr.format == 22u) && raw.size() >= pxCount * 4u)
    {
        for (std::size_t i = 0; i < pxCount; ++i)
        {
            rgba[i * 4u + 0u] = raw[i * 4u + 2u];
            rgba[i * 4u + 1u] = raw[i * 4u + 1u];
            rgba[i * 4u + 2u] = raw[i * 4u + 0u];
            rgba[i * 4u + 3u] = (fr.format == 22u) ? 255u : raw[i * 4u + 3u];
        }
    }
    else if (fr.format == 23u && raw.size() >= pxCount * 2u) // A4R4G4B4
    {
        for (std::size_t i = 0; i < pxCount; ++i)
        {
            const std::uint16_t v = static_cast<std::uint16_t>(raw[i * 2u] | (raw[i * 2u + 1u] << 8));
            rgba[i * 4u + 0u] = static_cast<std::uint8_t>(((v >> 8) & 0xFu) * 17u);
            rgba[i * 4u + 1u] = static_cast<std::uint8_t>(((v >> 4) & 0xFu) * 17u);
            rgba[i * 4u + 2u] = static_cast<std::uint8_t>((v & 0xFu) * 17u);
            rgba[i * 4u + 3u] = static_cast<std::uint8_t>(((v >> 12) & 0xFu) * 17u);
        }
    }
    else if (fr.format == 25u && raw.size() >= pxCount * 2u) // A1R5G5B5
    {
        for (std::size_t i = 0; i < pxCount; ++i)
        {
            const std::uint16_t v = static_cast<std::uint16_t>(raw[i * 2u] | (raw[i * 2u + 1u] << 8));
            rgba[i * 4u + 0u] = static_cast<std::uint8_t>((((v >> 10) & 0x1Fu) * 255u) / 31u);
            rgba[i * 4u + 1u] = static_cast<std::uint8_t>((((v >> 5) & 0x1Fu) * 255u) / 31u);
            rgba[i * 4u + 2u] = static_cast<std::uint8_t>(((v & 0x1Fu) * 255u) / 31u);
            rgba[i * 4u + 3u] = ((v & 0x8000u) != 0u) ? 255u : 0u;
        }
    }
    return rgba;
}

bool UiQuadRenderer::Impl::UploadSprAtlas(RenderDevice& dev, const std::filesystem::path& path)
{
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr)
    {
        return false;
    }
    const auto mapped = core::MappedFile::Open(path);
    if (!mapped)
    {
        return false;
    }
    const auto bytes = mapped.Value().Bytes();
    const auto parsed = assets::ParseSpr(bytes);
    if (!parsed)
    {
        return false;
    }

    // Fast GPU path: native BC1/BC2/BC3 sprite sheets (e.g. item.spr 2048x2048 DXT1 -> 32x32 = 1024 icons).
    if (!parsed.Value().actions.empty() && !parsed.Value().actions[0].frames.empty())
    {
        const assets::SprFrame& fr = parsed.Value().actions[0].frames[0];
        DXGI_FORMAT bcnFmt = DXGI_FORMAT_UNKNOWN;
        std::uint32_t blockBytes = 0u;
        if (fr.format == 0x31545844u)
        {
            bcnFmt = DXGI_FORMAT_BC1_UNORM;
            blockBytes = 8u;
        }
        else if (fr.format == 0x33545844u)
        {
            bcnFmt = DXGI_FORMAT_BC2_UNORM;
            blockBytes = 16u;
        }
        else if (fr.format == 0x35545844u)
        {
            bcnFmt = DXGI_FORMAT_BC3_UNORM;
            blockBytes = 16u;
        }
        if (bcnFmt != DXGI_FORMAT_UNKNOWN && fr.xl >= 256u && fr.yl >= 256u && (fr.xl % 4u) == 0u &&
            (fr.yl % 4u) == 0u)
        {
            const auto raw = parsed.Value().FramePixels(bytes, 0u, 0u);
            const std::uint32_t rowPitch = (fr.xl / 4u) * blockBytes;
            const std::size_t expectedBytes = static_cast<std::size_t>(rowPitch) * (fr.yl / 4u);
            if (raw.size() >= expectedBytes)
            {
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = fr.xl;
                desc.Height = fr.yl;
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = bcnFmt;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_IMMUTABLE;
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                D3D11_SUBRESOURCE_DATA init{};
                init.pSysMem = raw.data();
                init.SysMemPitch = rowPitch;

                ComPtr<ID3D11Texture2D> newTex;
                ComPtr<ID3D11ShaderResourceView> newSrv;
                if (SUCCEEDED(d3d->CreateTexture2D(&desc, &init, &newTex)) &&
                    SUCCEEDED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
                {
                    iconTex = std::move(newTex);
                    iconSrv = std::move(newSrv);
                    sprAtlasPath = path;
                    iconGridCols = std::max<std::uint32_t>(1u, fr.xl / 64u);
                    iconGridRows = std::max<std::uint32_t>(1u, fr.yl / 64u);
                    iconCount = iconGridCols * iconGridRows;
                    return true;
                }
            }
        }
    }

    constexpr std::uint32_t kTile = 64u;
    constexpr std::uint32_t kGrid = 8u;
    constexpr std::uint32_t kAtlasSize = kTile * kGrid; // 512x512
    std::vector<std::uint8_t> atlas(static_cast<std::size_t>(kAtlasSize) * kAtlasSize * 4u, 0u);
    std::uint32_t count = 0;
    for (std::size_t a = 0; a < parsed.Value().actions.size() && count < 64u; ++a)
    {
        const auto& act = parsed.Value().actions[a];
        for (std::size_t f = 0; f < act.frames.size() && count < 64u; ++f)
        {
            const assets::SprFrame& fr = act.frames[f];
            const auto raw = parsed.Value().FramePixels(bytes, a, f);
            const std::vector<std::uint8_t> src = DecodeSprFrameRgba8(fr, raw);
            if (src.empty() || fr.xs == 0u || fr.ys == 0u)
            {
                continue;
            }
            const std::uint32_t tx = (count % kGrid) * kTile;
            const std::uint32_t ty = (count / kGrid) * kTile;
            for (std::uint32_t y = 0; y < kTile; ++y)
            {
                const std::uint32_t sy = std::min(fr.yl - 1u, (y * fr.ys) / kTile);
                for (std::uint32_t x = 0; x < kTile; ++x)
                {
                    const std::uint32_t sx = std::min(fr.xl - 1u, (x * fr.xs) / kTile);
                    const std::size_t sIdx = (static_cast<std::size_t>(sy) * fr.xl + sx) * 4u;
                    const std::size_t dIdx = (static_cast<std::size_t>(ty + y) * kAtlasSize + (tx + x)) * 4u;
                    atlas[dIdx + 0u] = src[sIdx + 0u];
                    atlas[dIdx + 1u] = src[sIdx + 1u];
                    atlas[dIdx + 2u] = src[sIdx + 2u];
                    atlas[dIdx + 3u] = src[sIdx + 3u];
                }
            }
            ++count;
        }
    }
    if (count == 0u)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kAtlasSize;
    desc.Height = kAtlasSize;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = atlas.data();
    init.SysMemPitch = kAtlasSize * 4u;

    ComPtr<ID3D11Texture2D> newTex;
    ComPtr<ID3D11ShaderResourceView> newSrv;
    if (FAILED(d3d->CreateTexture2D(&desc, &init, &newTex)) ||
        FAILED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
    {
        return false;
    }
    iconTex = std::move(newTex);
    iconSrv = std::move(newSrv);
    sprAtlasPath = path;
    iconCount = count;
    iconGridCols = kGrid;
    iconGridRows = kGrid;
    return true;
}

bool UiQuadRenderer::Impl::UploadMinimapRadar(RenderDevice& dev, const std::filesystem::path& path)
{
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr)
    {
        return false;
    }
    const auto mapped = core::MappedFile::Open(path);
    if (!mapped)
    {
        return false;
    }
    const auto bytes = mapped.Value().Bytes();
    const auto parsed = assets::ParseSpr(bytes);
    if (!parsed)
    {
        return false;
    }

    const assets::SprFrame* framePtr = nullptr;
    std::size_t actionIdx = 0u;
    for (std::size_t a = 0u; a < parsed.Value().actions.size(); ++a)
    {
        if (!parsed.Value().actions[a].frames.empty())
        {
            framePtr = &parsed.Value().actions[a].frames[0];
            actionIdx = a;
            break;
        }
    }
    if (framePtr == nullptr)
    {
        return false;
    }
    const assets::SprFrame& fr = *framePtr;
    const auto raw = parsed.Value().FramePixels(bytes, actionIdx, 0u);
    if (raw.empty() || fr.xl == 0u || fr.yl == 0u || fr.xl > 16384u || fr.yl > 16384u)
    {
        return false;
    }

    DXGI_FORMAT bcnFmt = DXGI_FORMAT_UNKNOWN;
    std::uint32_t blockBytes = 0u;
    if (fr.format == 0x31545844u)
    {
        bcnFmt = DXGI_FORMAT_BC1_UNORM;
        blockBytes = 8u;
    }
    else if (fr.format == 0x33545844u)
    {
        bcnFmt = DXGI_FORMAT_BC2_UNORM;
        blockBytes = 16u;
    }
    else if (fr.format == 0x35545844u)
    {
        bcnFmt = DXGI_FORMAT_BC3_UNORM;
        blockBytes = 16u;
    }

    if (bcnFmt != DXGI_FORMAT_UNKNOWN)
    {
        if (fr.xl < 4u || fr.yl < 4u || (fr.xl % 4u) != 0u || (fr.yl % 4u) != 0u)
        {
            return false;
        }
        const std::uint32_t rowPitch = (fr.xl / 4u) * blockBytes;
        const std::size_t expectedBytes = static_cast<std::size_t>(rowPitch) * (fr.yl / 4u);
        if (raw.size() < expectedBytes)
        {
            return false;
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = fr.xl;
        desc.Height = fr.yl;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = bcnFmt;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = raw.data();
        init.SysMemPitch = rowPitch;

        ComPtr<ID3D11Texture2D> newTex;
        ComPtr<ID3D11ShaderResourceView> newSrv;
        if (FAILED(d3d->CreateTexture2D(&desc, &init, &newTex)) ||
            FAILED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
        {
            return false;
        }
        radarTex = std::move(newTex);
        radarSrv = std::move(newSrv);
        radarSprPath = path;
        hasRadar = true;
        return true;
    }

    const auto decoded = assets::DecodeSprFrameToRgba8(parsed.Value(), bytes, actionIdx, 0u);
    if (!decoded)
    {
        return false;
    }
    const std::uint32_t texW = std::max<std::uint32_t>(1u, decoded.Value().width);
    const std::uint32_t texH = std::max<std::uint32_t>(1u, decoded.Value().height);
    const std::vector<std::uint8_t>& rgba = decoded.Value().rgba8;
    if (rgba.size() < static_cast<std::size_t>(texW) * texH * 4u)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = texW;
    desc.Height = texH;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = rgba.data();
    init.SysMemPitch = texW * 4u;

    ComPtr<ID3D11Texture2D> newTex;
    ComPtr<ID3D11ShaderResourceView> newSrv;
    if (FAILED(d3d->CreateTexture2D(&desc, &init, &newTex)) ||
        FAILED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
    {
        return false;
    }
    radarTex = std::move(newTex);
    radarSrv = std::move(newSrv);
    radarSprPath = path;
    hasRadar = true;
    return true;
}

namespace
{
bool CreateImmutableTextureSrv(ID3D11Device* d3d, std::uint32_t width, std::uint32_t height, DXGI_FORMAT format,
                               const void* pixels, std::uint32_t rowPitch, ComPtr<ID3D11Texture2D>& outTex,
                               ComPtr<ID3D11ShaderResourceView>& outSrv)
{
    if (d3d == nullptr || width == 0u || height == 0u || pixels == nullptr || rowPitch == 0u)
    {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = pixels;
    init.SysMemPitch = rowPitch;

    ComPtr<ID3D11Texture2D> newTex;
    ComPtr<ID3D11ShaderResourceView> newSrv;
    if (FAILED(d3d->CreateTexture2D(&desc, &init, &newTex)) ||
        FAILED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
    {
        return false;
    }
    outTex = std::move(newTex);
    outSrv = std::move(newSrv);
    return true;
}

bool UploadDdsToSlot(RenderDevice& dev, const std::filesystem::path& ddsPath, ComPtr<ID3D11Texture2D>& outTex,
                     ComPtr<ID3D11ShaderResourceView>& outSrv)
{
    namespace sr = Synaptix::Renderer;
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr || ddsPath.empty())
    {
        return false;
    }
    const auto mapped = core::MappedFile::Open(ddsPath);
    if (!mapped)
    {
        return false;
    }
    const auto rawBytes = mapped.Value().Bytes();
    const auto inspected = assets::InspectDds(rawBytes);
    if (!inspected)
    {
        return false;
    }
    const assets::DdsInfo& info = inspected.Value();
    if (info.width == 0u || info.height == 0u || info.dataOffset >= rawBytes.size())
    {
        return false;
    }

    std::vector<std::uint8_t> unlocked;
    std::span<const std::uint8_t> bytes = rawBytes;
    if (info.wasLocked)
    {
        unlocked = assets::UnlockedCopy(rawBytes);
        bytes = unlocked;
    }
    const std::span<const std::uint8_t> mip0 = bytes.subspan(info.dataOffset);

    DXGI_FORMAT dxgi = DXGI_FORMAT_UNKNOWN;
    std::uint32_t rowPitch = 0u;
    std::vector<std::uint8_t> unpackedPixels;
    const void* initDataPtr = nullptr;

    if (info.fourCC != 0u)
    {
        sr::PixelFormat pf = sr::PixelFormat::Unknown;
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
        if (dxgi == DXGI_FORMAT_UNKNOWN || (info.width % 4u) != 0u || (info.height % 4u) != 0u)
        {
            return false;
        }
        rowPitch = sr::ComputeSourceRowPitch(pf, info.width);
        const std::uint32_t sliceBytes = sr::ComputeSourceSliceSize(pf, info.width, info.height);
        if (mip0.size() < sliceBytes)
        {
            return false;
        }
        initDataPtr = mip0.data();
    }
    else if (info.rgbBitCount == 24u)
    {
        const std::size_t srcBytes = static_cast<std::size_t>(info.width) * info.height * 3u;
        if (mip0.size() < srcBytes)
        {
            return false;
        }
        dxgi = DXGI_FORMAT_B8G8R8A8_UNORM;
        rowPitch = info.width * 4u;
        unpackedPixels.resize(static_cast<std::size_t>(rowPitch) * info.height);
        for (std::size_t i = 0; i < static_cast<std::size_t>(info.width) * info.height; ++i)
        {
            unpackedPixels[i * 4u + 0u] = mip0[i * 3u + 0u];
            unpackedPixels[i * 4u + 1u] = mip0[i * 3u + 1u];
            unpackedPixels[i * 4u + 2u] = mip0[i * 3u + 2u];
            unpackedPixels[i * 4u + 3u] = 255u;
        }
        initDataPtr = unpackedPixels.data();
    }
    else if (info.rgbBitCount == 32u)
    {
        const std::size_t srcBytes = static_cast<std::size_t>(info.width) * info.height * 4u;
        if (mip0.size() < srcBytes)
        {
            return false;
        }
        dxgi = (info.rMask == 0x000000FFu) ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        rowPitch = info.width * 4u;
        if (info.aMask == 0u)
        {
            unpackedPixels.assign(mip0.begin(), mip0.begin() + srcBytes);
            for (std::size_t i = 3u; i < unpackedPixels.size(); i += 4u)
            {
                unpackedPixels[i] = 255u;
            }
            initDataPtr = unpackedPixels.data();
        }
        else
        {
            initDataPtr = mip0.data();
        }
    }
    else
    {
        return false;
    }

    return CreateImmutableTextureSrv(d3d, info.width, info.height, dxgi, initDataPtr, rowPitch, outTex, outSrv);
}

bool UploadSprFrame0ToSlot(RenderDevice& dev, const std::filesystem::path& sprPath, bool forceOpaqueAlpha,
                           bool allowPadded2048Stride, ComPtr<ID3D11Texture2D>& outTex,
                           ComPtr<ID3D11ShaderResourceView>& outSrv)
{
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr || sprPath.empty())
    {
        return false;
    }
    const auto mapped = core::MappedFile::Open(sprPath);
    if (!mapped)
    {
        return false;
    }
    const auto bytes = mapped.Value().Bytes();
    const auto parsed = assets::ParseSpr(bytes);
    if (!parsed || parsed.Value().actions.empty() || parsed.Value().actions[0].frames.empty())
    {
        return false;
    }
    const assets::SprFrame& fr = parsed.Value().actions[0].frames[0];
    const auto raw = parsed.Value().FramePixels(bytes, 0u, 0u);
    const std::uint32_t w = (std::max)(std::uint32_t{1u}, fr.xl);
    const std::uint32_t h = (std::max)(std::uint32_t{1u}, fr.yl);

    DXGI_FORMAT bcnFmt = DXGI_FORMAT_UNKNOWN;
    std::uint32_t blockBytes = 0u;
    if (fr.format == 0x31545844u)
    {
        bcnFmt = DXGI_FORMAT_BC1_UNORM;
        blockBytes = 8u;
    }
    else if (fr.format == 0x33545844u)
    {
        bcnFmt = DXGI_FORMAT_BC2_UNORM;
        blockBytes = 16u;
    }
    else if (fr.format == 0x35545844u)
    {
        bcnFmt = DXGI_FORMAT_BC3_UNORM;
        blockBytes = 16u;
    }
    if (bcnFmt != DXGI_FORMAT_UNKNOWN && (w % 4u) == 0u && (h % 4u) == 0u)
    {
        const std::uint32_t rowPitch = (w / 4u) * blockBytes;
        const std::size_t expected = static_cast<std::size_t>(rowPitch) * (h / 4u);
        if (raw.size() >= expected)
        {
            return CreateImmutableTextureSrv(d3d, w, h, bcnFmt, raw.data(), rowPitch, outTex, outSrv);
        }
        return false;
    }

    // Handle uncompressed A8R8G8B8 (format 21) cropping visible fr.xs x fr.ys (e.g. 1600x1200) out of fr.xl x fr.yl (2048x2048).
    if ((fr.format == 21u || fr.format == 22u) && allowPadded2048Stride && raw.size() >= static_cast<std::size_t>(w) * h * 4u)
    {
        const std::uint32_t dstW = (fr.xs > 0u && fr.xs <= w) ? fr.xs : w;
        const std::uint32_t dstH = (fr.ys > 0u && fr.ys <= h) ? fr.ys : h;
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(dstW) * dstH * 4u, 255u);
        for (std::uint32_t y = 0u; y < dstH; ++y)
        {
            const std::size_t srcRow = static_cast<std::size_t>(y) * w * 4u;
            const std::size_t dstRow = static_cast<std::size_t>(y) * dstW * 4u;
            for (std::uint32_t x = 0u; x < dstW; ++x)
            {
                rgba[dstRow + x * 4u + 0u] = raw[srcRow + x * 4u + 2u];
                rgba[dstRow + x * 4u + 1u] = raw[srcRow + x * 4u + 1u];
                rgba[dstRow + x * 4u + 2u] = raw[srcRow + x * 4u + 0u];
                rgba[dstRow + x * 4u + 3u] =
                    (forceOpaqueAlpha || fr.format == 22u) ? 255u : raw[srcRow + x * 4u + 3u];
            }
        }
        return CreateImmutableTextureSrv(d3d, dstW, dstH, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), dstW * 4u, outTex,
                                         outSrv);
    }

    std::vector<std::uint8_t> rgba = DecodeSprFrameRgba8(fr, raw);
    if (rgba.empty())
    {
        return false;
    }
    if (forceOpaqueAlpha)
    {
        for (std::size_t i = 3u; i < rgba.size(); i += 4u)
        {
            rgba[i] = 255u;
        }
    }
    return CreateImmutableTextureSrv(d3d, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), w * 4u, outTex, outSrv);
}
} // namespace

bool UiQuadRenderer::Impl::UploadLoadingBackdrop(RenderDevice& dev, const std::filesystem::path& ddsPath)
{
    if (!UploadDdsToSlot(dev, ddsPath, loadingTex, loadingSrv))
    {
        return false;
    }
    loadingDdsPath = ddsPath;
    hasLoadingBackdrop = true;
    return true;
}

bool UiQuadRenderer::Impl::UploadBootLoading(RenderDevice& dev, const std::filesystem::path& sprPath)
{
    if (!UploadSprFrame0ToSlot(dev, sprPath, true, true, bootLoadingTex, bootLoadingSrv))
    {
        return false;
    }
    bootLoadingSprPath = sprPath;
    hasBootLoading = true;
    return true;
}

bool UiQuadRenderer::Impl::UploadTitleLogo(RenderDevice& dev, const std::filesystem::path& assetRoot)
{
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr || assetRoot.empty())
    {
        return false;
    }

    std::error_code ec;
    const auto extLower = assetRoot.extension().string();
    const bool isExplicitDds = (extLower == ".dds" || extLower == ".DDS");
    const bool isExplicitTga = (extLower == ".tga" || extLower == ".TGA");

    const std::filesystem::path ddsCandidate = isExplicitDds ? assetRoot : (assetRoot / "System" / "titlelogo.dds");
    if (std::filesystem::exists(ddsCandidate, ec) && UploadDdsToSlot(dev, ddsCandidate, titleLogoTex, titleLogoSrv))
    {
        titleLogoSourcePath = assetRoot;
        hasTitleLogo = true;
        return true;
    }

    const std::filesystem::path tgaCandidate = isExplicitTga ? assetRoot : (assetRoot / "System" / "titlelogo.tga");
    const auto mapped = core::MappedFile::Open(tgaCandidate);
    if (!mapped)
    {
        return false;
    }
    const auto b = mapped.Value().Bytes();
    if (b.size() < 18u)
    {
        return false;
    }
    const std::uint8_t idLen = b[0];
    const std::uint8_t colorMapType = b[1];
    const std::uint8_t imageType = b[2];
    const std::uint32_t colorMapLen = static_cast<std::uint32_t>(b[5]) | (static_cast<std::uint32_t>(b[6]) << 8u);
    const std::uint32_t colorMapEntryBytes = (colorMapType != 0u) ? ((static_cast<std::uint32_t>(b[7]) + 7u) / 8u) : 0u;
    const std::uint32_t width = static_cast<std::uint32_t>(b[12]) | (static_cast<std::uint32_t>(b[13]) << 8u);
    const std::uint32_t height = static_cast<std::uint32_t>(b[14]) | (static_cast<std::uint32_t>(b[15]) << 8u);
    const std::uint8_t bpp = b[16];
    const std::uint8_t desc = b[17];
    if (imageType != 2u || width == 0u || height == 0u || (bpp != 24u && bpp != 32u))
    {
        return false;
    }

    const std::size_t dataOffset = 18u + static_cast<std::size_t>(idLen) +
                                   static_cast<std::size_t>(colorMapLen) * colorMapEntryBytes;
    const std::size_t srcBytesPerPx = bpp / 8u;
    const std::size_t expectedBytes = static_cast<std::size_t>(width) * height * srcBytesPerPx;
    if (dataOffset >= b.size() || b.size() - dataOffset < expectedBytes)
    {
        return false;
    }

    const bool topOrigin = (desc & 0x20u) != 0u;
    const std::uint8_t* src = b.data() + dataOffset;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4u, 255u);
    for (std::uint32_t y = 0u; y < height; ++y)
    {
        const std::uint32_t srcY = topOrigin ? y : (height - 1u - y);
        const std::size_t srcRow = static_cast<std::size_t>(srcY) * width * srcBytesPerPx;
        const std::size_t dstRow = static_cast<std::size_t>(y) * width * 4u;
        for (std::uint32_t x = 0u; x < width; ++x)
        {
            const std::size_t sp = srcRow + static_cast<std::size_t>(x) * srcBytesPerPx;
            const std::size_t dp = dstRow + static_cast<std::size_t>(x) * 4u;
            rgba[dp + 0u] = src[sp + 2u];
            rgba[dp + 1u] = src[sp + 1u];
            rgba[dp + 2u] = src[sp + 0u];
            rgba[dp + 3u] = (bpp == 32u) ? src[sp + 3u] : 255u;
        }
    }

    if (!CreateImmutableTextureSrv(d3d, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, rgba.data(), width * 4u,
                                   titleLogoTex, titleLogoSrv))
    {
        return false;
    }
    titleLogoSourcePath = assetRoot;
    hasTitleLogo = true;
    return true;
}

bool UiQuadRenderer::Impl::UploadIntroLogo(RenderDevice& dev, const std::filesystem::path& ddsPath)
{
    if (!UploadDdsToSlot(dev, ddsPath, introLogoTex, introLogoSrv))
    {
        return false;
    }
    introLogoDdsPath = ddsPath;
    hasIntroLogo = true;
    return true;
}

bool UiQuadRenderer::Impl::UploadMapLoadingFrame(RenderDevice& dev, const std::filesystem::path& sprPath)
{
    if (!UploadSprFrame0ToSlot(dev, sprPath, false, false, mapLoadingFrameTex, mapLoadingFrameSrv))
    {
        return false;
    }
    mapLoadingFrameSprPath = sprPath;
    hasMapLoadingFrame = true;
    return true;
}
} // namespace synaptix::render
