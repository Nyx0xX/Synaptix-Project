#pragma once

#include "render/RenderDevice.h"

#include <d3d11.h>
#include <dxgi1_6.h>
#include <dxgidebug.h>
#include <wrl/client.h>

namespace synaptix::render
{
struct RenderDeviceNative
{
    core::Log* log = nullptr;
    RenderDeviceDesc desc;
    AdapterInfo adapter;

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> backBufferView;
    Microsoft::WRL::ComPtr<ID3D11InfoQueue> d3dInfoQueue;
    Microsoft::WRL::ComPtr<IDXGIInfoQueue> dxgiInfoQueue;

    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t swapChainFlags = 0;
    std::uint32_t epoch = 0;
    bool tearing = false;
    bool lost = false;

    std::shared_ptr<DeviceResourceRegistry> registry = std::make_shared<DeviceResourceRegistry>();
    std::vector<std::string> debugTexts;
};

[[nodiscard]] inline ID3D11Device* NativeDevice(RenderDevice& device) noexcept
{
    return device.Native().device.Get();
}

[[nodiscard]] inline ID3D11DeviceContext* NativeContext(RenderDevice& device) noexcept
{
    return device.Native().context.Get();
}

[[nodiscard]] inline ID3D11RenderTargetView* BackBufferView(RenderDevice& device) noexcept
{
    return device.Native().backBufferView.Get();
}
} // namespace synaptix::render
