#include "render/InstancedProxyRenderer.h"

#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include "renderer/D3D11StateCache.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace synaptix::render
{
namespace sr = Synaptix::Renderer;

namespace
{
constexpr std::uint32_t kInitialInstanceCapacity = 1024;

constexpr std::string_view kProxyHlsl = R"hlsl(
cbuffer FrameConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 lightDirection;
};

struct VsIn
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 placement : INSTANCE0;
    float yaw : INSTANCE1;
    float4 color : INSTANCE2;
};

struct VsOut
{
    float4 position : SV_Position;
    float3 color : COLOR0;
};

VsOut VsProxy(VsIn input)
{
    float s = sin(input.yaw);
    float c = cos(input.yaw);
    float3 local = float3(input.position.x * c + input.position.z * s, input.position.y,
                          -input.position.x * s + input.position.z * c);
    float3 normal = float3(input.normal.x * c + input.normal.z * s, input.normal.y,
                           -input.normal.x * s + input.normal.z * c);
    float3 world = local * input.placement.w + input.placement.xyz;
    VsOut output;
    output.position = mul(float4(world, 1.0), viewProjection);
    float light = saturate(dot(normalize(normal), -lightDirection.xyz)) * 0.7 + 0.3;
    output.color = input.color.rgb * light;
    return output;
}

float4 PsProxy(VsOut input) : SV_Target
{
    return float4(input.color, 1.0);
}
)hlsl";

struct BoxVertex
{
    float px, py, pz;
    float nx, ny, nz;
};

struct Face
{
    float n[3];
    float u[3];
    float v[3];
};

constexpr std::array<Face, 6> kFaces = {{
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
    {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},
    {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
    {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
    {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
}};

struct FrameConstants
{
    float viewProjection[16];
    float lightDirection[4];
};
} // namespace

struct InstancedProxyRenderer::Gpu
{
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
    Microsoft::WRL::ComPtr<ID3D11Buffer> boxVertices;
    Microsoft::WRL::ComPtr<ID3D11Buffer> boxIndices;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
    Microsoft::WRL::ComPtr<ID3D11Buffer> instances;
    sr::D3D11StateCache states;
};

InstancedProxyRenderer::InstancedProxyRenderer() = default;

InstancedProxyRenderer::~InstancedProxyRenderer()
{
    if (registry_ != nullptr)
    {
        registry_->Unregister(this);
    }
    OnDeviceLost();
}

core::Result<void> InstancedProxyRenderer::Initialize(RenderDevice& device)
{
    device_ = &device;
    if (registry_ == nullptr)
    {
        registry_ = device.Registry();
        registry_->Register(this);
    }
    return CreateGpu();
}

core::Result<void> InstancedProxyRenderer::CreateGpu()
{
    gpu_ = std::make_unique<Gpu>();
    instanceCapacity_ = 0;
    ID3D11Device* device = NativeDevice(*device_);

    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> vs = CompileShader(kProxyHlsl, "VsProxy", "vs_5_0");
    if (!vs)
    {
        return vs.GetError();
    }
    core::Result<Microsoft::WRL::ComPtr<ID3DBlob>> ps = CompileShader(kProxyHlsl, "PsProxy", "ps_5_0");
    if (!ps)
    {
        return ps.GetError();
    }
    const auto& vsBlob = vs.Value();
    const auto& psBlob = ps.Value();
    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr,
                                          &gpu_->vertexShader)) ||
        FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr,
                                         &gpu_->pixelShader)))
    {
        return core::MakeError("InstancedProxyRenderer: shader creation failed");
    }

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"INSTANCE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 1, DXGI_FORMAT_R32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE", 2, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 20, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)), vsBlob->GetBufferPointer(),
                                         vsBlob->GetBufferSize(), &gpu_->inputLayout)))
    {
        return core::MakeError("InstancedProxyRenderer: input layout creation failed");
    }

    std::array<BoxVertex, 24> vertices{};
    std::array<std::uint16_t, 36> indices{};
    for (std::size_t f = 0; f < kFaces.size(); ++f)
    {
        const Face& face = kFaces[f];
        const float signs[4][2] = {{-0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, -0.5f}};
        for (std::size_t c = 0; c < 4; ++c)
        {
            BoxVertex& vertex = vertices[f * 4 + c];
            vertex.px = face.n[0] * 0.5f + face.u[0] * signs[c][0] + face.v[0] * signs[c][1];
            vertex.py = face.n[1] * 0.5f + face.u[1] * signs[c][0] + face.v[1] * signs[c][1];
            vertex.pz = face.n[2] * 0.5f + face.u[2] * signs[c][0] + face.v[2] * signs[c][1];
            vertex.nx = face.n[0];
            vertex.ny = face.n[1];
            vertex.nz = face.n[2];
        }
        const auto base = static_cast<std::uint16_t>(f * 4);
        const std::uint16_t order[6] = {0, 2, 1, 0, 3, 2};
        for (std::size_t i = 0; i < 6; ++i)
        {
            indices[f * 6 + i] = static_cast<std::uint16_t>(base + order[i]);
        }
    }

    D3D11_BUFFER_DESC desc{};
    D3D11_SUBRESOURCE_DATA data{};
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.ByteWidth = static_cast<UINT>(sizeof(vertices));
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    data.pSysMem = vertices.data();
    if (FAILED(device->CreateBuffer(&desc, &data, &gpu_->boxVertices)))
    {
        return core::MakeError("InstancedProxyRenderer: box vertex buffer creation failed");
    }
    desc.ByteWidth = static_cast<UINT>(sizeof(indices));
    desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    data.pSysMem = indices.data();
    if (FAILED(device->CreateBuffer(&desc, &data, &gpu_->boxIndices)))
    {
        return core::MakeError("InstancedProxyRenderer: box index buffer creation failed");
    }
    D3D11_BUFFER_DESC constantsDesc{};
    constantsDesc.Usage = D3D11_USAGE_DYNAMIC;
    constantsDesc.ByteWidth = sizeof(FrameConstants);
    constantsDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    constantsDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&constantsDesc, nullptr, &gpu_->constants)))
    {
        return core::MakeError("InstancedProxyRenderer: constant buffer creation failed");
    }
    gpu_->states.Init(device);
    return {};
}

bool InstancedProxyRenderer::EnsureInstanceCapacity(std::uint32_t count)
{
    if (gpu_->instances != nullptr && count <= instanceCapacity_)
    {
        return true;
    }
    std::uint32_t capacity = std::max(instanceCapacity_, kInitialInstanceCapacity);
    while (capacity < count)
    {
        capacity *= 2;
    }
    D3D11_BUFFER_DESC desc{};
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.ByteWidth = capacity * static_cast<UINT>(sizeof(ProxyInstance));
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    if (FAILED(NativeDevice(*device_)->CreateBuffer(&desc, nullptr, &buffer)))
    {
        return false;
    }
    gpu_->instances = buffer;
    instanceCapacity_ = capacity;
    return true;
}

void InstancedProxyRenderer::Draw(std::span<const ProxyInstance> instances, const core::Mat4& viewProjection)
{
    lastInstanceCount_ = 0;
    if (gpu_ == nullptr || device_ == nullptr || device_->IsDeviceLost() || instances.empty())
    {
        return;
    }
    const auto count = static_cast<std::uint32_t>(instances.size());
    if (!EnsureInstanceCapacity(count))
    {
        return;
    }
    ID3D11DeviceContext* context = NativeContext(*device_);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(gpu_->instances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        return;
    }
    std::memcpy(mapped.pData, instances.data(), instances.size_bytes());
    context->Unmap(gpu_->instances.Get(), 0);

    if (FAILED(context->Map(gpu_->constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        return;
    }
    FrameConstants constants{};
    std::memcpy(constants.viewProjection, viewProjection.m, sizeof(constants.viewProjection));
    constants.lightDirection[0] = -0.4f;
    constants.lightDirection[1] = -0.8f;
    constants.lightDirection[2] = 0.3f;
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    context->Unmap(gpu_->constants.Get(), 0);

    sr::RasterStateDesc raster;
    raster.cullMode = sr::CullMode::CCW;
    const sr::DepthStencilStateDesc depth;
    const sr::BlendStateDesc blend;
    gpu_->states.ApplyRasterState(context, raster);
    gpu_->states.ApplyDepthStencilState(context, depth);
    gpu_->states.ApplyBlendState(context, blend);

    ID3D11Buffer* vertexBuffers[2] = {gpu_->boxVertices.Get(), gpu_->instances.Get()};
    const UINT strides[2] = {sizeof(BoxVertex), sizeof(ProxyInstance)};
    const UINT offsets[2] = {0, 0};
    context->IASetInputLayout(gpu_->inputLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 2, vertexBuffers, strides, offsets);
    context->IASetIndexBuffer(gpu_->boxIndices.Get(), DXGI_FORMAT_R16_UINT, 0);
    ID3D11Buffer* constantBuffer = gpu_->constants.Get();
    context->VSSetConstantBuffers(0, 1, &constantBuffer);
    context->VSSetShader(gpu_->vertexShader.Get(), nullptr, 0);
    context->PSSetShader(gpu_->pixelShader.Get(), nullptr, 0);
    context->DrawIndexedInstanced(36, count, 0, 0, 0);
    lastInstanceCount_ = count;

    ID3D11Buffer* noBuffers[2] = {nullptr, nullptr};
    const UINT zeros[2] = {0, 0};
    context->IASetVertexBuffers(0, 2, noBuffers, zeros, zeros);
    context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
}

void InstancedProxyRenderer::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        gpu_->states.Shutdown();
    }
    gpu_.reset();
    instanceCapacity_ = 0;
}

bool InstancedProxyRenderer::OnDeviceRestored(RenderDevice& device)
{
    device_ = &device;
    return CreateGpu().Ok();
}
} // namespace synaptix::render
