#pragma once

#include "renderer/D3D11Types.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <cstring>
#include <utility>

namespace Synaptix::Renderer {

class D3D11StateCache {
public:
    static constexpr uint32_t kFlatCacheCapacity = 64u;

    struct RasterKeyData {
        FillMode fillMode;
        CullMode cullMode;
        uint8_t scissorEnable;
        uint8_t multisampleEnable;
        uint8_t antialiasedLineEnable;
        uint8_t pad0;
        uint8_t pad1;
        uint8_t pad2;
        int32_t depthBias;
        float slopeScaledDepthBias;
    };

    struct DepthKeyData {
        uint8_t depthEnable;
        uint8_t depthWriteEnable;
        CompareFunc depthFunc;
        uint8_t stencilEnable;
        uint8_t stencilReadMask;
        uint8_t stencilWriteMask;
        StencilOp stencilFail;
        StencilOp stencilZFail;
        StencilOp stencilPass;
        CompareFunc stencilFunc;
        uint8_t twoSidedStencil;
        StencilOp ccwStencilFail;
        StencilOp ccwStencilZFail;
        StencilOp ccwStencilPass;
        CompareFunc ccwStencilFunc;
    };

    struct BlendKeyData {
        uint8_t blendEnable;
        BlendFactor srcBlend;
        BlendFactor destBlend;
        BlendOp blendOp;
        uint8_t separateAlphaBlend;
        BlendFactor srcBlendAlpha;
        BlendFactor destBlendAlpha;
        BlendOp blendOpAlpha;
        uint8_t colorWriteMask;
    };

    struct SamplerKeyData {
        TextureAddress addressU;
        TextureAddress addressV;
        TextureAddress addressW;
        TextureFilter magFilter;
        TextureFilter minFilter;
        TextureFilter mipFilter;
        uint8_t forceAniso16x;
        uint8_t pad1;
        float mipLodBias;
        uint32_t maxMipLevel;
        uint32_t maxAnisotropy;
        uint32_t borderColorArgb;
    };

    template <typename KeyT, typename ComT>
    struct FlatStateTable {
        uint64_t hashes[kFlatCacheCapacity]{};
        KeyT keys[kFlatCacheCapacity]{};
        Microsoft::WRL::ComPtr<ComT> values[kFlatCacheCapacity];
        uint32_t lastUse[kFlatCacheCapacity]{};
        uint32_t count = 0;
        uint32_t clock = 0;

        static uint32_t HomeIndex(uint64_t hash) noexcept {
            return static_cast<uint32_t>((hash * 11400714819323198485ull) >> 58u) & (kFlatCacheCapacity - 1u);
        }

        void Clear() noexcept {
            for (uint32_t i = 0; i < kFlatCacheCapacity; ++i) {
                hashes[i] = 0;
                values[i].Reset();
                lastUse[i] = 0;
            }
            std::memset(keys, 0, sizeof(keys));
            count = 0;
            clock = 0;
        }

        ComT* Find(uint64_t hash, const KeyT& key) noexcept {
            const uint32_t start = HomeIndex(hash);
            for (uint32_t probe = 0; probe < kFlatCacheCapacity; ++probe) {
                const uint32_t slot = (start + probe) & (kFlatCacheCapacity - 1u);
                const uint64_t h = hashes[slot];
                if (h == 0) {
                    return nullptr;
                }
                if (h == hash && std::memcmp(&keys[slot], &key, sizeof(KeyT)) == 0) {
                    lastUse[slot] = ++clock;
                    return values[slot].Get();
                }
            }
            return nullptr;
        }

        void EvictLru() noexcept {
            uint32_t victim = kFlatCacheCapacity;
            uint32_t minUse = UINT32_MAX;
            for (uint32_t i = 0; i < kFlatCacheCapacity; ++i) {
                if (hashes[i] != 0 && (victim == kFlatCacheCapacity || lastUse[i] < minUse)) {
                    minUse = lastUse[i];
                    victim = i;
                }
            }
            if (victim >= kFlatCacheCapacity) return;

            uint32_t hole = victim;
            uint32_t cur = (hole + 1u) & (kFlatCacheCapacity - 1u);
            while (hashes[cur] != 0) {
                const uint32_t home = HomeIndex(hashes[cur]);
                const uint32_t distHomeCur = (cur - home) & (kFlatCacheCapacity - 1u);
                const uint32_t distHoleCur = (cur - hole) & (kFlatCacheCapacity - 1u);
                if (distHomeCur >= distHoleCur) {
                    hashes[hole] = hashes[cur];
                    keys[hole] = keys[cur];
                    values[hole] = std::move(values[cur]);
                    lastUse[hole] = lastUse[cur];
                    hole = cur;
                }
                cur = (cur + 1u) & (kFlatCacheCapacity - 1u);
            }
            hashes[hole] = 0;
            std::memset(&keys[hole], 0, sizeof(KeyT));
            values[hole].Reset();
            lastUse[hole] = 0;
            if (count > 0) --count;
        }

        ComT* Insert(uint64_t hash, const KeyT& key, Microsoft::WRL::ComPtr<ComT> state) noexcept {
            if (!state) return nullptr;
            if (count >= kFlatCacheCapacity - 1u) {
                EvictLru();
            }
            const uint32_t start = HomeIndex(hash);
            for (uint32_t probe = 0; probe < kFlatCacheCapacity; ++probe) {
                const uint32_t slot = (start + probe) & (kFlatCacheCapacity - 1u);
                if (hashes[slot] == 0) {
                    hashes[slot] = hash;
                    keys[slot] = key;
                    values[slot] = std::move(state);
                    lastUse[slot] = ++clock;
                    ++count;
                    return values[slot].Get();
                }
                if (hashes[slot] == hash && std::memcmp(&keys[slot], &key, sizeof(KeyT)) == 0) {
                    lastUse[slot] = ++clock;
                    return values[slot].Get();
                }
            }
            return nullptr;
        }
    };

    void Init(ID3D11Device* device, RendererPerfCounters* perfCounters = nullptr);
    void Shutdown();
    void InvalidateBindings();

    void SetForceAnisotropic16x(bool enabled);
    bool ForceAnisotropic16x() const { return forceAniso16x_; }

    uint32_t RasterCacheCount() const { return rasterCache_.count; }
    uint32_t DepthCacheCount() const { return depthCache_.count; }
    uint32_t BlendCacheCount() const { return blendCache_.count; }
    uint32_t SamplerCacheCount() const { return samplerCache_.count; }
    bool AreSamplersBound(uint32_t activeMask) const noexcept {
        const uint8_t m = static_cast<uint8_t>(activeMask);
        return (boundSamplerMask_ & m) == m;
    }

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
    FlatStateTable<RasterKeyData, ID3D11RasterizerState> rasterCache_{};
    FlatStateTable<DepthKeyData, ID3D11DepthStencilState> depthCache_{};
    FlatStateTable<BlendKeyData, ID3D11BlendState> blendCache_{};
    FlatStateTable<SamplerKeyData, ID3D11SamplerState> samplerCache_{};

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
    bool forceAniso16x_ = false;
    uint8_t boundSamplerMask_ = 0;
    RendererPerfCounters* perfCounters_ = nullptr;
};

} // namespace Synaptix::Renderer
