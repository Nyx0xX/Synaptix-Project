#include "render/PresentDiagnostics.h"

#include "core/Clock.h"
#include "core/Text.h"
#include "render/RenderDeviceNative.h"

#include <windows.h>

#include <dwmapi.h>

#include <format>

namespace synaptix::render
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr std::uint32_t kPresentSamples = 120;
constexpr std::uint32_t kSyncSamples = 30;

std::string AdapterName(IDXGIAdapter* adapter)
{
    DXGI_ADAPTER_DESC desc{};
    if (adapter != nullptr && SUCCEEDED(adapter->GetDesc(&desc)))
    {
        return core::WideToUtf8(desc.Description);
    }
    return "unknown";
}

std::string JsonEscape(const std::string& text)
{
    std::string result;
    for (const char c : text)
    {
        if (c == '"' || c == '\\')
        {
            result += '\\';
        }
        result += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return result;
}
} // namespace

PresentSyncDiagnostics MeasurePresentSync(RenderDevice& device, bool full)
{
    PresentSyncDiagnostics result;
    result.full = full;
    RenderDeviceNative& native = device.Native();
    if (native.swapChain == nullptr)
    {
        return result;
    }

    ComPtr<IDXGIOutput> output;
    if (SUCCEEDED(native.swapChain->GetContainingOutput(&output)) && output != nullptr)
    {
        result.outputAvailable = true;
        DXGI_OUTPUT_DESC outputDesc{};
        if (SUCCEEDED(output->GetDesc(&outputDesc)))
        {
            result.outputDeviceName = core::WideToUtf8(outputDesc.DeviceName);
            const RECT& r = outputDesc.DesktopCoordinates;
            result.desktopRect = std::format("{},{} {}x{}", r.left, r.top, r.right - r.left, r.bottom - r.top);
            result.attachedToDesktop = outputDesc.AttachedToDesktop != FALSE;

            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (EnumDisplaySettingsW(outputDesc.DeviceName, ENUM_CURRENT_SETTINGS, &mode))
            {
                result.refreshHz = static_cast<double>(mode.dmDisplayFrequency);
            }
        }
        ComPtr<IDXGIAdapter> outputAdapter;
        if (SUCCEEDED(output->GetParent(IID_PPV_ARGS(&outputAdapter))))
        {
            result.outputAdapter = AdapterName(outputAdapter.Get());
            ComPtr<IDXGIDevice> dxgiDevice;
            ComPtr<IDXGIAdapter> deviceAdapter;
            if (SUCCEEDED(native.device.As(&dxgiDevice)) && SUCCEEDED(dxgiDevice->GetAdapter(&deviceAdapter)))
            {
                result.deviceAdapter = AdapterName(deviceAdapter.Get());
                DXGI_ADAPTER_DESC a{};
                DXGI_ADAPTER_DESC b{};
                if (SUCCEEDED(outputAdapter->GetDesc(&a)) && SUCCEEDED(deviceAdapter->GetDesc(&b)))
                {
                    result.sameAdapter = a.AdapterLuid.HighPart == b.AdapterLuid.HighPart &&
                                         a.AdapterLuid.LowPart == b.AdapterLuid.LowPart;
                }
            }
        }
    }

    if (full)
    {
        BOOL composition = FALSE;
        result.dwmCompositionEnabled = SUCCEEDED(DwmIsCompositionEnabled(&composition)) && composition != FALSE;

        std::uint64_t start = core::Clock::NowNanoseconds();
        for (std::uint32_t i = 0; i < kSyncSamples; ++i)
        {
            DwmFlush();
        }
        result.dwmFlushAverageMs = static_cast<double>(core::Clock::NowNanoseconds() - start) * 1e-6 / kSyncSamples;

        if (output != nullptr)
        {
            start = core::Clock::NowNanoseconds();
            HRESULT hr = S_OK;
            for (std::uint32_t i = 0; i < kSyncSamples && SUCCEEDED(hr); ++i)
            {
                hr = output->WaitForVBlank();
            }
            result.waitForVBlankResult = hr;
            if (SUCCEEDED(hr))
            {
                result.waitForVBlankAverageMs =
                    static_cast<double>(core::Clock::NowNanoseconds() - start) * 1e-6 / kSyncSamples;
            }
        }
        DXGI_FRAME_STATISTICS statistics{};
        result.frameStatisticsResult = native.swapChain->GetFrameStatistics(&statistics);
    }

    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    device.BeginFrame(clear);
    const RenderDevice::PresentResult first = device.Present(true);
    if (first == RenderDevice::PresentResult::DeviceLost)
    {
        return result;
    }
    const std::uint64_t start = core::Clock::NowNanoseconds();
    std::uint32_t samples = 0;
    for (std::uint32_t i = 0; i < kPresentSamples; ++i)
    {
        device.BeginFrame(clear);
        if (device.Present(true) == RenderDevice::PresentResult::DeviceLost)
        {
            break;
        }
        ++samples;
    }
    if (samples != 0)
    {
        result.presentSamples = samples;
        result.presentAverageMs = static_cast<double>(core::Clock::NowNanoseconds() - start) * 1e-6 / samples;
    }
    return result;
}

std::string PresentSyncToJson(const PresentSyncDiagnostics& d, int indent)
{
    const std::string pad(static_cast<std::size_t>(indent), ' ');
    const std::string inner = pad + "  ";
    std::string json = "{\n";
    json += std::format("{}\"outputAvailable\": {},\n", inner, d.outputAvailable ? "true" : "false");
    json += std::format("{}\"outputDeviceName\": \"{}\",\n", inner, JsonEscape(d.outputDeviceName));
    json += std::format("{}\"desktopRect\": \"{}\",\n", inner, d.desktopRect);
    json += std::format("{}\"attachedToDesktop\": {},\n", inner, d.attachedToDesktop ? "true" : "false");
    json += std::format("{}\"outputAdapter\": \"{}\",\n", inner, JsonEscape(d.outputAdapter));
    json += std::format("{}\"deviceAdapter\": \"{}\",\n", inner, JsonEscape(d.deviceAdapter));
    json += std::format("{}\"outputAdapterIsDeviceAdapter\": {},\n", inner, d.sameAdapter ? "true" : "false");
    json += std::format("{}\"monitorRefreshHz\": {:.1f},\n", inner, d.refreshHz);
    json += std::format("{}\"measuredFull\": {},\n", inner, d.full ? "true" : "false");
    json += std::format("{}\"dwmCompositionEnabled\": {},\n", inner, d.dwmCompositionEnabled ? "true" : "false");
    json += std::format("{}\"dwmFlushAverageMs\": {:.3f},\n", inner, d.dwmFlushAverageMs);
    json += std::format("{}\"waitForVBlankAverageMs\": {:.3f},\n", inner, d.waitForVBlankAverageMs);
    json += std::format("{}\"waitForVBlankHresult\": \"0x{:08X}\",\n", inner, static_cast<unsigned>(d.waitForVBlankResult));
    json += std::format("{}\"getFrameStatisticsHresult\": \"0x{:08X}\",\n", inner,
                        static_cast<unsigned>(d.frameStatisticsResult));
    json += std::format("{}\"presentAverageMs\": {:.3f},\n", inner, d.presentAverageMs);
    json += std::format("{}\"presentSamples\": {}\n", inner, d.presentSamples);
    json += pad + "}";
    return json;
}
} // namespace synaptix::render
