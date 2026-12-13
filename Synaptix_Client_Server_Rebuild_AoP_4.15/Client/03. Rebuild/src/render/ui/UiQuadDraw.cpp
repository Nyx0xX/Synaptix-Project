#include "render/ui/UiQuadInternal.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace synaptix::render
{
void UiQuadRenderer::Impl::OnDeviceLost() noexcept { ReleaseResources(); }

bool UiQuadRenderer::Impl::OnDeviceRestored(RenderDevice& dev)
{
    if (!CreateResources(dev).Ok())
    {
        return false;
    }
    if (!sprAtlasPath.empty())
    {
        (void)UploadSprAtlas(dev, sprAtlasPath);
    }
    if (!radarSprPath.empty())
    {
        if (!UploadMinimapRadar(dev, radarSprPath))
        {
            hasRadar = false;
        }
    }
    if (!skinAssetRoot.empty())
    {
        if (!UploadUiSkin(dev, skinAssetRoot))
        {
            skinAtlas = {};
            spriteAtlas.Clear();
        }
    }
    if (!loadingDdsPath.empty())
    {
        if (!UploadLoadingBackdrop(dev, loadingDdsPath))
        {
            hasLoadingBackdrop = false;
        }
    }
    if (!bootLoadingSprPath.empty())
    {
        if (!UploadBootLoading(dev, bootLoadingSprPath))
        {
            hasBootLoading = false;
        }
    }
    if (!titleLogoSourcePath.empty())
    {
        if (!UploadTitleLogo(dev, titleLogoSourcePath))
        {
            hasTitleLogo = false;
        }
    }
    if (!introLogoDdsPath.empty())
    {
        if (!UploadIntroLogo(dev, introLogoDdsPath))
        {
            hasIntroLogo = false;
        }
    }
    if (!mapLoadingFrameSprPath.empty())
    {
        if (!UploadMapLoadingFrame(dev, mapLoadingFrameSprPath))
        {
            hasMapLoadingFrame = false;
        }
    }
    return true;
}

UiQuadRenderer::UiQuadRenderer() : impl_(std::make_unique<Impl>()) {}
UiQuadRenderer::~UiQuadRenderer() { Shutdown(); }

core::Result<void> UiQuadRenderer::Initialize(RenderDevice& device)
{
    Shutdown();
    const auto res = impl_->CreateResources(device);
    if (!res)
    {
        return res;
    }
    impl_->registry = device.Native().registry;
    if (impl_->registry != nullptr)
    {
        impl_->registry->Register(impl_.get());
    }
    initialized_ = true;
    return {};
}

core::Result<UiRenderStats> UiQuadRenderer::Draw(RenderDevice& device, std::uint32_t viewportWidth,
                                                 std::uint32_t viewportHeight, std::span<const UiQuadInstance> quads)
{
    UiRenderStats stats{};
    if (!initialized_)
    {
        return core::MakeError("UiQuadRenderer::Draw called before Initialize");
    }
    if (quads.empty() || viewportWidth == 0 || viewportHeight == 0)
    {
        return stats;
    }

    ID3D11DeviceContext* ctx = NativeContext(device);
    if (ctx == nullptr)
    {
        return core::MakeError("UiQuadRenderer: null D3D11 context");
    }

    const std::uint32_t count =
        static_cast<std::uint32_t>(std::min<std::size_t>(quads.size(), kMaxUiQuadInstances));

    D3D11_MAPPED_SUBRESOURCE mappedCb{};
    if (FAILED(ctx->Map(impl_->viewportCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedCb)))
    {
        return core::MakeError("UiQuadRenderer: Map(viewportCb) failed");
    }
    UiViewportCB cb{};
    cb.invViewport[0] = 1.0f / static_cast<float>(viewportWidth);
    cb.invViewport[1] = 1.0f / static_cast<float>(viewportHeight);
    std::memcpy(mappedCb.pData, &cb, sizeof(cb));
    ctx->Unmap(impl_->viewportCb.Get(), 0);

    D3D11_MAPPED_SUBRESOURCE mappedInst{};
    if (FAILED(ctx->Map(impl_->instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedInst)))
    {
        return core::MakeError("UiQuadRenderer: Map(instanceBuffer) failed");
    }
    std::memcpy(mappedInst.pData, quads.data(), count * sizeof(UiQuadInstance));
    ctx->Unmap(impl_->instanceBuffer.Get(), 0);

    const float blendFactor[4]{0.0f, 0.0f, 0.0f, 0.0f};
    ctx->OMSetBlendState(impl_->alphaBlend.Get(), blendFactor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(impl_->depthDisabled.Get(), 0);
    ctx->RSSetState(impl_->noCullRs.Get());

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetIndexBuffer(impl_->indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);

    ID3D11Buffer* cbs[1]{impl_->viewportCb.Get()};
    ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, cbs);
    ID3D11ShaderResourceView* vsSrvs[1]{impl_->instanceSrv.Get()};
    ctx->VSSetShaderResources(0, 1, vsSrvs);

    ctx->PSSetShader(impl_->ps.Get(), nullptr, 0);
    ID3D11ShaderResourceView* psSrvs[9]{
        impl_->fontSrv.Get(),        impl_->iconSrv.Get(),      impl_->radarSrv.Get(),
        impl_->skinSrv.Get(),        impl_->loadingSrv.Get(),   impl_->bootLoadingSrv.Get(),
        impl_->titleLogoSrv.Get(),   impl_->introLogoSrv.Get(), impl_->mapLoadingFrameSrv.Get(),
    };
    ctx->PSSetShaderResources(1, 9, psSrvs);
    ID3D11SamplerState* samps[1]{impl_->pointSampler.Get()};
    ctx->PSSetSamplers(0, 1, samps);

    ctx->DrawIndexedInstanced(6, count, 0, 0, 0);

    ID3D11ShaderResourceView* nullSrvs[9]{};
    ctx->VSSetShaderResources(0, 1, nullSrvs);
    ctx->PSSetShaderResources(1, 9, nullSrvs);
    ctx->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->RSSetState(nullptr);

    stats.quadsDrawn = count;
    stats.drawCalls = 1;
    return stats;
}

bool UiQuadRenderer::LoadIconAtlasFromSpr(const std::filesystem::path& sprPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr)
    {
        return false;
    }
    return impl_->UploadSprAtlas(*impl_->ownerDev, sprPath);
}

bool UiQuadRenderer::HasIconAtlas() const noexcept { return impl_->iconCount > 0u; }

std::uint32_t UiQuadRenderer::LoadedIconCount() const noexcept { return impl_->iconCount; }

std::uint32_t UiQuadRenderer::IconGridCols() const noexcept { return impl_->iconGridCols; }

std::uint32_t UiQuadRenderer::IconGridRows() const noexcept { return impl_->iconGridRows; }

bool UiQuadRenderer::LoadMinimapRadarFromSpr(const std::filesystem::path& sprPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr)
    {
        return false;
    }
    return impl_->UploadMinimapRadar(*impl_->ownerDev, sprPath);
}

bool UiQuadRenderer::LoadMinimapRadarForMap(const std::filesystem::path& assetRoot,
                                          std::string_view minimapSpriteName)
{
    if (!initialized_ || impl_->ownerDev == nullptr || assetRoot.empty())
    {
        return false;
    }
    std::filesystem::path resolved;
    if (!minimapSpriteName.empty())
    {
        const std::string nameStr(minimapSpriteName);
        resolved = assets::ResolveSpriteImagePath(assetRoot, "Map/" + nameStr);
        if (resolved.empty())
        {
            resolved = assets::ResolveSpriteImagePath(assetRoot, "common/Map/" + nameStr);
        }
        if (resolved.empty())
        {
            resolved = assets::ResolveSpriteImagePath(assetRoot, nameStr);
        }
    }
    if (resolved.empty())
    {
        resolved = assets::ResolveSpriteImagePath(assetRoot, "Map/Cor_Field.spr");
    }
    if (resolved.empty())
    {
        resolved = assets::ResolveSpriteImagePath(assetRoot, "common/Map/Cor_Field.spr");
    }
    if (resolved.empty())
    {
        return false;
    }
    return impl_->UploadMinimapRadar(*impl_->ownerDev, resolved);
}

bool UiQuadRenderer::HasMinimapRadar() const noexcept { return impl_->hasRadar; }

bool UiQuadRenderer::LoadUiSkinFromInstall(const std::filesystem::path& assetRoot)
{
    if (!initialized_ || impl_->ownerDev == nullptr)
    {
        return false;
    }
    return impl_->UploadUiSkin(*impl_->ownerDev, assetRoot);
}

bool UiQuadRenderer::HasUiSkin() const noexcept { return impl_->skinAtlas.loaded; }

std::uint32_t UiQuadRenderer::LoadedSkinPartCount() const noexcept { return impl_->skinAtlas.partCount; }

const UiSkinAtlasInfo& UiQuadRenderer::SkinAtlas() const noexcept { return impl_->skinAtlas; }

const UiSpriteAtlas& UiQuadRenderer::SpriteAtlas() const noexcept { return impl_->spriteAtlas; }

bool UiQuadRenderer::LoadLoadingBackdropFromDds(const std::filesystem::path& ddsPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr || ddsPath.empty())
    {
        return false;
    }
    return impl_->UploadLoadingBackdrop(*impl_->ownerDev, ddsPath);
}

bool UiQuadRenderer::HasLoadingBackdrop() const noexcept { return impl_->hasLoadingBackdrop; }

bool UiQuadRenderer::LoadBootLoadingFromSpr(const std::filesystem::path& sprPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr || sprPath.empty())
    {
        return false;
    }
    return impl_->UploadBootLoading(*impl_->ownerDev, sprPath);
}

bool UiQuadRenderer::HasBootLoading() const noexcept { return impl_->hasBootLoading; }

bool UiQuadRenderer::LoadTitleLogoFromFile(const std::filesystem::path& assetRoot)
{
    if (!initialized_ || impl_->ownerDev == nullptr || assetRoot.empty())
    {
        return false;
    }
    return impl_->UploadTitleLogo(*impl_->ownerDev, assetRoot);
}

bool UiQuadRenderer::HasTitleLogo() const noexcept { return impl_->hasTitleLogo; }

bool UiQuadRenderer::LoadIntroLogoFromDds(const std::filesystem::path& ddsPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr || ddsPath.empty())
    {
        return false;
    }
    return impl_->UploadIntroLogo(*impl_->ownerDev, ddsPath);
}

bool UiQuadRenderer::HasIntroLogo() const noexcept { return impl_->hasIntroLogo; }

bool UiQuadRenderer::LoadMapLoadingFrameFromSpr(const std::filesystem::path& sprPath)
{
    if (!initialized_ || impl_->ownerDev == nullptr || sprPath.empty())
    {
        return false;
    }
    return impl_->UploadMapLoadingFrame(*impl_->ownerDev, sprPath);
}

bool UiQuadRenderer::HasMapLoadingFrame() const noexcept { return impl_->hasMapLoadingFrame; }

void UiQuadRenderer::Shutdown() noexcept
{
    if (impl_->registry != nullptr)
    {
        impl_->registry->Unregister(impl_.get());
        impl_->registry.reset();
    }
    impl_->ReleaseResources();
    impl_->ownerDev = nullptr;
    impl_->iconCount = 0;
    impl_->iconGridCols = 8;
    impl_->iconGridRows = 8;
    impl_->sprAtlasPath.clear();
    impl_->hasRadar = false;
    impl_->radarSprPath.clear();
    impl_->skinAssetRoot.clear();
    impl_->skinAtlas = {};
    impl_->spriteAtlas.Clear();
    impl_->hasLoadingBackdrop = false;
    impl_->loadingDdsPath.clear();
    impl_->hasBootLoading = false;
    impl_->bootLoadingSprPath.clear();
    impl_->hasTitleLogo = false;
    impl_->titleLogoSourcePath.clear();
    impl_->hasIntroLogo = false;
    impl_->introLogoDdsPath.clear();
    impl_->hasMapLoadingFrame = false;
    impl_->mapLoadingFrameSprPath.clear();
    initialized_ = false;
}
} // namespace synaptix::render
