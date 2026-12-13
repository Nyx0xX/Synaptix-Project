#include "render/RenderDeviceNative.h"

#include "core/Text.h"

#include <algorithm>
#include <format>

namespace synaptix::render
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr std::size_t kMaxRecordedTexts = 20;
constexpr HRESULT kSdkComponentMissing = static_cast<HRESULT>(0x887A002D);

core::Error HrError(const char* call, HRESULT hr)
{
    return core::MakeError(std::format("{} failed (HRESULT 0x{:08X})", call, static_cast<unsigned>(hr)));
}

bool IsDeviceLostResult(HRESULT hr) noexcept
{
    return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

void Tally(DebugMessageCounts& counts, core::Log& log, std::vector<std::string>& texts, const char* source,
           int severityIndex, const char* text)
{
    // severityIndex: 0 corruption, 1 error, 2 warning, 3 info, 4 message
    switch (severityIndex)
    {
    case 0:
        ++counts.corruption;
        break;
    case 1:
        ++counts.error;
        break;
    case 2:
        ++counts.warning;
        break;
    case 3:
        ++counts.info;
        break;
    default:
        ++counts.message;
        break;
    }
    if (severityIndex <= 2)
    {
        log.Write(severityIndex == 2 ? core::LogLevel::Warn : core::LogLevel::Error, "d3d",
                  std::format("{}: {}", source, text));
        if (texts.size() < kMaxRecordedTexts)
        {
            texts.push_back(std::format("{}: {}", source, text));
        }
    }
    else
    {
        log.Write(core::LogLevel::Trace, "d3d", std::format("{}: {}", source, text));
    }
}

void DrainD3dQueue(ID3D11InfoQueue* queue, DebugMessageCounts& counts, core::Log& log,
                   std::vector<std::string>& texts)
{
    if (queue == nullptr)
    {
        return;
    }
    const UINT64 stored = queue->GetNumStoredMessages();
    for (UINT64 i = 0; i < stored; ++i)
    {
        SIZE_T length = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &length)) || length == 0)
        {
            continue;
        }
        std::vector<std::uint64_t> storage((length + 7) / 8);
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(i, message, &length)))
        {
            continue;
        }
        int severity = 4;
        switch (message->Severity)
        {
        case D3D11_MESSAGE_SEVERITY_CORRUPTION:
            severity = 0;
            break;
        case D3D11_MESSAGE_SEVERITY_ERROR:
            severity = 1;
            break;
        case D3D11_MESSAGE_SEVERITY_WARNING:
            severity = 2;
            break;
        case D3D11_MESSAGE_SEVERITY_INFO:
            severity = 3;
            break;
        default:
            break;
        }
        Tally(counts, log, texts, "D3D11", severity, message->pDescription);
    }
    queue->ClearStoredMessages();
}

void DrainDxgiQueue(IDXGIInfoQueue* queue, DebugMessageCounts& counts, core::Log& log,
                    std::vector<std::string>& texts)
{
    if (queue == nullptr)
    {
        return;
    }
    const UINT64 stored = queue->GetNumStoredMessages(DXGI_DEBUG_DXGI);
    for (UINT64 i = 0; i < stored; ++i)
    {
        SIZE_T length = 0;
        if (FAILED(queue->GetMessage(DXGI_DEBUG_DXGI, i, nullptr, &length)) || length == 0)
        {
            continue;
        }
        std::vector<std::uint64_t> storage((length + 7) / 8);
        auto* message = reinterpret_cast<DXGI_INFO_QUEUE_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(DXGI_DEBUG_DXGI, i, message, &length)))
        {
            continue;
        }
        int severity = 4;
        switch (message->Severity)
        {
        case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_CORRUPTION:
            severity = 0;
            break;
        case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_ERROR:
            severity = 1;
            break;
        case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_WARNING:
            severity = 2;
            break;
        case DXGI_INFO_QUEUE_MESSAGE_SEVERITY_INFO:
            severity = 3;
            break;
        default:
            break;
        }
        Tally(counts, log, texts, "DXGI", severity, message->pDescription);
    }
    queue->ClearStoredMessages(DXGI_DEBUG_DXGI);
}

core::Result<void> CreateDeviceOnAdapter(RenderDeviceNative& n, IDXGIAdapter1* adapter, UINT flags)
{
    const D3D_FEATURE_LEVEL withFl11_1[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    const D3D_FEATURE_LEVEL withoutFl11_1[] = {D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL obtained{};
    HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, withFl11_1,
                                   static_cast<UINT>(std::size(withFl11_1)), D3D11_SDK_VERSION, &n.device, &obtained,
                                   &n.context);
    if (hr == E_INVALIDARG)
    {
        hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, withoutFl11_1,
                               static_cast<UINT>(std::size(withoutFl11_1)), D3D11_SDK_VERSION, &n.device, &obtained,
                               &n.context);
    }
    if (FAILED(hr))
    {
        return HrError("D3D11CreateDevice", hr);
    }
    n.adapter.featureLevel = static_cast<unsigned>(obtained);
    return {};
}
} // namespace

RenderDevice::RenderDevice() : native_(std::make_unique<RenderDeviceNative>()) {}

RenderDevice::~RenderDevice()
{
    NotifyResourcesLost();
    ReleaseGraphicsObjects();
    native_->registry->Detach();
}

std::vector<AdapterInfo> RenderDevice::EnumerateAdapters()
{
    std::vector<AdapterInfo> result;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))))
    {
        return result;
    }
    std::vector<ComPtr<IDXGIAdapter1>> adapters;
    ComPtr<IDXGIFactory6> factory6;
    ComPtr<IDXGIFactory1> factory1;
    if (SUCCEEDED(factory.As(&factory6)))
    {
        for (UINT i = 0;; ++i)
        {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(factory6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                            IID_PPV_ARGS(&adapter))))
            {
                break;
            }
            adapters.push_back(adapter);
        }
    }
    else if (SUCCEEDED(factory.As(&factory1)))
    {
        for (UINT i = 0;; ++i)
        {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(factory1->EnumAdapters1(i, &adapter)))
            {
                break;
            }
            adapters.push_back(adapter);
        }
    }
    for (const ComPtr<IDXGIAdapter1>& adapter : adapters)
    {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)))
        {
            AdapterInfo info{};
            info.description = core::WideToUtf8(desc.Description);
            info.dedicatedVideoMemory = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
            info.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
            result.push_back(std::move(info));
        }
    }
    return result;
}

core::Result<std::unique_ptr<RenderDevice>> RenderDevice::Create(const RenderDeviceDesc& desc, core::Log& log)
{
    if (desc.nativeWindow == nullptr)
    {
        return core::MakeError("RenderDevice::Create requires a native window");
    }
    if (desc.width == 0 || desc.height == 0)
    {
        return core::MakeError("RenderDevice::Create requires a non-zero client size");
    }
    std::unique_ptr<RenderDevice> device(new RenderDevice());
    device->native_->log = &log;
    device->native_->desc = desc;
    device->native_->width = desc.width;
    device->native_->height = desc.height;
    core::Result<void> built = device->Build();
    if (!built)
    {
        return built.GetError();
    }
    return device;
}

core::Result<void> RenderDevice::Build()
{
    RenderDeviceNative& n = *native_;
    const RenderDeviceDesc& desc = n.desc;

    HRESULT hr = CreateDXGIFactory2(desc.enableDebugLayer ? DXGI_CREATE_FACTORY_DEBUG : 0, IID_PPV_ARGS(&n.factory));
    if (FAILED(hr))
    {
        return HrError("CreateDXGIFactory2", hr);
    }

    ComPtr<IDXGIFactory5> factory5;
    if (desc.allowTearing && SUCCEEDED(n.factory.As(&factory5)))
    {
        BOOL allowed = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowed, sizeof(allowed))))
        {
            n.tearing = allowed != FALSE;
        }
    }
    else
    {
        n.tearing = false;
    }
    n.swapChainFlags = n.tearing ? static_cast<std::uint32_t>(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0u;

    std::vector<ComPtr<IDXGIAdapter1>> candidates;
    if (desc.useWarp)
    {
        ComPtr<IDXGIFactory4> factory4;
        ComPtr<IDXGIAdapter1> warp;
        if (SUCCEEDED(n.factory.As(&factory4)) && SUCCEEDED(factory4->EnumWarpAdapter(IID_PPV_ARGS(&warp))))
        {
            candidates.push_back(warp);
        }
    }
    else
    {
        ComPtr<IDXGIFactory6> factory6;
        ComPtr<IDXGIFactory1> factory1;
        if (SUCCEEDED(n.factory.As(&factory6)))
        {
            for (UINT i = 0;; ++i)
            {
                ComPtr<IDXGIAdapter1> adapter;
                if (FAILED(factory6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                IID_PPV_ARGS(&adapter))))
                {
                    break;
                }
                candidates.push_back(adapter);
            }
        }
        else if (SUCCEEDED(n.factory.As(&factory1)))
        {
            for (UINT i = 0;; ++i)
            {
                ComPtr<IDXGIAdapter1> adapter;
                if (FAILED(factory1->EnumAdapters1(i, &adapter)))
                {
                    break;
                }
                candidates.push_back(adapter);
            }
        }
        std::erase_if(candidates,
                      [](const ComPtr<IDXGIAdapter1>& adapter)
                      {
                          DXGI_ADAPTER_DESC1 info{};
                          return FAILED(adapter->GetDesc1(&info)) || (info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
                      });
    }
    if (candidates.empty())
    {
        return core::MakeError(desc.useWarp ? "no WARP adapter available" : "no hardware adapter available");
    }

    if (!desc.useWarp && !desc.preferredAdapter.empty())
    {
        const std::string needle = core::ToLowerAscii(desc.preferredAdapter);
        std::stable_partition(candidates.begin(), candidates.end(),
                              [&](const ComPtr<IDXGIAdapter1>& adapter)
                              {
                                  DXGI_ADAPTER_DESC1 info{};
                                  if (FAILED(adapter->GetDesc1(&info)))
                                  {
                                      return false;
                                  }
                                  const std::string name = core::ToLowerAscii(core::WideToUtf8(info.Description));
                                  return name.find(needle) != std::string::npos;
                              });
    }

    const UINT baseFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const UINT flags = baseFlags | (desc.enableDebugLayer ? D3D11_CREATE_DEVICE_DEBUG : 0u);
    core::Error lastError = core::MakeError("no adapter could create a device");
    ComPtr<IDXGIAdapter1> chosen;
    for (const ComPtr<IDXGIAdapter1>& candidate : candidates)
    {
        core::Result<void> created = CreateDeviceOnAdapter(n, candidate.Get(), flags);
        if (created)
        {
            chosen = candidate;
            break;
        }
        lastError = created.GetError();
        n.device.Reset();
        n.context.Reset();
    }
    if (chosen == nullptr)
    {
        if (desc.enableDebugLayer)
        {
            RenderDeviceNative probe;
            if (CreateDeviceOnAdapter(probe, candidates.front().Get(), baseFlags))
            {
                return core::MakeError(std::format("{}: {}", kDebugLayerMissingText, lastError.message));
            }
        }
        return lastError;
    }

    DXGI_ADAPTER_DESC1 adapterDesc{};
    if (SUCCEEDED(chosen->GetDesc1(&adapterDesc)))
    {
        n.adapter.description = core::WideToUtf8(adapterDesc.Description);
        n.adapter.dedicatedVideoMemory = adapterDesc.DedicatedVideoMemory;
        n.adapter.software = (adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || desc.useWarp;
    }

    if (desc.enableDebugLayer)
    {
        if (SUCCEEDED(n.device.As(&n.d3dInfoQueue)))
        {
            n.d3dInfoQueue->SetMessageCountLimit(1000000);
            n.d3dInfoQueue->ClearStoredMessages();
        }
        if (SUCCEEDED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&n.dxgiInfoQueue))))
        {
            n.dxgiInfoQueue->SetMessageCountLimit(DXGI_DEBUG_DXGI, 1000000);
            n.dxgiInfoQueue->ClearStoredMessages(DXGI_DEBUG_DXGI);
        }
    }

    DXGI_SWAP_CHAIN_DESC1 swapDesc{};
    swapDesc.Width = n.width;
    swapDesc.Height = n.height;
    swapDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    swapDesc.SampleDesc.Count = 1;
    swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapDesc.BufferCount = 2;
    swapDesc.Scaling = DXGI_SCALING_STRETCH;
    swapDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    swapDesc.Flags = n.swapChainFlags;
    HWND window = static_cast<HWND>(desc.nativeWindow);
    hr = n.factory->CreateSwapChainForHwnd(n.device.Get(), window, &swapDesc, nullptr, nullptr, &n.swapChain);
    if (FAILED(hr))
    {
        return HrError("IDXGIFactory2::CreateSwapChainForHwnd", hr);
    }
    hr = n.factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    if (FAILED(hr))
    {
        return HrError("IDXGIFactory2::MakeWindowAssociation", hr);
    }

    ComPtr<ID3D11Texture2D> backBuffer;
    hr = n.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
    {
        return HrError("IDXGISwapChain1::GetBuffer", hr);
    }
    hr = n.device->CreateRenderTargetView(backBuffer.Get(), nullptr, &n.backBufferView);
    if (FAILED(hr))
    {
        return HrError("ID3D11Device::CreateRenderTargetView", hr);
    }
    D3D11_TEXTURE2D_DESC textureDesc{};
    backBuffer->GetDesc(&textureDesc);
    n.width = textureDesc.Width;
    n.height = textureDesc.Height;
    n.lost = false;
    return {};
}

void RenderDevice::ReleaseGraphicsObjects() noexcept
{
    RenderDeviceNative& n = *native_;
    if (n.context != nullptr)
    {
        n.context->OMSetRenderTargets(0, nullptr, nullptr);
        n.context->ClearState();
        n.context->Flush();
    }
    n.backBufferView.Reset();
    n.swapChain.Reset();
    if (n.context != nullptr)
    {
        n.context->Flush();
    }
    n.d3dInfoQueue.Reset();
    n.dxgiInfoQueue.Reset();
    n.context.Reset();
    n.device.Reset();
    n.factory.Reset();
}

void RenderDevice::NotifyResourcesLost() noexcept
{
    native_->registry->NotifyLost();
}

void RenderDevice::MarkLost(long result, const char* where)
{
    RenderDeviceNative& n = *native_;
    n.lost = true;
    HRESULT reason = S_OK;
    if (n.device != nullptr)
    {
        reason = n.device->GetDeviceRemovedReason();
    }
    n.log->Write(core::LogLevel::Error, "render",
                 std::format("device lost in {} (HRESULT 0x{:08X}, removed reason 0x{:08X})", where,
                             static_cast<unsigned>(result), static_cast<unsigned>(reason)));
}

const AdapterInfo& RenderDevice::Adapter() const noexcept
{
    return native_->adapter;
}

std::uint32_t RenderDevice::BackBufferWidth() const noexcept
{
    return native_->width;
}

std::uint32_t RenderDevice::BackBufferHeight() const noexcept
{
    return native_->height;
}

bool RenderDevice::TearingSupported() const noexcept
{
    return native_->tearing;
}

std::uint32_t RenderDevice::DeviceEpoch() const noexcept
{
    return native_->epoch;
}

bool RenderDevice::IsDeviceLost() const noexcept
{
    return native_->lost;
}

void RenderDevice::SimulateDeviceLost() noexcept
{
    native_->lost = true;
}

core::Result<void> RenderDevice::Resize(std::uint32_t width, std::uint32_t height)
{
    RenderDeviceNative& n = *native_;
    if (width == 0 || height == 0)
    {
        return {};
    }
    if (n.lost || n.swapChain == nullptr)
    {
        return core::MakeError("Resize on a lost device");
    }
    if (width == n.width && height == n.height)
    {
        return {};
    }

    n.context->OMSetRenderTargets(0, nullptr, nullptr);
    n.backBufferView.Reset();
    n.context->Flush();
    HRESULT hr = n.swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, n.swapChainFlags);
    if (FAILED(hr))
    {
        if (IsDeviceLostResult(hr))
        {
            MarkLost(hr, "ResizeBuffers");
        }
        return HrError("IDXGISwapChain1::ResizeBuffers", hr);
    }

    ComPtr<ID3D11Texture2D> backBuffer;
    hr = n.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
    {
        return HrError("IDXGISwapChain1::GetBuffer", hr);
    }
    hr = n.device->CreateRenderTargetView(backBuffer.Get(), nullptr, &n.backBufferView);
    if (FAILED(hr))
    {
        return HrError("ID3D11Device::CreateRenderTargetView", hr);
    }
    D3D11_TEXTURE2D_DESC textureDesc{};
    backBuffer->GetDesc(&textureDesc);
    n.width = textureDesc.Width;
    n.height = textureDesc.Height;
    return {};
}

core::Result<void> RenderDevice::Recreate()
{
    RenderDeviceNative& n = *native_;
    NotifyResourcesLost();
    ReleaseGraphicsObjects();
    core::Result<void> built = Build();
    if (!built)
    {
        n.lost = true;
        return built;
    }
    ++n.epoch;
    n.log->Write(core::LogLevel::Info, "render",
                 std::format("device recreated (epoch {}) on '{}'", n.epoch, n.adapter.description));
    for (IDeviceResource* resource : n.registry->Snapshot())
    {
        if (!resource->OnDeviceRestored(*this))
        {
            n.lost = true;
            return core::MakeError("a device resource failed to restore after device recreation");
        }
    }
    return {};
}

void RenderDevice::RegisterResource(IDeviceResource* resource)
{
    native_->registry->Register(resource);
}

void RenderDevice::UnregisterResource(IDeviceResource* resource) noexcept
{
    native_->registry->Unregister(resource);
}

std::shared_ptr<DeviceResourceRegistry> RenderDevice::Registry() const noexcept
{
    return native_->registry;
}

void RenderDevice::BeginFrame(const float clearColor[4])
{
    RenderDeviceNative& n = *native_;
    if (n.lost || n.backBufferView == nullptr)
    {
        return;
    }
    ID3D11RenderTargetView* view = n.backBufferView.Get();
    n.context->OMSetRenderTargets(1, &view, nullptr);
    n.context->ClearRenderTargetView(view, clearColor);
    const D3D11_VIEWPORT viewport = {0.0f, 0.0f, static_cast<float>(n.width), static_cast<float>(n.height), 0.0f, 1.0f};
    n.context->RSSetViewports(1, &viewport);
}

RenderDevice::PresentResult RenderDevice::Present(bool vsync)
{
    RenderDeviceNative& n = *native_;
    if (n.lost || n.swapChain == nullptr)
    {
        return PresentResult::DeviceLost;
    }
    const UINT flags = (!vsync && n.tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    const HRESULT hr = n.swapChain->Present(vsync ? 1 : 0, flags);
    if (hr == DXGI_STATUS_OCCLUDED)
    {
        return PresentResult::Occluded;
    }
    if (IsDeviceLostResult(hr))
    {
        MarkLost(hr, "Present");
        return PresentResult::DeviceLost;
    }
    if (FAILED(hr))
    {
        MarkLost(hr, "Present (unexpected failure)");
        return PresentResult::DeviceLost;
    }
    return PresentResult::Ok;
}

DebugMessageCounts RenderDevice::DrainDebugMessages()
{
    RenderDeviceNative& n = *native_;
    DebugMessageCounts counts;
    DrainD3dQueue(n.d3dInfoQueue.Get(), counts, *n.log, n.debugTexts);
    DrainDxgiQueue(n.dxgiInfoQueue.Get(), counts, *n.log, n.debugTexts);
    return counts;
}

const std::vector<std::string>& RenderDevice::DebugMessageTexts() const noexcept
{
    return native_->debugTexts;
}

core::Result<std::vector<std::uint8_t>> RenderDevice::CaptureBackBufferRgba(std::uint32_t& outWidth,
                                                                            std::uint32_t& outHeight)
{
    RenderDeviceNative& n = *native_;
    if (n.lost || n.swapChain == nullptr)
    {
        return core::MakeError("CaptureBackBufferRgba on a lost device");
    }
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = n.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
    {
        return HrError("IDXGISwapChain1::GetBuffer", hr);
    }
    D3D11_TEXTURE2D_DESC textureDesc{};
    backBuffer->GetDesc(&textureDesc);
    textureDesc.Usage = D3D11_USAGE_STAGING;
    textureDesc.BindFlags = 0;
    textureDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    textureDesc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    hr = n.device->CreateTexture2D(&textureDesc, nullptr, &staging);
    if (FAILED(hr))
    {
        return HrError("ID3D11Device::CreateTexture2D (staging)", hr);
    }
    n.context->CopyResource(staging.Get(), backBuffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = n.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr))
    {
        return HrError("ID3D11DeviceContext::Map (staging)", hr);
    }
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(textureDesc.Width) * textureDesc.Height * 4);
    for (UINT y = 0; y < textureDesc.Height; ++y)
    {
        const auto* source = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
        std::uint8_t* target = pixels.data() + static_cast<std::size_t>(y) * textureDesc.Width * 4;
        for (UINT x = 0; x < textureDesc.Width; ++x)
        {
            target[x * 4 + 0] = source[x * 4 + 2];
            target[x * 4 + 1] = source[x * 4 + 1];
            target[x * 4 + 2] = source[x * 4 + 0];
            target[x * 4 + 3] = source[x * 4 + 3];
        }
    }
    n.context->Unmap(staging.Get(), 0);
    outWidth = textureDesc.Width;
    outHeight = textureDesc.Height;
    return pixels;
}

std::uint32_t ReportLiveGraphicsObjects(core::Log& log)
{
    ComPtr<IDXGIDebug1> debug;
    ComPtr<IDXGIInfoQueue> queue;
    if (FAILED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&debug))) ||
        FAILED(DXGIGetDebugInterface1(0, IID_PPV_ARGS(&queue))))
    {
        return 0;
    }
    queue->ClearStoredMessages(DXGI_DEBUG_ALL);
    if (FAILED(debug->ReportLiveObjects(DXGI_DEBUG_ALL, static_cast<DXGI_DEBUG_RLO_FLAGS>(DXGI_DEBUG_RLO_ALL))))
    {
        return 0;
    }

    std::uint32_t live = 0;
    const UINT64 stored = queue->GetNumStoredMessages(DXGI_DEBUG_ALL);
    for (UINT64 i = 0; i < stored; ++i)
    {
        SIZE_T length = 0;
        if (FAILED(queue->GetMessage(DXGI_DEBUG_ALL, i, nullptr, &length)) || length == 0)
        {
            continue;
        }
        std::vector<std::uint64_t> storage((length + 7) / 8);
        auto* message = reinterpret_cast<DXGI_INFO_QUEUE_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(DXGI_DEBUG_ALL, i, message, &length)))
        {
            continue;
        }
        const std::string_view text(message->pDescription);
        log.Write(core::LogLevel::Debug, "d3d-live", text);
        const std::size_t first = text.find_first_not_of(" \t");
        if (first != std::string_view::npos && text.substr(first).starts_with("Live ") &&
            text.find(" at 0x") != std::string_view::npos)
        {
            ++live;
        }
    }
    queue->ClearStoredMessages(DXGI_DEBUG_ALL);
    if (live != 0)
    {
        log.Write(core::LogLevel::Error, "render", std::format("{} live graphics objects at exit", live));
    }
    return live;
}
} // namespace synaptix::render
