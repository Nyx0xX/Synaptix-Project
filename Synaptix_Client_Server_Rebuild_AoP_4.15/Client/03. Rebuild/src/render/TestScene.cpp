#include "render/TestScene.h"

#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include "renderer/D3D11Resources.h"
#include "renderer/D3D11StateCache.h"

#include <cmath>
#include <cstring>

namespace synaptix::render
{
namespace sr = Synaptix::Renderer;

namespace
{
struct Vertex
{
    float x, y, z;
    float r, g, b, a;
};

constexpr std::uint32_t kVertexCount = 3;
constexpr std::uint32_t kVertexBytes = kVertexCount * sizeof(Vertex);
} // namespace

struct TestScene::Gpu
{
    Microsoft::WRL::ComPtr<ID3D11VertexShader> backgroundVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> backgroundPs;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> triangleVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> trianglePs;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> triangleLayout;
    std::shared_ptr<sr::GpuBuffer> vertexBuffer;
    sr::D3D11StateCache states;
};

TestScene::TestScene(RenderDevice& device) : device_(device), registry_(device.Registry())
{
    registry_->Register(this);
}

TestScene::~TestScene()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

core::Result<void> TestScene::Initialize()
{
    gpu_ = std::make_unique<Gpu>();
    ID3D11Device* device = NativeDevice(device_);

    const auto compile = [](const char* entry, const char* target)
    { return CompileShader(kBuiltinHlsl, entry, target); };
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> backgroundVs = compile("VsFullscreen", "vs_5_0");
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> backgroundPs = compile("PsChecker", "ps_5_0");
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> triangleVs = compile("VsTriangle", "vs_5_0");
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> trianglePs = compile("PsTriangle", "ps_5_0");
    for (const auto* result : {&backgroundVs, &backgroundPs, &triangleVs, &trianglePs})
    {
        if (!*result)
        {
            return result->GetError();
        }
    }

    const auto& bgVs = backgroundVs.Value();
    const auto& bgPs = backgroundPs.Value();
    const auto& triVs = triangleVs.Value();
    const auto& triPs = trianglePs.Value();
    if (FAILED(device->CreateVertexShader(bgVs->GetBufferPointer(), bgVs->GetBufferSize(), nullptr,
                                          &gpu_->backgroundVs)) ||
        FAILED(device->CreatePixelShader(bgPs->GetBufferPointer(), bgPs->GetBufferSize(), nullptr,
                                         &gpu_->backgroundPs)) ||
        FAILED(device->CreateVertexShader(triVs->GetBufferPointer(), triVs->GetBufferSize(), nullptr,
                                          &gpu_->triangleVs)) ||
        FAILED(device->CreatePixelShader(triPs->GetBufferPointer(), triPs->GetBufferSize(), nullptr,
                                         &gpu_->trianglePs)))
    {
        return core::MakeError("TestScene: shader creation failed");
    }

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)), triVs->GetBufferPointer(),
                                         triVs->GetBufferSize(), &gpu_->triangleLayout)))
    {
        return core::MakeError("TestScene: input layout creation failed");
    }

    gpu_->vertexBuffer = sr::GpuBuffer::Create(device, sr::BufferBind::Vertex, sr::BufferUsage::Dynamic, kVertexBytes);
    if (gpu_->vertexBuffer == nullptr)
    {
        return core::MakeError("TestScene: vertex buffer creation failed");
    }
    gpu_->states.Init(device);
    return {};
}

void TestScene::Draw(const SceneTarget& target, double timeSeconds)
{
    if (gpu_ == nullptr || device_.IsDeviceLost())
    {
        return;
    }
    ID3D11DeviceContext* context = NativeContext(device_);

    sr::RasterStateDesc raster;
    raster.cullMode = sr::CullMode::None;
    sr::DepthStencilStateDesc depth;
    depth.depthEnable = false;
    depth.depthWriteEnable = false;
    const sr::BlendStateDesc blend;
    gpu_->states.ApplyRasterState(context, raster);
    gpu_->states.ApplyDepthStencilState(context, depth);
    gpu_->states.ApplyBlendState(context, blend);

    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(gpu_->backgroundVs.Get(), nullptr, 0);
    context->PSSetShader(gpu_->backgroundPs.Get(), nullptr, 0);
    context->Draw(3, 0);

    const float aspect = target.Height() != 0 ? static_cast<float>(target.Width()) / static_cast<float>(target.Height())
                                              : 1.0f;
    const float angle = static_cast<float>(timeSeconds);
    const float radius = 0.6f;
    Vertex vertices[kVertexCount];
    for (std::uint32_t i = 0; i < kVertexCount; ++i)
    {
        const float theta = angle + static_cast<float>(i) * 2.0943951f;
        vertices[i].x = radius * std::cos(theta) / aspect;
        vertices[i].y = radius * std::sin(theta);
        vertices[i].z = 0.5f;
        vertices[i].r = i == 0 ? 1.0f : 0.1f;
        vertices[i].g = i == 1 ? 1.0f : 0.1f;
        vertices[i].b = i == 2 ? 1.0f : 0.1f;
        vertices[i].a = 1.0f;
    }
    void* mapped = nullptr;
    if (!gpu_->vertexBuffer->Lock(context, 0, kVertexBytes, sr::BufferLockMode::WriteDiscard, &mapped))
    {
        return;
    }
    std::memcpy(mapped, vertices, sizeof(vertices));
    gpu_->vertexBuffer->Unlock(context);

    ID3D11Buffer* buffer = gpu_->vertexBuffer->NativeBuffer();
    const UINT stride = sizeof(Vertex);
    const UINT offset = 0;
    context->IASetInputLayout(gpu_->triangleLayout.Get());
    context->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
    context->VSSetShader(gpu_->triangleVs.Get(), nullptr, 0);
    context->PSSetShader(gpu_->trianglePs.Get(), nullptr, 0);
    context->Draw(kVertexCount, 0);

    ID3D11Buffer* noBuffer = nullptr;
    const UINT zero = 0;
    context->IASetVertexBuffers(0, 1, &noBuffer, &zero, &zero);
}

void TestScene::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        if (gpu_->vertexBuffer != nullptr)
        {
            gpu_->vertexBuffer->ReleaseDeviceResources();
        }
        gpu_->states.Shutdown();
    }
    gpu_.reset();
}

bool TestScene::OnDeviceRestored(RenderDevice&)
{
    return Initialize().Ok();
}
} // namespace synaptix::render
