#include "render/ui/UiQuadInternal.h"

#include "core/File.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace synaptix::render
{
namespace
{
struct SheetSpec
{
    UiSpriteSheet sheet;
    const char* fileName;
};

constexpr std::array<SheetSpec, static_cast<std::size_t>(UiSpriteSheet::Count)> kSheetSpecs{{
    {UiSpriteSheet::Common, "common.spr"},
    {UiSpriteSheet::Login, "login.spr"},
    {UiSpriteSheet::Main, "main.spr"},
    {UiSpriteSheet::Inventory, "inventory.spr"},
    {UiSpriteSheet::Shop, "shop.spr"},
    {UiSpriteSheet::ItemUpgrade, "itemupgrade.spr"},
    {UiSpriteSheet::CharInfo, "charinfo.spr"},
    {UiSpriteSheet::SocketState, "SocketState.spr"},
    {UiSpriteSheet::System, "system.spr"},
}};

struct SprCandidate
{
    core::Result<core::MappedFile> mapped = core::MakeError("unloaded");
    assets::SprFile spr;
    bool valid = false;
};

struct DecodedSpriteEntry
{
    UiSpriteSheet sheet = UiSpriteSheet::Common;
    std::size_t actionIdx = 0;
    std::size_t frameIdx = 0;
    std::uint32_t w = 0;
    std::uint32_t h = 0;
    std::uint32_t srcStrideW = 0;
    std::vector<std::uint8_t> rgba8;
};

void CopyWithEdgeExtrusion(std::vector<std::uint8_t>& atlas, std::uint32_t atlasW, std::uint32_t dstX,
                           std::uint32_t dstY, const DecodedSpriteEntry& e)
{
    const std::uint32_t w = e.w;
    const std::uint32_t h = e.h;
    const std::uint32_t srcPitch = e.srcStrideW * 4u;
    for (std::uint32_t y = 0u; y < h; ++y)
    {
        const std::size_t srcRow = static_cast<std::size_t>(y) * srcPitch;
        const std::size_t dstRow = (static_cast<std::size_t>(dstY + y) * atlasW + dstX) * 4u;
        std::memcpy(&atlas[dstRow], &e.rgba8[srcRow], static_cast<std::size_t>(w) * 4u);
        // Left & right 1px extrusion
        std::memcpy(&atlas[dstRow - 4u], &atlas[dstRow], 4u);
        std::memcpy(&atlas[dstRow + static_cast<std::size_t>(w) * 4u],
                    &atlas[dstRow + static_cast<std::size_t>(w - 1u) * 4u], 4u);
    }
    // Top & bottom 1px extrusion (including corners)
    const std::size_t firstRow = (static_cast<std::size_t>(dstY) * atlasW + (dstX - 1u)) * 4u;
    const std::size_t topGutter = (static_cast<std::size_t>(dstY - 1u) * atlasW + (dstX - 1u)) * 4u;
    const std::size_t lastRow = (static_cast<std::size_t>(dstY + h - 1u) * atlasW + (dstX - 1u)) * 4u;
    const std::size_t botGutter = (static_cast<std::size_t>(dstY + h) * atlasW + (dstX - 1u)) * 4u;
    const std::size_t spanBytes = static_cast<std::size_t>(w + 2u) * 4u;
    std::memcpy(&atlas[topGutter], &atlas[firstRow], spanBytes);
    std::memcpy(&atlas[botGutter], &atlas[lastRow], spanBytes);
}
} // namespace

bool UiQuadRenderer::Impl::UploadUiSkin(RenderDevice& dev, const std::filesystem::path& assetRoot)
{
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr || assetRoot.empty())
    {
        return false;
    }

    const std::filesystem::path spriteRoot = assetRoot / "SpriteImage";
    std::vector<DecodedSpriteEntry> entries;
    entries.reserve(1024);

    for (const SheetSpec& spec : kSheetSpecs)
    {
        const std::array<std::filesystem::path, 3> paths{{
            spriteRoot / "en-ph" / spec.fileName,
            spriteRoot / "common" / spec.fileName,
            spriteRoot / spec.fileName,
        }};
        std::array<SprCandidate, 3> candidates;
        std::size_t maxActions = 0u;
        for (std::size_t c = 0u; c < paths.size(); ++c)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(paths[c], ec))
            {
                continue;
            }
            candidates[c].mapped = core::MappedFile::Open(paths[c]);
            if (candidates[c].mapped)
            {
                auto parsed = assets::ParseSpr(candidates[c].mapped.Value().Bytes());
                if (parsed)
                {
                    candidates[c].spr = std::move(parsed.Value());
                    candidates[c].valid = true;
                    maxActions = (std::max)(maxActions, candidates[c].spr.actions.size());
                }
            }
        }

        for (std::size_t a = 0u; a < maxActions; ++a)
        {
            std::size_t maxFrames = 0u;
            for (const SprCandidate& cand : candidates)
            {
                if (cand.valid && a < cand.spr.actions.size())
                {
                    maxFrames = (std::max)(maxFrames, cand.spr.actions[a].frames.size());
                }
            }
            for (std::size_t f = 0u; f < maxFrames; ++f)
            {
                for (const SprCandidate& cand : candidates)
                {
                    if (!cand.valid || a >= cand.spr.actions.size() || f >= cand.spr.actions[a].frames.size())
                    {
                        continue;
                    }
                    auto decoded = assets::DecodeSprFrameToRgba8(cand.spr, cand.mapped.Value().Bytes(), a, f);
                    if (!decoded)
                    {
                        break;
                    }
                    assets::DecodedSprImage& img = decoded.Value();
                    const std::uint32_t copyW =
                        (img.displayWidth > 0u && img.displayWidth <= img.width) ? img.displayWidth : img.width;
                    const std::uint32_t copyH =
                        (img.displayHeight > 0u && img.displayHeight <= img.height) ? img.displayHeight : img.height;
                    if (copyW == 0u || copyH == 0u || copyW > 1024u || copyH > 1024u ||
                        (copyW >= 700u && copyH >= 500u))
                    {
                        break;
                    }
                    DecodedSpriteEntry entry;
                    entry.sheet = spec.sheet;
                    entry.actionIdx = a;
                    entry.frameIdx = f;
                    entry.w = copyW;
                    entry.h = copyH;
                    entry.srcStrideW = img.width;
                    entry.rgba8 = std::move(img.rgba8);
                    entries.push_back(std::move(entry));
                    break;
                }
            }
        }
    }

    if (entries.empty())
    {
        return false;
    }

    std::sort(entries.begin(), entries.end(),
              [](const DecodedSpriteEntry& lhs, const DecodedSpriteEntry& rhs)
              {
                  if (lhs.h != rhs.h)
                  {
                      return lhs.h > rhs.h;
                  }
                  return lhs.w > rhs.w;
              });

    constexpr std::uint32_t kAtlasW = 2048u;
    constexpr std::uint32_t kAtlasH = 2048u;
    constexpr std::uint32_t kGutter = 2u;
    constexpr float kInvW = 1.0f / static_cast<float>(kAtlasW);
    constexpr float kInvH = 1.0f / static_cast<float>(kAtlasH);
    const std::size_t sliceBytes = static_cast<std::size_t>(kAtlasW) * kAtlasH * 4u;

    std::vector<std::vector<std::uint8_t>> slices;
    slices.emplace_back(sliceBytes, std::uint8_t{0});
    std::uint32_t curSlice = 0u;
    std::uint32_t curX = kGutter;
    std::uint32_t curY = kGutter;
    std::uint32_t rowH = 0u;

    UiSpriteAtlas nextSprites;
    for (const DecodedSpriteEntry& e : entries)
    {
        if (curX + e.w + kGutter > kAtlasW)
        {
            curX = kGutter;
            curY += rowH + kGutter;
            rowH = 0u;
        }
        if (curY + e.h + kGutter > kAtlasH)
        {
            slices.emplace_back(sliceBytes, std::uint8_t{0});
            ++curSlice;
            curX = kGutter;
            curY = kGutter;
            rowH = 0u;
        }
        CopyWithEdgeExtrusion(slices[curSlice], kAtlasW, curX, curY, e);

        UiSpriteRect rect;
        rect.u0 = (static_cast<float>(curX) + 0.5f) * kInvW;
        rect.v0 = (static_cast<float>(curY) + 0.5f) * kInvH;
        rect.u1 = (static_cast<float>(curX + e.w) - 0.5f) * kInvW;
        rect.v1 = (static_cast<float>(curY + e.h) - 0.5f) * kInvH;
        rect.width = e.w;
        rect.height = e.h;
        rect.slice = curSlice;
        rect.valid = true;
        nextSprites.SetEntry(e.sheet, e.actionIdx, e.frameIdx, rect);

        curX += e.w + kGutter;
        rowH = (std::max)(rowH, e.h);
    }

    const std::uint32_t numSlices = static_cast<std::uint32_t>(slices.size());
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kAtlasW;
    desc.Height = kAtlasH;
    desc.MipLevels = 1;
    desc.ArraySize = numSlices;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    std::vector<D3D11_SUBRESOURCE_DATA> initData(numSlices);
    for (std::uint32_t s = 0u; s < numSlices; ++s)
    {
        initData[s].pSysMem = slices[s].data();
        initData[s].SysMemPitch = kAtlasW * 4u;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    srvDesc.Texture2DArray.MostDetailedMip = 0;
    srvDesc.Texture2DArray.MipLevels = 1;
    srvDesc.Texture2DArray.FirstArraySlice = 0;
    srvDesc.Texture2DArray.ArraySize = numSlices;

    ComPtr<ID3D11Texture2D> newTex;
    ComPtr<ID3D11ShaderResourceView> newSrv;
    if (FAILED(d3d->CreateTexture2D(&desc, initData.data(), &newTex)) ||
        FAILED(d3d->CreateShaderResourceView(newTex.Get(), &srvDesc, &newSrv)))
    {
        return false;
    }

    nextSprites.SetLoaded(true, numSlices);

    // Populate legacy 13-part UiSkinAtlasInfo from the multi-slice atlas for backward compatibility.
    struct LegacyMap
    {
        UiSkinPart part;
        UiSpriteSheet sheet;
        std::size_t act;
        std::size_t frm;
    };
    static constexpr std::array<LegacyMap, static_cast<std::size_t>(UiSkinPart::Count)> kLegacy{{
        {UiSkinPart::WindowFrame, UiSpriteSheet::Common, 12u, 5u},
        {UiSkinPart::WindowHeader, UiSpriteSheet::Common, 4u, 0u},
        {UiSkinPart::ButtonNormal, UiSpriteSheet::Common, 1u, 0u},
        {UiSkinPart::ButtonHover, UiSpriteSheet::Common, 1u, 1u},
        {UiSkinPart::ButtonPressed, UiSpriteSheet::Common, 1u, 2u},
        {UiSkinPart::SlotFrame, UiSpriteSheet::Common, 7u, 8u},
        {UiSkinPart::HudBarFrame, UiSpriteSheet::Main, 0u, 0u},
        {UiSkinPart::HpFill, UiSpriteSheet::Main, 0u, 1u},
        {UiSkinPart::FpFill, UiSpriteSheet::Main, 0u, 2u},
        {UiSkinPart::SpFill, UiSpriteSheet::Main, 0u, 3u},
        {UiSkinPart::DpFill, UiSpriteSheet::CharInfo, 2u, 4u},
        {UiSkinPart::LoginPanel, UiSpriteSheet::Login, 7u, 0u},
        {UiSkinPart::MinimapFrame, UiSpriteSheet::Main, 3u, 0u},
    }};
    UiSkinAtlasInfo nextSkin{};
    for (const LegacyMap& m : kLegacy)
    {
        if (const UiSpriteRect* r = nextSprites.Find(m.sheet, m.act, m.frm))
        {
            UiSkinRect& dst = nextSkin.parts[static_cast<std::size_t>(m.part)];
            dst.u0 = r->u0;
            dst.v0 = r->v0;
            dst.u1 = r->u1;
            dst.v1 = r->v1;
            dst.width = r->width;
            dst.height = r->height;
            dst.slice = r->slice;
            dst.valid = true;
            ++nextSkin.partCount;
        }
    }
    nextSkin.loaded = (nextSkin.partCount > 0u);

    skinTex = std::move(newTex);
    skinSrv = std::move(newSrv);
    skinAssetRoot = assetRoot;
    skinAtlas = nextSkin;
    spriteAtlas = std::move(nextSprites);
    return true;
}
} // namespace synaptix::render
