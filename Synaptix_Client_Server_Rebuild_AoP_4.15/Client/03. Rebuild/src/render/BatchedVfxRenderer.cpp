#include "render/BatchedVfxRenderer.h"

#include "assets/DdsFile.h"
#include "core/File.h"
#include "render/RenderDeviceNative.h"
#include "render/ShaderCompile.h"
#include "render/vfx/BatchedVfxInternal.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <d3d11.h>
#include <format>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace synaptix::render
{
namespace
{
struct alignas(16) VfxSceneCB
{
    core::Mat4 viewProj{};
    float camRight[3]{1.0f, 0.0f, 0.0f};
    std::uint32_t instanceOffset = 0;
    float camUp[3]{0.0f, 1.0f, 0.0f};
    float hasVfxTex = 0.0f;
};
static_assert(sizeof(VfxSceneCB) == 96);
} // namespace

struct BatchedVfxRenderer::Impl final : public IDeviceResource
{
    RenderDevice* device = nullptr;
    std::shared_ptr<DeviceResourceRegistry> registry;

    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> sceneCb;
    ComPtr<ID3D11Buffer> indexBuffer;
    ComPtr<ID3D11Buffer> instanceBuffer;
    ComPtr<ID3D11ShaderResourceView> instanceSrv;
    ComPtr<ID3D11BlendState> alphaBlend;
    ComPtr<ID3D11BlendState> additiveBlend;
    ComPtr<ID3D11DepthStencilState> depthReadOnly;
    ComPtr<ID3D11RasterizerState> noCullRs;
    ComPtr<ID3D11Texture2D> vfxTex;
    ComPtr<ID3D11ShaderResourceView> vfxSrv;
    ComPtr<ID3D11SamplerState> vfxSampler;
    std::filesystem::path vfxTexPath;
    bool hasVfxTex = false;
    std::vector<VfxQuadInstance> stagingInstances;

    void OnDeviceLost() noexcept override { ReleaseResources(); }
    bool OnDeviceRestored(RenderDevice& dev) override
    {
        if (!CreateResources(dev).Ok())
        {
            return false;
        }
        if (!vfxTexPath.empty())
        {
            (void)UploadParticleDds(dev, vfxTexPath);
        }
        return true;
    }

    bool UploadParticleDds(RenderDevice& dev, const std::filesystem::path& path)
    {
        ID3D11Device* d3d = NativeDevice(dev);
        if (d3d == nullptr) return false;
        const auto mapped = core::MappedFile::Open(path);
        if (!mapped) return false;
        const std::vector<std::uint8_t> unlocked = assets::UnlockedCopy(mapped.Value().Bytes());
        const auto infoRes = assets::InspectDds(unlocked);
        if (!infoRes) return false;
        const assets::DdsInfo& info = infoRes.Value();
        if (info.width == 0u || info.height == 0u || info.cubeMap) return false;

        DXGI_FORMAT dxgiFmt = DXGI_FORMAT_UNKNOWN;
        std::uint32_t rowPitch = 0u;
        std::uint32_t rows = 0u;
        const std::uint32_t bx = (std::max)(1u, (info.width + 3u) / 4u);
        const std::uint32_t by = (std::max)(1u, (info.height + 3u) / 4u);
        if (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '1'))
        {
            dxgiFmt = DXGI_FORMAT_BC1_UNORM;
            rowPitch = bx * 8u;
            rows = by;
        }
        else if (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '3') ||
                 info.fourCC == assets::MakeFourCC('D', 'X', 'T', '5'))
        {
            dxgiFmt = (info.fourCC == assets::MakeFourCC('D', 'X', 'T', '3')) ? DXGI_FORMAT_BC2_UNORM : DXGI_FORMAT_BC3_UNORM;
            rowPitch = bx * 16u;
            rows = by;
        }
        else if (info.fourCC == 0u && info.rgbBitCount == 32u)
        {
            dxgiFmt = (info.rMask == 0x00FF0000u) ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
            rowPitch = info.width * 4u;
            rows = info.height;
        }
        else
        {
            return false;
        }

        if (unlocked.size() < info.dataOffset + static_cast<std::size_t>(rowPitch) * rows) return false;

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = info.width;
        desc.Height = info.height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = dxgiFmt;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{unlocked.data() + info.dataOffset, rowPitch, 0};

        ComPtr<ID3D11Texture2D> newTex;
        ComPtr<ID3D11ShaderResourceView> newSrv;
        if (FAILED(d3d->CreateTexture2D(&desc, &init, &newTex)) ||
            FAILED(d3d->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv)))
        {
            return false;
        }
        vfxTex = std::move(newTex);
        vfxSrv = std::move(newSrv);
        vfxTexPath = path;
        hasVfxTex = true;
        return true;
    }

    core::Result<void> CreateResources(RenderDevice& dev)
    {
        ID3D11Device* d3d = NativeDevice(dev);
        if (d3d == nullptr) return core::MakeError("BatchedVfxRenderer: null D3D11 device");

        const auto vsBlob = CompileShader(vfx_detail::kVfxShaderSource, "vs_main", "vs_5_0");
        if (!vsBlob) return vsBlob.GetError();
        const auto psBlob = CompileShader(vfx_detail::kVfxShaderSource, "ps_main", "ps_5_0");
        if (!psBlob) return psBlob.GetError();

        HRESULT hr =
            d3d->CreateVertexShader(vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(), nullptr, &vs);
        if (FAILED(hr))
        {
            return core::MakeError(std::format("BatchedVfxRenderer: CreateVertexShader failed (0x{:08X})",
                                               static_cast<std::uint32_t>(hr)));
        }
        hr = d3d->CreatePixelShader(psBlob.Value()->GetBufferPointer(), psBlob.Value()->GetBufferSize(), nullptr, &ps);
        if (FAILED(hr))
        {
            return core::MakeError(
                std::format("BatchedVfxRenderer: CreatePixelShader failed (0x{:08X})", static_cast<std::uint32_t>(hr)));
        }

        D3D11_BUFFER_DESC cbDesc{};
        cbDesc.ByteWidth = sizeof(VfxSceneCB);
        cbDesc.Usage = D3D11_USAGE_DYNAMIC;
        cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(d3d->CreateBuffer(&cbDesc, nullptr, &sceneCb)))
            return core::MakeError("BatchedVfxRenderer: CreateBuffer(sceneCb) failed");

        const std::array<std::uint16_t, 6> indices{0, 1, 2, 0, 2, 3};
        D3D11_BUFFER_DESC ibDesc{};
        ibDesc.ByteWidth = static_cast<UINT>(sizeof(indices));
        ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
        ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibInit{indices.data(), 0, 0};
        if (FAILED(d3d->CreateBuffer(&ibDesc, &ibInit, &indexBuffer)))
            return core::MakeError("BatchedVfxRenderer: CreateBuffer(indexBuffer) failed");

        D3D11_BUFFER_DESC instDesc{};
        instDesc.ByteWidth = static_cast<UINT>(kMaxBatchedVfxInstances * sizeof(VfxQuadInstance));
        instDesc.Usage = D3D11_USAGE_DYNAMIC;
        instDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        instDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        instDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        instDesc.StructureByteStride = sizeof(VfxQuadInstance);
        if (FAILED(d3d->CreateBuffer(&instDesc, nullptr, &instanceBuffer)))
            return core::MakeError("BatchedVfxRenderer: CreateBuffer(instanceBuffer) failed");

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = DXGI_FORMAT_UNKNOWN;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srvDesc.Buffer.NumElements = kMaxBatchedVfxInstances;
        if (FAILED(d3d->CreateShaderResourceView(instanceBuffer.Get(), &srvDesc, &instanceSrv)))
            return core::MakeError("BatchedVfxRenderer: CreateShaderResourceView(instanceSrv) failed");

        D3D11_BLEND_DESC alphaBlendDesc{};
        alphaBlendDesc.RenderTarget[0].BlendEnable = TRUE;
        alphaBlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        alphaBlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        alphaBlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        alphaBlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        alphaBlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        alphaBlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        alphaBlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(d3d->CreateBlendState(&alphaBlendDesc, &alphaBlend)))
            return core::MakeError("BatchedVfxRenderer: CreateBlendState(alphaBlend) failed");

        D3D11_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(d3d->CreateBlendState(&blendDesc, &additiveBlend)))
            return core::MakeError("BatchedVfxRenderer: CreateBlendState(additiveBlend) failed");

        D3D11_DEPTH_STENCIL_DESC dsDesc{};
        dsDesc.DepthEnable = TRUE;
        dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        if (FAILED(d3d->CreateDepthStencilState(&dsDesc, &depthReadOnly)))
            return core::MakeError("BatchedVfxRenderer: CreateDepthStencilState failed");

        D3D11_RASTERIZER_DESC rsDesc{};
        rsDesc.FillMode = D3D11_FILL_SOLID;
        rsDesc.CullMode = D3D11_CULL_NONE;
        rsDesc.DepthClipEnable = TRUE;
        if (FAILED(d3d->CreateRasterizerState(&rsDesc, &noCullRs)))
            return core::MakeError("BatchedVfxRenderer: CreateRasterizerState failed");

        const std::array<std::uint8_t, 4> whitePx{255u, 255u, 255u, 255u};
        D3D11_TEXTURE2D_DESC texDesc{};
        texDesc.Width = 1;
        texDesc.Height = 1;
        texDesc.MipLevels = 1;
        texDesc.ArraySize = 1;
        texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        texDesc.SampleDesc.Count = 1;
        texDesc.Usage = D3D11_USAGE_IMMUTABLE;
        texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA texInit{whitePx.data(), 4u, 0};
        if (FAILED(d3d->CreateTexture2D(&texDesc, &texInit, &vfxTex)) ||
            FAILED(d3d->CreateShaderResourceView(vfxTex.Get(), nullptr, &vfxSrv)))
        {
            return core::MakeError("BatchedVfxRenderer: CreateTexture2D(fallback vfxTex) failed");
        }

        D3D11_SAMPLER_DESC sampDesc{};
        sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(d3d->CreateSamplerState(&sampDesc, &vfxSampler)))
            return core::MakeError("BatchedVfxRenderer: CreateSamplerState failed");

        stagingInstances.reserve(kMaxBatchedVfxInstances);
        device = &dev;
        return {};
    }

    void ReleaseResources() noexcept
    {
        hasVfxTex = false;
        vfxSampler.Reset();
        vfxSrv.Reset();
        vfxTex.Reset();
        noCullRs.Reset();
        depthReadOnly.Reset();
        additiveBlend.Reset();
        alphaBlend.Reset();
        instanceSrv.Reset();
        instanceBuffer.Reset();
        indexBuffer.Reset();
        sceneCb.Reset();
        ps.Reset();
        vs.Reset();
    }
};

BatchedVfxRenderer::BatchedVfxRenderer() : impl_(std::make_unique<Impl>()) {}
BatchedVfxRenderer::~BatchedVfxRenderer() { Shutdown(); }

core::Result<void> BatchedVfxRenderer::Initialize(RenderDevice& device)
{
    Shutdown();
    const auto res = impl_->CreateResources(device);
    if (!res) return res;
    impl_->registry = device.Native().registry;
    if (impl_->registry != nullptr) impl_->registry->Register(impl_.get());
    initialized_ = true;
    return {};
}

core::Result<VfxRenderStats> BatchedVfxRenderer::Draw(RenderDevice& device, const core::Mat4& viewProj,
                                                      const core::Vec3& camRight, const core::Vec3& camUp,
                                                      std::span<const VfxQuadInstance> instances)
{
    VfxRenderStats stats{};
    if (!initialized_) return core::MakeError("BatchedVfxRenderer::Draw called before Initialize");
    if (instances.empty()) return stats;

    ID3D11DeviceContext* ctx = NativeContext(device);
    if (ctx == nullptr) return core::MakeError("BatchedVfxRenderer: null D3D11 device context");

    const std::uint32_t count =
        static_cast<std::uint32_t>((std::min)(instances.size(), static_cast<std::size_t>(kMaxBatchedVfxInstances)));
    const std::span<const VfxQuadInstance> clamped = instances.subspan(0, count);

    impl_->stagingInstances.clear();
    if (impl_->stagingInstances.capacity() < kMaxBatchedVfxInstances)
    {
        impl_->stagingInstances.reserve(kMaxBatchedVfxInstances);
    }
    for (const VfxQuadInstance& inst : clamped)
    {
        if (inst.kind == static_cast<std::uint32_t>(VfxVisualKind::ContactShadow))
        {
            impl_->stagingInstances.push_back(inst);
        }
    }
    const std::uint32_t shadowCount = static_cast<std::uint32_t>(impl_->stagingInstances.size());
    for (const VfxQuadInstance& inst : clamped)
    {
        if (inst.kind != static_cast<std::uint32_t>(VfxVisualKind::ContactShadow))
        {
            impl_->stagingInstances.push_back(inst);
        }
    }

    const auto writeSceneCb = [&](std::uint32_t instanceOffset) -> core::Result<void>
    {
        D3D11_MAPPED_SUBRESOURCE mappedCb{};
        if (FAILED(ctx->Map(impl_->sceneCb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedCb)))
        {
            return core::MakeError("BatchedVfxRenderer: Map(sceneCb) failed");
        }
        VfxSceneCB cb{};
        cb.viewProj = viewProj;
        cb.camRight[0] = camRight.x;
        cb.camRight[1] = camRight.y;
        cb.camRight[2] = camRight.z;
        cb.instanceOffset = instanceOffset;
        cb.camUp[0] = camUp.x;
        cb.camUp[1] = camUp.y;
        cb.camUp[2] = camUp.z;
        cb.hasVfxTex = impl_->hasVfxTex ? 1.0f : 0.0f;
        std::memcpy(mappedCb.pData, &cb, sizeof(cb));
        ctx->Unmap(impl_->sceneCb.Get(), 0);
        return {};
    };

    if (const auto cbRes = writeSceneCb(0u); !cbRes) return cbRes.GetError();

    D3D11_MAPPED_SUBRESOURCE mappedInst{};
    if (FAILED(ctx->Map(impl_->instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedInst)))
        return core::MakeError("BatchedVfxRenderer: Map(instanceBuffer) failed");
    std::memcpy(mappedInst.pData, impl_->stagingInstances.data(), count * sizeof(VfxQuadInstance));
    ctx->Unmap(impl_->instanceBuffer.Get(), 0);

    const float blendFactor[4]{0.0f, 0.0f, 0.0f, 0.0f};
    ctx->OMSetDepthStencilState(impl_->depthReadOnly.Get(), 0);
    ctx->RSSetState(impl_->noCullRs.Get());

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetIndexBuffer(impl_->indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);

    ID3D11Buffer* cbs[1]{impl_->sceneCb.Get()};
    ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, cbs);
    ID3D11ShaderResourceView* srvs[1]{impl_->instanceSrv.Get()};
    ctx->VSSetShaderResources(0, 1, srvs);
    ctx->PSSetShader(impl_->ps.Get(), nullptr, 0);
    ID3D11Buffer* psCbs[1]{impl_->sceneCb.Get()};
    ctx->PSSetConstantBuffers(0, 1, psCbs);
    ID3D11ShaderResourceView* psSrvs[1]{impl_->vfxSrv.Get()};
    ctx->PSSetShaderResources(1, 1, psSrvs);
    ID3D11SamplerState* psSamps[1]{impl_->vfxSampler.Get()};
    ctx->PSSetSamplers(0, 1, psSamps);

    std::uint32_t drawCalls = 0;
    if (shadowCount > 0u)
    {
        ctx->OMSetBlendState(impl_->alphaBlend.Get(), blendFactor, 0xFFFFFFFFu);
        ctx->DrawIndexedInstanced(6, shadowCount, 0, 0, 0);
        ++drawCalls;
        if (shadowCount < count)
        {
            if (const auto cbRes = writeSceneCb(shadowCount); !cbRes) return cbRes.GetError();
            ctx->OMSetBlendState(impl_->additiveBlend.Get(), blendFactor, 0xFFFFFFFFu);
            ctx->DrawIndexedInstanced(6, count - shadowCount, 0, 0, shadowCount);
            ++drawCalls;
        }
    }
    else
    {
        ctx->OMSetBlendState(impl_->additiveBlend.Get(), blendFactor, 0xFFFFFFFFu);
        ctx->DrawIndexedInstanced(6, count, 0, 0, 0);
        ++drawCalls;
    }

    ID3D11ShaderResourceView* nullSrv[1]{nullptr};
    ctx->VSSetShaderResources(0, 1, nullSrv);
    ctx->PSSetShaderResources(1, 1, nullSrv);
    ctx->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->RSSetState(nullptr);

    stats.instancesDrawn = count;
    stats.drawCalls = drawCalls;
    return stats;
}

bool BatchedVfxRenderer::LoadParticleTextureFromDds(const std::filesystem::path& ddsPath)
{
    if (!initialized_ || impl_->device == nullptr)
    {
        return false;
    }
    return impl_->UploadParticleDds(*impl_->device, ddsPath);
}

bool BatchedVfxRenderer::HasParticleTexture() const noexcept
{
    return impl_->hasVfxTex;
}

void BatchedVfxRenderer::Shutdown() noexcept
{
    if (impl_->registry != nullptr)
    {
        impl_->registry->Unregister(impl_.get());
        impl_->registry.reset();
    }
    impl_->ReleaseResources();
    impl_->device = nullptr;
    impl_->hasVfxTex = false;
    impl_->vfxTexPath.clear();
    initialized_ = false;
}
} // namespace synaptix::render
