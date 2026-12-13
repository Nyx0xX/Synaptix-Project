#pragma once

#include "assets/MiscAssets.h"
#include "core/Result.h"
#include "render/RenderDeviceNative.h"
#include "render/UiQuadRenderer.h"

#include <array>
#include <cstdint>
#include <d3d11.h>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>
#include <wrl/client.h>

namespace synaptix::render
{
struct alignas(16) UiViewportCB
{
    float invViewport[2]{1.0f / 1920.0f, 1.0f / 1080.0f};
    float pad[2]{0.0f, 0.0f};
};
static_assert(sizeof(UiViewportCB) == 16);

std::array<std::uint8_t, 7> GlyphRows5x7(char ch) noexcept;
std::vector<std::uint8_t> BuildFontAtlasRgba8();
std::vector<std::uint8_t> DecodeSprFrameRgba8(const assets::SprFrame& fr, std::span<const std::uint8_t> raw);

struct UiQuadRenderer::Impl final : public IDeviceResource
{
    RenderDevice* ownerDev = nullptr;
    std::shared_ptr<DeviceResourceRegistry> registry;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
    Microsoft::WRL::ComPtr<ID3D11Buffer> viewportCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> instanceBuffer;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> instanceSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> fontTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> fontSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> iconTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> iconSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> radarTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> radarSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> skinTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> skinSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> loadingTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> loadingSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> bootLoadingTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> bootLoadingSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> titleLogoTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> titleLogoSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> introLogoTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> introLogoSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> mapLoadingFrameTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mapLoadingFrameSrv;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> pointSampler;
    Microsoft::WRL::ComPtr<ID3D11BlendState> alphaBlend;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthDisabled;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> noCullRs;
    std::filesystem::path sprAtlasPath;
    std::filesystem::path radarSprPath;
    std::filesystem::path skinAssetRoot;
    std::filesystem::path loadingDdsPath;
    std::filesystem::path bootLoadingSprPath;
    std::filesystem::path titleLogoSourcePath;
    std::filesystem::path introLogoDdsPath;
    std::filesystem::path mapLoadingFrameSprPath;
    UiSkinAtlasInfo skinAtlas{};
    UiSpriteAtlas spriteAtlas{};
    std::uint32_t iconCount = 0;
    std::uint32_t iconGridCols = 8;
    std::uint32_t iconGridRows = 8;
    bool hasRadar = false;
    bool hasLoadingBackdrop = false;
    bool hasBootLoading = false;
    bool hasTitleLogo = false;
    bool hasIntroLogo = false;
    bool hasMapLoadingFrame = false;

    void OnDeviceLost() noexcept override;
    bool OnDeviceRestored(RenderDevice& dev) override;

    bool UploadSprAtlas(RenderDevice& dev, const std::filesystem::path& path);
    bool UploadMinimapRadar(RenderDevice& dev, const std::filesystem::path& path);
    bool UploadUiSkin(RenderDevice& dev, const std::filesystem::path& assetRoot);
    bool UploadLoadingBackdrop(RenderDevice& dev, const std::filesystem::path& ddsPath);
    bool UploadBootLoading(RenderDevice& dev, const std::filesystem::path& sprPath);
    bool UploadTitleLogo(RenderDevice& dev, const std::filesystem::path& assetRoot);
    bool UploadIntroLogo(RenderDevice& dev, const std::filesystem::path& ddsPath);
    bool UploadMapLoadingFrame(RenderDevice& dev, const std::filesystem::path& sprPath);

    core::Result<void> CreateResources(RenderDevice& dev);
    void ReleaseResources() noexcept;
};
} // namespace synaptix::render
