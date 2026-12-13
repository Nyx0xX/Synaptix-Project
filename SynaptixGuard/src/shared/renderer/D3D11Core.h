#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace Synaptix::Renderer {

/// Exact RF Online 4.15 FVF 0x144 screen-quad vertex layout verified from sub_8B4AA0 (stride = 28 bytes).
struct ScreenQuadVertex {
    float    x;
    float    y;
    float    z;
    float    rhw;
    uint32_t diffuse; // D3DCOLOR (0xAARRGGBB; little-endian memory bytes [B, G, R, A])
    float    u;
    float    v;
};
static_assert(sizeof(ScreenQuadVertex) == 28, "RF 4.15 FVF 0x144 vertex stride must remain 28 bytes");

enum class InitStatus : uint8_t {
    Ok = 0,
    InvalidArguments,
    UnsupportedFeatureLevel,
    DeviceCreationFailed,
    SwapChainCreationFailed,
    TargetCreationFailed,
    ShaderCompileFailed,
    StateCreationFailed
};

enum class SwapModel : uint8_t {
    Unknown = 0,
    FlipDiscard,
    LegacyDiscard
};

enum class TextureAddressMode : uint8_t {
    Wrap = 1,  // Matches D3DTADDRESS_WRAP
    Clamp = 3  // Matches D3DTADDRESS_CLAMP
};

/// Maps D3D9 D3DBLEND integer codes (1..15) so Bridge & tests share one blend table.
enum class D3D9BlendFactor : uint8_t {
    Zero         = 1,
    One          = 2,
    SrcColor     = 3,
    InvSrcColor  = 4,
    SrcAlpha     = 5,
    InvSrcAlpha  = 6,
    DestAlpha    = 7,
    InvDestAlpha = 8,
    DestColor    = 9,
    InvDestColor = 10
};

struct ScreenQuadState {
    bool               alphaBlendEnable = true;
    D3D9BlendFactor    srcBlend         = D3D9BlendFactor::SrcAlpha;
    D3D9BlendFactor    destBlend        = D3D9BlendFactor::InvSrcAlpha;
    bool               alphaTestEnable  = false;
    uint8_t            alphaRef         = 0;
    TextureAddressMode addressU         = TextureAddressMode::Clamp;
    TextureAddressMode addressV         = TextureAddressMode::Clamp;
    bool               linearFilter     = false; // Point default preserves exact 1:1 texel alignment tests
    bool               scissorEnable    = false;
    RECT               scissorRect{};
};

struct D3D11InitOptions {
    HWND     window      = nullptr;
    uint32_t width       = 0;
    uint32_t height      = 0;
    bool     allowWarp   = false;
    bool     forceWarp   = false;
    bool     debugLayer  = false;
    bool     vsync       = false;
};

struct D3D11Texture {
    Microsoft::WRL::ComPtr<ID3D11Texture2D>          texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    uint32_t                                         width  = 0;
    uint32_t                                         height = 0;

    bool Valid() const noexcept { return texture && srv && width > 0 && height > 0; }
    void Reset() noexcept { srv.Reset(); texture.Reset(); width = 0; height = 0; }
};

/// Populates a 4-vertex D3DPT_TRIANGLESTRIP quad matching RF Online 4.15 sub_8B4AA0 (-0.5f DX9 pixel offset).
inline void BuildScreenQuadStrip(
    float x, float y, float z, float rhw,
    float width, float height,
    float u0, float u1, float v0, float v1,
    uint32_t diffuseARGB,
    ScreenQuadVertex (&out)[4]) noexcept
{
    const float left   = x - 0.5f;
    const float right  = x + width - 0.5f;
    const float top    = y - 0.5f;
    const float bottom = y + height - 0.5f;

    out[0] = { left,  bottom, z, rhw, diffuseARGB, u0, v1 };
    out[1] = { left,  top,    z, rhw, diffuseARGB, u0, v0 };
    out[2] = { right, bottom, z, rhw, diffuseARGB, u1, v1 };
    out[3] = { right, top,    z, rhw, diffuseARGB, u1, v0 };
}

/// Applies native RF sub_8AF4B0 blend flag overrides onto a ScreenQuadState.
inline void ApplyRFBlendFlag(uint8_t blendFlag, ScreenQuadState& state) noexcept {
    if (blendFlag == 0) return;
    state.alphaBlendEnable = true;
    switch (blendFlag & 0x0Fu) {
    case 1:
        state.alphaTestEnable = true;
        state.srcBlend        = D3D9BlendFactor::SrcAlpha;
        state.destBlend       = D3D9BlendFactor::InvSrcAlpha;
        break;
    case 2:
    case 0x0E:
        state.srcBlend  = D3D9BlendFactor::SrcAlpha;
        state.destBlend = D3D9BlendFactor::InvSrcColor;
        break;
    case 3:
        state.srcBlend  = D3D9BlendFactor::SrcAlpha;
        state.destBlend = D3D9BlendFactor::One;
        break;
    case 6:
        state.srcBlend  = D3D9BlendFactor::InvSrcAlpha;
        state.destBlend = D3D9BlendFactor::Zero;
        break;
    case 8:
        state.srcBlend  = D3D9BlendFactor::One;
        state.destBlend = D3D9BlendFactor::InvSrcColor;
        break;
    case 0x0A:
        state.srcBlend  = D3D9BlendFactor::DestColor;
        state.destBlend = D3D9BlendFactor::SrcColor;
        break;
    case 0x0B:
        state.srcBlend  = D3D9BlendFactor::Zero;
        state.destBlend = D3D9BlendFactor::InvSrcColor;
        break;
    default:
        break;
    }
}

/// Portable Win32/x64 D3D11 core backend owning device, swap chain, caches, and 2D screen-quad pipeline.
class D3D11Core {
public:
    D3D11Core() = default;
    ~D3D11Core();

    D3D11Core(const D3D11Core&) = delete;
    D3D11Core& operator=(const D3D11Core&) = delete;

    InitStatus Init(const D3D11InitOptions& options);
    void       Release() noexcept;
    bool       Resize(uint32_t width, uint32_t height);

    bool CreateTextureBGRA8(uint32_t width, uint32_t height, const uint32_t* pixelsBGRA, D3D11Texture& outTex) const;

    void BeginFrame(float clearR, float clearG, float clearB, float clearA);
    void SetViewport(float x, float y, float width, float height, float minDepth = 0.0f, float maxDepth = 1.0f);
    bool DrawScreenQuadStrip(const ScreenQuadVertex* vertices, uint32_t vertexCount,
                             const D3D11Texture* texture, const ScreenQuadState& state);
    HRESULT PresentFrame(bool vsync);

    bool ReadbackBackBufferBGRA(uint32_t& outWidth, uint32_t& outHeight, std::vector<uint32_t>& outPixelsBGRA) const;

    bool              IsReady() const noexcept { return ready_; }
    bool              IsDebugLayerActive() const noexcept { return debugLayerActive_; }
    bool              IsWarpDevice() const noexcept { return warpDevice_; }
    D3D_FEATURE_LEVEL FeatureLevel() const noexcept { return featureLevel_; }
    SwapModel         ActiveSwapModel() const noexcept { return swapModel_; }
    uint32_t          Width() const noexcept { return width_; }
    uint32_t          Height() const noexcept { return height_; }
    HRESULT           LastHResult() const noexcept { return lastHr_; }
    const std::string& LastError() const noexcept { return lastError_; }

    ID3D11Device*        Device() const noexcept { return device_.Get(); }
    ID3D11DeviceContext* Context() const noexcept { return context_.Get(); }
    IDXGISwapChain*      SwapChain() const noexcept { return swapChain_.Get(); }

private:
    bool CreateSwapChainAndTargets(HWND hwnd, uint32_t width, uint32_t height);
    bool CreateRenderAndDepthViews(uint32_t width, uint32_t height);
    bool CreateQuadPipelineResources();
    ID3D11BlendState*   GetOrCreateBlendState(const ScreenQuadState& state);
    ID3D11SamplerState* GetOrCreateSamplerState(const ScreenQuadState& state);
    void                BindActiveRenderTargets() noexcept;
    void                AssertContextThread() const noexcept;

    bool              ready_            = false;
    bool              debugLayerActive_ = false;
    bool              warpDevice_       = false;
    bool              tearingSupported_ = false;
    bool              defaultVsync_     = false;
    DWORD             contextOwnerTid_  = 0;
    HWND              hwnd_             = nullptr;
    uint32_t          width_            = 0;
    uint32_t          height_           = 0;
    D3D_FEATURE_LEVEL featureLevel_     = D3D_FEATURE_LEVEL_9_1;
    SwapModel         swapModel_        = SwapModel::Unknown;
    HRESULT           lastHr_           = S_OK;
    std::string       lastError_;

    D3D11_VIEWPORT    activeViewport_{};
    UINT              vbCapacityVertices_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Device>             device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>      context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain>           swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView>   rtv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>          depthTex_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView>   dsv_;

    Microsoft::WRL::ComPtr<ID3D11VertexShader>       quadVs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>        quadPs_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>        quadLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer>             quadVb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer>             quadCb_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState>  depthDisabledState_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState>    rasterNoScissor_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState>    rasterScissor_;

    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID3D11BlendState>>   blendCache_;
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID3D11SamplerState>> samplerCache_;
};

} // namespace Synaptix::Renderer
