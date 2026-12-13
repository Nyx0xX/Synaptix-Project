#include "render/Wave7PreviewRenderer.h"

#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"

#include "renderer/D3D11Resources.h"
#include "renderer/D3D11StateCache.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace synaptix::render
{
namespace sr = Synaptix::Renderer;

namespace
{
struct alignas(16) FadeConstantsGpu
{
    float color[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float hasTexture = 0.0f;
    float pad[3]{0.0f, 0.0f, 0.0f};
};
static_assert(sizeof(FadeConstantsGpu) == 32);

struct alignas(16) Preview3dConstantsGpu
{
    core::Mat4 worldViewProj{};
    core::Mat4 world{};
    float tint[4]{0.74f, 0.80f, 0.92f, 1.0f};
    float lightDir[4]{0.42f, 0.72f, -0.55f, 0.0f};
};
static_assert(sizeof(Preview3dConstantsGpu) == 160);

struct PreviewVertex
{
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
};

constexpr const char* kWave7FadeHlsl = R"(
cbuffer FadeCB : register(b0)
{
    float4 uFadeColor;
    float  uHasTexture;
    float3 uFadePad;
};

Texture2D<float4> gFadeTex : register(t0);
SamplerState      gFadeSamp : register(s0);

struct VsFadeOut
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

VsFadeOut VsFadeScreen(uint id : SV_VertexID)
{
    VsFadeOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.position = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.uv = uv;
    return o;
}

float4 PsFadeScreen(VsFadeOut input) : SV_Target
{
    float4 col = uFadeColor;
    if (uHasTexture > 0.5f)
    {
        float4 tex = gFadeTex.Sample(gFadeSamp, input.uv);
        col = float4(col.rgb * tex.rgb, saturate(col.a * tex.a));
    }
    return col;
}
)";

constexpr const char* kWave7Preview3dHlsl = R"(
cbuffer Preview3dCB : register(b0)
{
    row_major float4x4 uWorldViewProj;
    row_major float4x4 uWorld;
    float4 uTint;
    float4 uLightDir;
};

struct VsPreviewIn
{
    float3 pos   : POSITION;
    float3 norm  : NORMAL;
    float3 color : COLOR0;
};

struct VsPreviewOut
{
    float4 clipPos   : SV_Position;
    float3 worldNorm : TEXCOORD0;
    float3 color     : COLOR0;
};

VsPreviewOut VsPreviewMesh(VsPreviewIn input)
{
    VsPreviewOut o;
    o.clipPos = mul(float4(input.pos, 1.0f), uWorldViewProj);
    o.worldNorm = mul(float4(input.norm, 0.0f), uWorld).xyz;
    o.color = input.color;
    return o;
}

float4 PsPreviewMesh(VsPreviewOut input) : SV_Target
{
    float3 n = normalize(input.worldNorm);
    float3 l = normalize(uLightDir.xyz);
    float ndl = saturate(dot(n, l));
    float3 h = normalize(l + float3(0.0f, 0.25f, -1.0f));
    float spec = pow(saturate(dot(n, h)), 24.0f) * 0.45f;
    float3 lit = input.color * uTint.rgb * (0.34f + 0.86f * ndl) + float3(spec, spec, spec);
    return float4(saturate(lit), 1.0f);
}
)";

core::Mat4 BuildRotationY(float radians) noexcept
{
    const float s = std::sin(radians);
    const float c = std::cos(radians);
    return core::Mat4{{c, 0.0f, -s, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, s, 0.0f, c, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}};
}

void AppendBox(std::vector<PreviewVertex>& verts, std::vector<std::uint16_t>& indices, float cx, float cy, float cz,
               float hx, float hy, float hz, float r, float g, float b)
{
    struct FaceSpec
    {
        float nx, ny, nz;
        float vx[4][3];
    };
    const FaceSpec faces[6] = {
        {0.0f, 0.0f, -1.0f, {{cx - hx, cy - hy, cz - hz}, {cx - hx, cy + hy, cz - hz}, {cx + hx, cy + hy, cz - hz}, {cx + hx, cy - hy, cz - hz}}},
        {0.0f, 0.0f, 1.0f, {{cx + hx, cy - hy, cz + hz}, {cx + hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz + hz}, {cx - hx, cy - hy, cz + hz}}},
        {-1.0f, 0.0f, 0.0f, {{cx - hx, cy - hy, cz + hz}, {cx - hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz - hz}, {cx - hx, cy - hy, cz - hz}}},
        {1.0f, 0.0f, 0.0f, {{cx + hx, cy - hy, cz - hz}, {cx + hx, cy + hy, cz - hz}, {cx + hx, cy + hy, cz + hz}, {cx + hx, cy - hy, cz + hz}}},
        {0.0f, 1.0f, 0.0f, {{cx - hx, cy + hy, cz - hz}, {cx - hx, cy + hy, cz + hz}, {cx + hx, cy + hy, cz + hz}, {cx + hx, cy + hy, cz - hz}}},
        {0.0f, -1.0f, 0.0f, {{cx - hx, cy - hy, cz + hz}, {cx - hx, cy - hy, cz - hz}, {cx + hx, cy - hy, cz - hz}, {cx + hx, cy - hy, cz + hz}}},
    };
    for (const FaceSpec& f : faces)
    {
        const std::uint16_t base = static_cast<std::uint16_t>(verts.size());
        for (int i = 0; i < 4; ++i)
        {
            verts.push_back(PreviewVertex{f.vx[i][0], f.vx[i][1], f.vx[i][2], f.nx, f.ny, f.nz, r, g, b});
        }
        indices.push_back(static_cast<std::uint16_t>(base + 0u));
        indices.push_back(static_cast<std::uint16_t>(base + 1u));
        indices.push_back(static_cast<std::uint16_t>(base + 2u));
        indices.push_back(static_cast<std::uint16_t>(base + 0u));
        indices.push_back(static_cast<std::uint16_t>(base + 2u));
        indices.push_back(static_cast<std::uint16_t>(base + 3u));
    }
}

void BuildSubjectGeometry(PreviewSubjectKind kind, std::vector<PreviewVertex>& verts,
                          std::vector<std::uint16_t>& indices)
{
    verts.clear();
    indices.clear();
    if (kind == PreviewSubjectKind::MauUnit)
    {
        AppendBox(verts, indices, 0.0f, 0.4f, 0.0f, 1.9f, 1.4f, 1.4f, 0.72f, 0.78f, 0.90f);
        AppendBox(verts, indices, -2.35f, 0.7f, 0.1f, 0.75f, 1.25f, 1.6f, 0.92f, 0.56f, 0.24f);
        AppendBox(verts, indices, 2.35f, 0.7f, 0.1f, 0.75f, 1.25f, 1.6f, 0.92f, 0.56f, 0.24f);
        AppendBox(verts, indices, 0.0f, 2.2f, 0.2f, 0.9f, 0.65f, 0.9f, 0.35f, 0.85f, 1.00f);
    }
    else if (kind == PreviewSubjectKind::EquipmentItem)
    {
        AppendBox(verts, indices, 0.0f, 0.3f, 0.0f, 0.42f, 2.7f, 0.18f, 0.92f, 0.95f, 1.00f);
        AppendBox(verts, indices, 0.0f, -1.6f, 0.0f, 1.55f, 0.28f, 0.35f, 1.00f, 0.76f, 0.28f);
        AppendBox(verts, indices, 0.0f, -2.4f, 0.0f, 0.24f, 0.7f, 0.24f, 0.58f, 0.34f, 0.20f);
    }
    else if (kind == PreviewSubjectKind::CashShopItem)
    {
        AppendBox(verts, indices, 0.0f, -1.5f, 0.0f, 1.7f, 0.55f, 1.7f, 0.86f, 0.70f, 0.26f);
        AppendBox(verts, indices, 0.0f, 0.5f, 0.0f, 1.1f, 1.6f, 1.1f, 0.42f, 0.92f, 1.00f);
        AppendBox(verts, indices, 0.0f, 2.4f, 0.0f, 0.55f, 0.55f, 0.55f, 1.00f, 0.84f, 0.38f);
    }
    else
    {
        AppendBox(verts, indices, 0.0f, 0.2f, 0.0f, 1.35f, 1.65f, 0.85f, 0.76f, 0.82f, 0.94f);
        AppendBox(verts, indices, -1.75f, 1.25f, 0.0f, 0.55f, 0.75f, 0.75f, 0.95f, 0.62f, 0.28f);
        AppendBox(verts, indices, 1.75f, 1.25f, 0.0f, 0.55f, 0.75f, 0.75f, 0.95f, 0.62f, 0.28f);
        AppendBox(verts, indices, 0.0f, 2.35f, 0.0f, 0.68f, 0.68f, 0.68f, 0.88f, 0.90f, 0.96f);
    }
}
} // namespace

struct ScreenFadePass::Gpu
{
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> cb;
    sr::D3D11StateCache states;
};

ScreenFadePass::ScreenFadePass(RenderDevice& device) : device_(device), registry_(device.Registry())
{
    registry_->Register(this);
}

ScreenFadePass::~ScreenFadePass()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

std::uint32_t ScreenFadePass::PackFadeArgb(std::uint32_t rgb24, float alpha) noexcept
{
    const float clamped = std::clamp(alpha, 0.0f, 1.0f);
    const std::uint32_t alphaByte = static_cast<std::uint32_t>(clamped * 255.0f) & 0xFFu;
    return (rgb24 & 0x00FFFFFFu) | (alphaByte << 24u);
}

core::Result<void> ScreenFadePass::Initialize()
{
    if (device_.IsDeviceLost())
    {
        return core::MakeError("ScreenFadePass::Initialize: device is lost");
    }
    ID3D11Device* d3d = NativeDevice(device_);
    if (d3d == nullptr)
    {
        return core::MakeError("ScreenFadePass::Initialize: null ID3D11Device");
    }

    auto gpu = std::make_unique<Gpu>();
    auto vsBlob = CompileShader(kWave7FadeHlsl, "VsFadeScreen", "vs_5_0");
    if (!vsBlob)
    {
        return vsBlob.GetError();
    }
    auto psBlob = CompileShader(kWave7FadeHlsl, "PsFadeScreen", "ps_5_0");
    if (!psBlob)
    {
        return psBlob.GetError();
    }

    if (FAILED(d3d->CreateVertexShader(vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(), nullptr,
                                       &gpu->vs)))
    {
        return core::MakeError("ScreenFadePass: CreateVertexShader failed");
    }
    if (FAILED(d3d->CreatePixelShader(psBlob.Value()->GetBufferPointer(), psBlob.Value()->GetBufferSize(), nullptr,
                                      &gpu->ps)))
    {
        return core::MakeError("ScreenFadePass: CreatePixelShader failed");
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(FadeConstantsGpu);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(d3d->CreateBuffer(&cbDesc, nullptr, &gpu->cb)))
    {
        return core::MakeError("ScreenFadePass: CreateBuffer failed");
    }

    gpu->states.Init(d3d);
    gpu_ = std::move(gpu);
    initialized_ = true;
    return {};
}

bool ScreenFadePass::DrawFadeScreen(const ScreenFadeParams& params)
{
    // 1:1 sub_89CF40 (RF_Online_415.bin.c:714790-714810): straight alpha fullscreen pass [0..W, 0..H].
    const float clampedAlpha = std::clamp(params.alpha, 0.0f, 1.0f);
    if (clampedAlpha <= 1.0e-4f)
    {
        return true;
    }
    if (!initialized_ || gpu_ == nullptr || device_.IsDeviceLost())
    {
        return false;
    }

    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (ctx == nullptr)
    {
        return false;
    }

    const std::uint32_t argb = PackFadeArgb(params.rgb24, clampedAlpha);
    FadeConstantsGpu cbData{};
    cbData.color[0] = static_cast<float>((argb >> 16u) & 0xFFu) / 255.0f;
    cbData.color[1] = static_cast<float>((argb >> 8u) & 0xFFu) / 255.0f;
    cbData.color[2] = static_cast<float>(argb & 0xFFu) / 255.0f;
    cbData.color[3] = static_cast<float>((argb >> 24u) & 0xFFu) / 255.0f;
    cbData.hasTexture = (params.optionalTexture != nullptr) ? 1.0f : 0.0f;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(gpu_->cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        return false;
    }
    std::memcpy(mapped.pData, &cbData, sizeof(cbData));
    ctx->Unmap(gpu_->cb.Get(), 0);

    ComPtr<ID3D11RenderTargetView> currentRtv;
    ComPtr<ID3D11DepthStencilView> currentDsv;
    ctx->OMGetRenderTargets(1, &currentRtv, &currentDsv);
    if (currentRtv == nullptr)
    {
        ID3D11RenderTargetView* backBuffer = BackBufferView(device_);
        if (backBuffer == nullptr)
        {
            return false;
        }
        ctx->OMSetRenderTargets(1, &backBuffer, nullptr);
        const D3D11_VIEWPORT vp{0.0f,
                                0.0f,
                                static_cast<float>(device_.BackBufferWidth()),
                                static_cast<float>(device_.BackBufferHeight()),
                                0.0f,
                                1.0f};
        ctx->RSSetViewports(1, &vp);
    }

    sr::RasterStateDesc raster{};
    raster.cullMode = sr::CullMode::None;
    sr::DepthStencilStateDesc depth{};
    depth.depthEnable = false;
    depth.depthWriteEnable = false;
    sr::BlendStateDesc blend{};
    blend.blendEnable = true;
    blend.srcBlend = sr::BlendFactor::SrcAlpha;
    blend.destBlend = sr::BlendFactor::InvSrcAlpha;
    blend.blendOp = sr::BlendOp::Add;
    blend.srcBlendAlpha = sr::BlendFactor::One;
    blend.destBlendAlpha = sr::BlendFactor::InvSrcAlpha;
    blend.blendOpAlpha = sr::BlendOp::Add;

    sr::SamplerStateDesc sampler{};
    sampler.addressU = sr::TextureAddress::Clamp;
    sampler.addressV = sr::TextureAddress::Clamp;
    sampler.addressW = sr::TextureAddress::Clamp;

    gpu_->states.ApplyRasterState(ctx, raster);
    gpu_->states.ApplyDepthStencilState(ctx, depth);
    gpu_->states.ApplyBlendState(ctx, blend);
    gpu_->states.ApplySamplerStates(ctx, 0, 1, &sampler, 0x1u);

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(gpu_->vs.Get(), nullptr, 0);
    ctx->PSSetShader(gpu_->ps.Get(), nullptr, 0);
    ID3D11Buffer* cbPtr = gpu_->cb.Get();
    ctx->PSSetConstantBuffers(0, 1, &cbPtr);
    ID3D11ShaderResourceView* srv = params.optionalTexture;
    ctx->PSSetShaderResources(0, 1, &srv);
    ctx->Draw(3, 0);

    ID3D11ShaderResourceView* nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    return true;
}

void ScreenFadePass::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        gpu_->states.Shutdown();
        gpu_.reset();
    }
    initialized_ = false;
}

bool ScreenFadePass::OnDeviceRestored(RenderDevice&)
{
    return Initialize().Ok();
}

struct Offscreen3dPreviewViewport::Gpu
{
    std::shared_ptr<sr::GpuSurface> color;
    std::shared_ptr<sr::GpuSurface> depth;
    ComPtr<ID3D11Texture2D> staging;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> inputLayout;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11Buffer> vb;
    ComPtr<ID3D11Buffer> ib;
    std::uint32_t indexCount = 0;
    PreviewSubjectKind builtSubject = PreviewSubjectKind::EquipmentItem;
    bool meshDirty = true;
    sr::D3D11StateCache states;

    bool hasSavedTargets = false;
    ComPtr<ID3D11RenderTargetView> savedRtv;
    ComPtr<ID3D11DepthStencilView> savedDsv;
    D3D11_VIEWPORT savedViewport{};
    bool hasSavedViewport = false;
};

Offscreen3dPreviewViewport::Offscreen3dPreviewViewport(RenderDevice& device)
    : device_(device), registry_(device.Registry())
{
    registry_->Register(this);
}

Offscreen3dPreviewViewport::~Offscreen3dPreviewViewport()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

core::Result<void> Offscreen3dPreviewViewport::Initialize(const PreviewViewportConfig& config)
{
    if (device_.IsDeviceLost())
    {
        return core::MakeError("Offscreen3dPreviewViewport::Initialize: device is lost");
    }
    ID3D11Device* d3d = NativeDevice(device_);
    if (d3d == nullptr)
    {
        return core::MakeError("Offscreen3dPreviewViewport::Initialize: null ID3D11Device");
    }

    config_ = config;
    config_.width = std::clamp(config_.width, 16u, 4096u);
    config_.height = std::clamp(config_.height, 16u, 4096u);

    auto gpu = std::make_unique<Gpu>();
    auto vsBlob = CompileShader(kWave7Preview3dHlsl, "VsPreviewMesh", "vs_5_0");
    if (!vsBlob)
    {
        return vsBlob.GetError();
    }
    auto psBlob = CompileShader(kWave7Preview3dHlsl, "PsPreviewMesh", "ps_5_0");
    if (!psBlob)
    {
        return psBlob.GetError();
    }

    if (FAILED(d3d->CreateVertexShader(vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(), nullptr,
                                       &gpu->vs)))
    {
        return core::MakeError("Offscreen3dPreviewViewport: CreateVertexShader failed");
    }
    if (FAILED(d3d->CreatePixelShader(psBlob.Value()->GetBufferPointer(), psBlob.Value()->GetBufferSize(), nullptr,
                                      &gpu->ps)))
    {
        return core::MakeError("Offscreen3dPreviewViewport: CreatePixelShader failed");
    }

    const D3D11_INPUT_ELEMENT_DESC layout[3] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(d3d->CreateInputLayout(layout, 3, vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(),
                                      &gpu->inputLayout)))
    {
        return core::MakeError("Offscreen3dPreviewViewport: CreateInputLayout failed");
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(Preview3dConstantsGpu);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(d3d->CreateBuffer(&cbDesc, nullptr, &gpu->cb)))
    {
        return core::MakeError("Offscreen3dPreviewViewport: CreateBuffer(cb) failed");
    }

    gpu->states.Init(d3d);
    gpu_ = std::move(gpu);
    width_ = 0u;
    height_ = 0u;
    if (!EnsureTargets())
    {
        return core::MakeError("Offscreen3dPreviewViewport: EnsureTargets failed");
    }
    initialized_ = true;
    return {};
}

core::Result<void> Offscreen3dPreviewViewport::Resize(std::uint32_t width, std::uint32_t height)
{
    config_.width = std::clamp(width, 16u, 4096u);
    config_.height = std::clamp(height, 16u, 4096u);
    if (!EnsureTargets())
    {
        return core::MakeError("Offscreen3dPreviewViewport::Resize failed");
    }
    return {};
}

void Offscreen3dPreviewViewport::SetSubject(PreviewSubjectKind kind, std::uint32_t modelId, float r, float g,
                                            float b) noexcept
{
    if (subjectKind_ != kind && gpu_ != nullptr)
    {
        gpu_->meshDirty = true;
    }
    subjectKind_ = kind;
    subjectModelId_ = modelId;
    tintR_ = r;
    tintG_ = g;
    tintB_ = b;
}

bool Offscreen3dPreviewViewport::HandleMouseDrag(std::uint16_t msgType, std::int32_t mouseX, std::int32_t mouseY,
                                                 std::int32_t winX, std::int32_t winY, std::int32_t winW,
                                                 std::int32_t winH) noexcept
{
    // 1:1 CGUIPrev3DRenderWindow::MouseMessage (sub_6DD9A0, RF_Online_415.bin.c:502041-502109).
    if (msgType == 1u)
    {
        if (mouseX >= winX && mouseX <= winX + winW && mouseY >= winY && mouseY <= winY + winH)
        {
            dragging_ = true;
            dragAnchorX_ = mouseX;
            return true;
        }
        return false;
    }
    if (msgType == 2u)
    {
        if (dragging_)
        {
            yawDegrees_ += static_cast<float>(dragAnchorX_ - mouseX);
            dragAnchorX_ = mouseX;
            return true;
        }
        return false;
    }
    dragging_ = false;
    return false;
}

bool Offscreen3dPreviewViewport::EnsureTargets()
{
    if (gpu_ == nullptr || device_.IsDeviceLost())
    {
        return false;
    }
    if (gpu_->color != nullptr && gpu_->depth != nullptr && width_ == config_.width && height_ == config_.height)
    {
        return true;
    }

    ID3D11Device* d3d = NativeDevice(device_);
    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (d3d == nullptr || ctx == nullptr)
    {
        return false;
    }

    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    gpu_->color.reset();
    gpu_->depth.reset();
    gpu_->staging.Reset();

    gpu_->color = sr::GpuSurface::CreateRenderTarget(d3d, config_.width, config_.height, sr::PixelFormat::B8G8R8A8_UNORM);
    gpu_->depth = sr::GpuSurface::CreateDepthStencil(d3d, config_.width, config_.height, sr::PixelFormat::D24_UNORM_S8_UINT);
    if (gpu_->color == nullptr || gpu_->depth == nullptr || gpu_->color->GetOrCreateSRV(d3d) == nullptr)
    {
        gpu_->color.reset();
        gpu_->depth.reset();
        return false;
    }

    D3D11_TEXTURE2D_DESC stDesc{};
    stDesc.Width = config_.width;
    stDesc.Height = config_.height;
    stDesc.MipLevels = 1;
    stDesc.ArraySize = 1;
    stDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    stDesc.SampleDesc.Count = 1;
    stDesc.Usage = D3D11_USAGE_STAGING;
    stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(d3d->CreateTexture2D(&stDesc, nullptr, &gpu_->staging)))
    {
        gpu_->color.reset();
        gpu_->depth.reset();
        return false;
    }

    width_ = config_.width;
    height_ = config_.height;
    return true;
}

bool Offscreen3dPreviewViewport::BeginRender()
{
    // 1:1 sub_6DDD50 (RF_Online_415.bin.c:502200-502234): save host RTV/DSV & viewport, switch to preview RT.
    if (!initialized_ || gpu_ == nullptr || device_.IsDeviceLost() || !EnsureTargets())
    {
        return false;
    }
    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (ctx == nullptr)
    {
        return false;
    }

    gpu_->savedRtv.Reset();
    gpu_->savedDsv.Reset();
    ctx->OMGetRenderTargets(1, &gpu_->savedRtv, &gpu_->savedDsv);
    UINT vpCount = 1;
    ctx->RSGetViewports(&vpCount, &gpu_->savedViewport);
    gpu_->hasSavedViewport = (vpCount == 1u);
    gpu_->hasSavedTargets = true;

    ID3D11RenderTargetView* rtv = gpu_->color->RTV();
    ID3D11DepthStencilView* dsv = gpu_->depth->DSV();
    ctx->OMSetRenderTargets(1, &rtv, dsv);

    float clearCol[4] = {0.06f, 0.07f, 0.10f, 1.0f};
    if (config_.drawBackdropTint)
    {
        clearCol[0] = static_cast<float>((config_.backdropArgb >> 16u) & 0xFFu) / 255.0f * 0.45f;
        clearCol[1] = static_cast<float>((config_.backdropArgb >> 8u) & 0xFFu) / 255.0f * 0.45f;
        clearCol[2] = static_cast<float>(config_.backdropArgb & 0xFFu) / 255.0f * 0.45f;
        clearCol[3] = static_cast<float>((config_.backdropArgb >> 24u) & 0xFFu) / 255.0f;
    }
    ctx->ClearRenderTargetView(rtv, clearCol);
    ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

    const D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f};
    ctx->RSSetViewports(1, &vp);
    return true;
}

void Offscreen3dPreviewViewport::DrawDefaultSubject(float elapsedSeconds)
{
    if (!initialized_ || gpu_ == nullptr || device_.IsDeviceLost() || width_ == 0u || height_ == 0u)
    {
        return;
    }
    ID3D11Device* d3d = NativeDevice(device_);
    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (d3d == nullptr || ctx == nullptr)
    {
        return;
    }

    if (gpu_->meshDirty || gpu_->builtSubject != subjectKind_ || gpu_->vb == nullptr || gpu_->ib == nullptr)
    {
        std::vector<PreviewVertex> verts;
        std::vector<std::uint16_t> indices;
        BuildSubjectGeometry(subjectKind_, verts, indices);
        gpu_->vb.Reset();
        gpu_->ib.Reset();

        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(PreviewVertex));
        vbd.Usage = D3D11_USAGE_IMMUTABLE;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vsd{verts.data(), 0, 0};
        if (FAILED(d3d->CreateBuffer(&vbd, &vsd, &gpu_->vb)))
        {
            return;
        }

        D3D11_BUFFER_DESC ibd{};
        ibd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(std::uint16_t));
        ibd.Usage = D3D11_USAGE_IMMUTABLE;
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA isd{indices.data(), 0, 0};
        if (FAILED(d3d->CreateBuffer(&ibd, &isd, &gpu_->ib)))
        {
            return;
        }

        gpu_->indexCount = static_cast<std::uint32_t>(indices.size());
        gpu_->builtSubject = subjectKind_;
        gpu_->meshDirty = false;
    }

    // 1:1 sub_6DD930 (near=1.0, far=40000.0) & sub_6DDD50 (cameraDistance=12.0).
    constexpr float kDegToRad = 3.14159265f / 180.0f;
    const float yawRad = (yawDegrees_ + elapsedSeconds * 0.0f) * kDegToRad;
    const core::Mat4 world = BuildRotationY(yawRad);
    const float dist = (std::max)(4.0f, config_.cameraDistance);
    const core::Vec3 eye{0.0f, config_.cameraHeightOffset + 0.8f, -dist};
    const core::Vec3 target{0.0f, config_.cameraHeightOffset + 0.4f, 0.0f};
    const core::Mat4 view = core::LookAtLH(eye, target, core::Vec3{0.0f, 1.0f, 0.0f});
    const float aspect = static_cast<float>(width_) / static_cast<float>((std::max)(1u, height_));
    const core::Mat4 proj = core::PerspectiveFovLH(config_.fovDegrees * kDegToRad, aspect, 1.0f, 40000.0f);

    Preview3dConstantsGpu cb{};
    cb.world = world;
    cb.worldViewProj = core::Multiply(world, core::Multiply(view, proj));
    cb.tint[0] = tintR_;
    cb.tint[1] = tintG_;
    cb.tint[2] = tintB_;
    cb.tint[3] = 1.0f;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(gpu_->cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        return;
    }
    std::memcpy(mapped.pData, &cb, sizeof(cb));
    ctx->Unmap(gpu_->cb.Get(), 0);

    sr::RasterStateDesc raster{};
    raster.cullMode = sr::CullMode::None;
    sr::DepthStencilStateDesc depth{};
    depth.depthEnable = true;
    depth.depthWriteEnable = true;
    const sr::BlendStateDesc blend{};

    gpu_->states.ApplyRasterState(ctx, raster);
    gpu_->states.ApplyDepthStencilState(ctx, depth);
    gpu_->states.ApplyBlendState(ctx, blend);

    const UINT stride = static_cast<UINT>(sizeof(PreviewVertex));
    const UINT offset = 0u;
    ID3D11Buffer* vbPtr = gpu_->vb.Get();
    ctx->IASetInputLayout(gpu_->inputLayout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetVertexBuffers(0, 1, &vbPtr, &stride, &offset);
    ctx->IASetIndexBuffer(gpu_->ib.Get(), DXGI_FORMAT_R16_UINT, 0);
    ctx->VSSetShader(gpu_->vs.Get(), nullptr, 0);
    ctx->PSSetShader(gpu_->ps.Get(), nullptr, 0);
    ID3D11Buffer* cbPtr = gpu_->cb.Get();
    ctx->VSSetConstantBuffers(0, 1, &cbPtr);
    ctx->PSSetConstantBuffers(0, 1, &cbPtr);
    ctx->DrawIndexed(gpu_->indexCount, 0, 0);
}

void Offscreen3dPreviewViewport::EndRender()
{
    if (gpu_ == nullptr || !gpu_->hasSavedTargets || device_.IsDeviceLost())
    {
        return;
    }
    ID3D11DeviceContext* ctx = NativeContext(device_);
    if (ctx != nullptr)
    {
        ID3D11RenderTargetView* restoreRtv = gpu_->savedRtv.Get();
        ID3D11DepthStencilView* restoreDsv = gpu_->savedDsv.Get();
        if (restoreRtv != nullptr)
        {
            ctx->OMSetRenderTargets(1, &restoreRtv, restoreDsv);
        }
        else
        {
            ID3D11RenderTargetView* backBuffer = BackBufferView(device_);
            ctx->OMSetRenderTargets(backBuffer != nullptr ? 1u : 0u, backBuffer != nullptr ? &backBuffer : nullptr,
                                    nullptr);
        }
        if (gpu_->hasSavedViewport)
        {
            ctx->RSSetViewports(1, &gpu_->savedViewport);
        }
        else
        {
            const D3D11_VIEWPORT vp{0.0f,
                                    0.0f,
                                    static_cast<float>(device_.BackBufferWidth()),
                                    static_cast<float>(device_.BackBufferHeight()),
                                    0.0f,
                                    1.0f};
            ctx->RSSetViewports(1, &vp);
        }
    }
    gpu_->savedRtv.Reset();
    gpu_->savedDsv.Reset();
    gpu_->hasSavedViewport = false;
    gpu_->hasSavedTargets = false;
}

bool Offscreen3dPreviewViewport::RenderDefaultPreviewFrame(float elapsedSeconds)
{
    if (!BeginRender())
    {
        return false;
    }
    DrawDefaultSubject(elapsedSeconds);
    EndRender();
    return true;
}

ID3D11ShaderResourceView* Offscreen3dPreviewViewport::ShaderResourceView() const noexcept
{
    if (gpu_ == nullptr || gpu_->color == nullptr || device_.IsDeviceLost())
    {
        return nullptr;
    }
    return gpu_->color->GetOrCreateSRV(NativeDevice(device_));
}

core::Result<std::vector<std::uint8_t>> Offscreen3dPreviewViewport::CaptureRgba(std::uint32_t& outWidth,
                                                                               std::uint32_t& outHeight)
{
    if (gpu_ == nullptr || gpu_->color == nullptr || gpu_->staging == nullptr || device_.IsDeviceLost())
    {
        return core::MakeError("Offscreen3dPreviewViewport::CaptureRgba: preview target unavailable");
    }
    ID3D11DeviceContext* ctx = NativeContext(device_);
    ID3D11Texture2D* srcTex = gpu_->color->NativeTexture();
    if (ctx == nullptr || srcTex == nullptr)
    {
        return core::MakeError("Offscreen3dPreviewViewport::CaptureRgba: missing context or texture");
    }

    ctx->CopyResource(gpu_->staging.Get(), srcTex);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(gpu_->staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
    {
        return core::MakeError("Offscreen3dPreviewViewport::CaptureRgba: Map failed");
    }

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width_) * height_ * 4u);
    const auto* src = static_cast<const std::uint8_t*>(mapped.pData);
    for (std::uint32_t y = 0; y < height_; ++y)
    {
        const std::uint8_t* row = src + static_cast<std::size_t>(y) * mapped.RowPitch;
        std::uint8_t* dst = rgba.data() + static_cast<std::size_t>(y) * width_ * 4u;
        for (std::uint32_t x = 0; x < width_; ++x)
        {
            dst[x * 4u + 0u] = row[x * 4u + 2u];
            dst[x * 4u + 1u] = row[x * 4u + 1u];
            dst[x * 4u + 2u] = row[x * 4u + 0u];
            dst[x * 4u + 3u] = row[x * 4u + 3u];
        }
    }
    ctx->Unmap(gpu_->staging.Get(), 0);
    outWidth = width_;
    outHeight = height_;
    return rgba;
}

void Offscreen3dPreviewViewport::OnDeviceLost() noexcept
{
    if (gpu_ != nullptr)
    {
        gpu_->savedRtv.Reset();
        gpu_->savedDsv.Reset();
        gpu_->states.Shutdown();
        gpu_.reset();
    }
    width_ = 0u;
    height_ = 0u;
    initialized_ = false;
}

bool Offscreen3dPreviewViewport::OnDeviceRestored(RenderDevice&)
{
    return Initialize(config_).Ok();
}
} // namespace synaptix::render
