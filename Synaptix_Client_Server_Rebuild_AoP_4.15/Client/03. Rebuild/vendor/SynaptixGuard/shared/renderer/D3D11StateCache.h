#pragma once

#include "renderer/D3D11Types.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <unordered_map>

namespace Synaptix::Renderer {

class D3D11StateCache {
public:
    void Init(ID3D11Device* device, RendererPerfCounters* perfCounters = nullptr);
    void Shutdown();
    void InvalidateBindings();

    void ApplyRasterState(ID3D11DeviceContext* ctx, const RasterStateDesc& desc);
    void ApplyDepthStencilState(ID3D11DeviceContext* ctx, const DepthStencilStateDesc& desc);
    void ApplyBlendState(ID3D11DeviceContext* ctx, const BlendStateDesc& desc);
    void ApplySamplerStates(ID3D11DeviceContext* ctx,
                            uint32_t startSlot,
                            uint32_t count,
                            const SamplerStateDesc* descs,
                            uint32_t activeMask = 0xFFu);

private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID3D11RasterizerState>> rasterCache_;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID3D11DepthStencilState>> depthCache_;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID3D11BlendState>> blendCache_;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID3D11SamplerState>> samplerCache_;

    RasterStateDesc lastRasterDesc_{};
    DepthStencilStateDesc lastDepthDesc_{};
    BlendStateDesc lastBlendDesc_{};
    SamplerStateDesc lastSamplerDescs_[8]{};
    ID3D11SamplerState* boundSamplers_[8]{};

    uint64_t lastRasterHash_ = 0;
    uint64_t lastDepthHash_ = 0;
    uint8_t lastStencilRef_ = 0;
    uint64_t lastBlendHash_ = 0;
    uint32_t lastBlendFactorArgb_ = 0;
    uint64_t lastSamplerHashes_[8]{};
    bool hasBoundRaster_ = false;
    bool hasBoundDepth_ = false;
    bool hasBoundBlend_ = false;
    uint8_t boundSamplerMask_ = 0;
    RendererPerfCounters* perfCounters_ = nullptr;
};

} // namespace Synaptix::Renderer
