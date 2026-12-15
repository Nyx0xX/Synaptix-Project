#include "renderer/D3D11Renderer.h"
#include "renderer/D3D11Formats.h"

#include <dxgi1_6.h>
#include <intrin.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace Synaptix::Renderer {

namespace {

inline DXGI_FORMAT SwapChainFormatFor(PixelFormat fmt) {
    switch (fmt) {
    case PixelFormat::B8G8R8A8_UNORM:
    case PixelFormat::B8G8R8X8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case PixelFormat::R8G8B8A8_UNORM:
    case PixelFormat::R8G8B8X8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    default:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    }
}

inline uint32_t VertexCountForPrimitives(PrimitiveType type, uint32_t primCount) {
    switch (type) {
    case PrimitiveType::PointList: return primCount;
    case PrimitiveType::LineList: return primCount * 2u;
    case PrimitiveType::LineStrip: return primCount + 1u;
    case PrimitiveType::TriangleList: return primCount * 3u;
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::TriangleFan: return primCount + 2u;
    default: return 0u;
    }
}

inline bool CheckAllowTearing(IDXGIFactory* factory) {
    if (!factory) return false;
    Microsoft::WRL::ComPtr<IDXGIFactory5> f5;
    if (FAILED(factory->QueryInterface(IID_PPV_ARGS(&f5))) || !f5) return false;
    BOOL allow = FALSE;
    if (FAILED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow)))) {
        return false;
    }
    return allow == TRUE;
}

template <typename T>
void TrackWeakResource(std::vector<std::weak_ptr<T>>& list, const std::shared_ptr<T>& item) {
    if (!item) return;
    if (list.size() >= 256u) {
        list.erase(
            std::remove_if(list.begin(), list.end(), [](const std::weak_ptr<T>& w) { return w.expired(); }),
            list.end());
    }
    list.push_back(item);
}

template <typename T, typename Fn>
void ForEachLiveResource(std::vector<std::weak_ptr<T>>& list, Fn&& fn) {
    list.erase(
        std::remove_if(list.begin(), list.end(), [](const std::weak_ptr<T>& w) { return w.expired(); }),
        list.end());
    for (const auto& weakItem : list) {
        if (auto item = weakItem.lock()) {
            fn(item);
        }
    }
}

bool SelectHighPerformanceAdapter(Microsoft::WRL::ComPtr<IDXGIAdapter1>& outAdapter) {
    outAdapter.Reset();
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory6;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory6))) && factory6) {
        for (UINT idx = 0;; ++idx) {
            Microsoft::WRL::ComPtr<IDXGIAdapter1> cand;
            if (FAILED(factory6->EnumAdapterByGpuPreference(idx,
                                                            DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                            IID_PPV_ARGS(&cand)))) {
                break;
            }
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(cand->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                outAdapter = std::move(cand);
                return true;
            }
        }
    }
    return false;
}

} // namespace

D3D11Renderer::~D3D11Renderer() {
    Shutdown();
}

void D3D11Renderer::AssertContextThread() const {
#ifdef _DEBUG
    assert(contextOwnerTid_ == 0 || contextOwnerTid_ == GetCurrentThreadId());
#endif
}

void D3D11Renderer::OnScratchSrvEvicted(ID3D11ShaderResourceView* srv, void* userData) {
    auto* self = static_cast<D3D11Renderer*>(userData);
    if (!self || !srv || !self->context_) return;
    for (uint32_t s = 0; s < kMaxSamplerSlots; ++s) {
        if (self->boundSrvs_[s] == srv) {
            ID3D11ShaderResourceView* nullSrv = nullptr;
            self->context_->PSSetShaderResources(s, 1, &nullSrv);
            self->boundSrvs_[s] = nullptr;
        }
    }
}

bool D3D11Renderer::ProbeHardwareSupport(RendererDiagnostics* outDiag) {
    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    Microsoft::WRL::ComPtr<IDXGIAdapter1> preferredAdapter;
    SelectHighPerformanceAdapter(preferredAdapter);

    Microsoft::WRL::ComPtr<ID3D11Device> dev;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL selected = D3D_FEATURE_LEVEL_10_0;
    HRESULT hr = E_FAIL;
    if (preferredAdapter) {
        hr = D3D11CreateDevice(
            preferredAdapter.Get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,
            static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
            D3D11_SDK_VERSION,
            &dev,
            &selected,
            &ctx);
    }
    if (FAILED(hr) || !dev) {
        dev.Reset();
        ctx.Reset();
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,
            static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
            D3D11_SDK_VERSION,
            &dev,
            &selected,
            &ctx);
    }

    if (outDiag) {
        std::memset(outDiag, 0, sizeof(RendererDiagnostics));
        outDiag->lastHresult = static_cast<long>(hr);
        if (SUCCEEDED(hr) && dev) {
            outDiag->featureLevel = static_cast<uint32_t>(selected);
            Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDev;
            Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
            if (SUCCEEDED(dev.As(&dxgiDev)) && SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
                DXGI_ADAPTER_DESC desc{};
                if (SUCCEEDED(adapter->GetDesc(&desc))) {
                    wcsncpy_s(outDiag->adapterDescription, desc.Description, _TRUNCATE);
                }
            }
        }
    }
    return SUCCEEDED(hr) && dev != nullptr;
}

bool D3D11Renderer::Init(const RendererInitParams& params, std::string* outError) {
    Shutdown();
    if (!InitializeDeviceAndSwapChain(params, outError)) {
        Shutdown();
        return false;
    }
    deviceLost_ = false;
    deviceResetReady_ = true;
    return true;
}

bool D3D11Renderer::InitializeDeviceAndSwapChain(const RendererInitParams& params, std::string* outError) {
    if (!params.hwnd) {
        if (outError) *outError = "HWND is null";
        return false;
    }

    hwnd_ = params.hwnd;
    enableDebugLayer_ = params.enableDebugLayer;

    HWND hwnd = static_cast<HWND>(params.hwnd);
    uint32_t width = params.width;
    uint32_t height = params.height;
    if (width == 0 || height == 0) {
        RECT rc{};
        if (GetClientRect(hwnd, &rc)) {
            width = static_cast<uint32_t>((std::max<LONG>)(1, rc.right - rc.left));
            height = static_cast<uint32_t>((std::max<LONG>)(1, rc.bottom - rc.top));
        } else {
            width = 800;
            height = 600;
        }
    }

    singleThreadedDeviceActive_ = params.singleThreadedDevice && !params.enableCommandRing;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (singleThreadedDeviceActive_) {
        flags |= D3D11_CREATE_DEVICE_SINGLETHREADED;
    }
    if (params.enableDebugLayer) {
        flags |= D3D11_CREATE_DEVICE_DEBUG;
    }

    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };

    Microsoft::WRL::ComPtr<IDXGIAdapter1> preferredAdapter;
    SelectHighPerformanceAdapter(preferredAdapter);

    auto tryCreate = [&](UINT createFlags) -> std::pair<HRESULT, D3D_FEATURE_LEVEL> {
        D3D_FEATURE_LEVEL sel = D3D_FEATURE_LEVEL_10_0;
        HRESULT res = E_FAIL;
        if (preferredAdapter) {
            res = D3D11CreateDevice(
                preferredAdapter.Get(),
                D3D_DRIVER_TYPE_UNKNOWN,
                nullptr,
                createFlags,
                levels,
                static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
                D3D11_SDK_VERSION,
                &device_,
                &sel,
                &context_);
        }
        if (FAILED(res) || !device_ || !context_) {
            device_.Reset();
            context_.Reset();
            res = D3D11CreateDevice(
                nullptr,
                D3D_DRIVER_TYPE_HARDWARE,
                nullptr,
                createFlags,
                levels,
                static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
                D3D11_SDK_VERSION,
                &device_,
                &sel,
                &context_);
        }
        return {res, sel};
    };

    auto [hr, selectedLevel] = tryCreate(flags);
    bool debugActive = params.enableDebugLayer && SUCCEEDED(hr);
    if (FAILED(hr) && params.enableDebugLayer) {
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;
        std::tie(hr, selectedLevel) = tryCreate(flags);
        debugActive = false;
    }

    if (FAILED(hr) || !device_ || !context_) {
        diag_.lastHresult = static_cast<long>(hr);
        if (outError) *outError = "D3D11CreateDevice failed";
        return false;
    }

    contextOwnerTid_ = GetCurrentThreadId();

    if (debugActive) {
        device_.As(&infoQueue_);
    }

    Microsoft::WRL::ComPtr<IDXGIDevice1> dxgiDevice1;
    if (SUCCEEDED(device_.As(&dxgiDevice1)) && dxgiDevice1) {
        dxgiDevice1->SetMaximumFrameLatency(3);
    }

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (FAILED(device_.As(&dxgiDevice)) ||
        FAILED(dxgiDevice->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
        if (outError) *outError = "Failed resolving DXGI factory";
        ReleasePipelineAndSwapChain(true, true);
        return false;
    }

    DXGI_ADAPTER_DESC adapterDesc{};
    if (SUCCEEDED(adapter->GetDesc(&adapterDesc))) {
        wcsncpy_s(diag_.adapterDescription, adapterDesc.Description, _TRUNCATE);
    }

    allowTearing_ = CheckAllowTearing(factory.Get());
    const DXGI_FORMAT swapFormat = SwapChainFormatFor(params.backBufferFormat);

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory2;
    // RF's D3D9 frontend expects a stable fullscreen back buffer. Keep flip
    // presentation for windowed/borderless, and use the exclusive discard path
    // for fullscreen mode switches (including non-desktop resolutions).
    if (params.windowed && SUCCEEDED(factory.As(&factory2)) && factory2) {
        DXGI_SWAP_CHAIN_DESC1 sd1{};
        sd1.Width = width;
        sd1.Height = height;
        sd1.Format = swapFormat;
        sd1.SampleDesc.Count = 1;
        sd1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd1.BufferCount = 3;
        sd1.Scaling = DXGI_SCALING_STRETCH;
        sd1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd1.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        sd1.Flags = allowTearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;

        Microsoft::WRL::ComPtr<IDXGISwapChain1> sc1;
        hr = factory2->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd1, nullptr, nullptr, &sc1);
        if (FAILED(hr)) {
            sd1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            hr = factory2->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd1, nullptr, nullptr, &sc1);
        }
        if (FAILED(hr)) {
            sd1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            hr = factory2->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd1, nullptr, nullptr, &sc1);
            if (FAILED(hr)) {
                sd1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
                hr = factory2->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd1, nullptr, nullptr, &sc1);
            }
        }
        if (SUCCEEDED(hr) && sc1) {
            usingFlip_ = true;
            swapChain_ = sc1;
        }
    }

    if (!swapChain_) {
        usingFlip_ = false;
        allowTearing_ = false;
        if (!params.windowed && IsWindow(hwnd) && !IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_SHOW);
        }
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 1;
        sd.BufferDesc.Width = width;
        sd.BufferDesc.Height = height;
        sd.BufferDesc.Format = swapFormat;
        sd.BufferUsage = params.windowed
                             ? (DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT)
                             : DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = params.windowed ? TRUE : FALSE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        sd.Flags = params.windowed ? 0u : DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
        hr = factory->CreateSwapChain(device_.Get(), &sd, &swapChain_);
        if (FAILED(hr) || !swapChain_) {
            sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            hr = factory->CreateSwapChain(device_.Get(), &sd, &swapChain_);
        }
        if (FAILED(hr) || !swapChain_) {
            diag_.lastHresult = static_cast<long>(hr);
            if (outError) *outError = "CreateSwapChain failed";
            ReleasePipelineAndSwapChain(true, true);
            return false;
        }
    }

    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    width_ = width;
    height_ = height;
    backBufferFormat_ = params.backBufferFormat;
    autoDepthStencil_ = params.autoDepthStencil;
    depthFormat_ = params.depthStencilFormat;

    scratchPool_ = std::make_shared<D3D11ScratchTexturePool>();
    frameNumber_ = 0;

    if (!CreateBackBufferViews(width_, height_, backBufferFormat_, autoDepthStencil_, depthFormat_, outError)) {
        ReleasePipelineAndSwapChain(true, true);
        return false;
    }

    supportsCbOffsetting_ = false;
    context1_.Reset();
    progVsRingCB_.Reset();
    progVsRingOffset_ = 0;
    progVsRingUseSeq_ = 0;
    for (auto& e : progVsRingCache_) e = {};
    if (SUCCEEDED(context_.As(&context1_)) && context1_) {
        D3D11_FEATURE_DATA_D3D11_OPTIONS opts{};
        if (SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &opts, sizeof(opts))) &&
            opts.ConstantBufferOffsetting) {
            supportsCbOffsetting_ = true;
        }
    }

    stateCache_.Init(device_.Get(), &perfCounters_);
    if (!fixedFunction_.Init(device_.Get(), outError, &perfCounters_, supportsCbOffsetting_)) {
        ReleasePipelineAndSwapChain(true, true);
        return false;
    }

    auto createDynamicCb = [&](UINT byteWidth, Microsoft::WRL::ComPtr<ID3D11Buffer>& outCb) {
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = byteWidth;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED(device_->CreateBuffer(&cbd, nullptr, &outCb));
    };
    for (uint32_t i = 0; i < kProgVsCbPoolSize; ++i) {
        if (!createDynamicCb(256u * 16u, progVsCbPool_[i].buffer)) {
            if (outError) *outError = "Failed creating programmable VS constant buffer";
            ReleasePipelineAndSwapChain(true, true);
            return false;
        }
        progVsCbPool_[i].valid = false;
        progVsCbPool_[i].lastUsedSeq = 0;
    }
    activeProgVsCB_ = progVsCbPool_[0].buffer.Get();
    progVsCbUseSeq_ = 0;
    progVsRingBytes_ = 0;
    if (supportsCbOffsetting_) {
        static constexpr uint32_t kRingSizes[] = { kProgVsRingBytes, 8u * 1024u * 1024u, 4u * 1024u * 1024u };
        for (uint32_t tryBytes : kRingSizes) {
            if (createDynamicCb(tryBytes, progVsRingCB_)) {
                progVsRingBytes_ = tryBytes;
                break;
            }
        }
        if (progVsRingBytes_ == 0) {
            progVsRingCB_.Reset();
        }
    }
    if (!createDynamicCb(16u, progClipCBuffer_) ||
        !createDynamicCb(224u * 16u, progPsCBuffer_)) {
        if (outError) *outError = "Failed creating programmable shader constant buffers";
        ReleasePipelineAndSwapChain(true, true);
        return false;
    }

    InvalidateContextCache();
    currentRtCount_ = 1;
    currentRts_[0] = defaultBackBuffer_;
    currentDsv_ = defaultDepthStencil_;
    SetRenderTargets(1, currentRts_, currentDsv_);

    diag_.featureLevel = static_cast<uint32_t>(selectedLevel);
    diag_.usingFlipSwapEffect = usingFlip_;
    diag_.allowTearing = allowTearing_;
    diag_.debugLayerActive = debugActive;
    diag_.lastHresult = S_OK;
    initialized_ = true;
    if (params.enableCommandRing) {
        SetCommandRingEnabled(true);
    }
    return true;
}

void D3D11Renderer::ReleasePipelineAndSwapChain(bool preserveDefaultSurfaceWrappers, bool keepDepthWrapper) {
    commandRing_.Stop();
    commandRingEnabled_ = false;
    contextOwnerTid_ = GetCurrentThreadId();
    initialized_ = false;
    upBatch_.active = false;
    upBatch_.vertexCount = 0;
    upBatch_.queuedDraws = 0;
    upBatch_.indexData.clear();
    upBatch_.keptTextureCount = 0;
    upBatch_.ffWorldBaked = false;
    upBatch_.lastCopiedFfVsVersion = 0;
    upBatch_.lastCopiedFfPsVersion = 0;
    upBatch_.lastCopiedFfWorldVersion = 0;
    upBatch_.keptProgVs.reset();
    upBatch_.keptProgPs.reset();
    for (auto& kt : upBatch_.keptTextures) kt.reset();
    if (context_) {
        context_->ClearState();
    }
    for (auto& rt : currentRts_) rt.reset();
    currentDsv_.reset();
    if (defaultBackBuffer_) defaultBackBuffer_->ReleaseDeviceResources();
    if (defaultDepthStencil_) defaultDepthStencil_->ReleaseDeviceResources();
    if (!preserveDefaultSurfaceWrappers) {
        defaultBackBuffer_.reset();
        defaultDepthStencil_.reset();
    } else if (!keepDepthWrapper) {
        defaultDepthStencil_.reset();
    }
    ReleaseBackBufferViews();

    scratchVB_.Reset();
    scratchIB_.Reset();
    fanIB_.Reset();
    for (auto& slot : progVsCbPool_) {
        slot.buffer.Reset();
        slot.bytes = 0;
        slot.hash = 0;
        slot.version = 0;
        slot.lastUsedSeq = 0;
        slot.valid = false;
    }
    activeProgVsCB_ = nullptr;
    progVsCbUseSeq_ = 0;
    progVsRingCB_.Reset();
    progVsRingOffset_ = 0;
    progVsRingUseSeq_ = 0;
    progVsRingDiscardsThisFrame_ = 0;
    supportsCbOffsetting_ = false;
    for (auto& e : progVsRingCache_) e = {};
    progClipCBuffer_.Reset();
    progPsCBuffer_.Reset();
    if (scratchPool_) {
        scratchPool_->Clear();
        scratchPool_.reset();
    }
    crowdBoneBuffer_.Reset();
    crowdBoneSrv_.Reset();
    crowdBoneCapacity_ = 0;
    crowdBoneCursor_ = 0;
    crowdBoneLogicalCursor_ = 0;
    crowdInstanceBuffer_.Reset();
    crowdInstanceCapacity_ = 0;
    crowdInstanceCursor_ = 0;
    crowdPassCB_.Reset();
    crowdPsCB_.Reset();
    crowdPS_.Reset();
    crowdVsCache_.clear();
    for (uint32_t s = 0; s < kCrowdRingSlots; ++s) {
        crowdBoneRegBuffer_[s].Reset();
        crowdBoneRegSrv_[s].Reset();
        crowdBoneRegCapacity_[s] = 0;
        crowdInstOffsetBuffer_[s].Reset();
        crowdInstOffsetCapacity_[s] = 0;
    }
    crowdRingSlot_ = 0u;
    crowdFlushActive_ = false;
    crowdPrevFfPsHash_ = 0u;
    crowdPrevEffectiveTexMask_ = 0xFFFFFFFFu;
    crowdPrevInstVs_ = nullptr;
    imguiFastVS_.Reset();
    imguiFastPS_.Reset();
    imguiFastIL_.Reset();
    imguiFastCB_.Reset();
    imguiFastBlend_.Reset();
    imguiFastRaster_.Reset();
    imguiFastDepth_.Reset();
    imguiFastSampler_.Reset();
    imguiFastWhiteSrv_.Reset();
    imguiFastWhiteTex_.Reset();
    for (auto& e : upLayoutCache_) e = {};
    scratchVBBytes_ = 0;
    scratchVBOffset_ = 0;
    scratchVBHasData_ = false;
    scratchIBBytes_ = 0;
    scratchIBOffset_ = 0;
    scratchIBHasData_ = false;
    fanIBCapacityIndices_ = 0;
    InvalidateContextCache();

    fixedFunction_.Shutdown();
    stateCache_.Shutdown();

    if (swapChain_) {
        swapChain_->SetFullscreenState(FALSE, nullptr);
        swapChain_.Reset();
    }
    infoQueue_.Reset();
    context1_.Reset();
    context_.Reset();
    device_.Reset();
    contextOwnerTid_ = 0;
    singleThreadedDeviceActive_ = false;
}

void D3D11Renderer::Shutdown() {
    ForEachLiveResource(liveBuffers_, [](const std::shared_ptr<GpuBuffer>& b) { b->SetPerfCounters(nullptr); });
    ReleasePipelineAndSwapChain(false, false);
    liveBuffers_.clear();
    liveTextures_.clear();
    liveOffscreens_.clear();
    liveQueries_.clear();
    hwnd_ = nullptr;
    deviceLost_ = false;
    deviceResetReady_ = true;
}

void D3D11Renderer::ReleasePostProcessResources() {
    postProcessSrcSrv_.Reset();
    postProcessSrcTex_.Reset();
    postProcessTexW_ = 0;
    postProcessTexH_ = 0;
    postProcessTexFmt_ = DXGI_FORMAT_UNKNOWN;
}

void D3D11Renderer::ReleaseBackBufferViews() {
    ReleaseScaledSceneTargets();
    ReleasePostProcessResources();
    backBufferRTV_.Reset();
    depthDSV_.Reset();
    depthTex_.Reset();
}

void D3D11Renderer::ReleaseScaledSceneTargets() {
    scaledSceneRT_.reset();
    scaledSceneDSV_.reset();
    scaledWidth_ = 0;
    scaledHeight_ = 0;
    sceneScaleActive_ = false;
    sceneScaleApplied_ = false;
    sceneScaleFactor_ = 1.0f;
}

bool D3D11Renderer::IsTargetingDefaultBackBuffer() const {
    return sceneScaleActive_ && scaledSceneRT_ && defaultBackBuffer_ &&
           currentRtCount_ > 0 && currentRts_[0] == defaultBackBuffer_;
}

bool D3D11Renderer::EnsureScaledSceneTargets(uint32_t scaledW, uint32_t scaledH) {
    if (!device_ || scaledW == 0 || scaledH == 0) return false;
    if (scaledSceneRT_ && scaledWidth_ == scaledW && scaledHeight_ == scaledH &&
        (!autoDepthStencil_ || scaledSceneDSV_)) {
        return true;
    }
    scaledSceneRT_.reset();
    scaledSceneDSV_.reset();
    scaledSceneRT_ = GpuSurface::CreateRenderTarget(device_.Get(), scaledW, scaledH, backBufferFormat_);
    if (!scaledSceneRT_) {
        ReleaseScaledSceneTargets();
        return false;
    }
    if (autoDepthStencil_) {
        scaledSceneDSV_ = GpuSurface::CreateDepthStencil(device_.Get(), scaledW, scaledH, depthFormat_);
        if (!scaledSceneDSV_) {
            ReleaseScaledSceneTargets();
            return false;
        }
    }
    scaledWidth_ = scaledW;
    scaledHeight_ = scaledH;
    return true;
}

void D3D11Renderer::SetForceAnisotropic16x(bool enabled) {
    if (commandRingEnabled_) DrainCommandRing();
    stateCache_.SetForceAnisotropic16x(enabled);
}

void D3D11Renderer::PrewarmCommonShaders() {
    if (!initialized_ || !device_) return;
    if (commandRingEnabled_) DrainCommandRing();
    fixedFunction_.PrewarmCommonPermutations();
}

namespace {
void ResetCmdRingEnqueueCaches();
}

bool D3D11Renderer::SetCommandRingEnabled(bool enabled) {
    if (commandRingEnabled_ == enabled) return true;
    if (enabled) {
        if (!initialized_ || !device_ || !context_) return false;
        if (!commandRing_.Start(&D3D11Renderer::ExecuteCommandRingBuffer, this)) {
            return false;
        }
        commandRingEnabled_ = true;
        ResetCmdRingEnqueueCaches();
        return true;
    } else {
        commandRing_.Stop();
        commandRingEnabled_ = false;
        ResetCmdRingEnqueueCaches();
        contextOwnerTid_ = GetCurrentThreadId();
        return true;
    }
}

void D3D11Renderer::DrainCommandRing() {
    if (!commandRingEnabled_) return;
    commandRing_.Drain();
    ResetCmdRingEnqueueCaches();
    contextOwnerTid_ = GetCurrentThreadId();
}

void D3D11Renderer::BeginImGuiDX11Pass() {
    if (!initialized_ || !context_ || deviceLost_) return;
    Resolve3DSceneScale();
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();
    ID3D11RenderTargetView* rtv = defaultBackBuffer_ ? defaultBackBuffer_->RTV() : backBufferRTV_.Get();
    if (rtv) {
        ID3D11ShaderResourceView* nullSrvs[kMaxSamplerSlots]{};
        context_->PSSetShaderResources(0, kMaxSamplerSlots, nullSrvs);
        std::memset(boundSrvs_, 0, sizeof(boundSrvs_));
        context_->OMSetRenderTargets(1, &rtv, nullptr);
        boundRts_[0] = rtv;
        boundRts_[1] = nullptr;
        boundRts_[2] = nullptr;
        boundRts_[3] = nullptr;
        boundRtCount_ = 1;
        boundDsv_ = nullptr;
        hasBoundTargets_ = true;
        D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>((std::max)(1u, width_)),
                          static_cast<float>((std::max)(1u, height_)), 0.0f, 1.0f};
        context_->RSSetViewports(1, &vp);
    }
}

void D3D11Renderer::EndImGuiDX11Pass() {
    if (!initialized_ || !context_) return;
    AssertContextThread();
    ID3D11RenderTargetView* savedRts[4]{boundRts_[0], boundRts_[1], boundRts_[2], boundRts_[3]};
    ID3D11DepthStencilView* savedDsv = boundDsv_;
    const uint32_t savedRtCount = boundRtCount_;
    stateCache_.InvalidateBindings();
    InvalidateContextBindingsOnly();
    for (uint32_t i = 0; i < 4u; ++i) boundRts_[i] = savedRts[i];
    boundDsv_ = savedDsv;
    boundRtCount_ = savedRtCount;
    hasBoundTargets_ = (savedRtCount > 0u);
}

bool D3D11Renderer::EnsureImGuiFastPipeline() {
    if (imguiFastVS_ && imguiFastPS_ && imguiFastIL_ && imguiFastCB_ &&
        imguiFastBlend_ && imguiFastRaster_ && imguiFastDepth_ &&
        imguiFastSampler_ && imguiFastWhiteSrv_) {
        return true;
    }
    if (!device_) return false;

    static const char* kImGuiFastVsHlsl =
        "cbuffer ImGuiOrthoCB : register(b0) { float4x4 uProj; };\n"
        "struct VSIn { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
        "struct PSIn { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "PSIn main(VSIn i) {\n"
        "    PSIn o;\n"
        "    o.pos = mul(uProj, float4(i.pos.xy, 0.0f, 1.0f));\n"
        "    o.col = i.col;\n"
        "    o.uv = i.uv;\n"
        "    return o;\n"
        "}\n";

    static const char* kImGuiFastPsHlsl =
        "Texture2D gTex : register(t0);\n"
        "SamplerState gSamp : register(s0);\n"
        "struct PSIn { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
        "float4 main(PSIn i) : SV_TARGET {\n"
        "    return i.col * gTex.Sample(gSamp, i.uv);\n"
        "}\n";

    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
    if (!D3D11FixedFunction::CompileHlsl(kImGuiFastVsHlsl, std::strlen(kImGuiFastVsHlsl),
                                         "ImGuiFastVS", "main", "vs_4_0", &vsBlob, nullptr) || !vsBlob) {
        return false;
    }
    if (!D3D11FixedFunction::CompileHlsl(kImGuiFastPsHlsl, std::strlen(kImGuiFastPsHlsl),
                                         "ImGuiFastPS", "main", "ps_4_0", &psBlob, nullptr) || !psBlob) {
        return false;
    }

    if (FAILED(device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &imguiFastVS_))) {
        return false;
    }
    if (FAILED(device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &imguiFastPS_))) {
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,   0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,   0,  8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (FAILED(device_->CreateInputLayout(layout, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &imguiFastIL_))) {
        return false;
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = 64u;
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&cbd, nullptr, &imguiFastCB_))) {
        return false;
    }

    D3D11_BLEND_DESC bd{};
    bd.AlphaToCoverageEnable = FALSE;
    bd.IndependentBlendEnable = FALSE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device_->CreateBlendState(&bd, &imguiFastBlend_))) {
        return false;
    }

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.ScissorEnable = TRUE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(device_->CreateRasterizerState(&rd, &imguiFastRaster_))) {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    dd.StencilEnable = FALSE;
    if (FAILED(device_->CreateDepthStencilState(&dd, &imguiFastDepth_))) {
        return false;
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sd.MinLOD = 0.0f;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device_->CreateSamplerState(&sd, &imguiFastSampler_))) {
        return false;
    }

    const uint32_t whitePixel = 0xFFFFFFFFu;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = 1u;
    td.Height = 1u;
    td.MipLevels = 1u;
    td.ArraySize = 1u;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = &whitePixel;
    initData.SysMemPitch = 4u;
    if (FAILED(device_->CreateTexture2D(&td, &initData, &imguiFastWhiteTex_))) {
        return false;
    }
    if (FAILED(device_->CreateShaderResourceView(imguiFastWhiteTex_.Get(), nullptr, &imguiFastWhiteSrv_))) {
        return false;
    }
    return true;
}

bool D3D11Renderer::RenderImGuiDrawDataFast(const ImGuiFastDrawData& data) {
    if (!initialized_ || !device_ || !context_ || deviceLost_) return false;
    if (data.displaySizeX <= 0.0f || data.displaySizeY <= 0.0f) return true;
    if (data.listCount == 0u || !data.lists) return true;

    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();

    if (!EnsureImGuiFastPipeline()) return false;

    uint32_t totalVtx = 0u;
    uint32_t totalIdx = 0u;
    for (uint32_t li = 0u; li < data.listCount; ++li) {
        const ImGuiFastDrawList& lst = data.lists[li];
        if (lst.vtxCount > 0u && !lst.vtxData) return false;
        if (lst.idxCount > 0u && !lst.idxData) return false;
        if (lst.cmdCount > 0u && !lst.cmds) return false;
        totalVtx += lst.vtxCount;
        totalIdx += lst.idxCount;
    }
    if (totalVtx == 0u || totalIdx == 0u) return true;

    constexpr uint32_t kImGuiVertexStride = 20u;
    const uint32_t vtxBytes = totalVtx * kImGuiVertexStride;
    const uint32_t idxBytes = totalIdx * static_cast<uint32_t>(sizeof(uint16_t));

    uint32_t baseVertex = 0u;
    void* vbMapped = nullptr;
    if (!AllocateScratchVBAligned(vtxBytes, kImGuiVertexStride, baseVertex, &vbMapped)) {
        return false;
    }
    uint8_t* vbDst = static_cast<uint8_t*>(vbMapped);
    for (uint32_t li = 0u; li < data.listCount; ++li) {
        const ImGuiFastDrawList& lst = data.lists[li];
        if (lst.vtxCount > 0u) {
            const size_t bytes = static_cast<size_t>(lst.vtxCount) * kImGuiVertexStride;
            std::memcpy(vbDst, lst.vtxData, bytes);
            vbDst += bytes;
        }
    }
    context_->Unmap(scratchVB_.Get(), 0);

    uint32_t ibByteOffset = 0u;
    void* ibMapped = nullptr;
    if (!AllocateScratchIB(idxBytes, ibByteOffset, &ibMapped)) {
        return false;
    }
    uint16_t* ibDst = static_cast<uint16_t*>(ibMapped);
    for (uint32_t li = 0u; li < data.listCount; ++li) {
        const ImGuiFastDrawList& lst = data.lists[li];
        if (lst.idxCount > 0u) {
            std::memcpy(ibDst, lst.idxData, static_cast<size_t>(lst.idxCount) * sizeof(uint16_t));
            ibDst += lst.idxCount;
        }
    }
    context_->Unmap(scratchIB_.Get(), 0);

    {
        const float L = data.displayPosX;
        const float R = data.displayPosX + data.displaySizeX;
        const float T = data.displayPosY;
        const float B = data.displayPosY + data.displaySizeY;
        const float mvp[4][4] = {
            { 2.0f / (R - L),    0.0f,              0.0f, 0.0f },
            { 0.0f,              2.0f / (T - B),    0.0f, 0.0f },
            { 0.0f,              0.0f,              0.5f, 0.0f },
            { (R + L) / (L - R), (T + B) / (B - T), 0.5f, 1.0f },
        };
        D3D11_MAPPED_SUBRESOURCE cbMap{};
        if (FAILED(context_->Map(imguiFastCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
            return false;
        }
        std::memcpy(cbMap.pData, mvp, sizeof(mvp));
        context_->Unmap(imguiFastCB_.Get(), 0);
    }

    ID3D11RenderTargetView* savedRts[4]{boundRts_[0], boundRts_[1], boundRts_[2], boundRts_[3]};
    ID3D11DepthStencilView* savedDsv = boundDsv_;
    const uint32_t savedRtCount = boundRtCount_;
    const bool hadSavedTargets = hasBoundTargets_;

    ID3D11RenderTargetView* targetRtv = nullptr;
    if (currentRtCount_ > 0u && currentRts_[0]) {
        targetRtv = currentRts_[0]->RTV();
    }
    if (!targetRtv) {
        targetRtv = defaultBackBuffer_ ? defaultBackBuffer_->RTV() : backBufferRTV_.Get();
    }
    const bool changedTargets = (targetRtv != nullptr) &&
        (!hadSavedTargets || savedRtCount != 1u || savedRts[0] != targetRtv || savedDsv != nullptr);
    if (changedTargets) {
        context_->OMSetRenderTargets(1u, &targetRtv, nullptr);
    }

    const D3D11_VIEWPORT vp{
        0.0f, 0.0f,
        data.displaySizeX, data.displaySizeY,
        0.0f, 1.0f
    };
    context_->RSSetViewports(1u, &vp);

    const UINT stride = kImGuiVertexStride;
    const UINT vbZeroOffset = 0u;
    ID3D11Buffer* vb = scratchVB_.Get();
    context_->IASetInputLayout(imguiFastIL_.Get());
    context_->IASetVertexBuffers(0u, 1u, &vb, &stride, &vbZeroOffset);
    context_->IASetIndexBuffer(scratchIB_.Get(), DXGI_FORMAT_R16_UINT, ibByteOffset);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D11Buffer* vsCb = imguiFastCB_.Get();
    context_->VSSetShader(imguiFastVS_.Get(), nullptr, 0u);
    context_->VSSetConstantBuffers(0u, 1u, &vsCb);

    ID3D11SamplerState* smp = imguiFastSampler_.Get();
    context_->PSSetShader(imguiFastPS_.Get(), nullptr, 0u);
    context_->PSSetSamplers(0u, 1u, &smp);

    const float blendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context_->OMSetBlendState(imguiFastBlend_.Get(), blendFactor, 0xFFFFFFFFu);
    context_->OMSetDepthStencilState(imguiFastDepth_.Get(), 0u);
    context_->RSSetState(imguiFastRaster_.Get());

    ID3D11ShaderResourceView* curSrv = nullptr;
    bool hasCurScissor = false;
    D3D11_RECT curScissor{};

    uint32_t listVtxOffset = 0u;
    uint32_t listIdxOffset = 0u;
    for (uint32_t li = 0u; li < data.listCount; ++li) {
        const ImGuiFastDrawList& lst = data.lists[li];
        for (uint32_t ci = 0u; ci < lst.cmdCount; ++ci) {
            const ImGuiFastDrawCmd& cmd = lst.cmds[ci];
            if (cmd.elemCount == 0u) continue;
            const float cMinX = cmd.clipRect[0] - data.displayPosX;
            const float cMinY = cmd.clipRect[1] - data.displayPosY;
            const float cMaxX = cmd.clipRect[2] - data.displayPosX;
            const float cMaxY = cmd.clipRect[3] - data.displayPosY;
            if (cMaxX <= cMinX || cMaxY <= cMinY) continue;

            const LONG left = static_cast<LONG>((std::max)(0.0f, cMinX));
            const LONG top = static_cast<LONG>((std::max)(0.0f, cMinY));
            const LONG right = static_cast<LONG>((std::max)(static_cast<float>(left), cMaxX));
            const LONG bottom = static_cast<LONG>((std::max)(static_cast<float>(top), cMaxY));
            if (right <= left || bottom <= top) continue;

            if (!hasCurScissor || curScissor.left != left || curScissor.top != top ||
                curScissor.right != right || curScissor.bottom != bottom) {
                curScissor = { left, top, right, bottom };
                context_->RSSetScissorRects(1u, &curScissor);
                hasCurScissor = true;
            }

            ID3D11ShaderResourceView* srv = cmd.tex ? cmd.tex->SRV() : imguiFastWhiteSrv_.Get();
            if (!srv) srv = imguiFastWhiteSrv_.Get();
            if (srv != curSrv) {
                context_->PSSetShaderResources(0u, 1u, &srv);
                curSrv = srv;
                ++perfCounters_.srvBindChanges;
            }

            context_->DrawIndexed(cmd.elemCount,
                                  listIdxOffset + cmd.idxOffset,
                                  static_cast<INT>(baseVertex + listVtxOffset) + cmd.vtxOffset);
            ++perfCounters_.drawCalls;
        }
        listVtxOffset += lst.vtxCount;
        listIdxOffset += lst.idxCount;
    }

    if (changedTargets && hadSavedTargets) {
        context_->OMSetRenderTargets(savedRtCount, savedRts, savedDsv);
    }

    // Invalidate ONLY the D3D11 immediate-context cache fields touched by this fast pass.
    stateCache_.InvalidateBindings();
    boundVS_ = nullptr;
    boundPS_ = nullptr;
    boundInputLayout_ = nullptr;
    boundVsCB_ = nullptr;
    boundVsCB0FirstConst_ = 0u;
    boundVsCB0NumConsts_ = 0u;
    boundVbs_[0] = nullptr;
    boundVbStrides_[0] = 0u;
    boundVbOffsets_[0] = 0u;
    boundIb_ = nullptr;
    boundIbFormat_ = DXGI_FORMAT_UNKNOWN;
    boundIbOffset_ = 0u;
    boundTopology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    std::memset(boundSrvs_, 0, sizeof(boundSrvs_));
    hasCachedViewport_ = false;
    hasCachedScissor_ = false;
    pendingDirtySyncMask_ |= kSyncRaster | kSyncDepth | kSyncBlend | kSyncSamplers | kSyncTextures | kSyncViewport | kSyncScissor;
    return true;
}

bool D3D11Renderer::QueryD3D11Handles(ID3D11Device** outDevice,
                                       ID3D11DeviceContext** outContext,
                                       ID3D11RenderTargetView** outBackBufferRtv) {
    if (!initialized_ || !device_ || !context_) return false;
    if (commandRingEnabled_) DrainCommandRing();
    if (outDevice) *outDevice = device_.Get();
    if (outContext) *outContext = context_.Get();
    if (outBackBufferRtv) {
        *outBackBufferRtv = defaultBackBuffer_ ? defaultBackBuffer_->RTV() : backBufferRTV_.Get();
    }
    return true;
}

void D3D11Renderer::Begin3DSceneScale(float scale) {
    if (!initialized_ || !device_ || !context_ || deviceLost_) return;
    if (scale < 0.5f) scale = 0.5f;
    if (scale > 2.0f) scale = 2.0f;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            float scale;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::Begin3DSceneScale));
        cmd->scale = scale;
        const bool disableScale = (scale > 0.99f && scale < 1.01f) || width_ < 64u || height_ < 64u;
        sceneScalePending_ = !disableScale;
        pendingSceneScale_ = disableScale ? 1.0f : scale;
        return;
    }
    Begin3DSceneScaleImmediate(scale);
}

void D3D11Renderer::Begin3DSceneScaleImmediate(float scale) {
    if (!initialized_ || !device_ || !context_ || deviceLost_) return;
    AssertContextThread();
    if (scale < 0.5f) scale = 0.5f;
    if (scale > 2.0f) scale = 2.0f;
    if ((scale > 0.99f && scale < 1.01f) || width_ < 64u || height_ < 64u) {
        if (sceneScaleActive_) {
            Resolve3DSceneScaleImmediate();
        }
        sceneScaleFactor_ = 1.0f;
        sceneScalePending_ = false;
        pendingSceneScale_ = 1.0f;
        return;
    }
    const uint32_t scaledW = (std::min)(7680u, (std::max)(32u, (static_cast<uint32_t>(static_cast<float>(width_) * scale) + 1u) & ~1u));
    const uint32_t scaledH = (std::min)(4320u, (std::max)(32u, (static_cast<uint32_t>(static_cast<float>(height_) * scale) + 1u) & ~1u));
    if (scaledW == width_ && scaledH == height_) {
        if (sceneScaleActive_) {
            Resolve3DSceneScaleImmediate();
        }
        sceneScaleFactor_ = 1.0f;
        sceneScalePending_ = false;
        pendingSceneScale_ = 1.0f;
        return;
    }
    if (!EnsureScaledSceneTargets(scaledW, scaledH)) {
        return;
    }
    FlushUpBatchInternal();
    sceneScaleFactor_ = scale;
    sceneScaleActive_ = true;
    sceneScaleApplied_ = false;
    sceneScalePending_ = true;
    pendingSceneScale_ = scale;
    GpuSurface* rawRts[4]{
        currentRts_[0].get(), currentRts_[1].get(), currentRts_[2].get(), currentRts_[3].get()
    };
    SetRenderTargetsImmediate(currentRtCount_, rawRts, currentDsv_.get());
    hasCachedViewport_ = false;
    hasCachedScissor_ = false;
    pendingDirtySyncMask_ |= (kSyncViewport | kSyncScissor | kSyncTextures);
}

void D3D11Renderer::Resolve3DSceneScale() {
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        if (!sceneScalePending_ && !sceneScaleActive_) return;
        commandRing_.AllocateCommand(sizeof(RenderCmdHeader), RenderCmdOp::Resolve3DSceneScale);
        sceneScalePending_ = false;
        pendingSceneScale_ = 1.0f;
        return;
    }
    Resolve3DSceneScaleImmediate();
}

void D3D11Renderer::Resolve3DSceneScaleImmediate() {
    sceneScalePending_ = false;
    pendingSceneScale_ = 1.0f;
    if (!sceneScaleActive_) return;
    AssertContextThread();
    FlushUpBatchInternal();
    const bool shouldBlit = sceneScaleApplied_ && scaledSceneRT_ && defaultBackBuffer_;
    sceneScaleActive_ = false;
    sceneScaleApplied_ = false;
    GpuSurface* rawRts[4]{
        currentRts_[0].get(), currentRts_[1].get(), currentRts_[2].get(), currentRts_[3].get()
    };
    SetRenderTargetsImmediate(currentRtCount_, rawRts, currentDsv_.get());
    if (shouldBlit && context_ && !deviceLost_) {
        StretchRectImmediate(scaledSceneRT_.get(), nullptr, defaultBackBuffer_.get(), nullptr, true);
    }
    hasCachedViewport_ = false;
    hasCachedScissor_ = false;
    pendingDirtySyncMask_ |= (kSyncViewport | kSyncScissor | kSyncTextures);
}

bool D3D11Renderer::CreateBackBufferViews(uint32_t width,
                                          uint32_t height,
                                          PixelFormat backBufferFormat,
                                          bool autoDepthStencil,
                                          PixelFormat depthFormat,
                                          std::string* outError) {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backTex;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backTex))) || !backTex) {
        if (outError) *outError = "SwapChain->GetBuffer failed";
        return false;
    }
    if (FAILED(device_->CreateRenderTargetView(backTex.Get(), nullptr, &backBufferRTV_))) {
        if (outError) *outError = "CreateRenderTargetView failed";
        return false;
    }

    if (defaultBackBuffer_) {
        defaultBackBuffer_->UpdateWrappedViews(backBufferRTV_.Get(), nullptr, width, height, backBufferFormat);
    } else {
        defaultBackBuffer_ = GpuSurface::WrapSwapChainView(backBufferRTV_.Get(), nullptr, width, height, backBufferFormat, false);
    }
    if (defaultBackBuffer_) {
        defaultBackBuffer_->SetScratchPool(scratchPool_, &frameNumber_);
    }

    if (autoDepthStencil) {
        const FormatLayoutInfo dInfo = QueryFormatLayout(depthFormat);
        const DXGI_FORMAT texFmt = (dInfo.gpuTextureFormat != DXGI_FORMAT_UNKNOWN && dInfo.depthStencil)
                                       ? dInfo.gpuTextureFormat
                                       : DXGI_FORMAT_R24G8_TYPELESS;
        const DXGI_FORMAT dsvFmt = (dInfo.gpuDepthViewFormat != DXGI_FORMAT_UNKNOWN && dInfo.depthStencil)
                                       ? dInfo.gpuDepthViewFormat
                                       : DXGI_FORMAT_D24_UNORM_S8_UINT;
        const PixelFormat resolvedFmt = dInfo.depthStencil ? depthFormat : PixelFormat::D24_UNORM_S8_UINT;

        D3D11_TEXTURE2D_DESC td{};
        td.Width = width;
        td.Height = height;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = texFmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(device_->CreateTexture2D(&td, nullptr, &depthTex_))) {
            if (outError) *outError = "CreateDepthTexture failed";
            return false;
        }
        D3D11_DEPTH_STENCIL_VIEW_DESC dsvd{};
        dsvd.Format = dsvFmt;
        dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (FAILED(device_->CreateDepthStencilView(depthTex_.Get(), &dsvd, &depthDSV_))) {
            if (outError) *outError = "CreateDepthStencilView failed";
            return false;
        }
        if (defaultDepthStencil_) {
            defaultDepthStencil_->UpdateWrappedViews(nullptr, depthDSV_.Get(), width, height, resolvedFmt);
        } else {
            defaultDepthStencil_ = GpuSurface::WrapSwapChainView(nullptr, depthDSV_.Get(), width, height, resolvedFmt, true);
        }
    } else {
        defaultDepthStencil_.reset();
    }

    return true;
}

bool D3D11Renderer::Resize(uint32_t width,
                           uint32_t height,
                           PixelFormat backBufferFormat,
                           bool autoDepthStencil,
                           PixelFormat depthStencilFormat,
                           std::string* outError) {
    if (!initialized_ || !swapChain_ || !context_) return false;
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();
    const uint32_t w = (std::max)(1u, width);
    const uint32_t h = (std::max)(1u, height);

    context_->ClearState();
    stateCache_.InvalidateBindings();
    InvalidateContextCache();
    if (scratchPool_) {
        scratchPool_->Clear();
    }
    scratchVBOffset_ = 0;
    scratchVBHasData_ = false;
    scratchIBOffset_ = 0;
    scratchIBHasData_ = false;
    if (defaultBackBuffer_) defaultBackBuffer_->UpdateWrappedViews(nullptr, nullptr, w, h, backBufferFormat);
    if (defaultDepthStencil_) defaultDepthStencil_->UpdateWrappedViews(nullptr, nullptr, w, h, depthStencilFormat);
    ReleaseBackBufferViews();

    DXGI_SWAP_CHAIN_DESC currentDesc{};
    const UINT flags = SUCCEEDED(swapChain_->GetDesc(&currentDesc)) ? currentDesc.Flags : (allowTearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u);
    const HRESULT hr = swapChain_->ResizeBuffers(0, w, h, SwapChainFormatFor(backBufferFormat), flags);
    if (FAILED(hr)) {
        diag_.lastHresult = static_cast<long>(hr);
        if (outError) *outError = "SwapChain->ResizeBuffers failed";
        return false;
    }

    width_ = w;
    height_ = h;
    backBufferFormat_ = backBufferFormat;
    autoDepthStencil_ = autoDepthStencil;
    depthFormat_ = depthStencilFormat;

    if (!CreateBackBufferViews(w, h, backBufferFormat_, autoDepthStencil_, depthFormat_, outError)) {
        return false;
    }

    InvalidateContextCache();
    currentRtCount_ = 1;
    currentRts_[0] = defaultBackBuffer_;
    currentDsv_ = defaultDepthStencil_;
    GpuSurface* rawRts[4]{defaultBackBuffer_.get(), nullptr, nullptr, nullptr};
    SetRenderTargetsImmediate(1, rawRts, currentDsv_.get());
    return true;
}

bool D3D11Renderer::RecreateDevice(void* hwnd,
                                   uint32_t width,
                                   uint32_t height,
                                   bool windowed,
                                   PixelFormat backBufferFormat,
                                   bool autoDepthStencil,
                                   PixelFormat depthStencilFormat,
                                   std::string* outError) {
    void* targetHwnd = hwnd ? hwnd : hwnd_;
    if (!targetHwnd) {
        if (outError) *outError = "HWND is null";
        return false;
    }
    const bool restoreCommandRing = commandRingEnabled_;
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();

    if (device_ && context_ && SUCCEEDED(device_->GetDeviceRemovedReason())) {
        ForEachLiveResource(liveBuffers_, [&](const std::shared_ptr<GpuBuffer>& b) {
            b->SnapshotFromGpu(device_.Get(), context_.Get());
        });
        ForEachLiveResource(liveTextures_, [&](const std::shared_ptr<GpuTexture>& t) {
            t->SnapshotFromGpu(device_.Get(), context_.Get());
        });
    }

    ForEachLiveResource(liveBuffers_, [](const std::shared_ptr<GpuBuffer>& b) { b->ReleaseDeviceResources(); });
    ForEachLiveResource(liveTextures_, [](const std::shared_ptr<GpuTexture>& t) { t->ReleaseDeviceResources(); });
    ForEachLiveResource(liveOffscreens_, [](const std::shared_ptr<GpuSurface>& s) { s->ReleaseDeviceResources(); });
    ForEachLiveResource(liveQueries_, [](const std::shared_ptr<GpuQuery>& q) { q->ReleaseDeviceResources(); });

    ReleasePipelineAndSwapChain(true, autoDepthStencil);

    RendererInitParams rp{};
    rp.hwnd = targetHwnd;
    rp.width = (std::max)(1u, width);
    rp.height = (std::max)(1u, height);
    rp.windowed = windowed;
    rp.backBufferFormat = backBufferFormat;
    rp.autoDepthStencil = autoDepthStencil;
    rp.depthStencilFormat = depthStencilFormat;
    rp.enableDebugLayer = enableDebugLayer_;
    rp.singleThreadedDevice = !restoreCommandRing;
    rp.enableCommandRing = restoreCommandRing;

    if (!InitializeDeviceAndSwapChain(rp, outError)) {
        deviceLost_ = true;
        return false;
    }

    if (commandRingEnabled_) DrainCommandRing();

    bool ok = true;
    ForEachLiveResource(liveBuffers_, [&](const std::shared_ptr<GpuBuffer>& b) {
        if (ok && !b->Recreate(device_.Get(), context_.Get())) ok = false;
    });
    ForEachLiveResource(liveTextures_, [&](const std::shared_ptr<GpuTexture>& t) {
        if (ok && !t->Recreate(device_.Get(), context_.Get())) ok = false;
    });
    ForEachLiveResource(liveOffscreens_, [&](const std::shared_ptr<GpuSurface>& s) {
        if (ok && !s->RecreateOffscreenPlain(device_.Get())) ok = false;
    });
    ForEachLiveResource(liveQueries_, [&](const std::shared_ptr<GpuQuery>& q) {
        if (ok && !q->Recreate(device_.Get())) ok = false;
    });

    if (!ok) {
        if (outError) *outError = "Failed recreating tracked resources on new D3D11 device";
        deviceLost_ = true;
        return false;
    }

    deviceLost_ = false;
    deviceResetReady_ = true;
    ++deviceEpoch_;
    return true;
}

std::shared_ptr<GpuBuffer> D3D11Renderer::CreateBuffer(BufferBind bind, BufferUsage usage, uint32_t byteSize, bool keepCpuShadow) {
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    auto out = GpuBuffer::Create(device_.Get(), bind, usage, byteSize, &perfCounters_, keepCpuShadow);
    TrackWeakResource(liveBuffers_, out);
    return out;
}

std::shared_ptr<GpuTexture> D3D11Renderer::CreateTexture(const TextureDesc& desc) {
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    auto out = GpuTexture::Create(device_.Get(), desc);
    TrackWeakResource(liveTextures_, out);
    return out;
}

std::shared_ptr<GpuSurface> D3D11Renderer::CreateRenderTarget(uint32_t width, uint32_t height, PixelFormat format) {
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    auto out = GpuSurface::CreateRenderTarget(device_.Get(), width, height, format);
    if (out) out->SetScratchPool(scratchPool_, &frameNumber_);
    return out;
}

std::shared_ptr<GpuSurface> D3D11Renderer::CreateDepthStencil(uint32_t width, uint32_t height, PixelFormat format) {
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    return GpuSurface::CreateDepthStencil(device_.Get(), width, height, format);
}

std::shared_ptr<GpuSurface> D3D11Renderer::CreateOffscreenPlain(uint32_t width, uint32_t height, PixelFormat format) {
    auto out = GpuSurface::CreateOffscreenPlain(device_.Get(), width, height, format);
    if (out) out->SetScratchPool(scratchPool_, &frameNumber_);
    TrackWeakResource(liveOffscreens_, out);
    return out;
}

std::shared_ptr<GpuQuery> D3D11Renderer::CreateQuery(QueryType type) {
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    auto out = GpuQuery::Create(device_.Get(), type);
    TrackWeakResource(liveQueries_, out);
    return out;
}

namespace {

struct CachedDxbcKey {
    bool isVertexShader = false;
    uint64_t hlslHash = 0;
    std::string hlslSource;

    bool operator==(const CachedDxbcKey& rhs) const {
        return isVertexShader == rhs.isVertexShader &&
               hlslHash == rhs.hlslHash &&
               hlslSource == rhs.hlslSource;
    }
};

struct CachedDxbcKeyHash {
    size_t operator()(const CachedDxbcKey& k) const {
        return static_cast<size_t>(k.hlslHash ^ (k.isVertexShader ? 0x9E3779B97F4A7C15ull : 0ull));
    }
};

uint64_t HashHlslBytes(const char* data, size_t bytes) {
    uint64_t h = 14695981039346656037ull;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h ? h : 1ull;
}

bool GetOrCompileCachedDxbc(bool isVS,
                            const char* hlslSource,
                            size_t hlslBytes,
                            std::vector<uint8_t>& outDxbc,
                            std::string* outError,
                            bool* outCompiled = nullptr) {
    if (outCompiled) *outCompiled = false;
    static std::mutex s_cacheMutex;
    static std::unordered_map<CachedDxbcKey, std::vector<uint8_t>, CachedDxbcKeyHash> s_dxbcCache;
    constexpr size_t kMaxCachedShaders = 2048;

    const uint64_t hash = HashHlslBytes(hlslSource, hlslBytes);
    CachedDxbcKey lookup{isVS, hash, std::string(hlslSource, hlslBytes)};
    {
        std::lock_guard<std::mutex> lock(s_cacheMutex);
        auto it = s_dxbcCache.find(lookup);
        if (it != s_dxbcCache.end()) {
            outDxbc = it->second;
            return true;
        }
    }

    Microsoft::WRL::ComPtr<ID3DBlob> code;
    if (!D3D11FixedFunction::CompileHlsl(hlslSource,
                                         hlslBytes,
                                         isVS ? "ProgVS" : "ProgPS",
                                         "main",
                                         isVS ? "vs_4_0" : "ps_4_0",
                                         &code,
                                         outError) ||
        !code) {
        return false;
    }
    if (outCompiled) *outCompiled = true;

    const uint8_t* ptr = static_cast<const uint8_t*>(code->GetBufferPointer());
    outDxbc.assign(ptr, ptr + code->GetBufferSize());

    std::lock_guard<std::mutex> lock(s_cacheMutex);
    if (s_dxbcCache.size() >= kMaxCachedShaders) {
        s_dxbcCache.clear();
    }
    s_dxbcCache.emplace(std::move(lookup), outDxbc);
    return true;
}

} // namespace

std::shared_ptr<GpuVertexShader> D3D11Renderer::CreateVertexShaderFromHlsl(const char* hlslSource,
                                                                           size_t hlslBytes,
                                                                           const VertexLayoutDesc& layout,
                                                                           std::string* outError,
                                                                           bool appendCrowdInstanceStream) {
    if (!device_ || !hlslSource || hlslBytes == 0) return nullptr;
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    std::vector<uint8_t> dxbc;
    bool compiled = false;
    if (!GetOrCompileCachedDxbc(true, hlslSource, hlslBytes, dxbc, outError, &compiled) || dxbc.empty()) {
        return nullptr;
    }
    if (compiled) ++progShaderCompiles_;
    return GpuVertexShader::Create(device_.Get(), dxbc.data(), dxbc.size(), layout, outError, appendCrowdInstanceStream);
}

std::shared_ptr<GpuPixelShader> D3D11Renderer::CreatePixelShaderFromHlsl(const char* hlslSource,
                                                                         size_t hlslBytes,
                                                                         std::string* outError) {
    if (!device_ || !hlslSource || hlslBytes == 0) return nullptr;
    if (singleThreadedDeviceActive_ && commandRingEnabled_) DrainCommandRing();
    std::vector<uint8_t> dxbc;
    bool compiled = false;
    if (!GetOrCompileCachedDxbc(false, hlslSource, hlslBytes, dxbc, outError, &compiled) || dxbc.empty()) {
        return nullptr;
    }
    if (compiled) ++progShaderCompiles_;
    return GpuPixelShader::Create(device_.Get(), dxbc.data(), dxbc.size(), outError);
}

void D3D11Renderer::InvalidateContextBindingsOnly() {
    std::memset(boundRts_, 0, sizeof(boundRts_));
    boundDsv_ = nullptr;
    boundRtCount_ = 0;
    hasBoundTargets_ = false;
    cachedViewport_ = {};
    hasCachedViewport_ = false;
    cachedViewportScaled_ = false;
    cachedScissor_ = {};
    hasCachedScissor_ = false;
    cachedScissorScaled_ = false;
    std::memset(boundSrvs_, 0, sizeof(boundSrvs_));
    boundInputLayout_ = nullptr;
    boundVS_ = nullptr;
    boundVsCB_ = nullptr;
    boundVsCB0FirstConst_ = 0;
    boundVsCB0NumConsts_ = 0;
    boundVsCB1_ = nullptr;
    boundPS_ = nullptr;
    boundPsCB_ = nullptr;
    std::memset(boundVbs_, 0, sizeof(boundVbs_));
    std::memset(boundVbStrides_, 0, sizeof(boundVbStrides_));
    std::memset(boundVbOffsets_, 0, sizeof(boundVbOffsets_));
    boundIb_ = nullptr;
    boundIbFormat_ = DXGI_FORMAT_UNKNOWN;
    boundIbOffset_ = 0;
    boundTopology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    pendingDirtySyncMask_ = kSyncAll;
    texturesHazardClean_ = false;
    crowdPrevFfPsHash_ = 0u;
    crowdPrevEffectiveTexMask_ = 0xFFFFFFFFu;
    crowdPrevInstVs_ = nullptr;
}

void D3D11Renderer::InvalidateContextCache() {
    InvalidateContextBindingsOnly();
    for (auto& slot : progVsCbPool_) {
        slot.bytes = 0;
        slot.hash = 0;
        slot.version = 0;
        slot.lastUsedSeq = 0;
        slot.valid = false;
    }
    activeProgVsCB_ = progVsCbPool_[0].buffer.Get();
    progVsRingOffset_ = 0;
    progVsRingUseSeq_ = 0;
    for (auto& e : progVsRingCache_) e = {};
    std::memset(lastProgClipOffset_, 0, sizeof(lastProgClipOffset_));
    hasLastProgClipOffset_ = false;
    std::memset(lastProgPsData_, 0, sizeof(lastProgPsData_));
    lastProgPsBytes_ = 0;
    lastProgPsVersion_ = 0;
    hasLastProgPs_ = false;
}

void D3D11Renderer::BindInputLayout(ID3D11InputLayout* layout) {
    if (boundInputLayout_ != layout) {
        context_->IASetInputLayout(layout);
        boundInputLayout_ = layout;
    }
}

void D3D11Renderer::BindVertexShader(ID3D11VertexShader* vs) {
    if (boundVS_ != vs) {
        context_->VSSetShader(vs, nullptr, 0);
        boundVS_ = vs;
        ++perfCounters_.shaderBindChanges;
    }
}

void D3D11Renderer::BindVsConstantBuffers(ID3D11Buffer* cb0, ID3D11Buffer* cb1,
                                          UINT cb0FirstConst, UINT cb0NumConsts) {
    const bool c0 = (boundVsCB_ != cb0 ||
                     boundVsCB0FirstConst_ != cb0FirstConst ||
                     boundVsCB0NumConsts_ != cb0NumConsts);
    const bool c1 = (boundVsCB1_ != cb1);
    if (!c0 && !c1) return;
    if (c0) {
        if (cb0NumConsts != 0 && context1_ && supportsCbOffsetting_) {
            context1_->VSSetConstantBuffers1(0, 1, &cb0, &cb0FirstConst, &cb0NumConsts);
        } else {
            context_->VSSetConstantBuffers(0, 1, &cb0);
        }
        boundVsCB_ = cb0;
        boundVsCB0FirstConst_ = cb0FirstConst;
        boundVsCB0NumConsts_ = cb0NumConsts;
    }
    if (c1) {
        context_->VSSetConstantBuffers(1, 1, &cb1);
        boundVsCB1_ = cb1;
    }
}

void D3D11Renderer::BindPixelShader(ID3D11PixelShader* ps) {
    if (boundPS_ != ps) {
        context_->PSSetShader(ps, nullptr, 0);
        boundPS_ = ps;
        ++perfCounters_.shaderBindChanges;
    }
}

void D3D11Renderer::BindPsConstantBuffer(ID3D11Buffer* cb) {
    if (boundPsCB_ != cb) {
        context_->PSSetConstantBuffers(0, 1, &cb);
        boundPsCB_ = cb;
    }
}

void D3D11Renderer::BindVertexBuffers(uint32_t count, ID3D11Buffer* const* vbs, const UINT* strides, const UINT* offsets) {
    const uint32_t n = (std::min)(count, 4u);
    uint32_t effectiveN = n;
    for (uint32_t i = n; i < 4u; ++i) {
        if (boundVbs_[i] != nullptr) {
            effectiveN = i + 1u;
        }
    }
    if (effectiveN == 0) return;

    ID3D11Buffer* localVbs[4]{};
    UINT localStrides[4]{};
    UINT localOffsets[4]{};
    bool changed = false;
    for (uint32_t i = 0; i < effectiveN; ++i) {
        localVbs[i] = (i < n) ? vbs[i] : nullptr;
        localStrides[i] = (i < n) ? strides[i] : 0u;
        localOffsets[i] = (i < n) ? offsets[i] : 0u;
        if (boundVbs_[i] != localVbs[i] || boundVbStrides_[i] != localStrides[i] || boundVbOffsets_[i] != localOffsets[i]) {
            changed = true;
        }
    }
    if (!changed) return;
    context_->IASetVertexBuffers(0, effectiveN, localVbs, localStrides, localOffsets);
    ++perfCounters_.vbBindChanges;
    for (uint32_t i = 0; i < effectiveN; ++i) {
        boundVbs_[i] = localVbs[i];
        boundVbStrides_[i] = localStrides[i];
        boundVbOffsets_[i] = localOffsets[i];
    }
}

void D3D11Renderer::BindIndexBuffer(ID3D11Buffer* ib, DXGI_FORMAT format, UINT offset) {
    if (boundIb_ != ib || boundIbFormat_ != format || boundIbOffset_ != offset) {
        context_->IASetIndexBuffer(ib, format, offset);
        boundIb_ = ib;
        boundIbFormat_ = format;
        boundIbOffset_ = offset;
        ++perfCounters_.ibBindChanges;
    }
}

void D3D11Renderer::BindPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY topology) {
    if (boundTopology_ != topology) {
        context_->IASetPrimitiveTopology(topology);
        boundTopology_ = topology;
    }
}

void D3D11Renderer::SetRenderTargets(uint32_t count,
                                     const std::shared_ptr<GpuSurface>* rts,
                                     const std::shared_ptr<GpuSurface>& dsv) {
    GpuSurface* rawRts[4]{};
    const uint32_t clamped = (std::min)(count, 4u);
    for (uint32_t i = 0; i < clamped; ++i) {
        rawRts[i] = (rts && rts[i]) ? rts[i].get() : nullptr;
    }
    SetRenderTargetsRaw(clamped, rawRts, dsv.get());
}

void D3D11Renderer::SetRenderTargetsRaw(uint32_t count, GpuSurface* const* rts, GpuSurface* dsv) {
    if (!context_) return;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            uint32_t count;
            GpuSurface* rts[4];
            GpuSurface* dsv;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::SetRenderTargets));
        const uint32_t clamped = (std::min)(count, 4u);
        cmd->count = clamped;
        cmd->dsv = dsv;
        if (dsv && !dsv->weak_from_this().expired()) commandRing_.KeepRef(dsv->shared_from_this());
        for (uint32_t i = 0; i < 4u; ++i) {
            cmd->rts[i] = (i < clamped && rts) ? rts[i] : nullptr;
            if (cmd->rts[i] && !cmd->rts[i]->weak_from_this().expired()) {
                commandRing_.KeepRef(cmd->rts[i]->shared_from_this());
            }
        }
        return;
    }
    SetRenderTargetsImmediate(count, rts, dsv);
}

void D3D11Renderer::SetRenderTargetsImmediate(uint32_t count, GpuSurface* const* rts, GpuSurface* dsv) {
    if (!context_) return;
    AssertContextThread();

    auto retainSurface = [](GpuSurface* s) -> std::shared_ptr<GpuSurface> {
        if (!s || s->weak_from_this().expired()) return {};
        return s->shared_from_this();
    };

    const uint32_t clamped = (std::min)(count, 4u);
    ID3D11RenderTargetView* views[4]{};
    GpuSurface* effDsvPtr = (sceneScaleActive_ && scaledSceneDSV_ && dsv == defaultDepthStencil_.get())
                                ? scaledSceneDSV_.get()
                                : dsv;
    ID3D11DepthStencilView* targetDsv = effDsvPtr ? effDsvPtr->DSV() : nullptr;

    uint32_t targetW = 0;
    uint32_t targetH = 0;
    for (uint32_t i = 0; i < clamped; ++i) {
        GpuSurface* effRt = (rts && rts[i]) ? rts[i] : nullptr;
        if (effRt && sceneScaleActive_ && scaledSceneRT_ && effRt == defaultBackBuffer_.get()) {
            effRt = scaledSceneRT_.get();
        }
        if (effRt && effRt->RTV()) {
            views[i] = effRt->RTV();
            if (i == 0) {
                targetW = effRt->Width();
                targetH = effRt->Height();
            }
            if (targetDsv && effDsvPtr && (effRt->Width() != effDsvPtr->Width() || effRt->Height() != effDsvPtr->Height())) {
                // D3D11 requires all bound RTVs and the DSV to have identical dimensions;
                // D3D9 games often bind a smaller offscreen RT before clearing depth.
                targetDsv = nullptr;
            }
        }
    }

    const bool prevScaledTarget = (boundRtCount_ > 0 && scaledSceneRT_ && boundRts_[0] == scaledSceneRT_->RTV());
    const bool nowScaledTarget = (clamped > 0 && scaledSceneRT_ && views[0] == scaledSceneRT_->RTV());

    if (hasBoundTargets_ && boundRtCount_ == clamped && boundDsv_ == targetDsv &&
        std::memcmp(boundRts_, views, sizeof(views)) == 0) {
        for (uint32_t i = 0; i < 4; ++i) {
            GpuSurface* s = (i < clamped && rts && rts[i] && rts[i]->RTV()) ? rts[i] : nullptr;
            if (currentRts_[i].get() != s) {
                currentRts_[i] = retainSurface(s);
            }
        }
        currentRtCount_ = clamped;
        if (currentDsv_.get() != dsv) {
            currentDsv_ = retainSurface(dsv);
        }
        return;
    }

    FlushUpBatchInternal();

    const uint32_t prevW = currentRts_[0] ? currentRts_[0]->Width() : 0u;
    const uint32_t prevH = currentRts_[0] ? currentRts_[0]->Height() : 0u;
    const bool rtSizeChanged = (prevW != targetW || prevH != targetH || prevScaledTarget != nowScaledTarget);

    for (uint32_t i = 0; i < 4; ++i) {
        GpuSurface* s = (i < clamped && rts && rts[i] && rts[i]->RTV()) ? rts[i] : nullptr;
        if (currentRts_[i].get() != s) {
            currentRts_[i] = retainSurface(s);
        }
    }
    currentRtCount_ = clamped;
    if (currentDsv_.get() != dsv) {
        currentDsv_ = retainSurface(dsv);
    }

    // Only unbind SRV slots that are currently bound to prevent RTV/SRV hazard warnings.
    uint32_t firstBoundSrv = kMaxSamplerSlots;
    uint32_t lastBoundSrv = 0;
    for (uint32_t i = 0; i < kMaxSamplerSlots; ++i) {
        if (boundSrvs_[i] != nullptr) {
            if (i < firstBoundSrv) firstBoundSrv = i;
            if (i > lastBoundSrv) lastBoundSrv = i;
            boundSrvs_[i] = nullptr;
        }
    }
    if (firstBoundSrv <= lastBoundSrv && firstBoundSrv < kMaxSamplerSlots) {
        ID3D11ShaderResourceView* nullSrvs[kMaxSamplerSlots]{};
        context_->PSSetShaderResources(firstBoundSrv, lastBoundSrv - firstBoundSrv + 1u, nullSrvs);
        ++perfCounters_.srvBindChanges;
    }

    context_->OMSetRenderTargets(clamped, views, targetDsv);
    ++perfCounters_.rtSwitches;
    pendingDirtySyncMask_ |= kSyncTextures | (rtSizeChanged ? (kSyncViewport | kSyncScissor) : 0u);
    texturesHazardClean_ = false;
    if (prevScaledTarget != nowScaledTarget) {
        hasCachedViewport_ = false;
        hasCachedScissor_ = false;
    }
    std::memcpy(boundRts_, views, sizeof(views));
    boundRtCount_ = clamped;
    boundDsv_ = targetDsv;
    hasBoundTargets_ = true;
}

void D3D11Renderer::SetViewport(const ViewportDesc& viewport) {
    if (!context_) return;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            ViewportDesc viewport;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::SetViewport));
        cmd->viewport = viewport;
        return;
    }
    SetViewportImmediate(viewport);
}

void D3D11Renderer::SetViewportImmediate(const ViewportDesc& viewport) {
    if (!context_) return;
    AssertContextThread();
    const bool scaleNow = !inInternalBlit_ && IsTargetingDefaultBackBuffer() &&
                          width_ > 0 && height_ > 0 && scaledWidth_ > 0 && scaledHeight_ > 0;
    if (hasCachedViewport_ && cachedViewportScaled_ == scaleNow &&
        viewport.x == cachedViewport_.x && viewport.y == cachedViewport_.y &&
        viewport.width == cachedViewport_.width && viewport.height == cachedViewport_.height &&
        viewport.minZ == cachedViewport_.minZ && viewport.maxZ == cachedViewport_.maxZ) {
        return;
    }
    D3D11_VIEWPORT vp{};
    if (scaleNow) {
        const float sx = static_cast<float>(scaledWidth_) / static_cast<float>(width_);
        const float sy = static_cast<float>(scaledHeight_) / static_cast<float>(height_);
        vp.TopLeftX = static_cast<float>(viewport.x) * sx;
        vp.TopLeftY = static_cast<float>(viewport.y) * sy;
        vp.Width = (std::max)(1.0f, static_cast<float>(viewport.width) * sx);
        vp.Height = (std::max)(1.0f, static_cast<float>(viewport.height) * sy);
    } else {
        vp.TopLeftX = static_cast<float>(viewport.x);
        vp.TopLeftY = static_cast<float>(viewport.y);
        vp.Width = static_cast<float>((std::max)(1u, viewport.width));
        vp.Height = static_cast<float>((std::max)(1u, viewport.height));
    }
    vp.MinDepth = viewport.minZ;
    vp.MaxDepth = viewport.maxZ;
    context_->RSSetViewports(1, &vp);
    cachedViewport_ = viewport;
    hasCachedViewport_ = true;
    cachedViewportScaled_ = scaleNow;
}

void D3D11Renderer::SetScissorRect(const Rect& rect) {
    if (!context_) return;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            Rect rect;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::SetScissor));
        cmd->rect = rect;
        return;
    }
    SetScissorRectImmediate(rect);
}

void D3D11Renderer::SetScissorRectImmediate(const Rect& rect) {
    if (!context_) return;
    AssertContextThread();
    const bool scaleNow = !inInternalBlit_ && IsTargetingDefaultBackBuffer() &&
                          width_ > 0 && height_ > 0 && scaledWidth_ > 0 && scaledHeight_ > 0;
    if (hasCachedScissor_ && cachedScissorScaled_ == scaleNow &&
        rect.left == cachedScissor_.left && rect.top == cachedScissor_.top &&
        rect.right == cachedScissor_.right && rect.bottom == cachedScissor_.bottom) {
        return;
    }
    D3D11_RECT r{rect.left, rect.top, rect.right, rect.bottom};
    if (scaleNow) {
        const float sx = static_cast<float>(scaledWidth_) / static_cast<float>(width_);
        const float sy = static_cast<float>(scaledHeight_) / static_cast<float>(height_);
        const LONG maxW = static_cast<LONG>(scaledWidth_);
        const LONG maxH = static_cast<LONG>(scaledHeight_);
        r.left = (std::max)(0L, (std::min)(maxW, static_cast<LONG>(static_cast<float>(rect.left) * sx)));
        r.top = (std::max)(0L, (std::min)(maxH, static_cast<LONG>(static_cast<float>(rect.top) * sy)));
        r.right = (std::max)(r.left, (std::min)(maxW, static_cast<LONG>(static_cast<float>(rect.right) * sx + 0.5f)));
        r.bottom = (std::max)(r.top, (std::min)(maxH, static_cast<LONG>(static_cast<float>(rect.bottom) * sy + 0.5f)));
    }
    context_->RSSetScissorRects(1, &r);
    cachedScissor_ = rect;
    hasCachedScissor_ = true;
    cachedScissorScaled_ = scaleNow;
}

bool D3D11Renderer::Clear(const std::shared_ptr<GpuSurface>& activeRt,
                          const std::shared_ptr<GpuSurface>& activeDsv,
                          bool clearColor,
                          uint32_t argbColor,
                          bool clearDepth,
                          float depth,
                          bool clearStencil,
                          uint8_t stencil,
                          const Rect* rects,
                          uint32_t rectCount) {
    return ClearRaw(activeRt.get(), activeDsv.get(), clearColor, argbColor,
                    clearDepth, depth, clearStencil, stencil, rects, rectCount);
}

bool D3D11Renderer::ClearRaw(GpuSurface* activeRt,
                             GpuSurface* activeDsv,
                             bool clearColor,
                             uint32_t argbColor,
                             bool clearDepth,
                             float depth,
                             bool clearStencil,
                             uint8_t stencil,
                             const Rect* rects,
                             uint32_t rectCount) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            GpuSurface* activeRt;
            GpuSurface* activeDsv;
            uint32_t argbColor;
            float depth;
            uint32_t rectCount;
            uint8_t clearColor;
            uint8_t clearDepth;
            uint8_t clearStencil;
            uint8_t stencil;
        };
        const uint32_t safeCount = rects ? rectCount : 0u;
        const uint32_t totalBytes = static_cast<uint32_t>(sizeof(Cmd) + safeCount * sizeof(Rect));
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(totalBytes, RenderCmdOp::Clear));
        cmd->activeRt = activeRt;
        cmd->activeDsv = activeDsv;
        cmd->argbColor = argbColor;
        cmd->depth = depth;
        cmd->rectCount = safeCount;
        cmd->clearColor = clearColor ? 1u : 0u;
        cmd->clearDepth = clearDepth ? 1u : 0u;
        cmd->clearStencil = clearStencil ? 1u : 0u;
        cmd->stencil = stencil;
        if (safeCount > 0) {
            std::memcpy(reinterpret_cast<uint8_t*>(cmd) + sizeof(Cmd), rects, safeCount * sizeof(Rect));
        }
        if (activeRt && !activeRt->weak_from_this().expired()) commandRing_.KeepRef(activeRt->shared_from_this());
        if (activeDsv && !activeDsv->weak_from_this().expired()) commandRing_.KeepRef(activeDsv->shared_from_this());
        return true;
    }
    return ClearImmediate(activeRt, activeDsv, clearColor, argbColor, clearDepth, depth, clearStencil, stencil, rects, rectCount);
}

bool D3D11Renderer::ClearImmediate(GpuSurface* activeRt,
                                   GpuSurface* activeDsv,
                                   bool clearColor,
                                   uint32_t argbColor,
                                   bool clearDepth,
                                   float depth,
                                   bool clearStencil,
                                   uint8_t stencil,
                                   const Rect* rects,
                                   uint32_t rectCount) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    AssertContextThread();
    FlushUpBatchInternal();
    ++perfCounters_.clearCalls;
    const bool redirectedRt = sceneScaleActive_ && scaledSceneRT_ && (!activeRt || activeRt == defaultBackBuffer_.get());
    GpuSurface* rt = redirectedRt ? scaledSceneRT_.get() : (activeRt ? activeRt : defaultBackBuffer_.get());
    GpuSurface* dsv = (sceneScaleActive_ && scaledSceneDSV_ && activeDsv == defaultDepthStencil_.get()) ? scaledSceneDSV_.get() : activeDsv;
    if (redirectedRt && clearColor) {
        sceneScaleApplied_ = true;
    }

    const int32_t logicalW = redirectedRt ? static_cast<int32_t>(width_) : (rt ? static_cast<int32_t>(rt->Width()) : 0);
    const int32_t logicalH = redirectedRt ? static_cast<int32_t>(height_) : (rt ? static_cast<int32_t>(rt->Height()) : 0);
    const bool fullClear =
        (!rects || rectCount == 0) ||
        (rectCount == 1 && rt &&
         rects[0].left <= 0 && rects[0].top <= 0 &&
         rects[0].right >= logicalW &&
         rects[0].bottom >= logicalH);

    const uint32_t clearArgb = (rt && rt->Format() == PixelFormat::B8G8R8X8_UNORM)
                                   ? (argbColor | 0xFF000000u)
                                   : argbColor;

    if (fullClear) {
        if (clearColor && rt && rt->RTV()) {
            const Float4 c = UnpackArgbColor(clearArgb);
            const float rgba[4] = {c.x, c.y, c.z, c.w};
            context_->ClearRenderTargetView(rt->RTV(), rgba);
            rt->SnapshotState().NotifyModified();
        }
        if ((clearDepth || clearStencil) && dsv && dsv->DSV()) {
            UINT dflags = 0;
            if (clearDepth) dflags |= D3D11_CLEAR_DEPTH;
            if (clearStencil) dflags |= D3D11_CLEAR_STENCIL;
            context_->ClearDepthStencilView(dsv->DSV(), dflags, depth, stencil);
        }
        return true;
    }

    // Sub-rect clear via scissored screen-space quad draw
    if (!rt || !rt->RTV()) return false;
    const uint32_t rtW = redirectedRt ? width_ : rt->Width();
    const uint32_t rtH = redirectedRt ? height_ : rt->Height();
    ViewportDesc vp{0, 0, rtW, rtH, 0.0f, 1.0f};

    struct ClearVertex {
        float x, y, z, rhw;
        uint32_t diffuse;
    };

    VertexLayoutDesc layout{};
    layout.count = 2;
    layout.elements[0] = {0, 0, VertexElementType::Float4, VertexUsage::PositionT, 0};
    layout.elements[1] = {0, 16, VertexElementType::ColorBgra8, VertexUsage::Color, 0};

    FixedFunctionState ff{};
    ff.stages[0].colorOp = TextureOp::SelectArg1;
    ff.stages[0].colorArg1 = 0; // DIFFUSE
    ff.stages[0].alphaOp = TextureOp::SelectArg1;
    ff.stages[0].alphaArg1 = 0; // DIFFUSE
    ff.stages[1].colorOp = TextureOp::Disable;
    ff.stages[1].alphaOp = TextureOp::Disable;
    ff.lightingEnabled = false;
    ff.fogEnabled = false;
    ff.alphaTestEnabled = false;

    RasterStateDesc raster{};
    raster.cullMode = CullMode::None;
    raster.scissorEnable = true;

    DepthStencilStateDesc ds{};
    ds.depthEnable = clearDepth;
    ds.depthWriteEnable = clearDepth;
    ds.depthFunc = CompareFunc::Always;
    ds.stencilEnable = clearStencil;
    ds.stencilRef = stencil;
    ds.stencilPass = StencilOp::Replace;
    ds.stencilFunc = CompareFunc::Always;

    BlendStateDesc blend{};
    blend.blendEnable = false;
    blend.colorWriteMask = clearColor ? 0x0Fu : 0x00u;

    for (uint32_t i = 0; i < rectCount; ++i) {
        const Rect& r = rects[i];
        const float x0 = static_cast<float>(r.left) - 0.5f;
        const float y0 = static_cast<float>(r.top) - 0.5f;
        const float x1 = static_cast<float>(r.right) - 0.5f;
        const float y1 = static_cast<float>(r.bottom) - 0.5f;
        const ClearVertex quad[4] = {
            {x0, y0, depth, 1.0f, clearArgb},
            {x1, y0, depth, 1.0f, clearArgb},
            {x0, y1, depth, 1.0f, clearArgb},
            {x1, y1, depth, 1.0f, clearArgb},
        };
        DrawPrimitiveUPImmediate(
            PrimitiveType::TriangleStrip,
            2,
            quad,
            sizeof(ClearVertex),
            layout,
            nullptr,
            nullptr,
            0,
            raster,
            ds,
            blend,
            ff,
            vp,
            r,
            nullptr,
            0, 0, 0,
            kSyncAll,
            kMaxSamplerSlots);
    }
    return true;
}

bool D3D11Renderer::EnsureScratchVB(uint32_t requiredBytes) {
    if (requiredBytes <= scratchVBBytes_ && scratchVB_) return true;
    const uint32_t alloc = (std::max)(requiredBytes, (std::max)(scratchVBBytes_ * 2u, 4u * 1024u * 1024u));
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = (alloc + 15u) & ~15u;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf))) return false;
    scratchVB_ = buf;
    scratchVBBytes_ = bd.ByteWidth;
    scratchVBOffset_ = 0;
    scratchVBHasData_ = false;
    return true;
}

bool D3D11Renderer::EnsureScratchIB(uint32_t requiredBytes) {
    if (requiredBytes <= scratchIBBytes_ && scratchIB_) return true;
    const uint32_t alloc = (std::max)(requiredBytes, (std::max)(scratchIBBytes_ * 2u, 1u * 1024u * 1024u));
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = (alloc + 15u) & ~15u;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf))) return false;
    scratchIB_ = buf;
    scratchIBBytes_ = bd.ByteWidth;
    scratchIBOffset_ = 0;
    scratchIBHasData_ = false;
    return true;
}

bool D3D11Renderer::AllocateScratchVB(uint32_t requiredBytes, uint32_t& outOffset, void** outMapped) {
    if (!context_ || !outMapped) return false;
    const uint32_t aligned = (requiredBytes + 15u) & ~15u;
    if (!EnsureScratchVB(aligned)) return false;

    D3D11_MAP mapType = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (!scratchVBHasData_ || scratchVBOffset_ + aligned > scratchVBBytes_) {
        scratchVBOffset_ = 0;
        mapType = D3D11_MAP_WRITE_DISCARD;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(scratchVB_.Get(), 0, mapType, 0, &mapped))) return false;
    ++perfCounters_.scratchVbMaps;
    if (mapType == D3D11_MAP_WRITE_DISCARD) ++perfCounters_.scratchVbDiscards;
    outOffset = scratchVBOffset_;
    *outMapped = static_cast<uint8_t*>(mapped.pData) + scratchVBOffset_;
    scratchVBOffset_ += aligned;
    scratchVBHasData_ = true;
    return true;
}

bool D3D11Renderer::AllocateScratchVBAligned(uint32_t requiredBytes, uint32_t stride, uint32_t& outBaseVertex, void** outMapped) {
    if (!context_ || !outMapped || stride == 0) return false;
    if (!EnsureScratchVB(requiredBytes)) return false;

    const uint32_t rem = scratchVBOffset_ % stride;
    const uint32_t alignedStart = (rem == 0u) ? scratchVBOffset_ : (scratchVBOffset_ + (stride - rem));
    D3D11_MAP mapType = D3D11_MAP_WRITE_NO_OVERWRITE;
    uint32_t startOffset = alignedStart;
    if (!scratchVBHasData_ || startOffset + requiredBytes > scratchVBBytes_) {
        startOffset = 0;
        mapType = D3D11_MAP_WRITE_DISCARD;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(scratchVB_.Get(), 0, mapType, 0, &mapped))) return false;
    ++perfCounters_.scratchVbMaps;
    if (mapType == D3D11_MAP_WRITE_DISCARD) ++perfCounters_.scratchVbDiscards;
    outBaseVertex = startOffset / stride;
    *outMapped = static_cast<uint8_t*>(mapped.pData) + startOffset;
    scratchVBOffset_ = (startOffset + requiredBytes + 15u) & ~15u;
    scratchVBHasData_ = true;
    return true;
}

bool D3D11Renderer::AllocateScratchIB(uint32_t requiredBytes, uint32_t& outOffset, void** outMapped) {
    if (!context_ || !outMapped) return false;
    const uint32_t aligned = (requiredBytes + 15u) & ~15u;
    if (!EnsureScratchIB(aligned)) return false;

    D3D11_MAP mapType = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (!scratchIBHasData_ || scratchIBOffset_ + aligned > scratchIBBytes_) {
        scratchIBOffset_ = 0;
        mapType = D3D11_MAP_WRITE_DISCARD;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(scratchIB_.Get(), 0, mapType, 0, &mapped))) return false;
    ++perfCounters_.scratchIbMaps;
    if (mapType == D3D11_MAP_WRITE_DISCARD) ++perfCounters_.scratchIbDiscards;
    outOffset = scratchIBOffset_;
    *outMapped = static_cast<uint8_t*>(mapped.pData) + scratchIBOffset_;
    scratchIBOffset_ += aligned;
    scratchIBHasData_ = true;
    return true;
}

bool D3D11Renderer::EnsureFanIB(uint32_t primCount) {
    const uint32_t neededIndices = primCount * 3u;
    if (neededIndices <= fanIBCapacityIndices_ && fanIB_) return true;
    const uint32_t cap = (std::max)(neededIndices, (std::max)(fanIBCapacityIndices_ * 2u, 3072u));
    std::vector<uint32_t> indices(cap);
    const uint32_t maxPrims = cap / 3u;
    for (uint32_t p = 0; p < maxPrims; ++p) {
        indices[p * 3u + 0u] = 0u;
        indices[p * 3u + 1u] = p + 1u;
        indices[p * 3u + 2u] = p + 2u;
    }
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA initData{indices.data(), 0, 0};
    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, &initData, &buf))) return false;
    fanIB_ = buf;
    fanIBCapacityIndices_ = cap;
    return true;
}

uint32_t D3D11Renderer::IndexCountForPrimitives(PrimitiveType type, uint32_t primCount) const {
    return VertexCountForPrimitives(type, primCount);
}

D3D11_PRIMITIVE_TOPOLOGY D3D11Renderer::ToD3DTopology(PrimitiveType type) const {
    switch (type) {
    case PrimitiveType::PointList: return D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
    case PrimitiveType::LineList: return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
    case PrimitiveType::LineStrip: return D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
    case PrimitiveType::TriangleStrip: return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    case PrimitiveType::TriangleList:
    case PrimitiveType::TriangleFan:
    default: return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    }
}

namespace {

bool UploadProgBuffer(ID3D11DeviceContext* ctx,
                      ID3D11Buffer* cb,
                      const float* data,
                      uint32_t vecCount,
                      uint32_t maxVecs,
                      float* shadowBuf,
                      uint32_t& inOutPrevBytes,
                      uint64_t& inOutVersion,
                      bool& inOutHasData,
                      uint64_t version,
                      uint64_t& outMapCount,
                      uint64_t& outMapBytes) {
    if (!ctx || !cb) return false;
    const uint32_t copyVecs = (std::min)(vecCount, maxVecs);
    const uint32_t copyBytes = data ? (copyVecs * 16u) : 0u;
    if (copyBytes == 0u) return true;

    if (version != 0 && inOutHasData && version == inOutVersion && copyBytes <= inOutPrevBytes) {
        return true;
    }
    if (version == 0 && inOutVersion == 0 && inOutHasData && copyBytes == inOutPrevBytes &&
        std::memcmp(shadowBuf, data, copyBytes) == 0) {
        return true;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, data, copyBytes);
    ctx->Unmap(cb, 0);
    ++outMapCount;
    outMapBytes += copyBytes;

    if (version == 0) {
        std::memcpy(shadowBuf, data, copyBytes);
    }
    inOutPrevBytes = copyBytes;
    inOutVersion = version;
    inOutHasData = true;
    return true;
}

} // namespace

ID3D11ShaderResourceView* D3D11Renderer::ResolveTextureSrv(GpuTexture* tex) {
    if (!tex) return nullptr;
    ID3D11Texture2D* nativeTex = tex->NativeTexture();
    if (!nativeTex) return tex->SRV();

    GpuSurface* matchedRt = nullptr;
    for (uint32_t r = 0; r < currentRtCount_; ++r) {
        if (currentRts_[r] && currentRts_[r]->NativeTexture() == nativeTex) {
            matchedRt = currentRts_[r].get();
            break;
        }
    }
    if (!matchedRt) {
        return tex->SRV();
    }

    if (!scratchPool_) {
        return nullptr;
    }

    D3D11_TEXTURE2D_DESC td{};
    nativeTex->GetDesc(&td);
    const SurfaceSnapshotState& rtSnap = matchedRt->SnapshotState();
    const DXGI_FORMAT srvFmt = ResolveSrvFormatForTexture(td.Format, tex->Desc().format);
    bool coalesced = false;
    ID3D11Texture2D* tempTex = nullptr;
    ID3D11ShaderResourceView* tempSrv = nullptr;
    if (!scratchPool_->AcquireTempSrv(device_.Get(),
                                      td.Width,
                                      td.Height,
                                      td.MipLevels,
                                      td.Format,
                                      srvFmt,
                                      frameNumber_,
                                      rtSnap.surfaceId,
                                      rtSnap.sceneWriteEpoch,
                                      coalesced,
                                      tempTex,
                                      tempSrv,
                                      &D3D11Renderer::OnScratchSrvEvicted,
                                      this)) {
        return nullptr;
    }
    if (coalesced) {
        ++perfCounters_.srvSnapshotCoalesced;
        return tempSrv;
    }

    context_->CopyResource(tempTex, nativeTex);
    scratchPool_->UpdateTempSrvSource(tempTex, rtSnap.surfaceId, rtSnap.sceneWriteEpoch);
    ++perfCounters_.srvSnapshotExecuted;
    return tempSrv;
}

void D3D11Renderer::NotifyRenderTargetsDrawn(GpuTexture* const* textures,
                                             uint32_t textureSlotCount,
                                             const BlendStateDesc& blend,
                                             const ProgrammableDrawDesc* programmable) {
    if (blend.colorWriteMask == 0) return;
    const bool singleRt0 = (currentRts_[0] != nullptr &&
                            currentRts_[1] == nullptr &&
                            currentRts_[2] == nullptr &&
                            currentRts_[3] == nullptr);
    if (singleRt0 &&
        programmable != nullptr &&
        (programmable->rawPixelShader != nullptr || programmable->pixelShader != nullptr)) {
        const SurfaceSnapshotState& rtSnap = currentRts_[0]->SnapshotState();
        ID3D11Texture2D* rtTex = currentRts_[0]->NativeTexture();
        const uint32_t slotCount = (std::min)(textureSlotCount, kMaxSamplerSlots);
        bool isRefractionSelfOrSnapshot = false;
        for (uint32_t i = 0; i < slotCount; ++i) {
            GpuTexture* t = textures ? textures[i] : nullptr;
            if (!t) continue;
            if (rtTex != nullptr && t->NativeTexture() == rtTex) {
                isRefractionSelfOrSnapshot = true;
                break;
            }
            const SurfaceSnapshotState* mip0 = t->MipSnapshotState(0);
            if (mip0 && mip0->snapshotSourceId != 0 && rtSnap.surfaceId != 0 &&
                mip0->snapshotSourceId == rtSnap.surfaceId &&
                mip0->snapshotSourceEpoch == rtSnap.sceneWriteEpoch) {
                isRefractionSelfOrSnapshot = true;
                break;
            }
        }
        if (isRefractionSelfOrSnapshot) {
            currentRts_[0]->SnapshotState().ClearSnapshotSourceOnly();
            if (IsTargetingDefaultBackBuffer()) {
                scaledSceneRT_->SnapshotState().ClearSnapshotSourceOnly();
                sceneScaleApplied_ = true;
            }
            return;
        }
    }

    for (uint32_t r = 0; r < currentRtCount_; ++r) {
        if (currentRts_[r]) {
            currentRts_[r]->SnapshotState().NotifyModified();
        }
    }
    if (IsTargetingDefaultBackBuffer()) {
        scaledSceneRT_->SnapshotState().NotifyModified();
        sceneScaleApplied_ = true;
    }
}

ID3D11Buffer* D3D11Renderer::UploadProgVsSlice(const float* data, uint32_t vecCount, uint64_t version,
                                               UINT& outFirstConst, UINT& outNumConsts) {
    if (!supportsCbOffsetting_ || !context1_ || !progVsRingCB_) {
        outFirstConst = 0;
        outNumConsts = 0;
        return UploadProgVsPooled(data, vecCount, version);
    }

    const uint32_t copyVecs = (std::min)(vecCount, 256u);
    const uint32_t copyBytes = data ? (copyVecs * 16u) : 0u;
    if (copyBytes == 0u) {
        if (boundVsCB_ == progVsRingCB_.Get() && boundVsCB0NumConsts_ != 0) {
            outFirstConst = boundVsCB0FirstConst_;
            outNumConsts = boundVsCB0NumConsts_;
            return progVsRingCB_.Get();
        }
        outFirstConst = 0;
        outNumConsts = 0;
        return progVsCbPool_[0].buffer.Get();
    }

    RingCbVersionEntry* lru = &progVsRingCache_[0];
    if (version != 0) {
        for (uint32_t i = 0; i < kProgVsCbPoolSize; ++i) {
            RingCbVersionEntry& e = progVsRingCache_[i];
            if (e.numConsts != 0 && e.version == version && copyBytes <= e.bytes) {
                e.lastUsedSeq = ++progVsRingUseSeq_;
                outFirstConst = e.firstConst;
                outNumConsts = e.numConsts;
                return progVsRingCB_.Get();
            }
            if (e.numConsts == 0) {
                lru = &e;
            } else if (lru->numConsts != 0 && e.lastUsedSeq < lru->lastUsedSeq) {
                lru = &e;
            }
        }
    }

    const uint32_t alignedBytes = (copyBytes + 255u) & ~255u;
    D3D11_MAP mapType = D3D11_MAP_WRITE_NO_OVERWRITE;
    const uint32_t ringCap = progVsRingBytes_ > 0u ? progVsRingBytes_ : kProgVsRingBytes;
    if (progVsRingOffset_ + alignedBytes > ringCap) {
        mapType = D3D11_MAP_WRITE_DISCARD;
        progVsRingOffset_ = 0;
        for (auto& e : progVsRingCache_) e = {};
        lru = &progVsRingCache_[0];
        ++perfCounters_.progVsRingDiscards;
        if (progVsRingDiscardsThisFrame_ > 0u) {
            ++perfCounters_.progVsRingMidFrameWraps;
        }
        ++progVsRingDiscardsThisFrame_;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(progVsRingCB_.Get(), 0, mapType, 0, &mapped))) {
        std::memcpy(static_cast<uint8_t*>(mapped.pData) + progVsRingOffset_, data, copyBytes);
        context_->Unmap(progVsRingCB_.Get(), 0);
        outFirstConst = static_cast<UINT>(progVsRingOffset_ / 16u);
        outNumConsts = static_cast<UINT>(alignedBytes / 16u);
        progVsRingOffset_ += alignedBytes;
        ++perfCounters_.progVsCbMaps;
        perfCounters_.progVsCbBytes += copyBytes;
        if (version != 0) {
            lru->version = version;
            lru->firstConst = outFirstConst;
            lru->numConsts = outNumConsts;
            lru->bytes = copyBytes;
            lru->lastUsedSeq = ++progVsRingUseSeq_;
        }
        return progVsRingCB_.Get();
    }

    outFirstConst = 0;
    outNumConsts = 0;
    return progVsCbPool_[0].buffer.Get();
}

ID3D11Buffer* D3D11Renderer::UploadProgVsPooled(const float* data, uint32_t vecCount, uint64_t version) {
    const uint32_t copyVecs = (std::min)(vecCount, 256u);
    const uint32_t copyBytes = data ? (copyVecs * 16u) : 0u;
    if (copyBytes == 0u) {
        return activeProgVsCB_ ? activeProgVsCB_ : progVsCbPool_[0].buffer.Get();
    }

    if (version != 0) {
        for (uint32_t i = 0; i < kProgVsCbPoolSize; ++i) {
            ProgCbSlot& s = progVsCbPool_[i];
            if (s.valid && s.version == version && copyBytes <= s.bytes) {
                s.lastUsedSeq = ++progVsCbUseSeq_;
                activeProgVsCB_ = s.buffer.Get();
                return activeProgVsCB_;
            }
        }
    }

    const uint64_t* words = reinterpret_cast<const uint64_t*>(data);
    const size_t wordCount = copyBytes / sizeof(uint64_t);
    uint64_t hash = 14695981039346656037ull;
    for (size_t w = 0; w < wordCount; ++w) {
        hash ^= words[w];
        hash *= 1099511628211ull;
    }

    ProgCbSlot* lruSlot = &progVsCbPool_[0];
    for (uint32_t i = 0; i < kProgVsCbPoolSize; ++i) {
        ProgCbSlot& s = progVsCbPool_[i];
        if (s.valid && s.hash == hash && s.bytes == copyBytes &&
            std::memcmp(s.data, data, copyBytes) == 0) {
            s.lastUsedSeq = ++progVsCbUseSeq_;
            if (version != 0) s.version = version;
            activeProgVsCB_ = s.buffer.Get();
            return activeProgVsCB_;
        }
        if (!s.valid) {
            lruSlot = &s;
            break;
        }
        if (s.lastUsedSeq < lruSlot->lastUsedSeq) {
            lruSlot = &s;
        }
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(lruSlot->buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, data, copyBytes);
        context_->Unmap(lruSlot->buffer.Get(), 0);
        std::memcpy(lruSlot->data, data, copyBytes);
        lruSlot->bytes = copyBytes;
        lruSlot->hash = hash;
        lruSlot->version = version;
        lruSlot->lastUsedSeq = ++progVsCbUseSeq_;
        lruSlot->valid = true;
        ++perfCounters_.progVsCbMaps;
        perfCounters_.progVsCbBytes += copyBytes;
        activeProgVsCB_ = lruSlot->buffer.Get();
    }
    return activeProgVsCB_ ? activeProgVsCB_ : progVsCbPool_[0].buffer.Get();
}

bool D3D11Renderer::HasRtvSrvHazard(GpuTexture* const* textures, uint32_t slotCount) const {
    if (!textures || slotCount == 0 || currentRtCount_ == 0) return false;
    // Stage F: Flip-model defaultBackBuffer_ has no DXGI_USAGE_SHADER_INPUT and can never be bound as an SRV.
    if (currentRtCount_ == 1u && currentRts_[0] == defaultBackBuffer_ && !sceneScaleActive_) {
        return false;
    }
    const uint32_t n = (std::min)(slotCount, kMaxSamplerSlots);
    for (uint32_t i = 0; i < n; ++i) {
        GpuTexture* t = textures[i];
        if (!t || !t->NativeTexture()) continue;
        ID3D11Texture2D* texPtr = t->NativeTexture();
        for (uint32_t r = 0; r < currentRtCount_; ++r) {
            if (currentRts_[r] && currentRts_[r]->NativeTexture() == texPtr) {
                return true;
            }
        }
    }
    return false;
}

void D3D11Renderer::FlushPendingBatch() {
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        commandRing_.AllocateCommand(sizeof(RenderCmdHeader), RenderCmdOp::FlushPendingBatch);
        return;
    }
    if (upBatch_.active) {
        AssertContextThread();
        FlushUpBatchInternal();
    }
}

void D3D11Renderer::ApplyCommonDrawStateRaw(const VertexLayoutDesc& layout,
                                            GpuTexture* const* textures,
                                            const SamplerStateDesc* samplers,
                                            uint32_t textureSlotCount,
                                            const RasterStateDesc& raster,
                                            const DepthStencilStateDesc& depthStencil,
                                            const BlendStateDesc& blend,
                                            const FixedFunctionState& ffState,
                                            const ViewportDesc& viewport,
                                            const Rect& scissor,
                                            const ProgrammableDrawDesc* programmable,
                                            uint64_t ffVsVersion,
                                            uint64_t ffPsVersion,
                                            uint64_t ffWorldVersion,
                                            uint32_t syncMask,
                                            uint32_t maxActiveTextureSlot) {
    AssertContextThread();
    const uint32_t effMask = syncMask | pendingDirtySyncMask_;
    pendingDirtySyncMask_ = 0;

    if (effMask & kSyncViewport) {
        SetViewportImmediate(viewport);
    }
    if ((effMask & (kSyncScissor | kSyncRaster)) && raster.scissorEnable) {
        SetScissorRectImmediate(scissor);
    }

    uint32_t effectiveTextureMask = ffState.boundTextureMask;
    const uint32_t slotCount = (std::min)(textureSlotCount, kMaxSamplerSlots);
    const uint32_t checkSlots = (effMask == kSyncAll) ? slotCount : (std::min)(slotCount, maxActiveTextureSlot);
    uint32_t activeSamplerMask = 0;

    const bool skipCrowdHazard = crowdFlushActive_ && IsTargetingDefaultBackBuffer();
    const bool checkHazard = !skipCrowdHazard && (((effMask & kSyncTextures) != 0) || !texturesHazardClean_);
    const bool hasHazard = checkHazard ? HasRtvSrvHazard(textures, checkSlots) : false;
    if ((effMask & kSyncTextures) || hasHazard) {
        ID3D11ShaderResourceView* srvs[kMaxSamplerSlots]{};
        for (uint32_t i = 0; i < checkSlots; ++i) {
            ID3D11ShaderResourceView* srv = (textures && textures[i]) ? ResolveTextureSrv(textures[i]) : nullptr;
            srvs[i] = srv;
            if (srv) {
                activeSamplerMask |= (1u << i);
                if (i < kMaxTextureStages) effectiveTextureMask |= (1u << i);
            } else {
                if (i < kMaxTextureStages) effectiveTextureMask &= ~(1u << i);
            }
        }
        for (uint32_t i = checkSlots; i < kMaxTextureStages; ++i) {
            effectiveTextureMask &= ~(1u << i);
        }

        uint32_t firstDiff = kMaxSamplerSlots;
        uint32_t lastDiff = 0;
        for (uint32_t i = 0; i < kMaxSamplerSlots; ++i) {
            if (boundSrvs_[i] != srvs[i]) {
                if (i < firstDiff) firstDiff = i;
                if (i > lastDiff) lastDiff = i;
                boundSrvs_[i] = srvs[i];
            }
        }
        if (firstDiff <= lastDiff && firstDiff < kMaxSamplerSlots) {
            context_->PSSetShaderResources(firstDiff, lastDiff - firstDiff + 1u, &srvs[firstDiff]);
            ++perfCounters_.srvBindChanges;
        }
        texturesHazardClean_ = !hasHazard;
    } else if (effMask & kSyncSamplers) {
        for (uint32_t i = 0; i < slotCount; ++i) {
            if (boundSrvs_[i] != nullptr) activeSamplerMask |= (1u << i);
        }
    }

    if (((effMask & kSyncSamplers) || ((effMask & kSyncTextures) && !stateCache_.AreSamplersBound(activeSamplerMask))) &&
        samplers && slotCount > 0) {
        stateCache_.ApplySamplerStates(context_.Get(), 0, slotCount, samplers, activeSamplerMask);
    }

    if (effMask & kSyncRaster) {
        stateCache_.ApplyRasterState(context_.Get(), raster);
    }
    if (effMask & kSyncDepth) {
        stateCache_.ApplyDepthStencilState(context_.Get(), depthStencil);
    }
    if (effMask & kSyncBlend) {
        stateCache_.ApplyBlendState(context_.Get(), blend);
    }

    GpuVertexShader* progVs =
        programmable ? (programmable->rawVertexShader ? programmable->rawVertexShader : programmable->vertexShader.get())
                     : nullptr;
    GpuPixelShader* progPs =
        programmable ? (programmable->rawPixelShader ? programmable->rawPixelShader : programmable->pixelShader.get())
                     : nullptr;

    if (progVs) ++perfCounters_.drawProgVs;
    if (progPs) ++perfCounters_.drawProgPs;
    if (!progVs && !progPs) ++perfCounters_.drawFF;

    if (progVs && progVs->Shader() && progVs->InputLayout()) {
        UINT cb0FirstConst = 0;
        UINT cb0NumConsts = 0;
        ID3D11Buffer* vsCb0 = (programmable->vsConstants && programmable->vsConstVecCount > 0u)
                                  ? UploadProgVsSlice(programmable->vsConstants,
                                                      programmable->vsConstVecCount,
                                                      programmable->vsConstVersion,
                                                      cb0FirstConst,
                                                      cb0NumConsts)
                                  : nullptr;
        if (progClipCBuffer_ && (!hasLastProgClipOffset_ || (effMask & kSyncViewport))) {
            const float vpW = static_cast<float>((std::max)(1u, viewport.width));
            const float vpH = static_cast<float>((std::max)(1u, viewport.height));
            const float clipOffset[4] = {1.0f / vpW, -1.0f / vpH, 0.0f, 0.0f};
            if (!hasLastProgClipOffset_ || std::memcmp(lastProgClipOffset_, clipOffset, sizeof(clipOffset)) != 0) {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(context_->Map(progClipCBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    std::memcpy(mapped.pData, clipOffset, sizeof(clipOffset));
                    context_->Unmap(progClipCBuffer_.Get(), 0);
                    std::memcpy(lastProgClipOffset_, clipOffset, sizeof(clipOffset));
                    hasLastProgClipOffset_ = true;
                }
            }
        }
        BindInputLayout(progVs->InputLayout());
        BindVertexShader(progVs->Shader());
        BindVsConstantBuffers(vsCb0, progClipCBuffer_.Get(), cb0FirstConst, cb0NumConsts);
    } else {
        D3D11FixedFunction::ResolvedVertexStage vsStage{};
        if (fixedFunction_.PrepareVertexOnly(context_.Get(), layout, viewport, ffState, vsStage,
                                              ffVsVersion, nullptr, ffWorldVersion, progPs != nullptr)) {
            BindInputLayout(vsStage.inputLayout);
            BindVertexShader(vsStage.vertexShader);
            BindVsConstantBuffers(vsStage.worldConstantBuffer, vsStage.passConstantBuffer,
                                  vsStage.worldFirstConst, vsStage.worldNumConsts);
        }
    }

    if (progPs && progPs->Shader()) {
        UploadProgBuffer(context_.Get(),
                         progPsCBuffer_.Get(),
                         programmable->psConstants,
                         programmable->psConstVecCount,
                         224u,
                         lastProgPsData_,
                         lastProgPsBytes_,
                         lastProgPsVersion_,
                         hasLastProgPs_,
                         programmable->psConstVersion,
                         perfCounters_.progPsCbMaps,
                         perfCounters_.progPsCbBytes);
        BindPixelShader(progPs->Shader());
        BindPsConstantBuffer(progPsCBuffer_.Get());
    } else {
        D3D11FixedFunction::ResolvedPixelStage psStage{};
        if (fixedFunction_.PreparePixelOnly(context_.Get(), ffState, effectiveTextureMask, psStage, ffPsVersion)) {
            BindPixelShader(psStage.pixelShader);
            BindPsConstantBuffer(psStage.constantBuffer);
        }
    }
}

bool D3D11Renderer::DrawPrimitive(PrimitiveType primType,
                                  uint32_t startVertex,
                                  uint32_t primCount,
                                  const VertexLayoutDesc& layout,
                                  const std::shared_ptr<GpuBuffer>* streams,
                                  const uint32_t* strides,
                                  const uint32_t* offsets,
                                  uint32_t streamCount,
                                  const std::shared_ptr<GpuTexture>* textures,
                                  const SamplerStateDesc* samplers,
                                  uint32_t textureSlotCount,
                                  const RasterStateDesc& raster,
                                  const DepthStencilStateDesc& depthStencil,
                                  const BlendStateDesc& blend,
                                  const FixedFunctionState& ffState,
                                  const ViewportDesc& viewport,
                                  const Rect& scissor,
                                  const ProgrammableDrawDesc* programmable) {
    GpuBuffer* rawStreams[4]{};
    const uint32_t boundStreams = (std::min)(streamCount, 4u);
    for (uint32_t i = 0; i < boundStreams; ++i) {
        rawStreams[i] = (streams && streams[i]) ? streams[i].get() : nullptr;
    }
    GpuTexture* rawTextures[kMaxSamplerSlots]{};
    const uint32_t texSlots = (std::min)(textureSlotCount, kMaxSamplerSlots);
    for (uint32_t i = 0; i < texSlots; ++i) {
        rawTextures[i] = (textures && textures[i]) ? textures[i].get() : nullptr;
    }
    return DrawPrimitiveRaw(primType, startVertex, primCount, layout, rawStreams, strides, offsets, streamCount,
                            rawTextures, samplers, textureSlotCount, raster, depthStencil, blend, ffState,
                            viewport, scissor, programmable, 0, 0);
}

namespace {

struct CmdDrawCommonPayload {
    RenderCmdHeader hdr;
    PrimitiveType primType;
    uint8_t indexIs32Bit;
    uint8_t hasProg;
    uint8_t hasFfState; // 0=reuse, 1=full FixedFunctionState, 2=compact PS-only
    uint8_t hasVsConst;
    uint8_t reservedPad;
    int32_t baseVertexIndex;
    uint32_t startVertexOrIndex;
    uint32_t minVertexIndex;
    uint32_t numVertices;
    uint32_t primCount;
    uint32_t vertexStride;
    uint32_t streamCount;
    uint32_t textureSlotCount;
    uint32_t maxActiveTextureSlot;
    uint32_t maxActiveStream;
    uint32_t syncMask;
    uint64_t ffVsVersion;
    uint64_t ffPsVersion;
    uint64_t ffWorldVersion;
    VertexLayoutDesc layout;
    GpuBuffer* streams[4];
    uint32_t strides[4];
    uint32_t offsets[4];
    GpuBuffer* indexBuffer;
    GpuTexture* textures[kMaxSamplerSlots];
    SamplerStateDesc samplers[kMaxSamplerSlots];
    RasterStateDesc raster;
    DepthStencilStateDesc depthStencil;
    BlendStateDesc blend;
    ViewportDesc viewport;
    Rect scissor;
    GpuVertexShader* progVs;
    GpuPixelShader* progPs;
    uint32_t vsConstVecCount;
    uint64_t vsConstVersion;
    uint32_t psConstVecCount;
    uint64_t psConstVersion;
    uint32_t vertexDataBytes;
    uint32_t indexDataBytes;
    uint32_t instanceCount;
    uint32_t startInstance;
};

struct CmdFfPsOnlyPayload {
    TextureStageStateDesc stages[kMaxTextureStages];
    uint32_t boundTextureMask;
    uint32_t textureFactor;
    uint32_t fogColor;
    CompareFunc alphaFunc;
    uint8_t alphaRef;
    uint8_t alphaTestEnabled;
    uint8_t specularEnabled;
    uint8_t fogEnabled;
};

constexpr uint32_t kKeptRefSetCap = 4096u;
const void* g_keptRefSet[kKeptRefSetCap]{};
bool g_enqHasLastFfFull = false;
bool g_enqHasLastFfPs = false;
uint64_t g_enqLastFfVsVer = 0;
uint64_t g_enqLastFfPsVer = 0;
uint64_t g_enqLastFfWorldVer = 0;
bool g_enqHasLastProgVs = false;
uint64_t g_enqLastProgVsVer = 0;
uint32_t g_enqLastProgVsVecs = 0;

void ResetCmdRingEnqueueCaches() {
    std::memset(g_keptRefSet, 0, sizeof(g_keptRefSet));
    g_enqHasLastFfFull = false;
    g_enqHasLastFfPs = false;
    g_enqLastFfVsVer = 0;
    g_enqLastFfPsVer = 0;
    g_enqLastFfWorldVer = 0;
    g_enqHasLastProgVs = false;
    g_enqLastProgVsVer = 0;
    g_enqLastProgVsVecs = 0;
}

inline bool TryMarkKeptRef(const void* ptr) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(ptr);
    const uint32_t h = (static_cast<uint32_t>(p >> 4u) * 2654435761u) & (kKeptRefSetCap - 1u);
    for (uint32_t i = 0; i < 8u; ++i) {
        const uint32_t slot = (h + i) & (kKeptRefSetCap - 1u);
        if (g_keptRefSet[slot] == ptr) return false; // Already kept in this frame buffer
        if (g_keptRefSet[slot] == nullptr) {
            g_keptRefSet[slot] = ptr;
            return true;
        }
    }
    return true;
}

template <typename T>
void KeepRawPtrRef(D3D11CommandRing& ring, T* ptr) {
    if (!ptr) return;
    if (!TryMarkKeptRef(ptr)) return;
    if (!ptr->weak_from_this().expired()) {
        ring.KeepRef(ptr->shared_from_this());
    }
}

void EnqueueDrawCommand(D3D11CommandRing& ring,
                        RenderCmdOp op,
                        PrimitiveType primType,
                        int32_t baseVertexIndex,
                        uint32_t startVertexOrIndex,
                        uint32_t minVertexIndex,
                        uint32_t numVertices,
                        uint32_t primCount,
                        const VertexLayoutDesc& layout,
                        GpuBuffer* const* streams,
                        const uint32_t* strides,
                        const uint32_t* offsets,
                        uint32_t streamCount,
                        GpuBuffer* indexBuffer,
                        bool indexIs32Bit,
                        const void* vertexData,
                        uint32_t vertexDataBytes,
                        uint32_t vertexStride,
                        const void* indexData,
                        uint32_t indexDataBytes,
                        GpuTexture* const* textures,
                        const SamplerStateDesc* samplers,
                        uint32_t textureSlotCount,
                        const RasterStateDesc& raster,
                        const DepthStencilStateDesc& depthStencil,
                        const BlendStateDesc& blend,
                        const FixedFunctionState& ffState,
                        const ViewportDesc& viewport,
                        const Rect& scissor,
                        const ProgrammableDrawDesc* programmable,
                        uint64_t ffVsVersion,
                        uint64_t ffPsVersion,
                        uint64_t ffWorldVersion,
                        uint32_t syncMask,
                        uint32_t maxActiveTextureSlot,
                        uint32_t maxActiveStream,
                        uint32_t instanceCount = 0u,
                        uint32_t startInstance = 0u) {
    GpuVertexShader* progVs =
        programmable ? (programmable->rawVertexShader ? programmable->rawVertexShader : programmable->vertexShader.get())
                     : nullptr;
    GpuPixelShader* progPs =
        programmable ? (programmable->rawPixelShader ? programmable->rawPixelShader : programmable->pixelShader.get())
                     : nullptr;
    const bool hasProg = (progVs != nullptr || progPs != nullptr);
    const uint32_t vsVecs = (hasProg && progVs && programmable->vsConstants)
                                ? (std::min)(programmable->vsConstVecCount, 256u)
                                : 0u;
    const uint32_t psVecs = (hasProg && progPs && programmable->psConstants)
                                ? (std::min)(programmable->psConstVecCount, 224u)
                                : 0u;
    uint8_t ffMode = 0u;
    if (!progVs) {
        const bool needFull = !g_enqHasLastFfFull ||
                              ffVsVersion == 0 || ffPsVersion == 0 || ffWorldVersion == 0 ||
                              ffVsVersion != g_enqLastFfVsVer ||
                              ffPsVersion != g_enqLastFfPsVer ||
                              ffWorldVersion != g_enqLastFfWorldVer;
        ffMode = needFull ? 1u : 0u;
    } else if (!progPs) {
        const bool needPsOnly = !g_enqHasLastFfPs || ffPsVersion == 0 || ffPsVersion != g_enqLastFfPsVer;
        ffMode = needPsOnly ? 2u : 0u;
    }
    const uint32_t ffStateBytes = (ffMode == 1u)
                                      ? static_cast<uint32_t>(sizeof(FixedFunctionState))
                                      : ((ffMode == 2u) ? static_cast<uint32_t>(sizeof(CmdFfPsOnlyPayload)) : 0u);
    const uint64_t progVsVer = programmable ? programmable->vsConstVersion : 0u;
    const bool needVsConst = (vsVecs > 0u) && (!g_enqHasLastProgVs || progVsVer == 0u ||
                             progVsVer != g_enqLastProgVsVer || vsVecs > g_enqLastProgVsVecs);
    const uint32_t vsConstBytes = needVsConst ? (vsVecs * 16u) : 0u;
    const uint32_t psConstBytes = psVecs * 16u;
    const uint32_t totalBytes = static_cast<uint32_t>(
        sizeof(CmdDrawCommonPayload) + ffStateBytes + vsConstBytes + psConstBytes + vertexDataBytes + indexDataBytes);

    auto* cmd = static_cast<CmdDrawCommonPayload*>(ring.AllocateCommand(totalBytes, op));
    cmd->primType = primType;
    cmd->indexIs32Bit = indexIs32Bit ? 1u : 0u;
    cmd->hasProg = hasProg ? 1u : 0u;
    cmd->hasFfState = ffMode;
    cmd->hasVsConst = needVsConst ? 1u : 0u;
    cmd->reservedPad = 0u;
    cmd->baseVertexIndex = baseVertexIndex;
    cmd->startVertexOrIndex = startVertexOrIndex;
    cmd->minVertexIndex = minVertexIndex;
    cmd->numVertices = numVertices;
    cmd->primCount = primCount;
    cmd->vertexStride = vertexStride;
    const uint32_t clampedStreams = (std::min)(streamCount, 4u);
    cmd->streamCount = clampedStreams;
    const uint32_t clampedTex = (std::min)(textureSlotCount, kMaxSamplerSlots);
    cmd->textureSlotCount = clampedTex;
    cmd->maxActiveTextureSlot = maxActiveTextureSlot;
    cmd->maxActiveStream = maxActiveStream;
    cmd->syncMask = syncMask;
    cmd->ffVsVersion = ffVsVersion;
    cmd->ffPsVersion = ffPsVersion;
    cmd->ffWorldVersion = ffWorldVersion;
    cmd->layout = layout;
    for (uint32_t i = 0; i < 4u; ++i) {
        cmd->streams[i] = (i < clampedStreams && streams) ? streams[i] : nullptr;
        cmd->strides[i] = (i < clampedStreams && strides) ? strides[i] : 0u;
        cmd->offsets[i] = (i < clampedStreams && offsets) ? offsets[i] : 0u;
        if (cmd->streams[i]) {
            KeepRawPtrRef(ring, cmd->streams[i]);
        }
    }
    cmd->indexBuffer = indexBuffer;
    KeepRawPtrRef(ring, indexBuffer);
    const uint32_t copyTexSlots = (syncMask == kSyncAll) ? clampedTex : (std::min)(clampedTex, maxActiveTextureSlot);
    for (uint32_t i = 0; i < copyTexSlots; ++i) {
        cmd->textures[i] = textures ? textures[i] : nullptr;
        cmd->samplers[i] = samplers ? samplers[i] : SamplerStateDesc{};
        KeepRawPtrRef(ring, cmd->textures[i]);
    }
    for (uint32_t i = copyTexSlots; i < kMaxSamplerSlots; ++i) {
        cmd->textures[i] = nullptr;
    }
    cmd->raster = raster;
    cmd->depthStencil = depthStencil;
    cmd->blend = blend;
    cmd->viewport = viewport;
    cmd->scissor = scissor;
    cmd->progVs = progVs;
    cmd->progPs = progPs;
    KeepRawPtrRef(ring, progVs);
    KeepRawPtrRef(ring, progPs);
    cmd->vsConstVecCount = vsVecs;
    cmd->vsConstVersion = programmable ? programmable->vsConstVersion : 0u;
    cmd->psConstVecCount = psVecs;
    cmd->psConstVersion = programmable ? programmable->psConstVersion : 0u;
    cmd->vertexDataBytes = vertexDataBytes;
    cmd->indexDataBytes = indexDataBytes;
    cmd->instanceCount = instanceCount;
    cmd->startInstance = startInstance;

    uint8_t* tail = reinterpret_cast<uint8_t*>(cmd) + sizeof(CmdDrawCommonPayload);
    if (ffMode == 1u) {
        std::memcpy(tail, &ffState, sizeof(FixedFunctionState));
        tail += sizeof(FixedFunctionState);
        g_enqHasLastFfFull = true;
        g_enqHasLastFfPs = true;
        g_enqLastFfVsVer = ffVsVersion;
        g_enqLastFfPsVer = ffPsVersion;
        g_enqLastFfWorldVer = ffWorldVersion;
    } else if (ffMode == 2u) {
        CmdFfPsOnlyPayload psOnly{};
        std::memcpy(psOnly.stages, ffState.stages, sizeof(psOnly.stages));
        psOnly.boundTextureMask = ffState.boundTextureMask;
        psOnly.textureFactor = ffState.textureFactor;
        psOnly.fogColor = ffState.fogColor;
        psOnly.alphaFunc = ffState.alphaFunc;
        psOnly.alphaRef = ffState.alphaRef;
        psOnly.alphaTestEnabled = ffState.alphaTestEnabled ? 1u : 0u;
        psOnly.specularEnabled = ffState.specularEnabled ? 1u : 0u;
        psOnly.fogEnabled = ffState.fogEnabled ? 1u : 0u;
        std::memcpy(tail, &psOnly, sizeof(CmdFfPsOnlyPayload));
        tail += sizeof(CmdFfPsOnlyPayload);
        g_enqHasLastFfPs = true;
        g_enqLastFfPsVer = ffPsVersion;
    }
    if (vsConstBytes > 0) {
        std::memcpy(tail, programmable->vsConstants, vsConstBytes);
        tail += vsConstBytes;
        g_enqHasLastProgVs = true;
        g_enqLastProgVsVer = progVsVer;
        g_enqLastProgVsVecs = vsVecs;
    }
    if (psConstBytes > 0) {
        std::memcpy(tail, programmable->psConstants, psConstBytes);
        tail += psConstBytes;
    }
    if (vertexDataBytes > 0 && vertexData) {
        std::memcpy(tail, vertexData, vertexDataBytes);
        tail += vertexDataBytes;
    }
    if (indexDataBytes > 0 && indexData) {
        std::memcpy(tail, indexData, indexDataBytes);
    }
}

} // namespace

bool D3D11Renderer::DrawPrimitiveRaw(PrimitiveType primType,
                                     uint32_t startVertex,
                                     uint32_t primCount,
                                     const VertexLayoutDesc& layout,
                                     GpuBuffer* const* streams,
                                     const uint32_t* strides,
                                     const uint32_t* offsets,
                                     uint32_t streamCount,
                                     GpuTexture* const* textures,
                                     const SamplerStateDesc* samplers,
                                     uint32_t textureSlotCount,
                                     const RasterStateDesc& raster,
                                     const DepthStencilStateDesc& depthStencil,
                                     const BlendStateDesc& blend,
                                     const FixedFunctionState& ffState,
                                     const ViewportDesc& viewport,
                                     const Rect& scissor,
                                     const ProgrammableDrawDesc* programmable,
                                     uint64_t ffVsVersion,
                                     uint64_t ffPsVersion,
                                     uint64_t ffWorldVersion,
                                     uint32_t syncMask,
                                     uint32_t maxActiveTextureSlot,
                                     uint32_t maxActiveStream) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        EnqueueDrawCommand(commandRing_, RenderCmdOp::DrawPrimitive, primType, 0, startVertex, 0, 0, primCount,
                           layout, streams, strides, offsets, streamCount, nullptr, false,
                           nullptr, 0, 0, nullptr, 0,
                           textures, samplers, textureSlotCount, raster, depthStencil, blend,
                           ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                           ffWorldVersion, syncMask, maxActiveTextureSlot, maxActiveStream);
        return true;
    }
    return DrawPrimitiveImmediate(primType, startVertex, primCount, layout, streams, strides, offsets, streamCount,
                                  textures, samplers, textureSlotCount, raster, depthStencil, blend, ffState,
                                  viewport, scissor, programmable, ffVsVersion, ffPsVersion, ffWorldVersion,
                                  syncMask, maxActiveTextureSlot, maxActiveStream);
}

bool D3D11Renderer::DrawPrimitiveImmediate(PrimitiveType primType,
                                           uint32_t startVertex,
                                           uint32_t primCount,
                                           const VertexLayoutDesc& layout,
                                           GpuBuffer* const* streams,
                                           const uint32_t* strides,
                                           const uint32_t* offsets,
                                           uint32_t streamCount,
                                           GpuTexture* const* textures,
                                           const SamplerStateDesc* samplers,
                                           uint32_t textureSlotCount,
                                           const RasterStateDesc& raster,
                                           const DepthStencilStateDesc& depthStencil,
                                           const BlendStateDesc& blend,
                                           const FixedFunctionState& ffState,
                                           const ViewportDesc& viewport,
                                           const Rect& scissor,
                                           const ProgrammableDrawDesc* programmable,
                                           uint64_t ffVsVersion,
                                           uint64_t ffPsVersion,
                                           uint64_t ffWorldVersion,
                                           uint32_t syncMask,
                                           uint32_t maxActiveTextureSlot,
                                           uint32_t maxActiveStream) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    AssertContextThread();
    FlushUpBatchInternal();
    ++perfCounters_.drawDP;
    if (primType == PrimitiveType::TriangleFan) ++perfCounters_.drawFan;

    ApplyCommonDrawStateRaw(layout, textures, samplers, textureSlotCount, raster, depthStencil, blend,
                            ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                            ffWorldVersion, syncMask, maxActiveTextureSlot);

    const uint32_t boundStreams = (std::min)(streamCount, (std::min)(maxActiveStream, 4u));
    ID3D11Buffer* vbs[4]{};
    UINT vbStrides[4]{};
    UINT vbOffsets[4]{};
    for (uint32_t i = 0; i < boundStreams; ++i) {
        vbs[i] = (streams && streams[i]) ? streams[i]->NativeBuffer() : nullptr;
        vbStrides[i] = strides ? strides[i] : 0u;
        vbOffsets[i] = offsets ? offsets[i] : 0u;
    }
    BindVertexBuffers(boundStreams, vbs, vbStrides, vbOffsets);

    if (primType == PrimitiveType::TriangleFan) {
        if (!EnsureFanIB(primCount)) return false;
        BindPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        BindIndexBuffer(fanIB_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context_->DrawIndexed(primCount * 3u, 0, static_cast<INT>(startVertex));
        ++perfCounters_.drawCalls;
        NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
        return true;
    }

    BindPrimitiveTopology(ToD3DTopology(primType));
    context_->Draw(VertexCountForPrimitives(primType, primCount), startVertex);
    ++perfCounters_.drawCalls;
    NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
    return true;
}

bool D3D11Renderer::DrawIndexedPrimitive(PrimitiveType primType,
                                         int32_t baseVertexIndex,
                                         uint32_t startIndex,
                                         uint32_t primCount,
                                         const VertexLayoutDesc& layout,
                                         const std::shared_ptr<GpuBuffer>* streams,
                                         const uint32_t* strides,
                                         const uint32_t* offsets,
                                         uint32_t streamCount,
                                         const std::shared_ptr<GpuBuffer>& indexBuffer,
                                         bool indexIs32Bit,
                                         const std::shared_ptr<GpuTexture>* textures,
                                         const SamplerStateDesc* samplers,
                                         uint32_t textureSlotCount,
                                         const RasterStateDesc& raster,
                                         const DepthStencilStateDesc& depthStencil,
                                         const BlendStateDesc& blend,
                                         const FixedFunctionState& ffState,
                                         const ViewportDesc& viewport,
                                         const Rect& scissor,
                                         const ProgrammableDrawDesc* programmable) {
    GpuBuffer* rawStreams[4]{};
    const uint32_t boundStreams = (std::min)(streamCount, 4u);
    for (uint32_t i = 0; i < boundStreams; ++i) {
        rawStreams[i] = (streams && streams[i]) ? streams[i].get() : nullptr;
    }
    GpuTexture* rawTextures[kMaxSamplerSlots]{};
    const uint32_t texSlots = (std::min)(textureSlotCount, kMaxSamplerSlots);
    for (uint32_t i = 0; i < texSlots; ++i) {
        rawTextures[i] = (textures && textures[i]) ? textures[i].get() : nullptr;
    }
    return DrawIndexedPrimitiveRaw(primType, baseVertexIndex, startIndex, primCount, layout, rawStreams,
                                   strides, offsets, streamCount, indexBuffer.get(), indexIs32Bit,
                                   rawTextures, samplers, textureSlotCount, raster, depthStencil, blend,
                                   ffState, viewport, scissor, programmable, 0, 0);
}

bool D3D11Renderer::DrawIndexedPrimitiveRaw(PrimitiveType primType,
                                            int32_t baseVertexIndex,
                                            uint32_t startIndex,
                                            uint32_t primCount,
                                            const VertexLayoutDesc& layout,
                                            GpuBuffer* const* streams,
                                            const uint32_t* strides,
                                            const uint32_t* offsets,
                                            uint32_t streamCount,
                                            GpuBuffer* indexBuffer,
                                            bool indexIs32Bit,
                                            GpuTexture* const* textures,
                                            const SamplerStateDesc* samplers,
                                            uint32_t textureSlotCount,
                                            const RasterStateDesc& raster,
                                            const DepthStencilStateDesc& depthStencil,
                                            const BlendStateDesc& blend,
                                            const FixedFunctionState& ffState,
                                            const ViewportDesc& viewport,
                                            const Rect& scissor,
                                            const ProgrammableDrawDesc* programmable,
                                            uint64_t ffVsVersion,
                                            uint64_t ffPsVersion,
                                            uint64_t ffWorldVersion,
                                            uint32_t syncMask,
                                            uint32_t maxActiveTextureSlot,
                                            uint32_t maxActiveStream,
                                            uint32_t instanceCount,
                                            uint32_t startInstance,
                                            uint32_t crowdBucketIdx) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!indexBuffer || !indexBuffer->NativeBuffer()) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        EnqueueDrawCommand(commandRing_, RenderCmdOp::DrawIndexedPrimitive, primType, baseVertexIndex, startIndex,
                           0, 0, primCount, layout, streams, strides, offsets, streamCount, indexBuffer, indexIs32Bit,
                           nullptr, 0, 0, nullptr, 0,
                           textures, samplers, textureSlotCount, raster, depthStencil, blend,
                           ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                           ffWorldVersion, syncMask, maxActiveTextureSlot, maxActiveStream,
                           instanceCount, startInstance);
        return true;
    }
    return DrawIndexedPrimitiveImmediate(primType, baseVertexIndex, startIndex, primCount, layout, streams,
                                         strides, offsets, streamCount, indexBuffer, indexIs32Bit, textures,
                                         samplers, textureSlotCount, raster, depthStencil, blend, ffState,
                                         viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                                         ffWorldVersion, syncMask, maxActiveTextureSlot, maxActiveStream,
                                         instanceCount, startInstance, crowdBucketIdx);
}

bool D3D11Renderer::DrawIndexedPrimitiveImmediate(PrimitiveType primType,
                                                  int32_t baseVertexIndex,
                                                  uint32_t startIndex,
                                                  uint32_t primCount,
                                                  const VertexLayoutDesc& layout,
                                                  GpuBuffer* const* streams,
                                                  const uint32_t* strides,
                                                  const uint32_t* offsets,
                                                  uint32_t streamCount,
                                                  GpuBuffer* indexBuffer,
                                                  bool indexIs32Bit,
                                                  GpuTexture* const* textures,
                                                  const SamplerStateDesc* samplers,
                                                  uint32_t textureSlotCount,
                                                  const RasterStateDesc& raster,
                                                  const DepthStencilStateDesc& depthStencil,
                                                  const BlendStateDesc& blend,
                                                  const FixedFunctionState& ffState,
                                                  const ViewportDesc& viewport,
                                                  const Rect& scissor,
                                                  const ProgrammableDrawDesc* programmable,
                                                  uint64_t ffVsVersion,
                                                  uint64_t ffPsVersion,
                                                  uint64_t ffWorldVersion,
                                                  uint32_t syncMask,
                                                  uint32_t maxActiveTextureSlot,
                                                  uint32_t maxActiveStream,
                                                  uint32_t instanceCount,
                                                  uint32_t startInstance,
                                                  uint32_t crowdBucketIdx) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!indexBuffer || !indexBuffer->NativeBuffer()) return false;
    AssertContextThread();
    FlushUpBatchInternal();
    ++perfCounters_.drawDIP;

    ApplyCommonDrawStateRaw(layout, textures, samplers, textureSlotCount, raster, depthStencil, blend,
                            ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                            ffWorldVersion, syncMask, maxActiveTextureSlot);

    const uint32_t boundStreams = (std::min)(streamCount, (std::min)(maxActiveStream, 4u));
    ID3D11Buffer* vbs[4]{};
    UINT vbStrides[4]{};
    UINT vbOffsets[4]{};
    for (uint32_t i = 0; i < boundStreams; ++i) {
        vbs[i] = (streams && streams[i]) ? streams[i]->NativeBuffer() : nullptr;
        vbStrides[i] = strides ? strides[i] : 0u;
        vbOffsets[i] = offsets ? offsets[i] : 0u;
    }
    BindVertexBuffers(boundStreams, vbs, vbStrides, vbOffsets);
    BindIndexBuffer(indexBuffer->NativeBuffer(),
                    indexIs32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,
                    0);
    BindPrimitiveTopology(ToD3DTopology(primType));
    const UINT idxCount = IndexCountForPrimitives(primType, primCount);
    (void)crowdBucketIdx;
    const uint32_t activeSlot = crowdRingSlot_;
    if (instanceCount > 0u && crowdBoneRegSrv_[activeSlot] && crowdInstOffsetBuffer_[activeSlot]) {
        ID3D11Buffer* instVb = crowdInstOffsetBuffer_[activeSlot].Get();
        const UINT instStride = 8u;
        const UINT instOffset = 0u;
        context_->IASetVertexBuffers(1, 1, &instVb, &instStride, &instOffset);
        boundVbs_[1] = instVb;
        boundVbStrides_[1] = instStride;
        boundVbOffsets_[1] = instOffset;
        if (!crowdFlushActive_) {
            ID3D11ShaderResourceView* vsSrv = crowdBoneRegSrv_[activeSlot].Get();
            context_->VSSetShaderResources(0, 1, &vsSrv);
        }
        context_->DrawIndexedInstanced(idxCount, instanceCount, startIndex, baseVertexIndex, startInstance);
        if (!crowdFlushActive_) {
            ID3D11ShaderResourceView* nullSrv = nullptr;
            context_->VSSetShaderResources(0, 1, &nullSrv);
            ID3D11Buffer* nullVb = nullptr;
            const UINT zero = 0u;
            context_->IASetVertexBuffers(1, 1, &nullVb, &zero, &zero);
            boundVbs_[1] = nullptr;
            boundVbStrides_[1] = 0u;
            boundVbOffsets_[1] = 0u;
        }
        ++perfCounters_.instancedCrowdDraws;
        perfCounters_.instancedCrowdInstances += instanceCount;
    } else {
        context_->DrawIndexed(idxCount, startIndex, baseVertexIndex);
    }
    ++perfCounters_.drawCalls;
    if (!crowdFlushActive_) {
        NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
    }
    return true;
}

bool D3D11Renderer::DrawPrimitiveUP(PrimitiveType primType,
                                    uint32_t primCount,
                                    const void* vertexData,
                                    uint32_t vertexStride,
                                    const VertexLayoutDesc& layout,
                                    const std::shared_ptr<GpuTexture>* textures,
                                    const SamplerStateDesc* samplers,
                                    uint32_t textureSlotCount,
                                    const RasterStateDesc& raster,
                                    const DepthStencilStateDesc& depthStencil,
                                    const BlendStateDesc& blend,
                                    const FixedFunctionState& ffState,
                                    const ViewportDesc& viewport,
                                    const Rect& scissor,
                                    const ProgrammableDrawDesc* programmable) {
    GpuTexture* rawTextures[kMaxSamplerSlots]{};
    const uint32_t texSlots = (std::min)(textureSlotCount, kMaxSamplerSlots);
    for (uint32_t i = 0; i < texSlots; ++i) {
        rawTextures[i] = (textures && textures[i]) ? textures[i].get() : nullptr;
    }
    return DrawPrimitiveUPRaw(primType, primCount, vertexData, vertexStride, layout, rawTextures, samplers,
                              textureSlotCount, raster, depthStencil, blend, ffState, viewport, scissor,
                              programmable, 0, 0);
}

namespace {

struct UpLayoutInfo {
    bool isTransformed = false;
    bool hasNormal = false;
    bool hasSkinning = false;
    uint32_t posFloat3Offset = 0xFFFFFFFFu;
};

UpLayoutInfo InspectUpLayout(const VertexLayoutDesc& layout) {
    UpLayoutInfo info{};
    for (uint32_t i = 0; i < layout.count; ++i) {
        const VertexElement& e = layout.elements[i];
        if (e.usage == VertexUsage::PositionT) {
            info.isTransformed = true;
        } else if (e.usage == VertexUsage::Position && e.usageIndex == 0 && e.type == VertexElementType::Float3) {
            info.posFloat3Offset = e.offset;
        } else if (e.usage == VertexUsage::Normal) {
            info.hasNormal = true;
        } else if (e.usage == VertexUsage::BlendWeight || e.usage == VertexUsage::BlendIndices) {
            info.hasSkinning = true;
        }
    }
    return info;
}

bool IsAffineWorldMatrix(const Float4x4& w) {
    return w.m[0][3] == 0.0f && w.m[1][3] == 0.0f && w.m[2][3] == 0.0f && w.m[3][3] == 1.0f;
}

bool CanBakeWorldForFF(const FixedFunctionState& ff, const UpLayoutInfo& info) {
    if (info.isTransformed || info.hasNormal || info.hasSkinning ||
        info.posFloat3Offset == 0xFFFFFFFFu || ff.lightingEnabled) {
        return false;
    }
    for (uint32_t i = 0; i < kMaxTextureStages; ++i) {
        if ((ff.stages[i].texTransformFlags & 0xFFu) != 0u || ff.stages[i].texCoordIndex >= 0x10000u) {
            return false;
        }
    }
    return IsAffineWorldMatrix(ff.world);
}

Float4x4 MakeIdentityFloat4x4() {
    Float4x4 id{};
    id.m[0][0] = 1.0f;
    id.m[1][1] = 1.0f;
    id.m[2][2] = 1.0f;
    id.m[3][3] = 1.0f;
    return id;
}

void TransformFloat3Positions(uint8_t* verts, uint32_t count, uint32_t stride,
                              uint32_t posOffset, const Float4x4& w) {
    for (uint32_t i = 0; i < count; ++i) {
        float* p = reinterpret_cast<float*>(verts + static_cast<size_t>(i) * stride + posOffset);
        const float x = p[0];
        const float y = p[1];
        const float z = p[2];
        p[0] = x * w.m[0][0] + y * w.m[1][0] + z * w.m[2][0] + w.m[3][0];
        p[1] = x * w.m[0][1] + y * w.m[1][1] + z * w.m[2][1] + w.m[3][1];
        p[2] = x * w.m[0][2] + y * w.m[1][2] + z * w.m[2][2] + w.m[3][2];
    }
}

} // namespace

void D3D11Renderer::FlushUpBatchInternal() {
    if (!upBatch_.active) return;
    upBatch_.active = false;
    const uint32_t vCount = upBatch_.vertexCount;
    const uint32_t strideVal = upBatch_.vertexStride;
    const uint32_t queued = upBatch_.queuedDraws;
    const bool isIndexed = upBatch_.isIndexed;
    const uint32_t iCount = isIndexed ? static_cast<uint32_t>(upBatch_.indexData.size()) : 0u;
    if (vCount == 0 || strideVal == 0 || (isIndexed && iCount == 0) || !initialized_ || !context_ || deviceLost_) {
        upBatch_.vertexCount = 0;
        upBatch_.queuedDraws = 0;
        upBatch_.indexData.clear();
        upBatch_.keptProgVs.reset();
        upBatch_.keptProgPs.reset();
        for (uint32_t i = 0; i < upBatch_.keptTextureCount; ++i) upBatch_.keptTextures[i].reset();
        upBatch_.keptTextureCount = 0;
        return;
    }

    const uint32_t vBytes = vCount * strideVal;
    uint32_t baseVertex = 0;
    void* vbPtr = nullptr;
    if (AllocateScratchVBAligned(vBytes, strideVal, baseVertex, &vbPtr)) {
        std::memcpy(vbPtr, upBatch_.vertexData.get(), vBytes);
        context_->Unmap(scratchVB_.Get(), 0);

        uint32_t ibOffset = 0;
        bool ibOk = true;
        if (isIndexed) {
            const uint32_t iBytes = iCount * static_cast<uint32_t>(sizeof(uint16_t));
            void* ibPtr = nullptr;
            ibOk = AllocateScratchIB(iBytes, ibOffset, &ibPtr);
            if (ibOk) {
                std::memcpy(ibPtr, upBatch_.indexData.data(), iBytes);
                context_->Unmap(scratchIB_.Get(), 0);
            }
        }

        if (ibOk) {
            ProgrammableDrawDesc progLocal{};
            const ProgrammableDrawDesc* progPtr = nullptr;
            if (upBatch_.hasProg) {
                progLocal = upBatch_.prog;
                progLocal.vsConstants = upBatch_.progVsConsts.empty() ? nullptr : upBatch_.progVsConsts.data();
                progLocal.psConstants = upBatch_.progPsConsts.empty() ? nullptr : upBatch_.progPsConsts.data();
                progPtr = &progLocal;
            }

            ApplyCommonDrawStateRaw(upBatch_.layout,
                                    upBatch_.textures,
                                    upBatch_.samplers,
                                    upBatch_.textureSlotCount,
                                    upBatch_.raster,
                                    upBatch_.depthStencil,
                                    upBatch_.blend,
                                    upBatch_.ffState,
                                    upBatch_.viewport,
                                    upBatch_.scissor,
                                    progPtr,
                                    upBatch_.ffVsVersion,
                                    upBatch_.ffPsVersion,
                                    upBatch_.ffWorldVersion,
                                    upBatch_.syncMask,
                                    upBatch_.maxActiveTextureSlot);

            ID3D11Buffer* vb = scratchVB_.Get();
            const UINT stride = strideVal;
            const UINT zeroOffset = 0u;
            BindVertexBuffers(1, &vb, &stride, &zeroOffset);
            if (isIndexed) {
                BindIndexBuffer(scratchIB_.Get(), DXGI_FORMAT_R16_UINT, ibOffset);
                BindPrimitiveTopology(ToD3DTopology(upBatch_.batchPrimType));
                context_->DrawIndexed(iCount, 0, static_cast<INT>(baseVertex));
            } else {
                BindPrimitiveTopology(ToD3DTopology(upBatch_.batchPrimType));
                context_->Draw(vCount, baseVertex);
            }
            ++perfCounters_.drawCalls;
            ++perfCounters_.dpupBatchFlushes;
            if (queued > 1u) {
                perfCounters_.dpupBatchedDraws += (queued - 1u);
            }
            NotifyRenderTargetsDrawn(upBatch_.textures, upBatch_.textureSlotCount, upBatch_.blend, progPtr);
        }
    }

    upBatch_.vertexCount = 0;
    upBatch_.queuedDraws = 0;
    upBatch_.indexData.clear();
    upBatch_.keptProgVs.reset();
    upBatch_.keptProgPs.reset();
    for (uint32_t i = 0; i < upBatch_.keptTextureCount; ++i) upBatch_.keptTextures[i].reset();
    upBatch_.keptTextureCount = 0;
}

bool D3D11Renderer::PrepareUpBatchForDraw(bool isIndexed,
                                          PrimitiveType targetBatchType,
                                          uint32_t addVerts,
                                          uint32_t addIndices,
                                          uint32_t vertexStride,
                                          const VertexLayoutDesc& layout,
                                          GpuTexture* const* textures,
                                          const SamplerStateDesc* samplers,
                                          uint32_t slotCount,
                                          const RasterStateDesc& raster,
                                          const DepthStencilStateDesc& depthStencil,
                                          const BlendStateDesc& blend,
                                          const FixedFunctionState& ffState,
                                          const ViewportDesc& viewport,
                                          const Rect& scissor,
                                          const ProgrammableDrawDesc* programmable,
                                          GpuVertexShader* progVs,
                                          GpuPixelShader* progPs,
                                          uint64_t ffVsVersion,
                                          uint64_t ffPsVersion,
                                          uint64_t ffWorldVersion,
                                          uint32_t syncMask,
                                          uint32_t maxActiveTextureSlot) {
    const bool hasProg = (progVs != nullptr || progPs != nullptr);
    uint64_t layoutHash = 14695981039346656037ull ^ static_cast<uint64_t>(layout.count);
    for (uint32_t li = 0u; li < layout.count; ++li) {
        const VertexElement& e = layout.elements[li];
        const uint64_t packed =
            static_cast<uint64_t>(e.stream) |
            (static_cast<uint64_t>(e.offset) << 16) |
            (static_cast<uint64_t>(e.type) << 32) |
            (static_cast<uint64_t>(e.usage) << 40) |
            (static_cast<uint64_t>(e.usageIndex) << 48);
        layoutHash ^= packed;
        layoutHash *= 1099511628211ull;
    }
    if (layoutHash == 0ull) layoutHash = 1ull;
    const uint32_t lcSlot = static_cast<uint32_t>(layoutHash ^ (layoutHash >> 32)) & (kUpLayoutCacheSize - 1u);
    UpLayoutCacheEntry& lc = upLayoutCache_[lcSlot];
    UpLayoutInfo layoutInfo{};
    if (lc.hash == layoutHash && lc.layout == layout) {
        layoutInfo.isTransformed = lc.isTransformed;
        layoutInfo.hasNormal = lc.hasNormal;
        layoutInfo.hasSkinning = lc.hasSkinning;
        layoutInfo.posFloat3Offset = lc.posFloat3Offset;
    } else {
        layoutInfo = InspectUpLayout(layout);
        lc.hash = layoutHash;
        lc.layout = layout;
        lc.isTransformed = layoutInfo.isTransformed;
        lc.hasNormal = layoutInfo.hasNormal;
        lc.hasSkinning = layoutInfo.hasSkinning;
        lc.posFloat3Offset = layoutInfo.posFloat3Offset;
    }
    if (upBatch_.active) {
        bool matches =
            upBatch_.isIndexed == isIndexed &&
            upBatch_.batchPrimType == targetBatchType &&
            upBatch_.vertexStride == vertexStride &&
            (upBatch_.vertexCount + addVerts) <= 8192u &&
            (!isIndexed || (upBatch_.indexData.size() + addIndices) <= 24576u) &&
            ((upBatch_.vertexCount + addVerts) * vertexStride) <= (1024u * 1024u) &&
            upBatch_.textureSlotCount == slotCount &&
            upBatch_.hasProg == hasProg &&
            upBatch_.viewport.x == viewport.x &&
            upBatch_.viewport.y == viewport.y &&
            upBatch_.viewport.width == viewport.width &&
            upBatch_.viewport.height == viewport.height &&
            upBatch_.viewport.minZ == viewport.minZ &&
            upBatch_.viewport.maxZ == viewport.maxZ &&
            upBatch_.raster == raster &&
            (!raster.scissorEnable || upBatch_.scissor == scissor) &&
            upBatch_.depthStencil == depthStencil &&
            upBatch_.depthStencil.stencilRef == depthStencil.stencilRef &&
            upBatch_.blend == blend &&
            upBatch_.blend.blendFactorArgb == blend.blendFactorArgb &&
            upBatch_.layout == layout;

        if (matches) {
            if (hasProg) {
                matches = (upBatch_.prog.rawVertexShader == progVs &&
                           upBatch_.prog.rawPixelShader == progPs &&
                           (!progVs || (upBatch_.prog.vsConstVersion == programmable->vsConstVersion &&
                                        upBatch_.prog.vsConstVecCount == programmable->vsConstVecCount)) &&
                           (!progPs || (upBatch_.prog.psConstVersion == programmable->psConstVersion &&
                                        upBatch_.prog.psConstVecCount == programmable->psConstVecCount)));
            }
            if (matches && (!progVs || !progPs)) {
                const bool rhwNoProg = layoutInfo.isTransformed && !hasProg;
                matches = (upBatch_.ffPsVersion == ffPsVersion &&
                           upBatch_.ffState.boundTextureMask == ffState.boundTextureMask &&
                           (rhwNoProg || upBatch_.ffVsVersion == ffVsVersion));
                if (matches && !layoutInfo.isTransformed) {
                    const bool sameWorld =
                        !upBatch_.ffWorldBaked &&
                        (upBatch_.ffWorldVersion == ffWorldVersion ||
                         std::memcmp(&upBatch_.ffState.world, &ffState.world, sizeof(Float4x4)) == 0);
                    if (!sameWorld) {
                        if (CanBakeWorldForFF(ffState, layoutInfo) &&
                            (upBatch_.ffWorldBaked || CanBakeWorldForFF(upBatch_.ffState, layoutInfo))) {
                            if (!upBatch_.ffWorldBaked) {
                                if (upBatch_.vertexCount > 0) {
                                    TransformFloat3Positions(upBatch_.vertexData.get(),
                                                             upBatch_.vertexCount,
                                                             upBatch_.vertexStride,
                                                             layoutInfo.posFloat3Offset,
                                                             upBatch_.ffState.world);
                                }
                                upBatch_.ffState.world = MakeIdentityFloat4x4();
                                upBatch_.ffWorldBaked = true;
                                upBatch_.ffWorldVersion = 0;
                                upBatch_.lastCopiedFfWorldVersion = 0;
                            }
                        } else {
                            matches = false;
                        }
                    }
                }
            }
        }

        if (matches) {
            const uint32_t cmpSlots = (std::min)(slotCount, (std::max)(upBatch_.maxActiveTextureSlot, maxActiveTextureSlot));
            for (uint32_t i = 0; i < cmpSlots; ++i) {
                GpuTexture* t = textures ? textures[i] : nullptr;
                if (upBatch_.textures[i] != t) {
                    matches = false;
                    break;
                }
                if (t && samplers && !(upBatch_.samplers[i] == samplers[i])) {
                    matches = false;
                    break;
                }
            }
            for (uint32_t i = cmpSlots; matches && i < slotCount; ++i) {
                GpuTexture* t = textures ? textures[i] : nullptr;
                if (upBatch_.textures[i] != t) {
                    matches = false;
                    break;
                }
            }
        }

        if (!matches) {
            FlushUpBatchInternal();
        }
    }

    if (!upBatch_.active) {
        upBatch_.active = true;
        upBatch_.isIndexed = isIndexed;
        upBatch_.batchPrimType = targetBatchType;
        upBatch_.vertexStride = vertexStride;
        upBatch_.vertexCount = 0;
        upBatch_.queuedDraws = 0;
        upBatch_.layout = layout;
        upBatch_.textureSlotCount = slotCount;
        upBatch_.ffWorldBaked = false;
        upBatch_.posElementOffset = layoutInfo.posFloat3Offset;
        uint32_t newKeptCount = 0;
        const uint32_t copySlots = (std::min)(slotCount, maxActiveTextureSlot);
        for (uint32_t i = 0; i < copySlots; ++i) {
            GpuTexture* t = textures ? textures[i] : nullptr;
            upBatch_.textures[i] = t;
            if (commandRingEnabled_ && t && !t->weak_from_this().expired()) {
                upBatch_.keptTextures[newKeptCount++] = t->shared_from_this();
            }
            if (samplers) {
                upBatch_.samplers[i] = samplers[i];
            } else {
                upBatch_.samplers[i] = {};
            }
        }
        for (uint32_t i = copySlots; i < kMaxSamplerSlots; ++i) {
            upBatch_.textures[i] = nullptr;
        }
        upBatch_.keptTextureCount = newKeptCount;
        upBatch_.raster = raster;
        upBatch_.depthStencil = depthStencil;
        upBatch_.blend = blend;
        upBatch_.viewport = viewport;
        upBatch_.scissor = scissor;
        upBatch_.hasProg = hasProg;
        upBatch_.keptProgVs.reset();
        upBatch_.keptProgPs.reset();
        upBatch_.progVsConsts.clear();
        upBatch_.progPsConsts.clear();
        if (hasProg) {
            upBatch_.prog = *programmable;
            upBatch_.prog.rawVertexShader = progVs;
            upBatch_.prog.rawPixelShader = progPs;
            if (commandRingEnabled_) {
                if (progVs && !progVs->weak_from_this().expired()) upBatch_.keptProgVs = progVs->shared_from_this();
                if (progPs && !progPs->weak_from_this().expired()) upBatch_.keptProgPs = progPs->shared_from_this();
            }
            if (progVs && programmable->vsConstants && programmable->vsConstVecCount > 0) {
                const uint32_t vecs = (std::min)(programmable->vsConstVecCount, 256u);
                upBatch_.progVsConsts.assign(programmable->vsConstants, programmable->vsConstants + vecs * 4u);
            }
            if (progPs && programmable->psConstants && programmable->psConstVecCount > 0) {
                const uint32_t vecs = (std::min)(programmable->psConstVecCount, 224u);
                upBatch_.progPsConsts.assign(programmable->psConstants, programmable->psConstants + vecs * 4u);
            }
        }
        if (!progVs || !progPs) {
            const bool sameVsPs =
                upBatch_.lastCopiedFfVsVersion != 0 &&
                upBatch_.lastCopiedFfVsVersion == ffVsVersion &&
                upBatch_.lastCopiedFfPsVersion == ffPsVersion &&
                upBatch_.ffState.boundTextureMask == ffState.boundTextureMask;
            if (!sameVsPs) {
                upBatch_.ffState = ffState;
                upBatch_.lastCopiedFfVsVersion = ffVsVersion;
                upBatch_.lastCopiedFfPsVersion = ffPsVersion;
                upBatch_.lastCopiedFfWorldVersion = ffWorldVersion;
            } else if (upBatch_.lastCopiedFfWorldVersion == 0 ||
                       upBatch_.lastCopiedFfWorldVersion != ffWorldVersion) {
                upBatch_.ffState.world = ffState.world;
                upBatch_.lastCopiedFfWorldVersion = ffWorldVersion;
            }
        }
        upBatch_.ffVsVersion = ffVsVersion;
        upBatch_.ffPsVersion = ffPsVersion;
        upBatch_.ffWorldVersion = ffWorldVersion;
        upBatch_.syncMask = syncMask;
        upBatch_.maxActiveTextureSlot = maxActiveTextureSlot;
        upBatch_.indexData.clear();
    } else {
        upBatch_.syncMask |= syncMask;
        upBatch_.maxActiveTextureSlot = (std::max)(upBatch_.maxActiveTextureSlot, maxActiveTextureSlot);
    }
    return true;
}

bool D3D11Renderer::DrawPrimitiveUPRaw(PrimitiveType primType,
                                       uint32_t primCount,
                                       const void* vertexData,
                                       uint32_t vertexStride,
                                       const VertexLayoutDesc& layout,
                                       GpuTexture* const* textures,
                                       const SamplerStateDesc* samplers,
                                       uint32_t textureSlotCount,
                                       const RasterStateDesc& raster,
                                       const DepthStencilStateDesc& depthStencil,
                                       const BlendStateDesc& blend,
                                       const FixedFunctionState& ffState,
                                       const ViewportDesc& viewport,
                                       const Rect& scissor,
                                       const ProgrammableDrawDesc* programmable,
                                       uint64_t ffVsVersion,
                                       uint64_t ffPsVersion,
                                       uint64_t ffWorldVersion,
                                       uint32_t syncMask,
                                       uint32_t maxActiveTextureSlot) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!vertexData || vertexStride == 0) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        const uint32_t vCount = VertexCountForPrimitives(primType, primCount);
        const uint32_t vBytes = vCount * vertexStride;
        EnqueueDrawCommand(commandRing_, RenderCmdOp::DrawPrimitiveUP, primType, 0, 0, 0, 0, primCount,
                           layout, nullptr, nullptr, nullptr, 0, nullptr, false,
                           vertexData, vBytes, vertexStride, nullptr, 0,
                           textures, samplers, textureSlotCount, raster, depthStencil, blend,
                           ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                           ffWorldVersion, syncMask, maxActiveTextureSlot, 4u);
        return true;
    }
    return DrawPrimitiveUPImmediate(primType, primCount, vertexData, vertexStride, layout, textures, samplers,
                                    textureSlotCount, raster, depthStencil, blend, ffState, viewport, scissor,
                                    programmable, ffVsVersion, ffPsVersion, ffWorldVersion, syncMask,
                                    maxActiveTextureSlot);
}

bool D3D11Renderer::DrawPrimitiveUPImmediate(PrimitiveType primType,
                                             uint32_t primCount,
                                             const void* vertexData,
                                             uint32_t vertexStride,
                                             const VertexLayoutDesc& layout,
                                             GpuTexture* const* textures,
                                             const SamplerStateDesc* samplers,
                                             uint32_t textureSlotCount,
                                             const RasterStateDesc& raster,
                                             const DepthStencilStateDesc& depthStencil,
                                             const BlendStateDesc& blend,
                                             const FixedFunctionState& ffState,
                                             const ViewportDesc& viewport,
                                             const Rect& scissor,
                                             const ProgrammableDrawDesc* programmable,
                                             uint64_t ffVsVersion,
                                             uint64_t ffPsVersion,
                                             uint64_t ffWorldVersion,
                                             uint32_t syncMask,
                                             uint32_t maxActiveTextureSlot) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!vertexData || vertexStride == 0) return false;
    AssertContextThread();
    ++perfCounters_.drawDPUP;
    if (primType == PrimitiveType::TriangleFan) ++perfCounters_.drawFan;

    const uint32_t slotCount = (std::min)(textureSlotCount, kMaxSamplerSlots);
    GpuVertexShader* progVs =
        programmable ? (programmable->rawVertexShader ? programmable->rawVertexShader : programmable->vertexShader.get())
                     : nullptr;
    GpuPixelShader* progPs =
        programmable ? (programmable->rawPixelShader ? programmable->rawPixelShader : programmable->pixelShader.get())
                     : nullptr;
    const bool hasProg = (progVs != nullptr || progPs != nullptr);

    bool batchableType = false;
    PrimitiveType targetBatchType = PrimitiveType::TriangleList;
    uint32_t expandedVerts = 0;
    switch (primType) {
    case PrimitiveType::TriangleList:
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::TriangleFan:
        batchableType = true;
        targetBatchType = PrimitiveType::TriangleList;
        expandedVerts = primCount * 3u;
        break;
    case PrimitiveType::PointList:
        batchableType = true;
        targetBatchType = PrimitiveType::PointList;
        expandedVerts = primCount;
        break;
    case PrimitiveType::LineList:
        batchableType = true;
        targetBatchType = PrimitiveType::LineList;
        expandedVerts = primCount * 2u;
        break;
    default:
        batchableType = false;
        break;
    }

    const bool versionsReady =
        (!hasProg && ffVsVersion != 0 && ffPsVersion != 0 && ffWorldVersion != 0) ||
        (hasProg &&
         (!progVs || (programmable->vsConstVersion != 0)) &&
         (!progPs || (programmable->psConstVersion != 0)) &&
         ((progVs && progPs) || (ffVsVersion != 0 && ffPsVersion != 0 && ffWorldVersion != 0)));

    const bool canBatch =
        batchableType &&
        versionsReady &&
        expandedVerts > 0u &&
        expandedVerts <= 2048u &&
        (IsTargetingDefaultBackBuffer() || !HasRtvSrvHazard(textures, (std::min)(slotCount, maxActiveTextureSlot)));

    if (canBatch) {
        PrepareUpBatchForDraw(false, targetBatchType, expandedVerts, 0u, vertexStride, layout,
                              textures, samplers, slotCount, raster, depthStencil, blend, ffState,
                              viewport, scissor, programmable, progVs, progPs,
                              ffVsVersion, ffPsVersion, ffWorldVersion, syncMask, maxActiveTextureSlot);

        const size_t baseBytes = static_cast<size_t>(upBatch_.vertexCount) * vertexStride;
        const size_t addBytes = static_cast<size_t>(expandedVerts) * vertexStride;
        upBatch_.EnsureVertexCap(baseBytes + addBytes);
        uint8_t* dst = upBatch_.vertexData.get() + baseBytes;
        const uint8_t* src = static_cast<const uint8_t*>(vertexData);
        if (primType == PrimitiveType::TriangleStrip) {
            for (uint32_t t = 0; t < primCount; ++t) {
                const uint32_t i0 = (t & 1u) ? (t + 1u) : t;
                const uint32_t i1 = (t & 1u) ? t : (t + 1u);
                const uint32_t i2 = t + 2u;
                std::memcpy(dst, src + static_cast<size_t>(i0) * vertexStride, vertexStride); dst += vertexStride;
                std::memcpy(dst, src + static_cast<size_t>(i1) * vertexStride, vertexStride); dst += vertexStride;
                std::memcpy(dst, src + static_cast<size_t>(i2) * vertexStride, vertexStride); dst += vertexStride;
            }
        } else if (primType == PrimitiveType::TriangleFan) {
            for (uint32_t t = 0; t < primCount; ++t) {
                std::memcpy(dst, src, vertexStride); dst += vertexStride;
                std::memcpy(dst, src + static_cast<size_t>(t + 1u) * vertexStride, vertexStride); dst += vertexStride;
                std::memcpy(dst, src + static_cast<size_t>(t + 2u) * vertexStride, vertexStride); dst += vertexStride;
            }
        } else {
            std::memcpy(dst, src, addBytes);
        }
        if (upBatch_.ffWorldBaked) {
            TransformFloat3Positions(upBatch_.vertexData.get() + baseBytes,
                                     expandedVerts,
                                     vertexStride,
                                     upBatch_.posElementOffset,
                                     ffState.world);
        }
        upBatch_.vertexCount += expandedVerts;
        ++upBatch_.queuedDraws;
        return true;
    }

    FlushUpBatchInternal();

    const uint32_t vCount = VertexCountForPrimitives(primType, primCount);
    const uint32_t vBytes = vCount * vertexStride;
    uint32_t baseVertex = 0;
    void* vbPtr = nullptr;
    if (!AllocateScratchVBAligned(vBytes, vertexStride, baseVertex, &vbPtr)) return false;
    std::memcpy(vbPtr, vertexData, vBytes);
    context_->Unmap(scratchVB_.Get(), 0);

    ApplyCommonDrawStateRaw(layout, textures, samplers, textureSlotCount, raster, depthStencil, blend,
                            ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                            ffWorldVersion, syncMask, maxActiveTextureSlot);

    ID3D11Buffer* vb = scratchVB_.Get();
    const UINT stride = vertexStride;
    const UINT zeroOffset = 0u;
    BindVertexBuffers(1, &vb, &stride, &zeroOffset);

    if (primType == PrimitiveType::TriangleFan) {
        if (!EnsureFanIB(primCount)) return false;
        BindPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        BindIndexBuffer(fanIB_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context_->DrawIndexed(primCount * 3u, 0, static_cast<INT>(baseVertex));
        ++perfCounters_.drawCalls;
        NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
        return true;
    }

    BindPrimitiveTopology(ToD3DTopology(primType));
    context_->Draw(vCount, baseVertex);
    ++perfCounters_.drawCalls;
    NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
    return true;
}

bool D3D11Renderer::DrawIndexedPrimitiveUP(PrimitiveType primType,
                                           uint32_t minVertexIndex,
                                           uint32_t numVertices,
                                           uint32_t primCount,
                                           const void* indexData,
                                           bool indexIs32Bit,
                                           const void* vertexData,
                                           uint32_t vertexStride,
                                           const VertexLayoutDesc& layout,
                                           const std::shared_ptr<GpuTexture>* textures,
                                           const SamplerStateDesc* samplers,
                                           uint32_t textureSlotCount,
                                           const RasterStateDesc& raster,
                                           const DepthStencilStateDesc& depthStencil,
                                           const BlendStateDesc& blend,
                                           const FixedFunctionState& ffState,
                                           const ViewportDesc& viewport,
                                           const Rect& scissor,
                                           const ProgrammableDrawDesc* programmable) {
    GpuTexture* rawTextures[kMaxSamplerSlots]{};
    const uint32_t texSlots = (std::min)(textureSlotCount, kMaxSamplerSlots);
    for (uint32_t i = 0; i < texSlots; ++i) {
        rawTextures[i] = (textures && textures[i]) ? textures[i].get() : nullptr;
    }
    return DrawIndexedPrimitiveUPRaw(primType, minVertexIndex, numVertices, primCount, indexData, indexIs32Bit,
                                     vertexData, vertexStride, layout, rawTextures, samplers, textureSlotCount,
                                     raster, depthStencil, blend, ffState, viewport, scissor, programmable,
                                     0, 0);
}

bool D3D11Renderer::DrawIndexedPrimitiveUPRaw(PrimitiveType primType,
                                              uint32_t minVertexIndex,
                                              uint32_t numVertices,
                                              uint32_t primCount,
                                              const void* indexData,
                                              bool indexIs32Bit,
                                              const void* vertexData,
                                              uint32_t vertexStride,
                                              const VertexLayoutDesc& layout,
                                              GpuTexture* const* textures,
                                              const SamplerStateDesc* samplers,
                                              uint32_t textureSlotCount,
                                              const RasterStateDesc& raster,
                                              const DepthStencilStateDesc& depthStencil,
                                              const BlendStateDesc& blend,
                                              const FixedFunctionState& ffState,
                                              const ViewportDesc& viewport,
                                              const Rect& scissor,
                                              const ProgrammableDrawDesc* programmable,
                                              uint64_t ffVsVersion,
                                              uint64_t ffPsVersion,
                                              uint64_t ffWorldVersion,
                                              uint32_t syncMask,
                                              uint32_t maxActiveTextureSlot) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!indexData || !vertexData || vertexStride == 0) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        const uint32_t vCount = minVertexIndex + numVertices;
        const uint32_t iCount = IndexCountForPrimitives(primType, primCount);
        const uint32_t vBytes = vCount * vertexStride;
        const uint32_t iBytes = iCount * (indexIs32Bit ? 4u : 2u);
        EnqueueDrawCommand(commandRing_, RenderCmdOp::DrawIndexedPrimitiveUP, primType, 0, 0,
                           minVertexIndex, numVertices, primCount, layout, nullptr, nullptr, nullptr, 0,
                           nullptr, indexIs32Bit, vertexData, vBytes, vertexStride, indexData, iBytes,
                           textures, samplers, textureSlotCount, raster, depthStencil, blend, ffState,
                           viewport, scissor, programmable, ffVsVersion, ffPsVersion, ffWorldVersion,
                           syncMask, maxActiveTextureSlot, 4u);
        return true;
    }
    return DrawIndexedPrimitiveUPImmediate(primType, minVertexIndex, numVertices, primCount, indexData, indexIs32Bit,
                                           vertexData, vertexStride, layout, textures, samplers, textureSlotCount,
                                           raster, depthStencil, blend, ffState, viewport, scissor, programmable,
                                           ffVsVersion, ffPsVersion, ffWorldVersion, syncMask,
                                           maxActiveTextureSlot);
}

bool D3D11Renderer::DrawIndexedPrimitiveUPImmediate(PrimitiveType primType,
                                                    uint32_t minVertexIndex,
                                                    uint32_t numVertices,
                                                    uint32_t primCount,
                                                    const void* indexData,
                                                    bool indexIs32Bit,
                                                    const void* vertexData,
                                                    uint32_t vertexStride,
                                                    const VertexLayoutDesc& layout,
                                                    GpuTexture* const* textures,
                                                    const SamplerStateDesc* samplers,
                                                    uint32_t textureSlotCount,
                                                    const RasterStateDesc& raster,
                                                    const DepthStencilStateDesc& depthStencil,
                                                    const BlendStateDesc& blend,
                                                    const FixedFunctionState& ffState,
                                                    const ViewportDesc& viewport,
                                                    const Rect& scissor,
                                                    const ProgrammableDrawDesc* programmable,
                                                    uint64_t ffVsVersion,
                                                    uint64_t ffPsVersion,
                                                    uint64_t ffWorldVersion,
                                                    uint32_t syncMask,
                                                    uint32_t maxActiveTextureSlot) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (primCount == 0) return true;
    if (!indexData || !vertexData || vertexStride == 0) return false;
    AssertContextThread();
    ++perfCounters_.drawDIPUP;
    if (primType == PrimitiveType::TriangleFan) ++perfCounters_.drawFan;

    const uint32_t vCount = minVertexIndex + numVertices;
    const uint32_t iCount = IndexCountForPrimitives(primType, primCount);
    const uint32_t slotCount = (std::min)(textureSlotCount, kMaxSamplerSlots);
    GpuVertexShader* progVs =
        programmable ? (programmable->rawVertexShader ? programmable->rawVertexShader : programmable->vertexShader.get())
                     : nullptr;
    GpuPixelShader* progPs =
        programmable ? (programmable->rawPixelShader ? programmable->rawPixelShader : programmable->pixelShader.get())
                     : nullptr;
    const bool hasProg = (progVs != nullptr || progPs != nullptr);

    bool batchableType = false;
    PrimitiveType targetBatchType = PrimitiveType::TriangleList;
    uint32_t expandedIndices = 0;
    switch (primType) {
    case PrimitiveType::TriangleList:
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::TriangleFan:
        batchableType = true;
        targetBatchType = PrimitiveType::TriangleList;
        expandedIndices = primCount * 3u;
        break;
    case PrimitiveType::PointList:
        batchableType = true;
        targetBatchType = PrimitiveType::PointList;
        expandedIndices = primCount;
        break;
    case PrimitiveType::LineList:
        batchableType = true;
        targetBatchType = PrimitiveType::LineList;
        expandedIndices = primCount * 2u;
        break;
    default:
        batchableType = false;
        break;
    }

    const bool versionsReady =
        (!hasProg && ffVsVersion != 0 && ffPsVersion != 0 && ffWorldVersion != 0) ||
        (hasProg &&
         (!progVs || (programmable->vsConstVersion != 0)) &&
         (!progPs || (programmable->psConstVersion != 0)) &&
         ((progVs && progPs) || (ffVsVersion != 0 && ffPsVersion != 0 && ffWorldVersion != 0)));

    const bool canBatch =
        batchableType &&
        versionsReady &&
        vCount > 0u &&
        vCount <= 2048u &&
        expandedIndices > 0u &&
        expandedIndices <= 4096u &&
        !HasRtvSrvHazard(textures, (std::min)(slotCount, maxActiveTextureSlot));

    if (canBatch) {
        PrepareUpBatchForDraw(true, targetBatchType, vCount, expandedIndices, vertexStride, layout,
                              textures, samplers, slotCount, raster, depthStencil, blend, ffState,
                              viewport, scissor, programmable, progVs, progPs,
                              ffVsVersion, ffPsVersion, ffWorldVersion, syncMask, maxActiveTextureSlot);

        const uint32_t baseV = upBatch_.vertexCount;
        const size_t baseVBytes = static_cast<size_t>(baseV) * vertexStride;
        const size_t addVBytes = static_cast<size_t>(vCount) * vertexStride;
        upBatch_.EnsureVertexCap(baseVBytes + addVBytes);
        std::memcpy(upBatch_.vertexData.get() + baseVBytes, vertexData, addVBytes);
        if (upBatch_.ffWorldBaked) {
            TransformFloat3Positions(upBatch_.vertexData.get() + baseVBytes,
                                     vCount,
                                     vertexStride,
                                     upBatch_.posElementOffset,
                                     ffState.world);
        }

        const size_t baseICount = upBatch_.indexData.size();
        upBatch_.indexData.resize(baseICount + expandedIndices);
        uint16_t* dstIdx = upBatch_.indexData.data() + baseICount;

        if (primType == PrimitiveType::TriangleList && !indexIs32Bit && baseV == 0u) {
            std::memcpy(dstIdx, indexData, static_cast<size_t>(iCount) * sizeof(uint16_t));
        } else {
            auto appendIndices = [&](const auto* sIdx) {
                if (primType == PrimitiveType::TriangleStrip) {
                    for (uint32_t t = 0; t < primCount; ++t) {
                        dstIdx[t * 3u + 0u] = static_cast<uint16_t>(sIdx[(t & 1u) ? (t + 1u) : t] + baseV);
                        dstIdx[t * 3u + 1u] = static_cast<uint16_t>(sIdx[(t & 1u) ? t : (t + 1u)] + baseV);
                        dstIdx[t * 3u + 2u] = static_cast<uint16_t>(sIdx[t + 2u] + baseV);
                    }
                } else if (primType == PrimitiveType::TriangleFan) {
                    for (uint32_t t = 0; t < primCount; ++t) {
                        dstIdx[t * 3u + 0u] = static_cast<uint16_t>(sIdx[0] + baseV);
                        dstIdx[t * 3u + 1u] = static_cast<uint16_t>(sIdx[t + 1u] + baseV);
                        dstIdx[t * 3u + 2u] = static_cast<uint16_t>(sIdx[t + 2u] + baseV);
                    }
                } else {
                    for (uint32_t k = 0; k < iCount; ++k) {
                        dstIdx[k] = static_cast<uint16_t>(sIdx[k] + baseV);
                    }
                }
            };

            if (indexIs32Bit) {
                appendIndices(static_cast<const uint32_t*>(indexData));
            } else {
                appendIndices(static_cast<const uint16_t*>(indexData));
            }
        }

        upBatch_.vertexCount += vCount;
        ++upBatch_.queuedDraws;
        return true;
    }

    FlushUpBatchInternal();

    const uint32_t vBytes = vCount * vertexStride;
    const uint32_t iBytes = iCount * (indexIs32Bit ? 4u : 2u);

    uint32_t baseVertex = 0;
    void* vbPtr = nullptr;
    if (!AllocateScratchVBAligned(vBytes, vertexStride, baseVertex, &vbPtr)) return false;
    std::memcpy(vbPtr, vertexData, vBytes);
    context_->Unmap(scratchVB_.Get(), 0);

    uint32_t ibOffset = 0;
    void* ibPtr = nullptr;
    if (!AllocateScratchIB(iBytes, ibOffset, &ibPtr)) return false;
    std::memcpy(ibPtr, indexData, iBytes);
    context_->Unmap(scratchIB_.Get(), 0);

    ApplyCommonDrawStateRaw(layout, textures, samplers, textureSlotCount, raster, depthStencil, blend,
                            ffState, viewport, scissor, programmable, ffVsVersion, ffPsVersion,
                            ffWorldVersion, syncMask, maxActiveTextureSlot);

    ID3D11Buffer* vb = scratchVB_.Get();
    const UINT stride = vertexStride;
    const UINT zeroOffset = 0u;
    BindVertexBuffers(1, &vb, &stride, &zeroOffset);
    BindIndexBuffer(scratchIB_.Get(),
                    indexIs32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,
                    ibOffset);
    BindPrimitiveTopology(ToD3DTopology(primType));
    context_->DrawIndexed(iCount, 0, static_cast<INT>(baseVertex));
    ++perfCounters_.drawCalls;
    NotifyRenderTargetsDrawn(textures, textureSlotCount, blend, programmable);
    return true;
}

bool D3D11Renderer::StretchRect(const std::shared_ptr<GpuSurface>& src,
                                const Rect* srcRect,
                                const std::shared_ptr<GpuSurface>& dst,
                                const Rect* dstRect,
                                bool linearFilter) {
    return StretchRectRaw(src.get(), srcRect, dst.get(), dstRect, linearFilter);
}

bool D3D11Renderer::StretchRectRaw(GpuSurface* src,
                                   const Rect* srcRect,
                                   GpuSurface* dst,
                                   const Rect* dstRect,
                                   bool linearFilter) {
    if (!initialized_ || !context_ || deviceLost_ || !src || !dst) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            GpuSurface* src;
            GpuSurface* dst;
            Rect srcRect;
            Rect dstRect;
            uint8_t hasSrcRect;
            uint8_t hasDstRect;
            uint8_t linearFilter;
            uint8_t pad0;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::StretchRect));
        cmd->src = src;
        cmd->dst = dst;
        cmd->hasSrcRect = srcRect ? 1u : 0u;
        cmd->hasDstRect = dstRect ? 1u : 0u;
        cmd->linearFilter = linearFilter ? 1u : 0u;
        cmd->pad0 = 0;
        if (srcRect) cmd->srcRect = *srcRect;
        if (dstRect) cmd->dstRect = *dstRect;
        KeepRawPtrRef(commandRing_, src);
        KeepRawPtrRef(commandRing_, dst);
        return true;
    }
    return StretchRectImmediate(src, srcRect, dst, dstRect, linearFilter);
}

bool D3D11Renderer::StretchRectImmediate(GpuSurface* src,
                                         const Rect* srcRect,
                                         GpuSurface* dst,
                                         const Rect* dstRect,
                                         bool linearFilter) {
    if (!initialized_ || !context_ || deviceLost_ || !src || !dst) return false;
    AssertContextThread();
    const bool srcIsScaledDefault = (sceneScaleActive_ && scaledSceneRT_ && src == defaultBackBuffer_.get());
    const bool dstIsScaledDefault = (sceneScaleActive_ && scaledSceneRT_ && dst == defaultBackBuffer_.get());
    GpuSurface* effectiveSrc = srcIsScaledDefault ? scaledSceneRT_.get() : src;
    GpuSurface* effectiveDst = dstIsScaledDefault ? scaledSceneRT_.get() : dst;
    if (!effectiveSrc->NativeTexture() || !effectiveDst->NativeTexture()) return false;
    FlushUpBatchInternal();

    auto scaleRectToSurface = [&](const Rect& inR, GpuSurface* surf) -> Rect {
        if (width_ == 0 || height_ == 0) return inR;
        const float sx = static_cast<float>(surf->Width()) / static_cast<float>(width_);
        const float sy = static_cast<float>(surf->Height()) / static_cast<float>(height_);
        const int32_t maxW = static_cast<int32_t>(surf->Width());
        const int32_t maxH = static_cast<int32_t>(surf->Height());
        Rect out{};
        out.left = (std::max)(0, (std::min)(maxW, static_cast<int32_t>(static_cast<float>(inR.left) * sx)));
        out.top = (std::max)(0, (std::min)(maxH, static_cast<int32_t>(static_cast<float>(inR.top) * sy)));
        out.right = (std::max)(out.left, (std::min)(maxW, static_cast<int32_t>(static_cast<float>(inR.right) * sx + 0.5f)));
        out.bottom = (std::max)(out.top, (std::min)(maxH, static_cast<int32_t>(static_cast<float>(inR.bottom) * sy + 0.5f)));
        if (inR.right > inR.left && out.right == out.left && out.right < maxW) ++out.right;
        if (inR.bottom > inR.top && out.bottom == out.top && out.bottom < maxH) ++out.bottom;
        return out;
    };

    const Rect sR = srcRect
                        ? (srcIsScaledDefault ? scaleRectToSurface(*srcRect, effectiveSrc) : *srcRect)
                        : Rect{0, 0, static_cast<int32_t>(effectiveSrc->Width()), static_cast<int32_t>(effectiveSrc->Height())};
    const Rect dR = dstRect
                        ? (dstIsScaledDefault ? scaleRectToSurface(*dstRect, effectiveDst) : *dstRect)
                        : Rect{0, 0, static_cast<int32_t>(effectiveDst->Width()), static_cast<int32_t>(effectiveDst->Height())};
    const bool fullSrc = (sR.left == 0 && sR.top == 0 &&
                          sR.right == static_cast<int32_t>(effectiveSrc->Width()) &&
                          sR.bottom == static_cast<int32_t>(effectiveSrc->Height()));
    const bool fullDst = (dR.left == 0 && dR.top == 0 &&
                          dR.right == static_cast<int32_t>(effectiveDst->Width()) &&
                          dR.bottom == static_cast<int32_t>(effectiveDst->Height()));
    const bool sameSize = (sR.right - sR.left == dR.right - dR.left) && (sR.bottom - sR.top == dR.bottom - dR.top);
    const bool sameSubresource =
        (effectiveSrc->NativeTexture() == effectiveDst->NativeTexture()) &&
        (effectiveSrc->SubresourceIndex() == effectiveDst->SubresourceIndex());
    if (sameSubresource && sameSize && sR.left == dR.left && sR.top == dR.top) {
        return true;
    }

    if (!sameSubresource && fullSrc && fullDst &&
        effectiveDst->SnapshotState().HasValidSnapshotOf(effectiveSrc->SnapshotState(), linearFilter)) {
        ++perfCounters_.stretchRectCoalesced;
        return true;
    }

    D3D11_TEXTURE2D_DESC sd{}, dd{};
    effectiveSrc->NativeTexture()->GetDesc(&sd);
    effectiveDst->NativeTexture()->GetDesc(&dd);
    if (!sameSubresource && sameSize && AreCopyCompatibleFormats(sd.Format, dd.Format) &&
        sR.left >= 0 && sR.top >= 0 && dR.left >= 0 && dR.top >= 0) {
        D3D11_BOX box{
            static_cast<UINT>(sR.left),
            static_cast<UINT>(sR.top),
            0,
            static_cast<UINT>(sR.right),
            static_cast<UINT>(sR.bottom),
            1
        };
        context_->CopySubresourceRegion(
            effectiveDst->NativeTexture(),
            effectiveDst->SubresourceIndex(),
            static_cast<UINT>(dR.left),
            static_cast<UINT>(dR.top),
            0,
            effectiveSrc->NativeTexture(),
            effectiveSrc->SubresourceIndex(),
            &box);
        ++perfCounters_.stretchRectExecuted;
        if (fullSrc && fullDst) {
            effectiveDst->SnapshotState().RecordSnapshotFrom(effectiveSrc->SnapshotState(), linearFilter);
        } else {
            effectiveDst->SnapshotState().NotifyModified();
        }
        if (dstIsScaledDefault) {
            sceneScaleApplied_ = true;
        }
        return true;
    }

    // Fallback shader-based blit for scaled or cross-format RT stretch
    if (!effectiveDst->RTV()) return false;
    ID3D11ShaderResourceView* rawSrcSrv = nullptr;
    if (effectiveSrc->NativeTexture() != effectiveDst->NativeTexture()) {
        rawSrcSrv = effectiveSrc->GetOrCreateSRV(device_.Get());
    }
    if (!rawSrcSrv) {
        if (!scratchPool_) return false;
        bool coalesced = false;
        ID3D11Texture2D* tempTex = nullptr;
        ID3D11ShaderResourceView* tempSrv = nullptr;
        const DXGI_FORMAT srvFmt = ResolveSrvFormatForTexture(sd.Format, effectiveSrc->Format());
        if (!scratchPool_->AcquireTempSrv(device_.Get(),
                                          sd.Width,
                                          sd.Height,
                                          1u,
                                          sd.Format,
                                          srvFmt,
                                          frameNumber_,
                                          0,
                                          0,
                                          coalesced,
                                          tempTex,
                                          tempSrv,
                                          &D3D11Renderer::OnScratchSrvEvicted,
                                          this)) {
            return false;
        }
        context_->CopySubresourceRegion(
            tempTex, 0, 0, 0, 0, effectiveSrc->NativeTexture(), effectiveSrc->SubresourceIndex(), nullptr);
        scratchPool_->UpdateTempSrvSource(tempTex, 0, 0);
        rawSrcSrv = tempSrv;
    }

    ID3D11RenderTargetView* savedRts[4]{};
    uint32_t effectiveSavedW[4]{};
    uint32_t effectiveSavedH[4]{};
    for (uint32_t i = 0; i < currentRtCount_; ++i) {
        const auto& effRt = (sceneScaleActive_ && scaledSceneRT_ && currentRts_[i] == defaultBackBuffer_)
                                ? scaledSceneRT_
                                : currentRts_[i];
        savedRts[i] = effRt ? effRt->RTV() : nullptr;
        effectiveSavedW[i] = effRt ? effRt->Width() : 0u;
        effectiveSavedH[i] = effRt ? effRt->Height() : 0u;
    }
    const bool hadSavedVp = hasCachedViewport_;
    const ViewportDesc savedVp = cachedViewport_;
    const bool hadSavedScissor = hasCachedScissor_;
    const Rect savedScissor = cachedScissor_;

    inInternalBlit_ = true;
    ID3D11ShaderResourceView* nullSrvs[8]{};
    context_->PSSetShaderResources(0, 8, nullSrvs);
    ID3D11RenderTargetView* targetRtv = effectiveDst->RTV();
    context_->OMSetRenderTargets(1, &targetRtv, nullptr);

    const ViewportDesc vp{0, 0, effectiveDst->Width(), effectiveDst->Height(), 0.0f, 1.0f};
    const Rect scissor{0, 0, static_cast<int32_t>(effectiveDst->Width()), static_cast<int32_t>(effectiveDst->Height())};
    SetViewportImmediate(vp);
    SetScissorRectImmediate(scissor);

    struct BlitVertex {
        float x, y, z, rhw;
        uint32_t diffuse;
        float u, v;
    };
    const float u0 = static_cast<float>(sR.left) / static_cast<float>(effectiveSrc->Width());
    const float v0 = static_cast<float>(sR.top) / static_cast<float>(effectiveSrc->Height());
    const float u1 = static_cast<float>(sR.right) / static_cast<float>(effectiveSrc->Width());
    const float v1 = static_cast<float>(sR.bottom) / static_cast<float>(effectiveSrc->Height());
    const BlitVertex verts[4] = {
        {static_cast<float>(dR.left) - 0.5f, static_cast<float>(dR.top) - 0.5f, 0.0f, 1.0f, 0xFFFFFFFFu, u0, v0},
        {static_cast<float>(dR.right) - 0.5f, static_cast<float>(dR.top) - 0.5f, 0.0f, 1.0f, 0xFFFFFFFFu, u1, v0},
        {static_cast<float>(dR.left) - 0.5f, static_cast<float>(dR.bottom) - 0.5f, 0.0f, 1.0f, 0xFFFFFFFFu, u0, v1},
        {static_cast<float>(dR.right) - 0.5f, static_cast<float>(dR.bottom) - 0.5f, 0.0f, 1.0f, 0xFFFFFFFFu, u1, v1},
    };

    VertexLayoutDesc layout{};
    layout.count = 3;
    layout.elements[0] = {0, 0, VertexElementType::Float4, VertexUsage::PositionT, 0};
    layout.elements[1] = {0, 16, VertexElementType::ColorBgra8, VertexUsage::Color, 0};
    layout.elements[2] = {0, 20, VertexElementType::Float2, VertexUsage::TexCoord, 0};

    FixedFunctionState ff{};
    ff.stages[0].colorOp = TextureOp::SelectArg1;
    ff.stages[0].colorArg1 = 2; // TEXTURE
    ff.stages[0].alphaOp = TextureOp::SelectArg1;
    ff.stages[0].alphaArg1 = 2;
    ff.stages[1].colorOp = TextureOp::Disable;
    ff.boundTextureMask = 1u;

    SamplerStateDesc samp{};
    samp.addressU = TextureAddress::Clamp;
    samp.addressV = TextureAddress::Clamp;
    samp.minFilter = linearFilter ? TextureFilter::Linear : TextureFilter::Point;
    samp.magFilter = linearFilter ? TextureFilter::Linear : TextureFilter::Point;
    const SamplerStateDesc samps[4] = {samp, samp, samp, samp};

    RasterStateDesc raster{};
    raster.cullMode = CullMode::None;
    DepthStencilStateDesc ds{};
    ds.depthEnable = false;
    ds.depthWriteEnable = false;
    BlendStateDesc blend{};

    uint32_t vbOffset = 0;
    void* vbPtr = nullptr;
    if (AllocateScratchVB(sizeof(verts), vbOffset, &vbPtr)) {
        std::memcpy(vbPtr, verts, sizeof(verts));
        context_->Unmap(scratchVB_.Get(), 0);
        context_->PSSetShaderResources(0, 1, &rawSrcSrv);
        stateCache_.ApplySamplerStates(context_.Get(), 0, 4, samps);
        stateCache_.ApplyRasterState(context_.Get(), raster);
        stateCache_.ApplyDepthStencilState(context_.Get(), ds);
        stateCache_.ApplyBlendState(context_.Get(), blend);
        fixedFunction_.BindPipeline(context_.Get(), layout, vp, ff, nullptr);
        ID3D11Buffer* vb = scratchVB_.Get();
        const UINT stride = sizeof(BlitVertex);
        const UINT off = vbOffset;
        context_->IASetVertexBuffers(0, 1, &vb, &stride, &off);
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        context_->Draw(4, 0);
    }

    const auto& effDsv = (sceneScaleActive_ && scaledSceneDSV_ && currentDsv_ == defaultDepthStencil_)
                             ? scaledSceneDSV_
                             : currentDsv_;
    ID3D11DepthStencilView* restoredDsv = effDsv ? effDsv->DSV() : nullptr;
    for (uint32_t i = 0; i < currentRtCount_ && restoredDsv; ++i) {
        if (savedRts[i] &&
            (effectiveSavedW[i] != effDsv->Width() ||
             effectiveSavedH[i] != effDsv->Height())) {
            restoredDsv = nullptr;
        }
    }
    context_->PSSetShaderResources(0, 8, nullSrvs);
    InvalidateContextBindingsOnly();
    context_->OMSetRenderTargets(currentRtCount_, savedRts, restoredDsv);
    std::memcpy(boundRts_, savedRts, sizeof(savedRts));
    boundRtCount_ = currentRtCount_;
    boundDsv_ = restoredDsv;
    hasBoundTargets_ = true;
    inInternalBlit_ = false;
    if (hadSavedVp) SetViewportImmediate(savedVp);
    if (hadSavedScissor) SetScissorRectImmediate(savedScissor);
    ++perfCounters_.stretchRectExecuted;
    if (!sameSubresource && fullSrc && fullDst) {
        effectiveDst->SnapshotState().RecordSnapshotFrom(effectiveSrc->SnapshotState(), linearFilter);
    } else {
        effectiveDst->SnapshotState().NotifyModified();
    }
    if (dstIsScaledDefault) {
        sceneScaleApplied_ = true;
    }
    return true;
}

bool D3D11Renderer::CopyTexture(const std::shared_ptr<GpuTexture>& src, const std::shared_ptr<GpuTexture>& dst) {
    if (!initialized_ || !context_ || deviceLost_ || !src || !dst) return false;
    if (!src->NativeTexture() || !dst->NativeTexture()) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            GpuTexture* src;
            GpuTexture* dst;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::CopyTexture));
        cmd->src = src.get();
        cmd->dst = dst.get();
        commandRing_.KeepRef(src);
        commandRing_.KeepRef(dst);
        return true;
    }
    return CopyTextureImmediate(src.get(), dst.get());
}

bool D3D11Renderer::CopyTextureImmediate(GpuTexture* src, GpuTexture* dst) {
    if (!initialized_ || !context_ || deviceLost_ || !src || !dst) return false;
    if (!src->NativeTexture() || !dst->NativeTexture()) return false;
    AssertContextThread();
    FlushUpBatchInternal();
    context_->CopyResource(dst->NativeTexture(), src->NativeTexture());
    dst->CopyAtlasIdentity(*src);
    dst->NotifyAllMipsModified();
    return true;
}

bool D3D11Renderer::UpdateSurface(const std::shared_ptr<GpuSurface>& srcOffscreen,
                                  const Rect* srcRect,
                                  const std::shared_ptr<GpuSurface>& dst,
                                  int32_t dstX,
                                  int32_t dstY) {
    return UpdateSurfaceRaw(srcOffscreen.get(), srcRect, dst.get(), dstX, dstY);
}

bool D3D11Renderer::UpdateSurfaceRaw(GpuSurface* srcOffscreen,
                                     const Rect* srcRect,
                                     GpuSurface* dst,
                                     int32_t dstX,
                                     int32_t dstY) {
    if (!initialized_ || !context_ || deviceLost_ || !srcOffscreen || !dst) return false;
    if (!dst->NativeTexture()) return false;
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();
    void* bits = nullptr;
    uint32_t pitch = 0;
    if (!srcOffscreen->Lock(context_.Get(), nullptr, true, bits, pitch)) return false;

    const Rect sR = srcRect
                        ? *srcRect
                        : Rect{0, 0, static_cast<int32_t>(srcOffscreen->Width()), static_cast<int32_t>(srcOffscreen->Height())};
    const FormatLayoutInfo fInfo = QueryFormatLayout(srcOffscreen->Format());
    if (fInfo.unpackToBgra8) {
        std::vector<uint8_t> bgra;
        uint32_t bgraPitch = 0;
        const bool ok = UnpackSourceRowsToBgra8(
            srcOffscreen->Format(),
            static_cast<const uint8_t*>(bits),
            pitch,
            srcOffscreen->Width(),
            srcOffscreen->Height(),
            bgra,
            bgraPitch);
        srcOffscreen->Unlock(context_.Get());
        if (!ok) return false;
        D3D11_BOX box{
            static_cast<UINT>(dstX),
            static_cast<UINT>(dstY),
            0,
            static_cast<UINT>(dstX + (sR.right - sR.left)),
            static_cast<UINT>(dstY + (sR.bottom - sR.top)),
            1
        };
        const uint8_t* start = bgra.data() + static_cast<size_t>(sR.top) * bgraPitch + static_cast<size_t>(sR.left) * 4u;
        context_->UpdateSubresource(dst->NativeTexture(), dst->SubresourceIndex(), &box, start, bgraPitch, 0);
        dst->SnapshotState().NotifyModified();
        return true;
    }

    D3D11_BOX box{
        static_cast<UINT>(dstX),
        static_cast<UINT>(dstY),
        0,
        static_cast<UINT>(dstX + (sR.right - sR.left)),
        static_cast<UINT>(dstY + (sR.bottom - sR.top)),
        1
    };
    const uint8_t* start =
        static_cast<const uint8_t*>(bits) + static_cast<size_t>(sR.top) * pitch + static_cast<size_t>(sR.left) * fInfo.sourceBytesPerPixel;
    context_->UpdateSubresource(dst->NativeTexture(), dst->SubresourceIndex(), &box, start, pitch, 0);
    if (auto parent = dst->ParentTexture(); parent && dst->SubresourceIndex() == 0 &&
        dstX == 0 && dstY == 0 && sR.right - sR.left == int(dst->Width()) &&
        sR.bottom - sR.top == int(dst->Height()) && dst->Format() == srcOffscreen->Format()) {
        parent->InspectAtlasGutter(start, pitch);
    }
    srcOffscreen->Unlock(context_.Get());
    dst->SnapshotState().NotifyModified();
    return true;
}

bool D3D11Renderer::GetRenderTargetData(const std::shared_ptr<GpuSurface>& srcRt,
                                        const std::shared_ptr<GpuSurface>& dstOffscreen) {
    return GetRenderTargetDataRaw(srcRt.get(), dstOffscreen.get());
}

bool D3D11Renderer::GetRenderTargetDataRaw(GpuSurface* srcRt, GpuSurface* dstOffscreen) {
    if (!initialized_ || !context_ || deviceLost_ || !srcRt || !dstOffscreen) return false;
    if (!srcRt->NativeTexture()) return false;
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();
    std::vector<uint8_t> pixels;
    uint32_t w = 0, h = 0;
    const auto rtRef = (!srcRt->weak_from_this().expired()) ? srcRt->shared_from_this() : std::shared_ptr<GpuSurface>{};
    if (!rtRef || !ReadbackSurfaceBGRA(rtRef, pixels, w, h)) return false;

    void* dstBits = nullptr;
    uint32_t dstPitch = 0;
    if (!dstOffscreen->Lock(context_.Get(), nullptr, false, dstBits, dstPitch)) return false;
    const uint32_t copyRows = (std::min)(h, dstOffscreen->Height());
    const uint32_t copyBytes = (std::min)(w * 4u, dstPitch);
    for (uint32_t y = 0; y < copyRows; ++y) {
        std::memcpy(static_cast<uint8_t*>(dstBits) + static_cast<size_t>(y) * dstPitch,
                    pixels.data() + static_cast<size_t>(y) * (w * 4u),
                    copyBytes);
    }
    dstOffscreen->Unlock(context_.Get());
    return true;
}

long D3D11Renderer::Present(uint32_t syncInterval) {
    if (!initialized_ || !swapChain_) return E_FAIL;
    if (deviceLost_) return static_cast<long>(DXGI_ERROR_DEVICE_REMOVED);
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct Cmd {
            RenderCmdHeader hdr;
            uint32_t syncInterval;
        };
        auto* cmd = static_cast<Cmd*>(commandRing_.AllocateCommand(sizeof(Cmd), RenderCmdOp::Present));
        cmd->syncInterval = syncInterval;
        commandRing_.SubmitAndFlip();
        ResetCmdRingEnqueueCaches();
        crowdBoneLogicalCursor_ = 0;
        return deviceLost_ ? static_cast<long>(DXGI_ERROR_DEVICE_REMOVED) : diag_.lastHresult;
    }
    return PresentImmediate(syncInterval);
}


void D3D11Renderer::Apply4KPostProcessImmediate() {
    if (!initialized_ || !device_ || !context_ || !swapChain_ || !backBufferRTV_ || deviceLost_ || postProcessInitFailed_) {
        return;
    }
    if (!postProcessCheckedFlag_) {
        postProcessCheckedFlag_ = true;
        // Opt-in: create an empty file "Synaptix\PostProcess.on" next to RF_Online.bin to enable 4K CAS/Bloom/ACES pass.
        postProcessEnabled_ = (GetFileAttributesW(L"Synaptix\\PostProcess.on") != INVALID_FILE_ATTRIBUTES);
    }
    if (!postProcessEnabled_) {
        return;
    }
    AssertContextThread();

    if (!postProcessVS_ || !postProcessPS_ || !postProcessSampler_ || !postProcessCB_) {
        static constexpr const char* kPostVsHlsl = R"(
struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    o.uv  = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return o;
}
)";
        static constexpr const char* kPostPsHlsl = R"(
Texture2D gSceneTex : register(t0);
SamplerState gLinearClamp : register(s0);
cbuffer PostProcessCB : register(b0) {
    float4 gInvRes;   // xy = 1/width, 1/height; zw = width, height
    float4 gParams;   // x = casStrength, y = bloomStrength, z = acesBlend, w = vibrance
};
struct PSIn {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float3 ACESFilm(float3 x) {
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float4 main(PSIn input) : SV_TARGET {
    float2 uv = input.uv;
    float2 px = gInvRes.xy;

    // 1. AMD FidelityFX-style Contrast Adaptive Sharpening (CAS)
    float3 c  = gSceneTex.Sample(gLinearClamp, uv).rgb;
    float3 n  = gSceneTex.Sample(gLinearClamp, uv + float2(0.0f, -px.y)).rgb;
    float3 s  = gSceneTex.Sample(gLinearClamp, uv + float2(0.0f,  px.y)).rgb;
    float3 w  = gSceneTex.Sample(gLinearClamp, uv + float2(-px.x, 0.0f)).rgb;
    float3 e  = gSceneTex.Sample(gLinearClamp, uv + float2( px.x, 0.0f)).rgb;

    float3 minRGB = min(c, min(min(n, s), min(w, e)));
    float3 maxRGB = max(c, max(max(n, s), max(w, e)));
    float3 amp = saturate(min(minRGB, 2.0f - maxRGB) * rcp(max(maxRGB, 1e-4f)));
    amp = sqrt(amp);
    float3 weight = amp * (-rcp(lerp(8.0f, 5.0f, gParams.x)));
    float3 sharp = saturate((c + (n + s + w + e) * weight) * rcp(1.0f + 4.0f * weight));

    // 2. Subtle local HDR Bloom on bright skill/force/weapon glow highlights
    float2 bOff = px * 2.5f;
    float3 b1 = gSceneTex.Sample(gLinearClamp, uv + float2( bOff.x,  bOff.y)).rgb;
    float3 b2 = gSceneTex.Sample(gLinearClamp, uv + float2(-bOff.x,  bOff.y)).rgb;
    float3 b3 = gSceneTex.Sample(gLinearClamp, uv + float2( bOff.x, -bOff.y)).rgb;
    float3 b4 = gSceneTex.Sample(gLinearClamp, uv + float2(-bOff.x, -bOff.y)).rgb;
    float3 avg = (b1 + b2 + b3 + b4) * 0.25f;
    float lum = dot(avg, float3(0.2126f, 0.7152f, 0.0722f));
    float3 bloom = max(avg - 0.76f, 0.0f) * smoothstep(0.72f, 0.98f, lum) * gParams.y;

    float3 col = sharp + bloom;

    // 3. Gentle ACES Filmic Tone-Mapping (preserves crisp UI readability)
    float3 lin = pow(max(col, 0.0f), 2.2f);
    float3 aces = pow(ACESFilm(lin * 1.12f), 1.0f / 2.2f);
    col = lerp(col, aces, gParams.z);

    // 4. Subtle Vibrance boost
    float luma = dot(col, float3(0.299f, 0.587f, 0.114f));
    float sat = max(col.r, max(col.g, col.b)) - min(col.r, min(col.g, col.b));
    col = saturate(lerp(float3(luma, luma, luma), col, 1.0f + gParams.w * (1.0f - sat)));

    return float4(col, 1.0f);
}
)";
        Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
        if (!D3D11FixedFunction::CompileHlsl(kPostVsHlsl, std::strlen(kPostVsHlsl), "PostProcessVS", "main", "vs_4_0", &vsBlob, nullptr) || !vsBlob ||
            !D3D11FixedFunction::CompileHlsl(kPostPsHlsl, std::strlen(kPostPsHlsl), "PostProcessPS", "main", "ps_4_0", &psBlob, nullptr) || !psBlob) {
            postProcessInitFailed_ = true;
            return;
        }
        if (FAILED(device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &postProcessVS_)) ||
            FAILED(device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &postProcessPS_))) {
            postProcessInitFailed_ = true;
            return;
        }
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(device_->CreateSamplerState(&sd, &postProcessSampler_))) {
            postProcessInitFailed_ = true;
            return;
        }
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = 32u;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&cbd, nullptr, &postProcessCB_))) {
            postProcessInitFailed_ = true;
            return;
        }
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backTex;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backTex))) || !backTex) {
        return;
    }
    D3D11_TEXTURE2D_DESC bbDesc{};
    backTex->GetDesc(&bbDesc);
    if (bbDesc.Width == 0 || bbDesc.Height == 0) {
        return;
    }

    if (!postProcessSrcTex_ || !postProcessSrcSrv_ ||
        postProcessTexW_ != bbDesc.Width || postProcessTexH_ != bbDesc.Height ||
        postProcessTexFmt_ != bbDesc.Format) {
        ReleasePostProcessResources();
        D3D11_TEXTURE2D_DESC td{};
        td.Width = bbDesc.Width;
        td.Height = bbDesc.Height;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = bbDesc.Format;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device_->CreateTexture2D(&td, nullptr, &postProcessSrcTex_)) || !postProcessSrcTex_) {
            return;
        }
        if (FAILED(device_->CreateShaderResourceView(postProcessSrcTex_.Get(), nullptr, &postProcessSrcSrv_)) || !postProcessSrcSrv_) {
            ReleasePostProcessResources();
            return;
        }
        postProcessTexW_ = bbDesc.Width;
        postProcessTexH_ = bbDesc.Height;
        postProcessTexFmt_ = bbDesc.Format;
    }

    // Copy current backbuffer into SRV texture
    context_->CopyResource(postProcessSrcTex_.Get(), backTex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(postProcessCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        float* cb = static_cast<float*>(mapped.pData);
        cb[0] = 1.0f / static_cast<float>(bbDesc.Width);
        cb[1] = 1.0f / static_cast<float>(bbDesc.Height);
        cb[2] = static_cast<float>(bbDesc.Width);
        cb[3] = static_cast<float>(bbDesc.Height);
        cb[4] = 0.65f; // CAS sharpening strength (crisp 4K detail without halo)
        cb[5] = 0.28f; // Subtle HDR bloom on bright skill/force/weapon glow
        cb[6] = 0.35f; // ACES filmic tone-map blend (rich contrast, clean HUD)
        cb[7] = 0.14f; // Subtle vibrance
        context_->Unmap(postProcessCB_.Get(), 0);
    }

    ID3D11RenderTargetView* rtv = backBufferRTV_.Get();
    context_->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(bbDesc.Width);
    vp.Height = static_cast<float>(bbDesc.Height);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
    D3D11_RECT sc{0, 0, static_cast<LONG>(bbDesc.Width), static_cast<LONG>(bbDesc.Height)};
    context_->RSSetScissorRects(1, &sc);

    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(postProcessVS_.Get(), nullptr, 0);
    context_->PSSetShader(postProcessPS_.Get(), nullptr, 0);
    ID3D11Buffer* cbPtr = postProcessCB_.Get();
    context_->PSSetConstantBuffers(0, 1, &cbPtr);
    ID3D11ShaderResourceView* srv = postProcessSrcSrv_.Get();
    context_->PSSetShaderResources(0, 1, &srv);
    ID3D11SamplerState* samp = postProcessSampler_.Get();
    context_->PSSetSamplers(0, 1, &samp);
    const float blendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context_->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
    context_->OMSetDepthStencilState(nullptr, 0);
    context_->RSSetState(nullptr);

    context_->Draw(3, 0);

    ID3D11ShaderResourceView* nullSrv = nullptr;
    context_->PSSetShaderResources(0, 1, &nullSrv);
    // Restore ONLY the exact pipeline slots touched by the fullscreen post-process pass.
    // Do NOT call InvalidateContextCache() here: it would zero boundRtCount_/boundRts_/boundDsv_
    // (breaking flip-model OMSetRenderTargets after Present) and wipe progVsCbPool_ every frame.
    context_->OMSetRenderTargets(boundRtCount_, boundRts_, boundDsv_);
    boundInputLayout_ = nullptr;
    boundVS_ = nullptr;
    boundPS_ = nullptr;
    boundPsCB_ = nullptr;
    boundSrvs_[0] = nullptr;
    boundTopology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    hasCachedViewport_ = false;
    hasCachedScissor_ = false;
    stateCache_.InvalidateBindings();
    pendingDirtySyncMask_ = kSyncAll;
    texturesHazardClean_ = false;
}

long D3D11Renderer::PresentImmediate(uint32_t syncInterval) {
    if (!initialized_ || !swapChain_) return E_FAIL;
    if (deviceLost_) return static_cast<long>(DXGI_ERROR_DEVICE_REMOVED);
    AssertContextThread();
    FlushUpBatchInternal();
    Resolve3DSceneScaleImmediate();
    Apply4KPostProcessImmediate();
    UINT flags = 0;
    if (syncInterval == 0 && allowTearing_ && usingFlip_) {
        flags = DXGI_PRESENT_ALLOW_TEARING;
    }
    const uint64_t tPres0 = __rdtsc();
    const HRESULT hr = swapChain_->Present(syncInterval, flags);
    perfCounters_.presentSwapCycles += (__rdtsc() - tPres0);
    diag_.lastHresult = static_cast<long>(hr);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        deviceLost_ = true;
        deviceResetReady_ = true;
    }
    if (!deviceLost_ && defaultBackBuffer_) {
        defaultBackBuffer_->SnapshotState().NotifyModified();
    }
    if (usingFlip_ && !deviceLost_) {
        context_->OMSetRenderTargets(boundRtCount_, boundRts_, boundDsv_);
    }
    ++frameNumber_;
    progVsRingDiscardsThisFrame_ = 0;
    crowdBoneCursor_ = 0;
    crowdBoneLogicalCursor_ = 0;
    crowdInstanceCursor_ = 0;
    if (scratchPool_) {
        scratchPool_->EvictExpired(frameNumber_, &D3D11Renderer::OnScratchSrvEvicted, this);
    }
    return static_cast<long>(hr);
}

bool D3D11Renderer::ReadbackSurfaceBGRA(const std::shared_ptr<GpuSurface>& surface,
                                          std::vector<uint8_t>& outBgra,
                                          uint32_t& outWidth,
                                          uint32_t& outHeight) {
    if (!initialized_ || !device_ || !context_) return false;
    FlushPendingBatch();
    if (commandRingEnabled_) DrainCommandRing();
    AssertContextThread();
    const auto target = surface ? surface : defaultBackBuffer_;
    if (!target || !target->NativeTexture()) return false;

    D3D11_TEXTURE2D_DESC td{};
    target->NativeTexture()->GetDesc(&td);
    const uint32_t w = target->Width();
    const uint32_t h = target->Height();

    ID3D11Texture2D* stagingRaw = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> fallbackStaging;
    if (scratchPool_) {
        stagingRaw = scratchPool_->AcquireStaging(device_.Get(), w, h, td.Format, D3D11_CPU_ACCESS_READ, frameNumber_);
    }
    if (!stagingRaw) {
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        td.MiscFlags = 0;
        if (FAILED(device_->CreateTexture2D(&td, nullptr, &fallbackStaging))) return false;
        stagingRaw = fallbackStaging.Get();
    }

    D3D11_BOX box{0, 0, 0, w, h, 1};
    context_->CopySubresourceRegion(stagingRaw, 0, 0, 0, 0, target->NativeTexture(), target->SubresourceIndex(), &box);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(stagingRaw, 0, D3D11_MAP_READ, 0, &mapped))) {
        if (!fallbackStaging && scratchPool_) {
            scratchPool_->ReleaseStaging(stagingRaw, frameNumber_);
        }
        return false;
    }

    outWidth = w;
    outHeight = h;
    outBgra.resize(static_cast<size_t>(w) * h * 4u);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* sRow = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
        uint8_t* dRow = outBgra.data() + static_cast<size_t>(y) * (w * 4u);
        std::memcpy(dRow, sRow, static_cast<size_t>(w) * 4u);
    }
    context_->Unmap(stagingRaw, 0);
    if (!fallbackStaging && scratchPool_) {
        scratchPool_->ReleaseStaging(stagingRaw, frameNumber_);
    }
    return true;
}

void D3D11Renderer::ExecuteCommandRingBuffer(void* userCtx, const D3D11CommandRing::FrameBuffer& buf) {
    auto* self = static_cast<D3D11Renderer*>(userCtx);
    if (self) {
        self->ExecuteCommandBuffer(buf);
    }
}

void D3D11Renderer::ExecuteCommandBuffer(const D3D11CommandRing::FrameBuffer& buf) {
    contextOwnerTid_ = GetCurrentThreadId();
    FixedFunctionState lastCmdFfState{};
    alignas(16) float lastCmdVsConst[256u * 4u]{};
    bool hasLastCmdVsConst = false;
    const uint8_t* ptr = buf.stream.data();
    const uint8_t* end = ptr + buf.stream.size();
    while (ptr + sizeof(RenderCmdHeader) <= end) {
        const auto* hdr = reinterpret_cast<const RenderCmdHeader*>(ptr);
        if (hdr->totalBytes < sizeof(RenderCmdHeader) || ptr + hdr->totalBytes > end) {
            break;
        }
        switch (hdr->op) {
        case RenderCmdOp::SetRenderTargets: {
            struct Cmd { RenderCmdHeader hdr; uint32_t count; GpuSurface* rts[4]; GpuSurface* dsv; };
            const auto* cmd = reinterpret_cast<const Cmd*>(ptr);
            SetRenderTargetsImmediate(cmd->count, cmd->rts, cmd->dsv);
            break;
        }
        case RenderCmdOp::SetViewport: {
            struct Cmd { RenderCmdHeader hdr; ViewportDesc viewport; };
            SetViewportImmediate(reinterpret_cast<const Cmd*>(ptr)->viewport);
            break;
        }
        case RenderCmdOp::SetScissor: {
            struct Cmd { RenderCmdHeader hdr; Rect rect; };
            SetScissorRectImmediate(reinterpret_cast<const Cmd*>(ptr)->rect);
            break;
        }
        case RenderCmdOp::Clear: {
            struct Cmd {
                RenderCmdHeader hdr; GpuSurface* activeRt; GpuSurface* activeDsv;
                uint32_t argbColor; float depth; uint32_t rectCount;
                uint8_t clearColor; uint8_t clearDepth; uint8_t clearStencil; uint8_t stencil;
            };
            const auto* cmd = reinterpret_cast<const Cmd*>(ptr);
            const Rect* rects = cmd->rectCount > 0 ? reinterpret_cast<const Rect*>(ptr + sizeof(Cmd)) : nullptr;
            ClearImmediate(cmd->activeRt, cmd->activeDsv, cmd->clearColor != 0, cmd->argbColor,
                           cmd->clearDepth != 0, cmd->depth, cmd->clearStencil != 0, cmd->stencil,
                           rects, cmd->rectCount);
            break;
        }
        case RenderCmdOp::DrawPrimitive:
        case RenderCmdOp::DrawIndexedPrimitive:
        case RenderCmdOp::DrawPrimitiveUP:
        case RenderCmdOp::DrawIndexedPrimitiveUP: {
            const auto* cmd = reinterpret_cast<const CmdDrawCommonPayload*>(ptr);
            const uint8_t* tail = ptr + sizeof(CmdDrawCommonPayload);
            if (cmd->hasFfState == 1u) {
                std::memcpy(&lastCmdFfState, tail, sizeof(FixedFunctionState));
                tail += sizeof(FixedFunctionState);
            } else if (cmd->hasFfState == 2u) {
                CmdFfPsOnlyPayload psOnly{};
                std::memcpy(&psOnly, tail, sizeof(CmdFfPsOnlyPayload));
                tail += sizeof(CmdFfPsOnlyPayload);
                std::memcpy(lastCmdFfState.stages, psOnly.stages, sizeof(lastCmdFfState.stages));
                lastCmdFfState.boundTextureMask = psOnly.boundTextureMask;
                lastCmdFfState.textureFactor = psOnly.textureFactor;
                lastCmdFfState.fogColor = psOnly.fogColor;
                lastCmdFfState.alphaFunc = psOnly.alphaFunc;
                lastCmdFfState.alphaRef = psOnly.alphaRef;
                lastCmdFfState.alphaTestEnabled = (psOnly.alphaTestEnabled != 0u);
                lastCmdFfState.specularEnabled = (psOnly.specularEnabled != 0u);
                lastCmdFfState.fogEnabled = (psOnly.fogEnabled != 0u);
            }
            const FixedFunctionState& drawFfState = lastCmdFfState;
            const uint32_t vsConstBytes = cmd->hasVsConst ? (cmd->vsConstVecCount * 16u) : 0u;
            const uint32_t psConstBytes = cmd->psConstVecCount * 16u;
            const float* vsConsts = nullptr;
            if (vsConstBytes > 0u) {
                vsConsts = reinterpret_cast<const float*>(tail);
                std::memcpy(lastCmdVsConst, tail, vsConstBytes);
                hasLastCmdVsConst = true;
                tail += vsConstBytes;
            } else if (cmd->vsConstVecCount > 0u && hasLastCmdVsConst) {
                vsConsts = lastCmdVsConst;
            }
            const float* psConsts = psConstBytes > 0 ? reinterpret_cast<const float*>(tail) : nullptr;
            tail += psConstBytes;
            const void* vData = cmd->vertexDataBytes > 0 ? tail : nullptr;
            tail += cmd->vertexDataBytes;
            const void* iData = cmd->indexDataBytes > 0 ? tail : nullptr;

            ProgrammableDrawDesc prog{};
            if (cmd->hasProg) {
                prog.rawVertexShader = cmd->progVs;
                prog.rawPixelShader = cmd->progPs;
                prog.vsConstants = vsConsts;
                prog.vsConstVecCount = cmd->vsConstVecCount;
                prog.vsConstVersion = cmd->vsConstVersion;
                prog.psConstants = psConsts;
                prog.psConstVecCount = cmd->psConstVecCount;
                prog.psConstVersion = cmd->psConstVersion;
            }
            const ProgrammableDrawDesc* pProg = cmd->hasProg ? &prog : nullptr;

            if (hdr->op == RenderCmdOp::DrawPrimitive) {
                DrawPrimitiveImmediate(cmd->primType, cmd->startVertexOrIndex, cmd->primCount, cmd->layout,
                                       cmd->streams, cmd->strides, cmd->offsets, cmd->streamCount,
                                       cmd->textures, cmd->samplers, cmd->textureSlotCount,
                                       cmd->raster, cmd->depthStencil, cmd->blend, drawFfState,
                                       cmd->viewport, cmd->scissor, pProg,
                                       cmd->ffVsVersion, cmd->ffPsVersion, cmd->ffWorldVersion,
                                       cmd->syncMask, cmd->maxActiveTextureSlot, cmd->maxActiveStream);
            } else if (hdr->op == RenderCmdOp::DrawIndexedPrimitive) {
                DrawIndexedPrimitiveImmediate(cmd->primType, cmd->baseVertexIndex, cmd->startVertexOrIndex,
                                              cmd->primCount, cmd->layout, cmd->streams, cmd->strides,
                                              cmd->offsets, cmd->streamCount, cmd->indexBuffer,
                                              cmd->indexIs32Bit != 0, cmd->textures, cmd->samplers,
                                              cmd->textureSlotCount, cmd->raster, cmd->depthStencil,
                                              cmd->blend, drawFfState, cmd->viewport, cmd->scissor, pProg,
                                              cmd->ffVsVersion, cmd->ffPsVersion, cmd->ffWorldVersion,
                                              cmd->syncMask, cmd->maxActiveTextureSlot, cmd->maxActiveStream,
                                              cmd->instanceCount, cmd->startInstance);
            } else if (hdr->op == RenderCmdOp::DrawPrimitiveUP) {
                DrawPrimitiveUPImmediate(cmd->primType, cmd->primCount, vData, cmd->vertexStride,
                                         cmd->layout, cmd->textures, cmd->samplers, cmd->textureSlotCount,
                                         cmd->raster, cmd->depthStencil, cmd->blend, drawFfState,
                                         cmd->viewport, cmd->scissor, pProg,
                                         cmd->ffVsVersion, cmd->ffPsVersion, cmd->ffWorldVersion,
                                         cmd->syncMask, cmd->maxActiveTextureSlot);
            } else {
                DrawIndexedPrimitiveUPImmediate(cmd->primType, cmd->minVertexIndex, cmd->numVertices,
                                                cmd->primCount, iData, cmd->indexIs32Bit != 0, vData,
                                                cmd->vertexStride, cmd->layout, cmd->textures, cmd->samplers,
                                                cmd->textureSlotCount, cmd->raster, cmd->depthStencil,
                                                cmd->blend, drawFfState, cmd->viewport, cmd->scissor, pProg,
                                                cmd->ffVsVersion, cmd->ffPsVersion, cmd->ffWorldVersion,
                                                cmd->syncMask, cmd->maxActiveTextureSlot);
            }
            break;
        }
        case RenderCmdOp::StretchRect: {
            struct Cmd {
                RenderCmdHeader hdr; GpuSurface* src; GpuSurface* dst;
                Rect srcRect; Rect dstRect;
                uint8_t hasSrcRect; uint8_t hasDstRect; uint8_t linearFilter; uint8_t pad0;
            };
            const auto* cmd = reinterpret_cast<const Cmd*>(ptr);
            StretchRectImmediate(cmd->src, cmd->hasSrcRect ? &cmd->srcRect : nullptr,
                                 cmd->dst, cmd->hasDstRect ? &cmd->dstRect : nullptr,
                                 cmd->linearFilter != 0);
            break;
        }
        case RenderCmdOp::CopyTexture: {
            struct Cmd { RenderCmdHeader hdr; GpuTexture* src; GpuTexture* dst; };
            const auto* cmd = reinterpret_cast<const Cmd*>(ptr);
            CopyTextureImmediate(cmd->src, cmd->dst);
            break;
        }
        case RenderCmdOp::Begin3DSceneScale: {
            struct Cmd { RenderCmdHeader hdr; float scale; };
            Begin3DSceneScaleImmediate(reinterpret_cast<const Cmd*>(ptr)->scale);
            break;
        }
        case RenderCmdOp::Resolve3DSceneScale:
            Resolve3DSceneScaleImmediate();
            break;
        case RenderCmdOp::FlushPendingBatch:
            FlushUpBatchInternal();
            break;
        case RenderCmdOp::InvalidateContextCache:
            InvalidateContextCache();
            break;
        case RenderCmdOp::DrawInstancedCrowd: {
            if (hdr->flags == 1u) {
                struct BoneCmd { RenderCmdHeader hdr; uint32_t baseIndex; uint32_t matrixCount; };
                const auto* bc = reinterpret_cast<const BoneCmd*>(ptr);
                const auto* mats = reinterpret_cast<const Float4x4*>(ptr + sizeof(BoneCmd));
                UploadCrowdBonesImmediate(bc->baseIndex, mats, bc->matrixCount);
            } else if (hdr->flags == 2u) {
                struct CrowdRegCmd { RenderCmdHeader hdr; uint32_t boneFloat4Count; uint32_t instOffsetCount; };
                const auto* rc = reinterpret_cast<const CrowdRegCmd*>(ptr);
                const float* boneData = reinterpret_cast<const float*>(ptr + sizeof(CrowdRegCmd));
                const uint32_t* offsetData = reinterpret_cast<const uint32_t*>(
                    ptr + sizeof(CrowdRegCmd) + static_cast<size_t>(rc->boneFloat4Count) * 16u);
                UploadCrowdBoneRegsAndOffsetsImmediate(boneData, rc->boneFloat4Count, offsetData, rc->instOffsetCount);
            } else {
                struct CrowdCmd {
                    RenderCmdHeader hdr;
                    CrowdBatchDesc desc;
                    GpuBuffer* vb;
                    GpuBuffer* ib;
                    GpuTexture* textures[kMaxSamplerSlots];
                    SamplerStateDesc samplers[kMaxSamplerSlots];
                    uint32_t textureSlotCount;
                    uint32_t instanceCount;
                };
                const auto* cc = reinterpret_cast<const CrowdCmd*>(ptr);
                const auto* inst = reinterpret_cast<const CrowdInstanceData*>(ptr + sizeof(CrowdCmd));
                DrawIndexedInstancedCrowdImmediate(cc->desc, cc->vb, cc->ib, cc->textures,
                                                   cc->samplers, cc->textureSlotCount,
                                                   inst, cc->instanceCount);
            }
            break;
        }
        case RenderCmdOp::Present: {
            struct Cmd { RenderCmdHeader hdr; uint32_t syncInterval; };
            PresentImmediate(reinterpret_cast<const Cmd*>(ptr)->syncInterval);
            break;
        }
        default:
            break;
        }
        ptr += hdr->totalBytes;
    }
}

bool D3D11Renderer::EnsureCrowdBoneAtlasCapacity(uint32_t requiredMatrices) {
    if (requiredMatrices <= crowdBoneCapacity_ && crowdBoneBuffer_ && crowdBoneSrv_) return true;
    const uint32_t newCap = (std::max)(requiredMatrices, (std::max)(crowdBoneCapacity_ * 2u, 4096u));
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCap * static_cast<UINT>(sizeof(Float4x4));
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = static_cast<UINT>(sizeof(Float4x4));

    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf)) || !buf) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_UNKNOWN;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srvd.Buffer.FirstElement = 0;
    srvd.Buffer.NumElements = newCap;

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device_->CreateShaderResourceView(buf.Get(), &srvd, &srv)) || !srv) return false;

    crowdBoneBuffer_ = buf;
    crowdBoneSrv_ = srv;
    crowdBoneCapacity_ = newCap;
    crowdBoneCursor_ = 0;
    return true;
}

bool D3D11Renderer::EnsureCrowdInstanceBufferCapacity(uint32_t requiredInstances) {
    if (requiredInstances <= crowdInstanceCapacity_ && crowdInstanceBuffer_) return true;
    const uint32_t newCap = (std::max)(requiredInstances, (std::max)(crowdInstanceCapacity_ * 2u, 1024u));
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCap * static_cast<UINT>(sizeof(CrowdInstanceData));
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf)) || !buf) return false;

    crowdInstanceBuffer_ = buf;
    crowdInstanceCapacity_ = newCap;
    crowdInstanceCursor_ = 0;
    return true;
}

bool D3D11Renderer::EnsureCrowdPipeline(const CrowdBatchDesc& desc,
                                        ID3D11VertexShader*& outVs,
                                        ID3D11InputLayout*& outIl,
                                        ID3D11PixelShader*& outPs) {
    if (!device_) return false;
    if (!crowdPassCB_) {
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = 256u;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&cbd, nullptr, &crowdPassCB_))) return false;
    }
    if (!crowdPsCB_) {
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = 32u;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&cbd, nullptr, &crowdPsCB_))) return false;
    }
    if (!crowdPS_) {
        static constexpr const char* kCrowdPsHlsl = R"(
Texture2D gTex0 : register(t0);
SamplerState gSamp0 : register(s0);
cbuffer CrowdPsCB : register(b0) {
    float4 gAlphaTest; // x=enable, y=ref
    float4 gReserved;
};
struct PSIn {
    float4 pos : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};
float4 main(PSIn input) : SV_TARGET {
    float4 c = gTex0.Sample(gSamp0, input.uv) * input.color;
    if (gAlphaTest.x > 0.5f) {
        clip(c.a - gAlphaTest.y + (0.25f / 255.0f));
    }
    return c;
}
)";
        Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
        if (!D3D11FixedFunction::CompileHlsl(kCrowdPsHlsl, std::strlen(kCrowdPsHlsl), "CrowdPS", "main", "ps_4_0", &psBlob, nullptr) || !psBlob) {
            return false;
        }
        if (FAILED(device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &crowdPS_))) {
            return false;
        }
    }

    bool hasNormal = false;
    bool hasDiffuse = false;
    bool hasWeights = false;
    bool hasIndices = false;
    bool indicesAreColor = false;
    uint64_t layoutHash = 14695981039346656037ull;
    const uint32_t elemCount = (std::min)(desc.layout.count, kMaxVertexElements);
    for (uint32_t i = 0; i < elemCount; ++i) {
        const VertexElement& e = desc.layout.elements[i];
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&e);
        for (size_t b = 0; b < sizeof(VertexElement); ++b) {
            layoutHash ^= p[b];
            layoutHash *= 1099511628211ull;
        }
        if (e.usage == VertexUsage::Normal) hasNormal = true;
        else if (e.usage == VertexUsage::Color && e.usageIndex == 0) hasDiffuse = true;
        else if (e.usage == VertexUsage::BlendWeight) hasWeights = true;
        else if (e.usage == VertexUsage::BlendIndices) {
            hasIndices = true;
            indicesAreColor = (e.type == VertexElementType::ColorBgra8);
        }
    }
    const bool hasSkinning = hasWeights && hasIndices;

    for (const auto& entry : crowdVsCache_) {
        if (entry.layoutHash == layoutHash && entry.hasNormal == hasNormal &&
            entry.hasDiffuse == hasDiffuse && entry.hasSkinning == hasSkinning &&
            entry.vs && entry.il) {
            outVs = entry.vs.Get();
            outIl = entry.il.Get();
            outPs = crowdPS_.Get();
            return true;
        }
    }

    std::string hlsl = R"(
StructuredBuffer<float4x4> gBoneAtlas : register(t0);
cbuffer CrowdPassCB : register(b0) {
    float4x4 gView;
    float4x4 gProj;
    float4 gLightDir;
    float4 gLightColor;
    float4 gAmbientColor;
    float4 gFlags;
};
struct VSIn {
)";
    bool hasTex0 = false;
    for (uint32_t i = 0; i < elemCount; ++i) {
        const VertexElement& e = desc.layout.elements[i];
        if (e.usage == VertexUsage::Position && e.usageIndex == 0) {
            hlsl += "    float3 pos : POSITION0;\n";
        } else if (e.usage == VertexUsage::Normal && e.usageIndex == 0) {
            hlsl += "    float3 norm : NORMAL0;\n";
        } else if (e.usage == VertexUsage::Color && e.usageIndex == 0) {
            hlsl += "    float4 color : COLOR0;\n";
        } else if (e.usage == VertexUsage::TexCoord && e.usageIndex == 0) {
            hlsl += "    float2 uv0 : TEXCOORD0;\n";
            hasTex0 = true;
        } else if (e.usage == VertexUsage::BlendWeight && e.usageIndex == 0) {
            hlsl += "    float4 weights : BLENDWEIGHT0;\n";
        } else if (e.usage == VertexUsage::BlendIndices && e.usageIndex == 0) {
            hlsl += indicesAreColor ? "    float4 indices : BLENDINDICES0;\n"
                                    : "    uint4 indices : BLENDINDICES0;\n";
        }
    }
    hlsl += R"(    float4 instRow0 : TEXCOORD4;
    float4 instRow1 : TEXCOORD5;
    float4 instRow2 : TEXCOORD6;
    float4 instRow3 : TEXCOORD7;
    uint4  instMeta : TEXCOORD8;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};
VSOut main(VSIn input) {
    VSOut o;
    float4 localPos = float4(input.pos, 1.0f);
)";
    hlsl += hasNormal ? "    float3 localNorm = input.norm;\n"
                      : "    float3 localNorm = float3(0.0f, 1.0f, 0.0f);\n";
    if (hasSkinning) {
        hlsl += "    if (input.instMeta.y > 0u) {\n";
        hlsl += indicesAreColor
                    ? "        uint4 bi = uint4(input.indices.zyxw * 255.0f + 0.5f);\n"
                    : "        uint4 bi = input.indices;\n";
        hlsl += R"(        float4 bw = input.weights;
        float4x4 skinM = gBoneAtlas[input.instMeta.x + bi.x] * bw.x
                       + gBoneAtlas[input.instMeta.x + bi.y] * bw.y
                       + gBoneAtlas[input.instMeta.x + bi.z] * bw.z
                       + gBoneAtlas[input.instMeta.x + bi.w] * bw.w;
        localPos = mul(localPos, skinM);
        localNorm = mul(localNorm, (float3x3)skinM);
    }
)";
    }
    hlsl += R"(    float4x4 instWorld = float4x4(input.instRow0, input.instRow1, input.instRow2, input.instRow3);
    float4 worldPos = mul(localPos, instWorld);
    float4 viewPos = mul(worldPos, gView);
    o.pos = mul(viewPos, gProj);
    uint tint = input.instMeta.z;
    float4 instColor = float4(
        ((tint >> 16) & 0xFFu) / 255.0f,
        ((tint >> 8) & 0xFFu) / 255.0f,
        (tint & 0xFFu) / 255.0f,
        ((tint >> 24) & 0xFFu) / 255.0f);
)";
    hlsl += hasDiffuse ? "    float4 vCol = input.color * instColor;\n"
                       : "    float4 vCol = instColor;\n";
    hlsl += R"(    if (gFlags.x > 0.5f) {
        float3 wn = normalize(mul(localNorm, (float3x3)instWorld));
        float ndl = saturate(dot(wn, normalize(-gLightDir.xyz)));
        vCol.rgb *= saturate(gAmbientColor.rgb + gLightColor.rgb * ndl);
    }
    o.color = vCol;
)";
    hlsl += hasTex0 ? "    o.uv = input.uv0;\n" : "    o.uv = float2(0.0f, 0.0f);\n";
    hlsl += "    return o;\n}\n";

    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
    if (!D3D11FixedFunction::CompileHlsl(hlsl.c_str(), hlsl.size(), "CrowdInstancedVS", "main", "vs_4_0", &vsBlob, nullptr) || !vsBlob) {
        return false;
    }

    CrowdVsEntry entry{};
    entry.layoutHash = layoutHash;
    entry.hasNormal = hasNormal;
    entry.hasDiffuse = hasDiffuse;
    entry.hasSkinning = hasSkinning;
    if (FAILED(device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &entry.vs))) {
        return false;
    }

    std::vector<D3D11_INPUT_ELEMENT_DESC> elems;
    BuildD3D11InputElements(desc.layout, elems);
    elems.push_back({"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0u, D3D11_INPUT_PER_INSTANCE_DATA, 1});
    elems.push_back({"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16u, D3D11_INPUT_PER_INSTANCE_DATA, 1});
    elems.push_back({"TEXCOORD", 6, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32u, D3D11_INPUT_PER_INSTANCE_DATA, 1});
    elems.push_back({"TEXCOORD", 7, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48u, D3D11_INPUT_PER_INSTANCE_DATA, 1});
    elems.push_back({"TEXCOORD", 8, DXGI_FORMAT_R32G32B32A32_UINT, 1, 64u, D3D11_INPUT_PER_INSTANCE_DATA, 1});

    if (FAILED(device_->CreateInputLayout(elems.data(), static_cast<UINT>(elems.size()),
                                          vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &entry.il))) {
        return false;
    }

    crowdVsCache_.push_back(entry);
    outVs = crowdVsCache_.back().vs.Get();
    outIl = crowdVsCache_.back().il.Get();
    outPs = crowdPS_.Get();
    return true;
}

void D3D11Renderer::ResetCrowdBoneAtlas() {
    crowdBoneLogicalCursor_ = 0;
    if (!commandRingEnabled_ || commandRing_.IsOnWorkerThread()) {
        crowdBoneCursor_ = 0;
    }
}

uint32_t D3D11Renderer::UploadCrowdBoneAtlas(const Float4x4* matrices, uint32_t matrixCount) {
    if (!initialized_ || !device_ || !context_ || !matrices || matrixCount == 0) return UINT32_MAX;
    const uint32_t baseIndex = crowdBoneLogicalCursor_;
    crowdBoneLogicalCursor_ += matrixCount;

    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct BoneCmd { RenderCmdHeader hdr; uint32_t baseIndex; uint32_t matrixCount; };
        const uint32_t totalBytes = static_cast<uint32_t>(sizeof(BoneCmd) + matrixCount * sizeof(Float4x4));
        auto* cmd = static_cast<BoneCmd*>(commandRing_.AllocateCommand(totalBytes, RenderCmdOp::DrawInstancedCrowd, 1u));
        cmd->baseIndex = baseIndex;
        cmd->matrixCount = matrixCount;
        std::memcpy(reinterpret_cast<uint8_t*>(cmd) + sizeof(BoneCmd), matrices, matrixCount * sizeof(Float4x4));
        return baseIndex;
    }

    UploadCrowdBonesImmediate(baseIndex, matrices, matrixCount);
    return baseIndex;
}

bool D3D11Renderer::EnsureCrowdBoneRegCapacity(uint32_t slot, uint32_t requiredFloat4s) {
    if (requiredFloat4s <= crowdBoneRegCapacity_[slot] && crowdBoneRegBuffer_[slot] && crowdBoneRegSrv_[slot]) return true;
    // Grow by +25% (min 65536 float4s = 1 MB) instead of 2x doubling to avoid jumping straight to 32 MB on iGPU.
    const uint32_t padded = requiredFloat4s + (requiredFloat4s >> 2u);
    const uint32_t aligned = (padded + 16383u) & ~16383u;
    const uint32_t newCap = (std::max)(aligned, 65536u);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCap * 16u;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = 16u;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf)) || !buf) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_UNKNOWN;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srvd.Buffer.FirstElement = 0;
    srvd.Buffer.NumElements = newCap;

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device_->CreateShaderResourceView(buf.Get(), &srvd, &srv)) || !srv) return false;

    crowdBoneRegBuffer_[slot] = buf;
    crowdBoneRegSrv_[slot] = srv;
    crowdBoneRegCapacity_[slot] = newCap;
    return true;
}

bool D3D11Renderer::EnsureCrowdInstOffsetCapacity(uint32_t slot, uint32_t requiredOffsets) {
    if (requiredOffsets <= crowdInstOffsetCapacity_[slot] && crowdInstOffsetBuffer_[slot]) return true;
    const uint32_t newCap = (std::max)(requiredOffsets, (std::max)(crowdInstOffsetCapacity_[slot] * 2u, 8192u));
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCap * 8u;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = 0u;
    bd.StructureByteStride = 0u;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &buf)) || !buf) return false;

    crowdInstOffsetBuffer_[slot] = buf;
    crowdInstOffsetCapacity_[slot] = newCap;
    return true;
}

void D3D11Renderer::BeginCrowdFlush() {
    if (!initialized_ || !device_ || !context_) return;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) return;
    AssertContextThread();
    FlushUpBatchInternal();
    const uint32_t slot = crowdRingSlot_;
    if (crowdBoneRegSrv_[slot] && crowdInstOffsetBuffer_[slot]) {
        ID3D11ShaderResourceView* vsSrv = crowdBoneRegSrv_[slot].Get();
        context_->VSSetShaderResources(0, 1, &vsSrv);

        ID3D11Buffer* instVb = crowdInstOffsetBuffer_[slot].Get();
        const UINT instStride = 8u;
        const UINT instOffset = 0u;
        context_->IASetVertexBuffers(1, 1, &instVb, &instStride, &instOffset);
        boundVbs_[1] = instVb;
        boundVbStrides_[1] = instStride;
        boundVbOffsets_[1] = instOffset;

        if (boundVbs_[2] != nullptr || boundVbs_[3] != nullptr) {
            ID3D11Buffer* nullVbs[2] = {nullptr, nullptr};
            const UINT zeros[2] = {0u, 0u};
            context_->IASetVertexBuffers(2, 2, nullVbs, zeros, zeros);
            boundVbs_[2] = nullptr;
            boundVbStrides_[2] = 0u;
            boundVbOffsets_[2] = 0u;
            boundVbs_[3] = nullptr;
            boundVbStrides_[3] = 0u;
            boundVbOffsets_[3] = 0u;
        }

        bool anyHighSrv = false;
        for (uint32_t i = 4u; i < kMaxSamplerSlots; ++i) {
            if (boundSrvs_[i] != nullptr) {
                anyHighSrv = true;
                break;
            }
        }
        if (anyHighSrv) {
            ID3D11ShaderResourceView* nullSrvs[kMaxSamplerSlots - 4u]{};
            context_->PSSetShaderResources(4, kMaxSamplerSlots - 4u, nullSrvs);
            for (uint32_t i = 4u; i < kMaxSamplerSlots; ++i) {
                boundSrvs_[i] = nullptr;
            }
        }

        BindPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        if (progClipCBuffer_ && boundVsCB1_ != progClipCBuffer_.Get()) {
            ID3D11Buffer* cb1 = progClipCBuffer_.Get();
            context_->VSSetConstantBuffers(1, 1, &cb1);
            boundVsCB1_ = cb1;
        }

        crowdPrevFfPsHash_ = 0u;
        crowdPrevEffectiveTexMask_ = 0xFFFFFFFFu;
        crowdPrevInstVs_ = nullptr;
        crowdFlushActive_ = true;
    }
}

bool D3D11Renderer::DrawCrowdBucketFast(const CrowdFastDrawDesc& d) {
    if (!initialized_ || !context_ || deviceLost_ || !crowdFlushActive_) return false;
    if (d.primCount == 0u || d.instanceCount == 0u || !d.instVs || !d.instVs->Shader() ||
        !d.instVs->InputLayout() || !d.vb || !d.vb->NativeBuffer() || !d.ib || !d.ib->NativeBuffer()) {
        return false;
    }
    AssertContextThread();
    ++perfCounters_.drawDIP;
    ++perfCounters_.drawProgVs;

    const uint32_t effMask = d.syncMask | pendingDirtySyncMask_;
    pendingDirtySyncMask_ = 0u;

    if (effMask & kSyncViewport) {
        SetViewportImmediate(*d.viewport);
    }
    if (progClipCBuffer_ && (!hasLastProgClipOffset_ || (effMask & kSyncViewport))) {
        const float vpW = static_cast<float>((std::max)(1u, d.viewport->width));
        const float vpH = static_cast<float>((std::max)(1u, d.viewport->height));
        const float clipOffset[4] = {1.0f / vpW, -1.0f / vpH, 0.0f, 0.0f};
        if (!hasLastProgClipOffset_ || std::memcmp(lastProgClipOffset_, clipOffset, sizeof(clipOffset)) != 0) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(context_->Map(progClipCBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                std::memcpy(mapped.pData, clipOffset, sizeof(clipOffset));
                context_->Unmap(progClipCBuffer_.Get(), 0);
                std::memcpy(lastProgClipOffset_, clipOffset, sizeof(clipOffset));
                hasLastProgClipOffset_ = true;
            }
        }
    }
    if ((effMask & (kSyncScissor | kSyncRaster)) && d.raster->scissorEnable) {
        SetScissorRectImmediate(*d.scissor);
    }

    uint32_t effectiveTexMask = d.ffState->boundTextureMask & 0x0Fu;
    uint32_t activeSamplerMask = 0u;
    const bool skipCrowdHazard = IsTargetingDefaultBackBuffer();
    const bool checkHazard = !skipCrowdHazard && (((effMask & kSyncTextures) != 0u) || !texturesHazardClean_);
    const bool hasHazard = checkHazard ? HasRtvSrvHazard(d.textures, 4u) : false;
    if ((effMask & kSyncTextures) || hasHazard) {
        ID3D11ShaderResourceView* srvs[4]{};
        uint32_t firstDiff = 4u;
        uint32_t lastDiff = 0u;
        for (uint32_t i = 0u; i < 4u; ++i) {
            ID3D11ShaderResourceView* srv = (d.textures && d.textures[i])
                ? (skipCrowdHazard ? d.textures[i]->SRV() : ResolveTextureSrv(d.textures[i]))
                : nullptr;
            srvs[i] = srv;
            if (srv) {
                activeSamplerMask |= (1u << i);
                effectiveTexMask |= (1u << i);
            } else {
                effectiveTexMask &= ~(1u << i);
            }
            if (boundSrvs_[i] != srv) {
                if (i < firstDiff) firstDiff = i;
                if (i > lastDiff) lastDiff = i;
                boundSrvs_[i] = srv;
            }
        }
        if (firstDiff <= lastDiff && firstDiff < 4u) {
            context_->PSSetShaderResources(firstDiff, lastDiff - firstDiff + 1u, &srvs[firstDiff]);
            ++perfCounters_.srvBindChanges;
        }
        texturesHazardClean_ = !hasHazard;
    } else {
        for (uint32_t i = 0u; i < 4u; ++i) {
            if (boundSrvs_[i] != nullptr) {
                activeSamplerMask |= (1u << i);
                effectiveTexMask |= (1u << i);
            } else {
                effectiveTexMask &= ~(1u << i);
            }
        }
    }

    if (((effMask & kSyncSamplers) || ((effMask & kSyncTextures) && !stateCache_.AreSamplersBound(activeSamplerMask))) &&
        d.samplers) {
        stateCache_.ApplySamplerStates(context_.Get(), 0u, 4u, d.samplers, activeSamplerMask);
    }
    if (effMask & kSyncRaster) {
        stateCache_.ApplyRasterState(context_.Get(), *d.raster);
    }
    if (effMask & kSyncDepth) {
        stateCache_.ApplyDepthStencilState(context_.Get(), *d.depthStencil);
    }
    if (effMask & kSyncBlend) {
        stateCache_.ApplyBlendState(context_.Get(), *d.blend);
    }

    if (d.instVs != crowdPrevInstVs_) {
        BindInputLayout(d.instVs->InputLayout());
        BindVertexShader(d.instVs->Shader());
        crowdPrevInstVs_ = d.instVs;
    }

    if (d.ffPsHash != crowdPrevFfPsHash_ || effectiveTexMask != crowdPrevEffectiveTexMask_) {
        D3D11FixedFunction::ResolvedPixelStage psStage{};
        if (fixedFunction_.PreparePixelOnly(context_.Get(), *d.ffState, effectiveTexMask, psStage, d.ffPsHash | (1ull << 62))) {
            BindPixelShader(psStage.pixelShader);
            BindPsConstantBuffer(psStage.constantBuffer);
        }
        crowdPrevFfPsHash_ = d.ffPsHash;
        crowdPrevEffectiveTexMask_ = effectiveTexMask;
    }

    ID3D11Buffer* vb0 = d.vb->NativeBuffer();
    const UINT stride0 = d.vbStride;
    const UINT offset0 = d.vbOffset;
    if (boundVbs_[0] != vb0 || boundVbStrides_[0] != stride0 || boundVbOffsets_[0] != offset0) {
        context_->IASetVertexBuffers(0, 1, &vb0, &stride0, &offset0);
        boundVbs_[0] = vb0;
        boundVbStrides_[0] = stride0;
        boundVbOffsets_[0] = offset0;
        ++perfCounters_.vbBindChanges;
    }

    BindIndexBuffer(d.ib->NativeBuffer(),
                    d.indexIs32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,
                    0u);

    const UINT idxCount = d.primCount * 3u;
    context_->DrawIndexedInstanced(idxCount, d.instanceCount, d.startIndex, d.baseVertexIndex, d.startInstance);
    ++perfCounters_.instancedCrowdDraws;
    perfCounters_.instancedCrowdInstances += d.instanceCount;
    ++perfCounters_.drawCalls;
    return true;
}

void D3D11Renderer::EndCrowdFlush() {
    if (!crowdFlushActive_) return;
    crowdFlushActive_ = false;
    crowdPrevFfPsHash_ = 0u;
    crowdPrevEffectiveTexMask_ = 0xFFFFFFFFu;
    crowdPrevInstVs_ = nullptr;
    if (context_) {
        ID3D11ShaderResourceView* nullSrv = nullptr;
        context_->VSSetShaderResources(0, 1, &nullSrv);
        ID3D11Buffer* nullVb = nullptr;
        const UINT zero = 0u;
        context_->IASetVertexBuffers(1, 1, &nullVb, &zero, &zero);
        boundVbs_[1] = nullptr;
        boundVbStrides_[1] = 0u;
        boundVbOffsets_[1] = 0u;
        context_->Flush();
    }
    NotifyRenderTargetsDrawn(nullptr, 0u, BlendStateDesc{}, nullptr);
}

bool D3D11Renderer::BeginCrowdUpload(uint32_t boneFloat4Count, uint32_t instOffsetCount,
                                     float*& outBonePtr, uint32_t*& outOffsetPtr, uint64_t& outStartTsc) {
    outBonePtr = nullptr;
    outOffsetPtr = nullptr;
    outStartTsc = 0;
    if (!initialized_ || !device_ || !context_ || boneFloat4Count == 0u || instOffsetCount == 0u) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) return false;
    AssertContextThread();
    outStartTsc = __rdtsc();
    crowdRingSlot_ = (crowdRingSlot_ + 1u) % kCrowdRingSlots;
    const uint32_t slot = crowdRingSlot_;
    if (!EnsureCrowdBoneRegCapacity(slot, boneFloat4Count) || !EnsureCrowdInstOffsetCapacity(slot, instOffsetCount)) {
        return false;
    }
    D3D11_MAPPED_SUBRESOURCE mappedBone{};
    if (FAILED(context_->Map(crowdBoneRegBuffer_[slot].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedBone))) {
        return false;
    }
    D3D11_MAPPED_SUBRESOURCE mappedOff{};
    if (FAILED(context_->Map(crowdInstOffsetBuffer_[slot].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedOff))) {
        context_->Unmap(crowdBoneRegBuffer_[slot].Get(), 0);
        return false;
    }
    outBonePtr = static_cast<float*>(mappedBone.pData);
    outOffsetPtr = static_cast<uint32_t*>(mappedOff.pData);
    return true;
}

void D3D11Renderer::EndCrowdUpload(uint64_t startTsc) {
    if (!context_) return;
    const uint32_t slot = crowdRingSlot_;
    context_->Unmap(crowdInstOffsetBuffer_[slot].Get(), 0);
    context_->Unmap(crowdBoneRegBuffer_[slot].Get(), 0);
    perfCounters_.crowdMapCycles += (__rdtsc() - startTsc);
}

void D3D11Renderer::AddCrowdFlushTelemetry(uint64_t flushCycles, uint64_t drawCycles,
                                           uint64_t stageBytes, uint64_t baseBytes, uint64_t boneBytes,
                                           uint64_t baseUploads, uint64_t boneUploads, uint32_t baseVecCount) {
    ++perfCounters_.crowdFlushes;
    perfCounters_.crowdFlushCycles += flushCycles;
    perfCounters_.crowdDrawCycles += drawCycles;
    perfCounters_.crowdStageBytes += stageBytes;
    perfCounters_.crowdBaseBytes += baseBytes;
    perfCounters_.crowdBoneBytes += boneBytes;
    perfCounters_.crowdBaseUploads += baseUploads;
    perfCounters_.crowdBoneUploads += boneUploads;
    perfCounters_.crowdLastBaseVecCount = baseVecCount;
}

void D3D11Renderer::UploadCrowdBoneRegsAndOffsets(const float* boneFloat4Data,
                                                  uint32_t boneFloat4Count,
                                                  const uint32_t* instOffsets,
                                                  uint32_t instOffsetCount) {
    if (!initialized_ || !device_ || !context_ || !boneFloat4Data || boneFloat4Count == 0 || !instOffsets || instOffsetCount == 0) {
        return;
    }
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct CrowdRegCmd { RenderCmdHeader hdr; uint32_t boneFloat4Count; uint32_t instOffsetCount; };
        const size_t boneBytes = static_cast<size_t>(boneFloat4Count) * 16u;
        const size_t offsetBytes = static_cast<size_t>(instOffsetCount) * 8u;
        const uint32_t totalBytes = static_cast<uint32_t>(sizeof(CrowdRegCmd) + boneBytes + offsetBytes);
        auto* cmd = static_cast<CrowdRegCmd*>(commandRing_.AllocateCommand(totalBytes, RenderCmdOp::DrawInstancedCrowd, 2u));
        cmd->boneFloat4Count = boneFloat4Count;
        cmd->instOffsetCount = instOffsetCount;
        uint8_t* tail = reinterpret_cast<uint8_t*>(cmd) + sizeof(CrowdRegCmd);
        std::memcpy(tail, boneFloat4Data, boneBytes);
        std::memcpy(tail + boneBytes, instOffsets, offsetBytes);
        return;
    }
    UploadCrowdBoneRegsAndOffsetsImmediate(boneFloat4Data, boneFloat4Count, instOffsets, instOffsetCount);
}

void D3D11Renderer::UploadCrowdBoneRegsAndOffsetsImmediate(const float* boneFloat4Data,
                                                           uint32_t boneFloat4Count,
                                                           const uint32_t* instOffsets,
                                                           uint32_t instOffsetCount) {
    if (!initialized_ || !device_ || !context_ || !boneFloat4Data || boneFloat4Count == 0 || !instOffsets || instOffsetCount == 0) {
        return;
    }
    AssertContextThread();
    const uint64_t t0 = __rdtsc();
    crowdRingSlot_ = (crowdRingSlot_ + 1u) % kCrowdRingSlots;
    const uint32_t slot = crowdRingSlot_;
    if (!EnsureCrowdBoneRegCapacity(slot, boneFloat4Count) || !EnsureCrowdInstOffsetCapacity(slot, instOffsetCount)) {
        return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(crowdBoneRegBuffer_[slot].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, boneFloat4Data, static_cast<size_t>(boneFloat4Count) * 16u);
        context_->Unmap(crowdBoneRegBuffer_[slot].Get(), 0);
    }
    if (SUCCEEDED(context_->Map(crowdInstOffsetBuffer_[slot].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, instOffsets, static_cast<size_t>(instOffsetCount) * 8u);
        context_->Unmap(crowdInstOffsetBuffer_[slot].Get(), 0);
    }
    perfCounters_.crowdMapCycles += (__rdtsc() - t0);
}

void D3D11Renderer::UploadCrowdBonesImmediate(uint32_t baseMatrixIndex, const Float4x4* matrices, uint32_t matrixCount) {
    if (!initialized_ || !device_ || !context_ || !matrices || matrixCount == 0) return;
    AssertContextThread();
    const uint32_t required = baseMatrixIndex + matrixCount;
    const bool hadBuffer = (crowdBoneBuffer_ != nullptr && required <= crowdBoneCapacity_);
    if (!EnsureCrowdBoneAtlasCapacity(required)) return;

    const D3D11_MAP mapMode = (hadBuffer && baseMatrixIndex > 0) ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(crowdBoneBuffer_.Get(), 0, mapMode, 0, &mapped))) {
        std::memcpy(static_cast<Float4x4*>(mapped.pData) + baseMatrixIndex,
                    matrices,
                    static_cast<size_t>(matrixCount) * sizeof(Float4x4));
        context_->Unmap(crowdBoneBuffer_.Get(), 0);
        crowdBoneCursor_ = (std::max)(crowdBoneCursor_, required);
    }
}

bool D3D11Renderer::DrawIndexedInstancedCrowd(const CrowdBatchDesc& desc,
                                              GpuBuffer* vertexBuffer,
                                              GpuBuffer* indexBuffer,
                                              GpuTexture* const* textures,
                                              const SamplerStateDesc* samplers,
                                              uint32_t textureSlotCount,
                                              const CrowdInstanceData* instances,
                                              uint32_t instanceCount) {
    static_assert(sizeof(CrowdInstanceData) == 80, "CrowdInstanceData stride must match input slot 1");
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (!vertexBuffer || !indexBuffer || !instances || instanceCount == 0 || desc.primCount == 0) return false;
    if (commandRingEnabled_ && !commandRing_.IsOnWorkerThread()) {
        struct CrowdCmd {
            RenderCmdHeader hdr;
            CrowdBatchDesc desc;
            GpuBuffer* vb;
            GpuBuffer* ib;
            GpuTexture* textures[kMaxSamplerSlots];
            SamplerStateDesc samplers[kMaxSamplerSlots];
            uint32_t textureSlotCount;
            uint32_t instanceCount;
        };
        const uint32_t totalBytes = static_cast<uint32_t>(sizeof(CrowdCmd) + instanceCount * sizeof(CrowdInstanceData));
        auto* cmd = static_cast<CrowdCmd*>(commandRing_.AllocateCommand(totalBytes, RenderCmdOp::DrawInstancedCrowd, 0u));
        cmd->desc = desc;
        cmd->vb = vertexBuffer;
        cmd->ib = indexBuffer;
        const uint32_t clampedTex = (std::min)(textureSlotCount, kMaxSamplerSlots);
        cmd->textureSlotCount = clampedTex;
        cmd->instanceCount = instanceCount;
        KeepRawPtrRef(commandRing_, vertexBuffer);
        KeepRawPtrRef(commandRing_, indexBuffer);
        for (uint32_t i = 0; i < kMaxSamplerSlots; ++i) {
            cmd->textures[i] = (i < clampedTex && textures) ? textures[i] : nullptr;
            cmd->samplers[i] = (i < clampedTex && samplers) ? samplers[i] : SamplerStateDesc{};
            KeepRawPtrRef(commandRing_, cmd->textures[i]);
        }
        std::memcpy(reinterpret_cast<uint8_t*>(cmd) + sizeof(CrowdCmd),
                    instances,
                    static_cast<size_t>(instanceCount) * sizeof(CrowdInstanceData));
        return true;
    }
    return DrawIndexedInstancedCrowdImmediate(desc, vertexBuffer, indexBuffer, textures, samplers,
                                              textureSlotCount, instances, instanceCount);
}

bool D3D11Renderer::DrawIndexedInstancedCrowdImmediate(const CrowdBatchDesc& desc,
                                                       GpuBuffer* vertexBuffer,
                                                       GpuBuffer* indexBuffer,
                                                       GpuTexture* const* textures,
                                                       const SamplerStateDesc* samplers,
                                                       uint32_t textureSlotCount,
                                                       const CrowdInstanceData* instances,
                                                       uint32_t instanceCount) {
    if (!initialized_ || !context_ || deviceLost_) return false;
    if (!vertexBuffer || !vertexBuffer->NativeBuffer() || !indexBuffer || !indexBuffer->NativeBuffer() ||
        !instances || instanceCount == 0 || desc.primCount == 0) {
        return false;
    }
    AssertContextThread();
    FlushUpBatchInternal();

    ID3D11VertexShader* vs = nullptr;
    ID3D11InputLayout* il = nullptr;
    ID3D11PixelShader* ps = nullptr;
    if (!EnsureCrowdPipeline(desc, vs, il, ps)) return false;
    if (!EnsureCrowdBoneAtlasCapacity((std::max)(1u, crowdBoneCursor_))) return false;
    if (!EnsureCrowdInstanceBufferCapacity(instanceCount)) return false;

    D3D11_MAP instMapMode = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (crowdInstanceCursor_ + instanceCount > crowdInstanceCapacity_) {
        crowdInstanceCursor_ = 0;
        instMapMode = D3D11_MAP_WRITE_DISCARD;
    }
    D3D11_MAPPED_SUBRESOURCE instMap{};
    if (FAILED(context_->Map(crowdInstanceBuffer_.Get(), 0, instMapMode, 0, &instMap))) return false;
    const uint32_t startInstance = crowdInstanceCursor_;
    std::memcpy(static_cast<CrowdInstanceData*>(instMap.pData) + startInstance,
                instances,
                static_cast<size_t>(instanceCount) * sizeof(CrowdInstanceData));
    context_->Unmap(crowdInstanceBuffer_.Get(), 0);
    crowdInstanceCursor_ += instanceCount;

    struct alignas(16) CrowdPassData {
        Float4x4 view;
        Float4x4 proj;
        Float4 lightDir;
        Float4 lightColor;
        Float4 ambientColor;
        Float4 flags;
    } passData{};
    passData.view = desc.ffState.view;
    passData.proj = desc.ffState.projection;
    passData.lightDir = {desc.ffState.lights[0].direction.x, desc.ffState.lights[0].direction.y,
                         desc.ffState.lights[0].direction.z, 0.0f};
    passData.lightColor = desc.ffState.lightEnabled[0] ? desc.ffState.lights[0].diffuse : Float4{1.0f, 1.0f, 1.0f, 1.0f};
    passData.ambientColor = UnpackArgbColor(desc.ffState.ambientColor);
    passData.flags = {desc.ffState.lightingEnabled ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    D3D11_MAPPED_SUBRESOURCE cbMap{};
    if (SUCCEEDED(context_->Map(crowdPassCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
        std::memcpy(cbMap.pData, &passData, sizeof(passData));
        context_->Unmap(crowdPassCB_.Get(), 0);
    }

    struct alignas(16) CrowdPsData {
        float alphaEnable;
        float alphaRef;
        float pad[6];
    } psData{};
    psData.alphaEnable = desc.ffState.alphaTestEnabled ? 1.0f : 0.0f;
    psData.alphaRef = static_cast<float>(desc.ffState.alphaRef) / 255.0f;
    if (SUCCEEDED(context_->Map(crowdPsCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
        std::memcpy(cbMap.pData, &psData, sizeof(psData));
        context_->Unmap(crowdPsCB_.Get(), 0);
    }

    SetViewportImmediate(desc.viewport);
    if (desc.raster.scissorEnable) {
        SetScissorRectImmediate(desc.scissor);
    }

    const uint32_t slotCount = (std::min)(textureSlotCount, kMaxSamplerSlots);
    ID3D11ShaderResourceView* srvs[kMaxSamplerSlots]{};
    uint32_t activeSamplerMask = 0;
    for (uint32_t i = 0; i < slotCount; ++i) {
        srvs[i] = (textures && textures[i]) ? ResolveTextureSrv(textures[i]) : nullptr;
        if (srvs[i]) activeSamplerMask |= (1u << i);
    }
    context_->PSSetShaderResources(0, slotCount > 0 ? slotCount : 1u, srvs);
    std::memcpy(boundSrvs_, srvs, sizeof(srvs));
    if (samplers && slotCount > 0) {
        stateCache_.ApplySamplerStates(context_.Get(), 0, slotCount, samplers, activeSamplerMask);
    }
    stateCache_.ApplyRasterState(context_.Get(), desc.raster);
    stateCache_.ApplyDepthStencilState(context_.Get(), desc.depthStencil);
    stateCache_.ApplyBlendState(context_.Get(), desc.blend);

    BindInputLayout(il);
    BindVertexShader(vs);
    BindPixelShader(ps);
    ID3D11Buffer* vsCb = crowdPassCB_.Get();
    context_->VSSetConstantBuffers(0, 1, &vsCb);
    ID3D11Buffer* psCb = crowdPsCB_.Get();
    context_->PSSetConstantBuffers(0, 1, &psCb);
    ID3D11ShaderResourceView* boneSrv = crowdBoneSrv_.Get();
    context_->VSSetShaderResources(0, 1, &boneSrv);

    ID3D11Buffer* vbs[2] = {vertexBuffer->NativeBuffer(), crowdInstanceBuffer_.Get()};
    const UINT strides[2] = {desc.vertexStride, static_cast<UINT>(sizeof(CrowdInstanceData))};
    const UINT offsets[2] = {desc.vertexOffset, startInstance * static_cast<UINT>(sizeof(CrowdInstanceData))};
    BindVertexBuffers(2, vbs, strides, offsets);
    BindIndexBuffer(indexBuffer->NativeBuffer(),
                    desc.indexIs32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,
                    0);
    BindPrimitiveTopology(ToD3DTopology(desc.primType));

    context_->DrawIndexedInstanced(IndexCountForPrimitives(desc.primType, desc.primCount),
                                   instanceCount,
                                   desc.startIndex,
                                   desc.baseVertexIndex,
                                   0);
    ++perfCounters_.drawCalls;
    ++perfCounters_.instancedCrowdDraws;
    perfCounters_.instancedCrowdInstances += instanceCount;

    ID3D11ShaderResourceView* nullVsSrv = nullptr;
    context_->VSSetShaderResources(0, 1, &nullVsSrv);
    InvalidateContextBindingsOnly();
    NotifyRenderTargetsDrawn(textures, textureSlotCount, desc.blend, nullptr);
    return true;
}

void D3D11Renderer::PumpDebugInfoQueue(uint32_t& outErrors, uint32_t& outWarnings) {
    if (!infoQueue_) {
        outErrors = diag_.infoQueueErrors;
        outWarnings = diag_.infoQueueWarnings;
        return;
    }
    const UINT64 count = infoQueue_->GetNumStoredMessages();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T len = 0;
        if (FAILED(infoQueue_->GetMessage(i, nullptr, &len)) || len == 0) continue;
        std::vector<uint8_t> buf(len);
        auto* msg = reinterpret_cast<D3D11_MESSAGE*>(buf.data());
        if (SUCCEEDED(infoQueue_->GetMessage(i, msg, &len))) {
            if (msg->Severity == D3D11_MESSAGE_SEVERITY_ERROR || msg->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION) {
                ++diag_.infoQueueErrors;
            } else if (msg->Severity == D3D11_MESSAGE_SEVERITY_WARNING) {
                ++diag_.infoQueueWarnings;
            }
        }
    }
    infoQueue_->ClearStoredMessages();
    outErrors = diag_.infoQueueErrors;
    outWarnings = diag_.infoQueueWarnings;
}

RendererDiagnostics D3D11Renderer::QueryDiagnostics() const {
    return diag_;
}

RendererPerfCounters D3D11Renderer::QueryPerfCounters() const {
    RendererPerfCounters out = perfCounters_;
    const uint64_t totalCompiles = progShaderCompiles_ + fixedFunction_.ShaderCompileCount();
    out.shaderCompiles = (totalCompiles >= shaderCompileBaseline_) ? (totalCompiles - shaderCompileBaseline_) : 0;
    return out;
}

void D3D11Renderer::ResetPerfCounters() {
    const bool timingEnabled = perfCounters_.timingEnabled;
    perfCounters_ = {};
    perfCounters_.timingEnabled = timingEnabled;
    shaderCompileBaseline_ = progShaderCompiles_ + fixedFunction_.ShaderCompileCount();
}

} // namespace Synaptix::Renderer
