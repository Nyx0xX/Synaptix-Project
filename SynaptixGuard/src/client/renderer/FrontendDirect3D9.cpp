#include "renderer/FrontendDirect3D9.h"
#include "renderer/FrontendDevice9.h"
#include "renderer/D3D11Renderer.h"

#include <dxgi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

// Export discrete-GPU preference symbols for NVIDIA Optimus and AMD PowerXpress laptops.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace Synaptix::Client::Renderer {

namespace {

void SelectHighPerformanceDxgiAdapter(Microsoft::WRL::ComPtr<IDXGIAdapter>& outAdapter) {
    outAdapter.Reset();
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory6;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(factory6.GetAddressOf()))) && factory6) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> prefAdapter;
        if (SUCCEEDED(factory6->EnumAdapterByGpuPreference(
                0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1),
                reinterpret_cast<void**>(prefAdapter.GetAddressOf()))) && prefAdapter) {
            outAdapter = prefAdapter;
            return;
        }
    }
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (SUCCEEDED(CreateDXGIFactory(__uuidof(IDXGIFactory), reinterpret_cast<void**>(factory.GetAddressOf()))) && factory) {
        factory->EnumAdapters(0, &outAdapter);
    }
}

void FillDefaultHalCaps(D3DCAPS9& caps) {
    std::memset(&caps, 0, sizeof(caps));
    caps.DeviceType = D3DDEVTYPE_HAL;
    caps.AdapterOrdinal = 0;
    caps.Caps = D3DCAPS_READ_SCANLINE;
    caps.Caps2 = D3DCAPS2_FULLSCREENGAMMA | D3DCAPS2_DYNAMICTEXTURES;
    caps.Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD;
    caps.PresentationIntervals = D3DPRESENT_INTERVAL_DEFAULT | D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
    caps.CursorCaps = D3DCURSORCAPS_COLOR;
    caps.DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY |
                   D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY |
                   D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY |
                   D3DDEVCAPS_TEXTURENONLOCALVIDMEM | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                   D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMITIVES2 |
                   D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWTRANSFORMANDLIGHT |
                   D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_PUREDEVICE;
    caps.PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW |
                             D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE |
                             D3DPMISCCAPS_CLIPTLVERTS | D3DPMISCCAPS_TSSARGTEMP |
                             D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_SEPARATEALPHABLEND;
    caps.RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX |
                      D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS |
                      D3DPRASTERCAPS_FOGRANGE | D3DPRASTERCAPS_ANISOTROPY |
                      D3DPRASTERCAPS_ZFOG | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_SCISSORTEST |
                      D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS;
    caps.ZCmpCaps = 0xFFu;
    caps.SrcBlendCaps = 0x3FFFu;
    caps.DestBlendCaps = 0x3FFFu;
    caps.AlphaCmpCaps = 0xFFu;
    caps.ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                     D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    caps.TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA |
                       D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_CUBEMAP;
    caps.TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                             D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MIPFPOINT |
                             D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT |
                             D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    caps.CubeTextureFilterCaps = caps.TextureFilterCaps;
    caps.TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR |
                              D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER |
                              D3DPTADDRESSCAPS_INDEPENDENTUV | D3DPTADDRESSCAPS_MIRRORONCE;
    caps.MaxTextureWidth = 8192;
    caps.MaxTextureHeight = 8192;
    caps.MaxVolumeExtent = 2048;
    caps.MaxTextureRepeat = 8192;
    caps.MaxTextureAspectRatio = 8192;
    caps.MaxAnisotropy = 16;
    caps.MaxVertexW = 1e10f;
    caps.GuardBandLeft = -32768.0f;
    caps.GuardBandTop = -32768.0f;
    caps.GuardBandRight = 32768.0f;
    caps.GuardBandBottom = 32768.0f;
    caps.ExtentsAdjust = 0.0f;
    caps.StencilCaps = 0xFFu;
    caps.FVFCaps = D3DFVFCAPS_PSIZE | 8u;
    caps.TextureOpCaps = 0x03FFFFFFu;
    caps.MaxTextureBlendStages = 8;
    caps.MaxSimultaneousTextures = 8;
    caps.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 |
                                D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS |
                                D3DVTXPCAPS_LOCALVIEWER;
    caps.MaxActiveLights = 8;
    caps.MaxUserClipPlanes = 6;
    caps.MaxVertexBlendMatrices = 4;
    caps.MaxVertexBlendMatrixIndex = 0;
    caps.MaxPointSize = 256.0f;
    caps.MaxPrimitiveCount = 0x00FFFFFFu;
    caps.MaxVertexIndex = 0x00FFFFFFu;
    caps.MaxStreams = 4;
    caps.MaxStreamStride = 512;
    caps.VertexShaderVersion = D3DVS_VERSION(3, 0);
    caps.MaxVertexShaderConst = 256;
    caps.PixelShaderVersion = D3DPS_VERSION(3, 0);
    caps.PixelShader1xMaxValue = 65504.0f;
    caps.DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES;
    caps.MaxNpatchTessellationLevel = 0.0f;
    caps.MasterAdapterOrdinal = 0;
    caps.AdapterOrdinalInGroup = 0;
    caps.NumberOfAdaptersInGroup = 1;
    caps.DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N |
                     D3DDTCAPS_SHORT4N | D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N |
                     D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    caps.NumSimultaneousRTs = 4;
    caps.StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                 D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    caps.MaxVShaderInstructionsExecuted = 65535;
    caps.MaxPShaderInstructionsExecuted = 65535;
    caps.MaxVertexShader30InstructionSlots = 512;
    caps.MaxPixelShader30InstructionSlots = 512;
}

} // namespace

IDirect3D9* CreateDirect3D9(UINT sdkVersion,
                            const BridgeOptions& options,
                            std::string* outDiagnosticInfo) {
    if (options.simulateProbeFailure) {
        if (outDiagnosticInfo) {
            *outDiagnosticInfo = "d3d11-probe-failed simulated=1 fl=0x0 hr=0x887A0004";
        }
        return nullptr;
    }

    Synaptix::Renderer::RendererDiagnostics diag{};
    if (!Synaptix::Renderer::D3D11Renderer::ProbeHardwareSupport(&diag) ||
        diag.featureLevel < static_cast<uint32_t>(D3D_FEATURE_LEVEL_10_0)) {
        if (outDiagnosticInfo) {
            char msg[192]{};
            std::snprintf(msg, sizeof(msg), "d3d11-probe-failed fl=0x%X hr=0x%08lX",
                          diag.featureLevel, static_cast<unsigned long>(diag.lastHresult));
            *outDiagnosticInfo = msg;
        }
        return nullptr;
    }
    if (outDiagnosticInfo) {
        char msg[256]{};
        char adapterUtf8[128]{};
        WideCharToMultiByte(CP_UTF8, 0, diag.adapterDescription, -1, adapterUtf8, sizeof(adapterUtf8), nullptr, nullptr);
        std::snprintf(msg, sizeof(msg), "d3d11-probe-ok fl=0x%X adapter=\"%s\"",
                      diag.featureLevel, adapterUtf8);
        *outDiagnosticInfo = msg;
    }
    return new FrontendDirect3D9(sdkVersion, options);
}

FrontendDirect3D9::FrontendDirect3D9(UINT sdkVersion, const BridgeOptions& options)
    : sdkVersion_(sdkVersion), options_(options) {
    std::memset(&adapterId_, 0, sizeof(adapterId_));
    strncpy_s(adapterId_.Driver, "SynaptixD3D11Bridge.dll", _TRUNCATE);
    strncpy_s(adapterId_.Description, "Synaptix D3D11 Bridge", _TRUNCATE);
    strncpy_s(adapterId_.DeviceName, "\\\\.\\DISPLAY1", _TRUNCATE);

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    SelectHighPerformanceDxgiAdapter(adapter);
    if (adapter) {
        DXGI_ADAPTER_DESC desc{};
        if (SUCCEEDED(adapter->GetDesc(&desc))) {
            WideCharToMultiByte(CP_ACP, 0, desc.Description, -1, adapterId_.Description, sizeof(adapterId_.Description), nullptr, nullptr);
            adapterId_.VendorId = desc.VendorId;
            adapterId_.DeviceId = desc.DeviceId;
            adapterId_.SubSysId = desc.SubSysId;
            adapterId_.Revision = desc.Revision;
        }
    }
    BuildModeList();
}

void FrontendDirect3D9::BuildModeList() {
    modes_.clear();
    const auto addUnique = [&](UINT w, UINT h, UINT hz, D3DFORMAT fmt) {
        if (w < 640 || h < 400) return;
        const UINT normalizedHz = hz ? hz : 60u;
        for (auto& existing : modes_) {
            if (existing.Width == w && existing.Height == h && existing.Format == fmt) {
                if (normalizedHz > existing.RefreshRate) {
                    existing.RefreshRate = normalizedHz;
                }
                return;
            }
        }
        modes_.push_back({w, h, normalizedHz, fmt});
    };

    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        addUnique(dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, D3DFMT_X8R8G8B8);
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    SelectHighPerformanceDxgiAdapter(adapter);
    Microsoft::WRL::ComPtr<IDXGIOutput> output;
    if (adapter && FAILED(adapter->EnumOutputs(0, &output))) {
        output.Reset();
        Microsoft::WRL::ComPtr<IDXGIFactory> factory;
        if (SUCCEEDED(CreateDXGIFactory(__uuidof(IDXGIFactory), reinterpret_cast<void**>(factory.GetAddressOf()))) && factory) {
            for (UINT idx = 0;; ++idx) {
                Microsoft::WRL::ComPtr<IDXGIAdapter> scanAdapter;
                if (FAILED(factory->EnumAdapters(idx, &scanAdapter)) || !scanAdapter) break;
                if (SUCCEEDED(scanAdapter->EnumOutputs(0, &output)) && output) {
                    break;
                }
            }
        }
    }
    if (output) {
        UINT count = 0;
        output->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &count, nullptr);
        if (count > 0) {
            std::vector<DXGI_MODE_DESC> list(count);
            if (SUCCEEDED(output->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &count, list.data()))) {
                for (const auto& m : list) {
                    const UINT hz = m.RefreshRate.Denominator ? (m.RefreshRate.Numerator / m.RefreshRate.Denominator) : 60u;
                    addUnique(m.Width, m.Height, hz, D3DFMT_X8R8G8B8);
                }
            }
        }
    }

    static const UINT kFallback[][2] = {
        {640, 480}, {800, 600}, {1024, 768}, {1280, 720},
        {1280, 1024}, {1366, 768}, {1600, 900}, {1920, 1080},
        {2560, 1440}, {3840, 2160}
    };
    for (const auto& res : kFallback) {
        addUnique(res[0], res[1], 60u, D3DFMT_X8R8G8B8);
    }

    std::sort(modes_.begin(), modes_.end(), [](const D3DDISPLAYMODE& a, const D3DDISPLAYMODE& b) {
        if (a.Width != b.Width) return a.Width < b.Width;
        return a.Height < b.Height;
    });
}

bool FrontendDirect3D9::IsSupportedBackBufferFormat(D3DFORMAT fmt) {
    return fmt == D3DFMT_X8R8G8B8 || fmt == D3DFMT_A8R8G8B8 || fmt == D3DFMT_R5G6B5;
}

bool FrontendDirect3D9::IsSupportedTextureFormat(D3DFORMAT fmt) {
    return ToPixelFormat(fmt) != Synaptix::Renderer::PixelFormat::Unknown;
}

bool FrontendDirect3D9::IsSupportedDepthFormat(D3DFORMAT fmt) {
    return fmt == D3DFMT_D16 || fmt == D3DFMT_D16_LOCKABLE || fmt == D3DFMT_D15S1 ||
           fmt == D3DFMT_D24X8 || fmt == D3DFMT_D24S8 || fmt == D3DFMT_D24X4S4 || fmt == D3DFMT_D32;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3D9)) {
        *ppvObj = this;
        AddRef();
        return S_OK;
    }
    *ppvObj = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE FrontendDirect3D9::AddRef() { return refCount_.fetch_add(1) + 1; }
ULONG STDMETHODCALLTYPE FrontendDirect3D9::Release() {
    const ULONG c = refCount_.fetch_sub(1) - 1;
    if (c == 0) delete this;
    return c;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::RegisterSoftwareDevice(void*) {
    if (options_.unimplementedLog) options_.unimplementedLog("IDirect3D9::RegisterSoftwareDevice");
    return E_NOTIMPL;
}

UINT STDMETHODCALLTYPE FrontendDirect3D9::GetAdapterCount() { return 1; }

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::GetAdapterIdentifier(UINT Adapter, DWORD, D3DADAPTER_IDENTIFIER9* pIdentifier) {
    if (!pIdentifier || Adapter >= 1) return D3DERR_INVALIDCALL;
    *pIdentifier = adapterId_;
    return D3D_OK;
}

UINT STDMETHODCALLTYPE FrontendDirect3D9::GetAdapterModeCount(UINT Adapter, D3DFORMAT Format) {
    if (Adapter >= 1 || !IsSupportedBackBufferFormat(Format)) return 0;
    return static_cast<UINT>(modes_.size());
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE* pMode) {
    if (!pMode || Adapter >= 1 || !IsSupportedBackBufferFormat(Format) || Mode >= modes_.size()) {
        return D3DERR_INVALIDCALL;
    }
    *pMode = modes_[Mode];
    pMode->Format = Format;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE* pMode) {
    if (!pMode || Adapter >= 1) return D3DERR_INVALIDCALL;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        pMode->Width = dm.dmPelsWidth;
        pMode->Height = dm.dmPelsHeight;
        pMode->RefreshRate = dm.dmDisplayFrequency ? dm.dmDisplayFrequency : 60u;
    } else {
        pMode->Width = 1366;
        pMode->Height = 768;
        pMode->RefreshRate = 60;
    }
    pMode->Format = D3DFMT_X8R8G8B8;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CheckDeviceType(UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL) {
    if (Adapter >= 1 || DevType != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
    if (!IsSupportedBackBufferFormat(AdapterFormat) || !IsSupportedBackBufferFormat(BackBufferFormat)) {
        return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CheckDeviceFormat(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType, D3DFORMAT CheckFormat) {
    if (Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL || !IsSupportedBackBufferFormat(AdapterFormat)) {
        return D3DERR_NOTAVAILABLE;
    }
    if (Usage & D3DUSAGE_DEPTHSTENCIL) {
        return IsSupportedDepthFormat(CheckFormat) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if (Usage & D3DUSAGE_RENDERTARGET) {
        if (RType != D3DRTYPE_TEXTURE && RType != D3DRTYPE_SURFACE) {
            return D3DERR_NOTAVAILABLE;
        }
        const bool isRenderableColor =
            (CheckFormat == D3DFMT_X8R8G8B8 || CheckFormat == D3DFMT_A8R8G8B8 ||
             CheckFormat == D3DFMT_X8B8G8R8 || CheckFormat == D3DFMT_A8B8G8R8 ||
             CheckFormat == D3DFMT_R5G6B5);
        return isRenderableColor ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if (RType == D3DRTYPE_TEXTURE || RType == D3DRTYPE_SURFACE) {
        if (IsSupportedDepthFormat(CheckFormat)) return D3D_OK;
        return IsSupportedTextureFormat(CheckFormat) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CheckDeviceMultiSampleType(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL, D3DMULTISAMPLE_TYPE MultiSampleType, DWORD* pQualityLevels) {
    if (Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
    if (!IsSupportedBackBufferFormat(SurfaceFormat) && !IsSupportedDepthFormat(SurfaceFormat)) {
        return D3DERR_NOTAVAILABLE;
    }
    if (MultiSampleType == D3DMULTISAMPLE_NONE) {
        if (pQualityLevels) *pQualityLevels = 1;
        return D3D_OK;
    }
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CheckDepthStencilMatch(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat) {
    if (Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
    if (!IsSupportedBackBufferFormat(AdapterFormat) || !IsSupportedBackBufferFormat(RenderTargetFormat) || !IsSupportedDepthFormat(DepthStencilFormat)) {
        return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CheckDeviceFormatConversion(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat) {
    if (Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
    if (!IsSupportedTextureFormat(SourceFormat) || !IsSupportedBackBufferFormat(TargetFormat)) {
        return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDirect3D9::GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9* pCaps) {
    if (!pCaps || Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
    FillDefaultHalCaps(*pCaps);
    pCaps->AdapterOrdinal = Adapter;
    return D3D_OK;
}

HMONITOR STDMETHODCALLTYPE FrontendDirect3D9::GetAdapterMonitor(UINT Adapter) {
    if (Adapter >= 1) return nullptr;
    return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDirect3D9::CreateDevice(UINT Adapter,
                                                                                D3DDEVTYPE DeviceType,
                                                                                HWND hFocusWindow,
                                                                                DWORD BehaviorFlags,
                                                                                D3DPRESENT_PARAMETERS* pPresentationParameters,
                                                                                IDirect3DDevice9** ppReturnedDeviceInterface) {
    if (!ppReturnedDeviceInterface || !pPresentationParameters || Adapter >= 1 || DeviceType != D3DDEVTYPE_HAL) {
        return D3DERR_INVALIDCALL;
    }
    *ppReturnedDeviceInterface = nullptr;

    DeviceCreateConfig cfg{};
    cfg.parentDirect3D = this;
    cfg.adapter = Adapter;
    cfg.deviceType = DeviceType;
    cfg.focusWindow = hFocusWindow;
    cfg.behaviorFlags = BehaviorFlags;
    cfg.presentParams = *pPresentationParameters;
    GetDeviceCaps(Adapter, DeviceType, &cfg.caps);
    cfg.enableDebugLayer = options_.enableDebugLayer;
    cfg.forcePresentInterval = options_.forcePresentInterval;
    cfg.unimplementedLog = options_.unimplementedLog;

    auto* dev = new FrontendDevice9();
    std::string err;
    const HRESULT hr = dev->Initialize(cfg, pPresentationParameters, &err);
    if (FAILED(hr)) {
        if (options_.diagnosticsLog && !err.empty()) {
            options_.diagnosticsLog(err.c_str());
        }
        dev->Release();
        return hr;
    }

    if (options_.diagnosticsLog && dev->Backend()) {
        const auto d = dev->Backend()->QueryDiagnostics();
        char buf[256]{};
        std::snprintf(buf, sizeof(buf), "d3d11-device-created fl=0x%X flip=%u tearing=%u debug=%u sync-override=%d size=%ux%u",
                      d.featureLevel, d.usingFlipSwapEffect ? 1u : 0u, d.allowTearing ? 1u : 0u,
                      d.debugLayerActive ? 1u : 0u, options_.forcePresentInterval,
                      pPresentationParameters->BackBufferWidth,
                      pPresentationParameters->BackBufferHeight);
        options_.diagnosticsLog(buf);
    }

    *ppReturnedDeviceInterface = dev;
    return D3D_OK;
}

} // namespace Synaptix::Client::Renderer
