#include "render/SceneTarget.h"

#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include "renderer/D3D11Resources.h"
#include "renderer/D3D11StateCache.h"

#include <algorithm>
#include <cmath>

namespace synaptix::render
{
namespace sr = Synaptix::Renderer;

struct SceneTarget::Gpu
{
    std::shared_ptr<sr::GpuSurface> color;
    std::shared_ptr<sr::GpuSurface> depth;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader;
    sr::D3D11StateCache states;
};

SceneTarget::SceneTarget(RenderDevice& device, double scale)
    : device_(device), scale_(ClampScale(scale)), registry_(device.Registry())
{
    registry_->Register(this);
}

SceneTarget::~SceneTarget()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

double SceneTarget::ClampScale(double scale) noexcept
{
    if (!(scale == scale))
    {
        return 1.0;
    }
    return std::clamp(scale, 0.5, 1.0);
}

std::uint32_t SceneTarget::ScaledSize(std::uint32_t backBufferSize, double scale) noexcept
{
    const double scaled = std::round(static_cast<double>(backBufferSize) * ClampScale(scale));
    return std::max<std::uint32_t>(1, static_cast<std::uint32_t>(scaled));
}

core::Result<void> SceneTarget::Initialize()
{
    gpu_ = std::make_unique<Gpu>();
    ID3D11Device* device = NativeDevice(device_);

    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> vs = CompileShader(kBuiltinHlsl, "VsFullscreen", "vs_5_0");
    if (!vs)
    {
        return vs.GetError();
    }
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> ps = CompileShader(kBuiltinHlsl, "PsBlit", "ps_5_0");
    if (!ps)
    {
        return ps.GetError();
    }
    const Microsoft::WRL::ComPtr<ID3DBlob>& vsBlob = vs.Value();
    const Microsoft::WRL::ComPtr<ID3DBlob>& psBlob = ps.Value();
    HRESULT hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr,
                                            &gpu_->vertexShader);
    if (FAILED(hr))
    {
        return core::MakeError("ID3D11Device::CreateVertexShader (blit) failed");
    }
    hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &gpu_->pixelShader);
    if (FAILED(hr))
    {
        return core::MakeError("ID3D11Device::CreatePixelShader (blit) failed");
    }
    gpu_->states.Init(device);
    return {};
}

bool SceneTarget::EnsureSurfaces()
{
    if (gpu_ == nullptr)
    {
        return false;
    }
    const std::uint32_t width = ScaledSize(device_.BackBufferWidth(), scale_);
    const std::uint32_t height = ScaledSize(device_.BackBufferHeight(), scale_);
    if (gpu_->color != nullptr && gpu_->depth != nullptr && width == width_ && height == height_)
    {
        return true;
    }
    ID3D11DeviceContext* context = NativeContext(device_);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    gpu_->color.reset();
    gpu_->depth.reset();
    ID3D11Device* device = NativeDevice(device_);
    gpu_->color = sr::GpuSurface::CreateRenderTarget(device, width, height, sr::PixelFormat::B8G8R8A8_UNORM);
    gpu_->depth = sr::GpuSurface::CreateDepthStencil(device, width, height, sr::PixelFormat::D24_UNORM_S8_UINT);
    if (gpu_->color == nullptr || gpu_->depth == nullptr)
    {
        gpu_->color.reset();
        gpu_->depth.reset();
        return false;
    }
    width_ = width;
    height_ = height;
    return true;
}

bool SceneTarget::Begin(const float clearColor[4])
{
    if (device_.IsDeviceLost() || !EnsureSurfaces())
    {
        return false;
    }
    ID3D11DeviceContext* context = NativeContext(device_);
    ID3D11RenderTargetView* rtv = gpu_->color->RTV();
    context->OMSetRenderTargets(1, &rtv, gpu_->depth->DSV());
    context->ClearRenderTargetView(rtv, clearColor);
    context->ClearDepthStencilView(gpu_->depth->DSV(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    const D3D11_VIEWPORT viewport = {0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f};
    context->RSSetViewports(1, &viewport);
    return true;
}

void SceneTarget::ResolveToBackBuffer()
{
    if (device_.IsDeviceLost() || gpu_ == nullptr || gpu_->color == nullptr)
    {
        return;
    }
    ID3D11DeviceContext* context = NativeContext(device_);
    ID3D11ShaderResourceView* srv = gpu_->color->GetOrCreateSRV(NativeDevice(device_));
    ID3D11RenderTargetView* backBuffer = BackBufferView(device_);
    if (srv == nullptr || backBuffer == nullptr)
    {
        return;
    }

    context->OMSetRenderTargets(1, &backBuffer, nullptr);
    const D3D11_VIEWPORT viewport = {0.0f,
                                     0.0f,
                                     static_cast<float>(device_.BackBufferWidth()),
                                     static_cast<float>(device_.BackBufferHeight()),
                                     0.0f,
                                     1.0f};
    context->RSSetViewports(1, &viewport);

    sr::RasterStateDesc raster;
    raster.cullMode = sr::CullMode::None;
    sr::DepthStencilStateDesc depth;
    depth.depthEnable = false;
    depth.depthWriteEnable = false;
    const sr::BlendStateDesc blend;
    sr::SamplerStateDesc sampler;
    sampler.addressU = sr::TextureAddress::Clamp;
    sampler.addressV = sr::TextureAddress::Clamp;
    sampler.addressW = sr::TextureAddress::Clamp;
    sampler.magFilter = sr::TextureFilter::Linear;
    sampler.minFilter = sr::TextureFilter::Linear;
    gpu_->states.ApplyRasterState(context, raster);
    gpu_->states.ApplyDepthStencilState(context, depth);
    gpu_->states.ApplyBlendState(context, blend);
    gpu_->states.ApplySamplerStates(context, 0, 1, &sampler, 0x1u);

    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(gpu_->vertexShader.Get(), nullptr, 0);
    context->PSSetShader(gpu_->pixelShader.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, &srv);
    context->Draw(3, 0);
    ID3D11ShaderResourceView* noView = nullptr;
    context->PSSetShaderResources(0, 1, &noView);
}

void SceneTarget::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        gpu_->states.Shutdown();
    }
    gpu_.reset();
    width_ = 0;
    height_ = 0;
}

bool SceneTarget::OnDeviceRestored(RenderDevice&)
{
    return Initialize().Ok();
}
} // namespace synaptix::render
