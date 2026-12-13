#include "renderer/D3D11Core.h"

#include <dxgi1_5.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cassert>
#include <cstdio>

namespace Synaptix::Renderer {
namespace {

struct alignas(16) ScreenQuadConstants {
    float viewportPos[2];  // x, y
    float viewportSize[2]; // w, h
    float hasTexture;
    float alphaTestEnable;
    float alphaRef;
    float pad;
};
static_assert(sizeof(ScreenQuadConstants) == 32, "Constant buffer size must match 16-byte register packing");

constexpr const char* kScreenQuadHLSL = R"(
cbuffer QuadCB : register(b0)
{
    float2 gViewportPos;
    float2 gViewportSize;
    float  gHasTexture;
    float  gAlphaTestEnable;
    float  gAlphaRef;
    float  gPad;
};

Texture2D    gTex     : register(t0);
SamplerState gSampler : register(s0);

struct VSInput
{
    float4 PosRhw  : POSITION;
    float4 Diffuse : COLOR0;
    float2 UV      : TEXCOORD0;
};

struct PSInput
{
    float4 Pos     : SV_POSITION;
    float4 Diffuse : COLOR0;
    float2 UV      : TEXCOORD0;
};

PSInput VS_Main(VSInput input)
{
    PSInput output;
    // RF 4.15 sub_8B4AA0 subtracts 0.5 for D3D9 pixel centers; restore +0.5 at D3D11 NDC boundary.
    float px = input.PosRhw.x + 0.5f - gViewportPos.x;
    float py = input.PosRhw.y + 0.5f - gViewportPos.y;
    float ndcX = (px / gViewportSize.x) * 2.0f - 1.0f;
    float ndcY = 1.0f - (py / gViewportSize.y) * 2.0f;
    output.Pos = float4(ndcX, ndcY, saturate(input.PosRhw.z), 1.0f);
    output.Diffuse = input.Diffuse;
    output.UV = input.UV;
    return output;
}

float4 PS_Main(PSInput input) : SV_TARGET
{
    float4 color = input.Diffuse;
    if (gHasTexture > 0.5f)
    {
        color *= gTex.Sample(gSampler, input.UV);
    }
    if (gAlphaTestEnable > 0.5f)
    {
        clip(color.a - gAlphaRef + (0.25f / 255.0f));
    }
    return color;
}
)";

D3D11_BLEND TranslateD3D9Blend(D3D9BlendFactor factor, bool isAlphaChannel) noexcept {
    switch (factor) {
    case D3D9BlendFactor::Zero:         return D3D11_BLEND_ZERO;
    case D3D9BlendFactor::One:          return D3D11_BLEND_ONE;
    case D3D9BlendFactor::SrcColor:     return isAlphaChannel ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case D3D9BlendFactor::InvSrcColor:  return isAlphaChannel ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case D3D9BlendFactor::SrcAlpha:     return D3D11_BLEND_SRC_ALPHA;
    case D3D9BlendFactor::InvSrcAlpha:  return D3D11_BLEND_INV_SRC_ALPHA;
    case D3D9BlendFactor::DestAlpha:    return D3D11_BLEND_DEST_ALPHA;
    case D3D9BlendFactor::InvDestAlpha: return D3D11_BLEND_INV_DEST_ALPHA;
    case D3D9BlendFactor::DestColor:    return isAlphaChannel ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case D3D9BlendFactor::InvDestColor: return isAlphaChannel ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    default:                            return D3D11_BLEND_ONE;
    }
}

bool CompileShaderFromSource(
    const char* entryPoint,
    const char* targetProfile,
    Microsoft::WRL::ComPtr<ID3DBlob>& outBytecode,
    HRESULT& outHr,
    std::string& outError)
{
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    outHr = D3DCompile(
        kScreenQuadHLSL,
        std::strlen(kScreenQuadHLSL),
        "SynaptixScreenQuad.hlsl",
        nullptr,
        nullptr,
        entryPoint,
        targetProfile,
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        outBytecode.GetAddressOf(),
        errors.GetAddressOf());
    if (FAILED(outHr)) {
        if (errors && errors->GetBufferPointer()) {
            outError.assign(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize());
        } else {
            char buf[64]{};
            snprintf(buf, sizeof(buf), "D3DCompile(%s) failed hr=0x%08lX", entryPoint, static_cast<unsigned long>(outHr));
            outError = buf;
        }
        return false;
    }
    return true;
}

bool QueryTearingSupport(IDXGIFactory2* factory2) noexcept {
    if (!factory2) return false;
    Microsoft::WRL::ComPtr<IDXGIFactory5> factory5;
    if (FAILED(factory2->QueryInterface(IID_PPV_ARGS(factory5.GetAddressOf())))) return false;
    BOOL allowTearing = FALSE;
    if (FAILED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing)))) {
        return false;
    }
    return allowTearing == TRUE;
}

} // namespace

D3D11Core::~D3D11Core() {
    Release();
}

InitStatus D3D11Core::Init(const D3D11InitOptions& options) {
    Release();
    if (!options.window || options.width == 0 || options.height == 0) {
        lastHr_ = E_INVALIDARG;
        lastError_ = "Invalid window handle or dimensions";
        return InitStatus::InvalidArguments;
    }

    hwnd_ = options.window;
    defaultVsync_ = options.vsync;

    constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };

    auto tryCreateDevice = [&](D3D_DRIVER_TYPE driver, UINT flags) -> HRESULT {
        return D3D11CreateDevice(
            nullptr,
            driver,
            nullptr,
            flags,
            kLevels,
            static_cast<UINT>(_countof(kLevels)),
            D3D11_SDK_VERSION,
            device_.GetAddressOf(),
            &featureLevel_,
            context_.GetAddressOf());
    };

    const UINT baseFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED;
    HRESULT hr = E_FAIL;
    if (!options.forceWarp) {
        if (options.debugLayer) {
            hr = tryCreateDevice(D3D_DRIVER_TYPE_HARDWARE, baseFlags | D3D11_CREATE_DEVICE_DEBUG);
            if (SUCCEEDED(hr)) {
                debugLayerActive_ = true;
            }
        }
        if (FAILED(hr)) {
            hr = tryCreateDevice(D3D_DRIVER_TYPE_HARDWARE, baseFlags);
            debugLayerActive_ = false;
        }
    }
    if (FAILED(hr) && (options.allowWarp || options.forceWarp)) {
        if (options.debugLayer) {
            hr = tryCreateDevice(D3D_DRIVER_TYPE_WARP, baseFlags | D3D11_CREATE_DEVICE_DEBUG);
            if (SUCCEEDED(hr)) debugLayerActive_ = true;
        }
        if (FAILED(hr)) {
            hr = tryCreateDevice(D3D_DRIVER_TYPE_WARP, baseFlags);
            debugLayerActive_ = false;
        }
        if (SUCCEEDED(hr)) warpDevice_ = true;
    }

    lastHr_ = hr;
    if (FAILED(hr) || !device_ || !context_) {
        Release();
        lastError_ = (hr == DXGI_ERROR_UNSUPPORTED || hr == E_INVALIDARG)
            ? "Hardware adapter lacks minimum Feature Level 10_0"
            : "D3D11CreateDevice failed";
        return (hr == DXGI_ERROR_UNSUPPORTED || hr == E_INVALIDARG)
            ? InitStatus::UnsupportedFeatureLevel
            : InitStatus::DeviceCreationFailed;
    }

    if (featureLevel_ < D3D_FEATURE_LEVEL_10_0) {
        Release();
        lastHr_ = DXGI_ERROR_UNSUPPORTED;
        lastError_ = "Selected feature level below 10_0";
        return InitStatus::UnsupportedFeatureLevel;
    }

    if (!CreateSwapChainAndTargets(options.window, options.width, options.height)) {
        const HRESULT savedHr = lastHr_;
        const std::string savedErr = lastError_;
        Release();
        lastHr_ = savedHr;
        lastError_ = savedErr;
        return InitStatus::SwapChainCreationFailed;
    }

    if (!CreateQuadPipelineResources()) {
        const HRESULT savedHr = lastHr_;
        const std::string savedErr = lastError_;
        Release();
        lastHr_ = savedHr;
        lastError_ = savedErr;
        return InitStatus::ShaderCompileFailed;
    }

    SetViewport(0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_));
    contextOwnerTid_ = GetCurrentThreadId();
    ready_ = true;
    lastHr_ = S_OK;
    return InitStatus::Ok;
}

void D3D11Core::AssertContextThread() const noexcept {
#ifdef _DEBUG
    assert(contextOwnerTid_ == 0 || contextOwnerTid_ == GetCurrentThreadId());
#endif
}

void D3D11Core::Release() noexcept {
    if (context_) {
        context_->ClearState();
    }
    contextOwnerTid_ = 0;

    blendCache_.clear();
    samplerCache_.clear();
    rasterScissor_.Reset();
    rasterNoScissor_.Reset();
    depthDisabledState_.Reset();
    quadCb_.Reset();
    quadVb_.Reset();
    quadLayout_.Reset();
    quadPs_.Reset();
    quadVs_.Reset();

    dsv_.Reset();
    depthTex_.Reset();
    rtv_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();

    ready_ = false;
    debugLayerActive_ = false;
    warpDevice_ = false;
    tearingSupported_ = false;
    hwnd_ = nullptr;
    width_ = 0;
    height_ = 0;
    vbCapacityVertices_ = 0;
    swapModel_ = SwapModel::Unknown;
}

bool D3D11Core::CreateSwapChainAndTargets(HWND hwnd, uint32_t width, uint32_t height) {
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    lastHr_ = device_->QueryInterface(IID_PPV_ARGS(dxgiDevice.GetAddressOf()));
    if (FAILED(lastHr_)) {
        lastError_ = "QueryInterface(IDXGIDevice) failed";
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    lastHr_ = dxgiDevice->GetAdapter(adapter.GetAddressOf());
    if (FAILED(lastHr_)) {
        lastError_ = "IDXGIDevice::GetAdapter failed";
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIFactory1> factory1;
    lastHr_ = adapter->GetParent(IID_PPV_ARGS(factory1.GetAddressOf()));
    if (FAILED(lastHr_)) {
        lastError_ = "IDXGIAdapter::GetParent(IDXGIFactory1) failed";
        return false;
    }

    factory1->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory2;
    if (SUCCEEDED(factory1->QueryInterface(IID_PPV_ARGS(factory2.GetAddressOf())))) {
        tearingSupported_ = QueryTearingSupport(factory2.Get());

        DXGI_SWAP_CHAIN_DESC1 desc1{};
        desc1.Width = width;
        desc1.Height = height;
        desc1.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc1.Stereo = FALSE;
        desc1.SampleDesc.Count = 1;
        desc1.SampleDesc.Quality = 0;
        desc1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc1.BufferCount = 2;
        desc1.Scaling = DXGI_SCALING_STRETCH;
        desc1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc1.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc1.Flags = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;

        Microsoft::WRL::ComPtr<IDXGISwapChain1> swap1;
        HRESULT flipHr = factory2->CreateSwapChainForHwnd(
            device_.Get(), hwnd, &desc1, nullptr, nullptr, swap1.GetAddressOf());
        if (SUCCEEDED(flipHr) && swap1) {
            lastHr_ = swap1->QueryInterface(IID_PPV_ARGS(swapChain_.GetAddressOf()));
            if (SUCCEEDED(lastHr_)) {
                swapModel_ = SwapModel::FlipDiscard;
                return CreateRenderAndDepthViews(width, height);
            }
        }
    }

    tearingSupported_ = false;
    DXGI_SWAP_CHAIN_DESC legacyDesc{};
    legacyDesc.BufferCount = 1;
    legacyDesc.BufferDesc.Width = width;
    legacyDesc.BufferDesc.Height = height;
    legacyDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    legacyDesc.BufferDesc.RefreshRate.Numerator = 0;
    legacyDesc.BufferDesc.RefreshRate.Denominator = 1;
    legacyDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    legacyDesc.OutputWindow = hwnd;
    legacyDesc.SampleDesc.Count = 1;
    legacyDesc.SampleDesc.Quality = 0;
    legacyDesc.Windowed = TRUE;
    legacyDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    lastHr_ = factory1->CreateSwapChain(device_.Get(), &legacyDesc, swapChain_.GetAddressOf());
    if (FAILED(lastHr_) || !swapChain_) {
        lastError_ = "CreateSwapChain failed";
        return false;
    }

    swapModel_ = SwapModel::LegacyDiscard;
    return CreateRenderAndDepthViews(width, height);
}

bool D3D11Core::CreateRenderAndDepthViews(uint32_t width, uint32_t height) {
    dsv_.Reset();
    depthTex_.Reset();
    rtv_.Reset();

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    lastHr_ = swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()));
    if (FAILED(lastHr_)) {
        lastError_ = "IDXGISwapChain::GetBuffer failed";
        return false;
    }

    lastHr_ = device_->CreateRenderTargetView(backBuffer.Get(), nullptr, rtv_.GetAddressOf());
    if (FAILED(lastHr_)) {
        lastError_ = "CreateRenderTargetView failed";
        return false;
    }

    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.SampleDesc.Quality = 0;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    lastHr_ = device_->CreateTexture2D(&depthDesc, nullptr, depthTex_.GetAddressOf());
    if (FAILED(lastHr_)) {
        lastError_ = "CreateTexture2D(DepthStencil) failed";
        return false;
    }

    lastHr_ = device_->CreateDepthStencilView(depthTex_.Get(), nullptr, dsv_.GetAddressOf());
    if (FAILED(lastHr_)) {
        lastError_ = "CreateDepthStencilView failed";
        return false;
    }

    width_ = width;
    height_ = height;
    return true;
}

bool D3D11Core::Resize(uint32_t width, uint32_t height) {
    if (!ready_ || !swapChain_ || width == 0 || height == 0) return false;
    AssertContextThread();

    if (context_) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
    }
    dsv_.Reset();
    depthTex_.Reset();
    rtv_.Reset();

    const UINT flags = (swapModel_ == SwapModel::FlipDiscard && tearingSupported_)
        ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING
        : 0u;
    lastHr_ = swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, flags);
    if (FAILED(lastHr_)) {
        lastError_ = "IDXGISwapChain::ResizeBuffers failed";
        return false;
    }

    if (!CreateRenderAndDepthViews(width, height)) {
        return false;
    }
    SetViewport(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    return true;
}

bool D3D11Core::CreateQuadPipelineResources() {
    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
    if (!CompileShaderFromSource("VS_Main", "vs_4_0", vsBlob, lastHr_, lastError_) ||
        !CompileShaderFromSource("PS_Main", "ps_4_0", psBlob, lastHr_, lastError_)) {
        return false;
    }

    lastHr_ = device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, quadVs_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateVertexShader failed"; return false; }

    lastHr_ = device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, quadPs_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreatePixelShader failed"; return false; }

    constexpr D3D11_INPUT_ELEMENT_DESC kInputElems[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(ScreenQuadVertex, x),       D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,     0, offsetof(ScreenQuadVertex, diffuse), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, offsetof(ScreenQuadVertex, u),       D3D11_INPUT_PER_VERTEX_DATA, 0 }
    };
    lastHr_ = device_->CreateInputLayout(
        kInputElems, static_cast<UINT>(_countof(kInputElems)),
        vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), quadLayout_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateInputLayout failed"; return false; }

    vbCapacityVertices_ = 256;
    D3D11_BUFFER_DESC vbDesc{};
    vbDesc.ByteWidth = vbCapacityVertices_ * sizeof(ScreenQuadVertex);
    vbDesc.Usage = D3D11_USAGE_DYNAMIC;
    vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    lastHr_ = device_->CreateBuffer(&vbDesc, nullptr, quadVb_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateBuffer(VertexBuffer) failed"; return false; }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(ScreenQuadConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    lastHr_ = device_->CreateBuffer(&cbDesc, nullptr, quadCb_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateBuffer(ConstantBuffer) failed"; return false; }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = FALSE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dsDesc.StencilEnable = FALSE;
    lastHr_ = device_->CreateDepthStencilState(&dsDesc, depthDisabledState_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateDepthStencilState failed"; return false; }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.DepthClipEnable = FALSE;
    rsDesc.ScissorEnable = FALSE;
    lastHr_ = device_->CreateRasterizerState(&rsDesc, rasterNoScissor_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateRasterizerState(no-scissor) failed"; return false; }

    rsDesc.ScissorEnable = TRUE;
    lastHr_ = device_->CreateRasterizerState(&rsDesc, rasterScissor_.GetAddressOf());
    if (FAILED(lastHr_)) { lastError_ = "CreateRasterizerState(scissor) failed"; return false; }

    return true;
}

bool D3D11Core::CreateTextureBGRA8(uint32_t width, uint32_t height, const uint32_t* pixelsBGRA, D3D11Texture& outTex) const {
    outTex.Reset();
    if (!device_ || width == 0 || height == 0 || !pixelsBGRA) return false;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = pixelsBGRA;
    initData.SysMemPitch = width * sizeof(uint32_t);

    HRESULT hr = device_->CreateTexture2D(&desc, &initData, outTex.texture.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    hr = device_->CreateShaderResourceView(outTex.texture.Get(), &srvDesc, outTex.srv.GetAddressOf());
    if (FAILED(hr)) {
        outTex.Reset();
        return false;
    }

    outTex.width = width;
    outTex.height = height;
    return true;
}

ID3D11BlendState* D3D11Core::GetOrCreateBlendState(const ScreenQuadState& state) {
    const uint32_t key = (state.alphaBlendEnable ? 1u : 0u)
        | (static_cast<uint32_t>(state.srcBlend) << 1)
        | (static_cast<uint32_t>(state.destBlend) << 8);
    if (const auto it = blendCache_.find(key); it != blendCache_.end()) {
        return it->second.Get();
    }

    D3D11_BLEND_DESC desc{};
    desc.AlphaToCoverageEnable = FALSE;
    desc.IndependentBlendEnable = FALSE;
    desc.RenderTarget[0].BlendEnable = state.alphaBlendEnable ? TRUE : FALSE;
    desc.RenderTarget[0].SrcBlend = TranslateD3D9Blend(state.srcBlend, false);
    desc.RenderTarget[0].DestBlend = TranslateD3D9Blend(state.destBlend, false);
    desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    desc.RenderTarget[0].SrcBlendAlpha = TranslateD3D9Blend(state.srcBlend, true);
    desc.RenderTarget[0].DestBlendAlpha = TranslateD3D9Blend(state.destBlend, true);
    desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    Microsoft::WRL::ComPtr<ID3D11BlendState> created;
    if (FAILED(device_->CreateBlendState(&desc, created.GetAddressOf()))) {
        return nullptr;
    }
    blendCache_[key] = created;
    return created.Get();
}

ID3D11SamplerState* D3D11Core::GetOrCreateSamplerState(const ScreenQuadState& state) {
    const uint32_t key = (static_cast<uint32_t>(state.addressU) & 0xFFu)
        | ((static_cast<uint32_t>(state.addressV) & 0xFFu) << 8)
        | (state.linearFilter ? (1u << 16) : 0u);
    if (const auto it = samplerCache_.find(key); it != samplerCache_.end()) {
        return it->second.Get();
    }

    D3D11_SAMPLER_DESC desc{};
    desc.Filter = state.linearFilter ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
    desc.AddressU = (state.addressU == TextureAddressMode::Clamp) ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
    desc.AddressV = (state.addressV == TextureAddressMode::Clamp) ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
    desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    desc.MinLOD = 0.0f;
    desc.MaxLOD = D3D11_FLOAT32_MAX;

    Microsoft::WRL::ComPtr<ID3D11SamplerState> created;
    if (FAILED(device_->CreateSamplerState(&desc, created.GetAddressOf()))) {
        return nullptr;
    }
    samplerCache_[key] = created;
    return created.Get();
}

void D3D11Core::BindActiveRenderTargets() noexcept {
    ID3D11RenderTargetView* rtvs[] = { rtv_.Get() };
    context_->OMSetRenderTargets(1, rtvs, dsv_.Get());
}

void D3D11Core::BeginFrame(float clearR, float clearG, float clearB, float clearA) {
    if (!ready_ || !context_ || !rtv_) return;
    AssertContextThread();
    BindActiveRenderTargets();
    const float clearColor[4] = { clearR, clearG, clearB, clearA };
    context_->ClearRenderTargetView(rtv_.Get(), clearColor);
    if (dsv_) {
        context_->ClearDepthStencilView(dsv_.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    }
}

void D3D11Core::SetViewport(float x, float y, float width, float height, float minDepth, float maxDepth) {
    activeViewport_.TopLeftX = x;
    activeViewport_.TopLeftY = y;
    activeViewport_.Width = (std::max)(width, 1.0f);
    activeViewport_.Height = (std::max)(height, 1.0f);
    activeViewport_.MinDepth = minDepth;
    activeViewport_.MaxDepth = maxDepth;
    if (context_) {
        context_->RSSetViewports(1, &activeViewport_);
    }
}

bool D3D11Core::DrawScreenQuadStrip(
    const ScreenQuadVertex* vertices,
    uint32_t vertexCount,
    const D3D11Texture* texture,
    const ScreenQuadState& state)
{
    if (!ready_ || !context_ || !vertices || vertexCount < 4) return false;
    AssertContextThread();
    if (vertexCount > vbCapacityVertices_) return false;

    D3D11_MAPPED_SUBRESOURCE mappedVb{};
    if (FAILED(context_->Map(quadVb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedVb))) {
        return false;
    }
    std::memcpy(mappedVb.pData, vertices, static_cast<size_t>(vertexCount) * sizeof(ScreenQuadVertex));
    context_->Unmap(quadVb_.Get(), 0);

    D3D11_MAPPED_SUBRESOURCE mappedCb{};
    if (FAILED(context_->Map(quadCb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedCb))) {
        return false;
    }
    auto* cb = static_cast<ScreenQuadConstants*>(mappedCb.pData);
    cb->viewportPos[0] = activeViewport_.TopLeftX;
    cb->viewportPos[1] = activeViewport_.TopLeftY;
    cb->viewportSize[0] = activeViewport_.Width;
    cb->viewportSize[1] = activeViewport_.Height;
    cb->hasTexture = (texture && texture->Valid()) ? 1.0f : 0.0f;
    cb->alphaTestEnable = state.alphaTestEnable ? 1.0f : 0.0f;
    cb->alphaRef = static_cast<float>(state.alphaRef) / 255.0f;
    cb->pad = 0.0f;
    context_->Unmap(quadCb_.Get(), 0);

    ID3D11BlendState* blend = GetOrCreateBlendState(state);
    ID3D11SamplerState* sampler = GetOrCreateSamplerState(state);
    if (!blend || !sampler) return false;

    BindActiveRenderTargets();
    context_->RSSetViewports(1, &activeViewport_);
    context_->RSSetState(state.scissorEnable ? rasterScissor_.Get() : rasterNoScissor_.Get());
    if (state.scissorEnable) {
        const D3D11_RECT rect{ state.scissorRect.left, state.scissorRect.top, state.scissorRect.right, state.scissorRect.bottom };
        context_->RSSetScissorRects(1, &rect);
    }

    const UINT stride = sizeof(ScreenQuadVertex);
    const UINT offset = 0;
    ID3D11Buffer* vbPtr = quadVb_.Get();
    ID3D11Buffer* cbPtr = quadCb_.Get();
    ID3D11ShaderResourceView* srvPtr = (texture && texture->Valid()) ? texture->srv.Get() : nullptr;

    context_->IASetInputLayout(quadLayout_.Get());
    context_->IASetVertexBuffers(0, 1, &vbPtr, &stride, &offset);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    context_->VSSetShader(quadVs_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, &cbPtr);
    context_->PSSetShader(quadPs_.Get(), nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, &cbPtr);
    context_->PSSetShaderResources(0, 1, &srvPtr);
    context_->PSSetSamplers(0, 1, &sampler);

    constexpr float kBlendFactor[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
    context_->OMSetBlendState(blend, kBlendFactor, 0xFFFFFFFFu);
    context_->OMSetDepthStencilState(depthDisabledState_.Get(), 0);

    context_->Draw(vertexCount, 0);

    ID3D11ShaderResourceView* nullSrv = nullptr;
    context_->PSSetShaderResources(0, 1, &nullSrv);
    return true;
}

HRESULT D3D11Core::PresentFrame(bool vsync) {
    if (!ready_ || !swapChain_) return E_FAIL;
    AssertContextThread();
    const UINT interval = vsync ? 1u : 0u;
    const UINT flags = (!vsync && swapModel_ == SwapModel::FlipDiscard && tearingSupported_)
        ? DXGI_PRESENT_ALLOW_TEARING
        : 0u;
    lastHr_ = swapChain_->Present(interval, flags);
    if (swapModel_ == SwapModel::FlipDiscard && context_) {
        // Flip model unbinds backbuffer RTV after Present; next BeginFrame/Draw rebinds cleanly.
        context_->OMSetRenderTargets(0, nullptr, nullptr);
    }
    return lastHr_;
}

bool D3D11Core::ReadbackBackBufferBGRA(uint32_t& outWidth, uint32_t& outHeight, std::vector<uint32_t>& outPixelsBGRA) const {
    outWidth = 0;
    outHeight = 0;
    outPixelsBGRA.clear();
    if (!ready_ || !device_ || !context_ || !swapChain_) return false;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) return false;

    D3D11_TEXTURE2D_DESC bbDesc{};
    backBuffer->GetDesc(&bbDesc);
    if (bbDesc.Width == 0 || bbDesc.Height == 0) return false;

    D3D11_TEXTURE2D_DESC stagingDesc = bbDesc;
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.SampleDesc.Quality = 0;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device_->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf()))) return false;

    context_->CopyResource(staging.Get(), backBuffer.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;

    outWidth = bbDesc.Width;
    outHeight = bbDesc.Height;
    outPixelsBGRA.resize(static_cast<size_t>(outWidth) * outHeight);

    const uint8_t* srcRow = static_cast<const uint8_t*>(mapped.pData);
    for (uint32_t y = 0; y < outHeight; ++y) {
        const uint32_t* rowPx = reinterpret_cast<const uint32_t*>(srcRow);
        if (bbDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || bbDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
            for (uint32_t x = 0; x < outWidth; ++x) {
                const uint32_t rgba = rowPx[x];
                const uint32_t r = rgba & 0xFFu;
                const uint32_t g = (rgba >> 8) & 0xFFu;
                const uint32_t b = (rgba >> 16) & 0xFFu;
                const uint32_t a = (rgba >> 24) & 0xFFu;
                outPixelsBGRA[static_cast<size_t>(y) * outWidth + x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        } else {
            std::memcpy(&outPixelsBGRA[static_cast<size_t>(y) * outWidth], rowPx, outWidth * sizeof(uint32_t));
        }
        srcRow += mapped.RowPitch;
    }
    context_->Unmap(staging.Get(), 0);
    return true;
}

} // namespace Synaptix::Renderer
