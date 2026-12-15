#include "renderer/D3D11StateCache.h"

#include <algorithm>
#include <cstring>

namespace Synaptix::Renderer {

namespace {

inline uint64_t Fmix64(uint64_t k) noexcept {
    k ^= k >> 33;
    k *= 0xFF51AFD7ED558CCDull;
    k ^= k >> 33;
    k *= 0xC4CEB9FE1A85EC53ull;
    k ^= k >> 33;
    return k ? k : 1ull;
}

inline uint64_t HashBytes(const void* data, size_t size) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash ? hash : 1ull;
}

D3D11_COMPARISON_FUNC ToD3DCompare(CompareFunc func) {
    switch (func) {
    case CompareFunc::Never: return D3D11_COMPARISON_NEVER;
    case CompareFunc::Less: return D3D11_COMPARISON_LESS;
    case CompareFunc::Equal: return D3D11_COMPARISON_EQUAL;
    case CompareFunc::LessEqual: return D3D11_COMPARISON_LESS_EQUAL;
    case CompareFunc::Greater: return D3D11_COMPARISON_GREATER;
    case CompareFunc::NotEqual: return D3D11_COMPARISON_NOT_EQUAL;
    case CompareFunc::GreaterEqual: return D3D11_COMPARISON_GREATER_EQUAL;
    case CompareFunc::Always:
    default: return D3D11_COMPARISON_ALWAYS;
    }
}

D3D11_STENCIL_OP ToD3DStencilOp(StencilOp op) {
    switch (op) {
    case StencilOp::Zero: return D3D11_STENCIL_OP_ZERO;
    case StencilOp::Replace: return D3D11_STENCIL_OP_REPLACE;
    case StencilOp::IncrSat: return D3D11_STENCIL_OP_INCR_SAT;
    case StencilOp::DecrSat: return D3D11_STENCIL_OP_DECR_SAT;
    case StencilOp::Invert: return D3D11_STENCIL_OP_INVERT;
    case StencilOp::Incr: return D3D11_STENCIL_OP_INCR;
    case StencilOp::Decr: return D3D11_STENCIL_OP_DECR;
    case StencilOp::Keep:
    default: return D3D11_STENCIL_OP_KEEP;
    }
}

D3D11_BLEND ToD3DColorBlend(BlendFactor factor) {
    switch (factor) {
    case BlendFactor::Zero: return D3D11_BLEND_ZERO;
    case BlendFactor::One: return D3D11_BLEND_ONE;
    case BlendFactor::SrcColor: return D3D11_BLEND_SRC_COLOR;
    case BlendFactor::InvSrcColor: return D3D11_BLEND_INV_SRC_COLOR;
    case BlendFactor::SrcAlpha: return D3D11_BLEND_SRC_ALPHA;
    case BlendFactor::InvSrcAlpha: return D3D11_BLEND_INV_SRC_ALPHA;
    case BlendFactor::DestAlpha: return D3D11_BLEND_DEST_ALPHA;
    case BlendFactor::InvDestAlpha: return D3D11_BLEND_INV_DEST_ALPHA;
    case BlendFactor::DestColor: return D3D11_BLEND_DEST_COLOR;
    case BlendFactor::InvDestColor: return D3D11_BLEND_INV_DEST_COLOR;
    case BlendFactor::SrcAlphaSat: return D3D11_BLEND_SRC_ALPHA_SAT;
    case BlendFactor::BlendFactor: return D3D11_BLEND_BLEND_FACTOR;
    case BlendFactor::InvBlendFactor: return D3D11_BLEND_INV_BLEND_FACTOR;
    default: return D3D11_BLEND_ONE;
    }
}

D3D11_BLEND ToD3DAlphaBlend(BlendFactor factor) {
    switch (factor) {
    case BlendFactor::SrcColor: return D3D11_BLEND_SRC_ALPHA;
    case BlendFactor::InvSrcColor: return D3D11_BLEND_INV_SRC_ALPHA;
    case BlendFactor::DestColor: return D3D11_BLEND_DEST_ALPHA;
    case BlendFactor::InvDestColor: return D3D11_BLEND_INV_DEST_ALPHA;
    default: return ToD3DColorBlend(factor);
    }
}

D3D11_BLEND_OP ToD3DBlendOp(BlendOp op) {
    switch (op) {
    case BlendOp::Subtract: return D3D11_BLEND_OP_SUBTRACT;
    case BlendOp::RevSubtract: return D3D11_BLEND_OP_REV_SUBTRACT;
    case BlendOp::Min: return D3D11_BLEND_OP_MIN;
    case BlendOp::Max: return D3D11_BLEND_OP_MAX;
    case BlendOp::Add:
    default: return D3D11_BLEND_OP_ADD;
    }
}

D3D11_TEXTURE_ADDRESS_MODE ToD3DAddress(TextureAddress mode) {
    switch (mode) {
    case TextureAddress::Mirror: return D3D11_TEXTURE_ADDRESS_MIRROR;
    case TextureAddress::Clamp: return D3D11_TEXTURE_ADDRESS_CLAMP;
    case TextureAddress::Border: return D3D11_TEXTURE_ADDRESS_BORDER;
    case TextureAddress::MirrorOnce: return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
    case TextureAddress::Wrap:
    default: return D3D11_TEXTURE_ADDRESS_WRAP;
    }
}

D3D11_FILTER ToD3DFilter(TextureFilter minF, TextureFilter magF, TextureFilter mipF) {
    if (minF == TextureFilter::Anisotropic || magF == TextureFilter::Anisotropic || mipF == TextureFilter::Anisotropic) {
        return D3D11_FILTER_ANISOTROPIC;
    }
    const bool minLin = (minF == TextureFilter::Linear);
    const bool magLin = (magF == TextureFilter::Linear);
    const bool mipLin = (mipF == TextureFilter::Linear);
    if (!minLin && !magLin && !mipLin) return D3D11_FILTER_MIN_MAG_MIP_POINT;
    if (!minLin && !magLin && mipLin) return D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR;
    if (!minLin && magLin && !mipLin) return D3D11_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT;
    if (!minLin && magLin && mipLin) return D3D11_FILTER_MIN_POINT_MAG_MIP_LINEAR;
    if (minLin && !magLin && !mipLin) return D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
    if (minLin && !magLin && mipLin) return D3D11_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR;
    if (minLin && magLin && !mipLin) return D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    return D3D11_FILTER_MIN_MAG_MIP_LINEAR;
}

} // namespace

void D3D11StateCache::Init(ID3D11Device* device, RendererPerfCounters* perfCounters) {
    Shutdown();
    device_ = device;
    perfCounters_ = perfCounters;
    InvalidateBindings();
}

void D3D11StateCache::Shutdown() {
    rasterCache_.Clear();
    depthCache_.Clear();
    blendCache_.Clear();
    samplerCache_.Clear();
    device_.Reset();
    perfCounters_ = nullptr;
    InvalidateBindings();
}

void D3D11StateCache::SetForceAnisotropic16x(bool enabled) {
    if (forceAniso16x_ != enabled) {
        forceAniso16x_ = enabled;
        std::memset(lastSamplerDescs_, 0, sizeof(lastSamplerDescs_));
        std::memset(lastSamplerHashes_, 0, sizeof(lastSamplerHashes_));
        std::memset(boundSamplers_, 0, sizeof(boundSamplers_));
        boundSamplerMask_ = 0;
    }
}

void D3D11StateCache::InvalidateBindings() {
    std::memset(&lastRasterDesc_, 0, sizeof(lastRasterDesc_));
    std::memset(&lastDepthDesc_, 0, sizeof(lastDepthDesc_));
    std::memset(&lastBlendDesc_, 0, sizeof(lastBlendDesc_));
    std::memset(lastSamplerDescs_, 0, sizeof(lastSamplerDescs_));
    std::memset(boundSamplers_, 0, sizeof(boundSamplers_));
    lastRasterHash_ = 0;
    lastDepthHash_ = 0;
    lastStencilRef_ = 0;
    lastBlendHash_ = 0;
    lastBlendFactorArgb_ = 0;
    std::memset(lastSamplerHashes_, 0, sizeof(lastSamplerHashes_));
    hasBoundRaster_ = false;
    hasBoundDepth_ = false;
    hasBoundBlend_ = false;
    boundSamplerMask_ = 0;
}

void D3D11StateCache::ApplyRasterState(ID3D11DeviceContext* ctx, const RasterStateDesc& desc) {
    if (!device_ || !ctx) return;
    if (hasBoundRaster_ && desc == lastRasterDesc_) return;
    uint32_t slopeBits = 0u;
    std::memcpy(&slopeBits, &desc.slopeScaledDepthBias, sizeof(slopeBits));
    const uint64_t flags =
        (static_cast<uint64_t>(desc.fillMode) & 0x3ull) |
        ((static_cast<uint64_t>(desc.cullMode) & 0x3ull) << 2) |
        ((desc.scissorEnable ? 1ull : 0ull) << 4) |
        ((desc.multisampleEnable ? 1ull : 0ull) << 5) |
        ((desc.antialiasedLineEnable ? 1ull : 0ull) << 6);
    const RasterKeyData key{
        flags | (static_cast<uint64_t>(static_cast<uint32_t>(desc.depthBias)) << 8),
        static_cast<uint64_t>(slopeBits)
    };

    const uint64_t hash = Fmix64(key.lo ^ Fmix64(key.hi + 0x9E3779B97F4A7C15ull));

    ID3D11RasterizerState* resolved = rasterCache_.Find(hash, key);
    if (!resolved) {
        D3D11_RASTERIZER_DESC d{};
        d.FillMode = (desc.fillMode == FillMode::Wireframe) ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
        switch (desc.cullMode) {
        case CullMode::None: d.CullMode = D3D11_CULL_NONE; break;
        case CullMode::CW: d.CullMode = D3D11_CULL_FRONT; break;
        case CullMode::CCW:
        default: d.CullMode = D3D11_CULL_BACK; break;
        }
        d.FrontCounterClockwise = FALSE;
        d.DepthBias = desc.depthBias;
        d.DepthBiasClamp = 0.0f;
        d.SlopeScaledDepthBias = desc.slopeScaledDepthBias;
        d.DepthClipEnable = TRUE;
        d.ScissorEnable = desc.scissorEnable ? TRUE : FALSE;
        d.MultisampleEnable = desc.multisampleEnable ? TRUE : FALSE;
        d.AntialiasedLineEnable = desc.antialiasedLineEnable ? TRUE : FALSE;

        Microsoft::WRL::ComPtr<ID3D11RasterizerState> state;
        if (FAILED(device_->CreateRasterizerState(&d, &state))) return;
        resolved = rasterCache_.Insert(hash, key, std::move(state));
        if (!resolved) return;
    }

    ctx->RSSetState(resolved);
    if (perfCounters_) ++perfCounters_->rasterStateChanges;
    lastRasterDesc_ = desc;
    lastRasterHash_ = hash;
    hasBoundRaster_ = true;
}

void D3D11StateCache::ApplyDepthStencilState(ID3D11DeviceContext* ctx, const DepthStencilStateDesc& desc) {
    if (!device_ || !ctx) return;
    if (hasBoundDepth_ && desc == lastDepthDesc_ && desc.stencilRef == lastStencilRef_) return;
    // Exclude stencilRef from state object key; pass via OMSetDepthStencilState.
    const uint64_t bits =
        (desc.depthEnable ? 1ull : 0ull) |
        ((desc.depthWriteEnable ? 1ull : 0ull) << 1) |
        ((static_cast<uint64_t>(desc.depthFunc) & 0xFull) << 2) |
        ((desc.stencilEnable ? 1ull : 0ull) << 6) |
        (static_cast<uint64_t>(desc.stencilReadMask) << 7) |
        (static_cast<uint64_t>(desc.stencilWriteMask) << 15) |
        ((static_cast<uint64_t>(desc.stencilFail) & 0xFull) << 23) |
        ((static_cast<uint64_t>(desc.stencilZFail) & 0xFull) << 27) |
        ((static_cast<uint64_t>(desc.stencilPass) & 0xFull) << 31) |
        ((static_cast<uint64_t>(desc.stencilFunc) & 0xFull) << 35) |
        ((desc.twoSidedStencil ? 1ull : 0ull) << 39) |
        ((static_cast<uint64_t>(desc.ccwStencilFail) & 0xFull) << 40) |
        ((static_cast<uint64_t>(desc.ccwStencilZFail) & 0xFull) << 44) |
        ((static_cast<uint64_t>(desc.ccwStencilPass) & 0xFull) << 48) |
        ((static_cast<uint64_t>(desc.ccwStencilFunc) & 0xFull) << 52);
    const DepthKeyData key{bits};

    const uint64_t hash = Fmix64(bits);

    ID3D11DepthStencilState* resolved = depthCache_.Find(hash, key);
    if (!resolved) {
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = desc.depthEnable ? TRUE : FALSE;
        d.DepthWriteMask = desc.depthWriteEnable ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        d.DepthFunc = ToD3DCompare(desc.depthFunc);
        d.StencilEnable = desc.stencilEnable ? TRUE : FALSE;
        d.StencilReadMask = desc.stencilReadMask;
        d.StencilWriteMask = desc.stencilWriteMask;

        d.FrontFace.StencilFailOp = ToD3DStencilOp(desc.stencilFail);
        d.FrontFace.StencilDepthFailOp = ToD3DStencilOp(desc.stencilZFail);
        d.FrontFace.StencilPassOp = ToD3DStencilOp(desc.stencilPass);
        d.FrontFace.StencilFunc = ToD3DCompare(desc.stencilFunc);

        if (desc.twoSidedStencil) {
            d.BackFace.StencilFailOp = ToD3DStencilOp(desc.ccwStencilFail);
            d.BackFace.StencilDepthFailOp = ToD3DStencilOp(desc.ccwStencilZFail);
            d.BackFace.StencilPassOp = ToD3DStencilOp(desc.ccwStencilPass);
            d.BackFace.StencilFunc = ToD3DCompare(desc.ccwStencilFunc);
        } else {
            d.BackFace = d.FrontFace;
        }

        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> state;
        if (FAILED(device_->CreateDepthStencilState(&d, &state))) return;
        resolved = depthCache_.Insert(hash, key, std::move(state));
        if (!resolved) return;
    }

    ctx->OMSetDepthStencilState(resolved, desc.stencilRef);
    if (perfCounters_) ++perfCounters_->depthStateChanges;
    lastDepthDesc_ = desc;
    lastDepthHash_ = hash;
    lastStencilRef_ = desc.stencilRef;
    hasBoundDepth_ = true;
}

void D3D11StateCache::ApplyBlendState(ID3D11DeviceContext* ctx, const BlendStateDesc& desc) {
    if (!device_ || !ctx) return;
    if (hasBoundBlend_ && desc == lastBlendDesc_ && desc.blendFactorArgb == lastBlendFactorArgb_) return;
    const uint64_t bits =
        (desc.blendEnable ? 1ull : 0ull) |
        ((static_cast<uint64_t>(desc.srcBlend) & 0xFull) << 1) |
        ((static_cast<uint64_t>(desc.destBlend) & 0xFull) << 5) |
        ((static_cast<uint64_t>(desc.blendOp) & 0x7ull) << 9) |
        ((desc.separateAlphaBlend ? 1ull : 0ull) << 12) |
        ((static_cast<uint64_t>(desc.srcBlendAlpha) & 0xFull) << 13) |
        ((static_cast<uint64_t>(desc.destBlendAlpha) & 0xFull) << 17) |
        ((static_cast<uint64_t>(desc.blendOpAlpha) & 0x7ull) << 21) |
        ((static_cast<uint64_t>(desc.colorWriteMask) & 0xFull) << 24);
    const BlendKeyData key{bits};

    const uint64_t hash = Fmix64(bits);

    ID3D11BlendState* resolved = blendCache_.Find(hash, key);
    if (!resolved) {
        D3D11_BLEND_DESC d{};
        d.AlphaToCoverageEnable = FALSE;
        d.IndependentBlendEnable = FALSE;
        D3D11_RENDER_TARGET_BLEND_DESC& rt = d.RenderTarget[0];
        rt.BlendEnable = desc.blendEnable ? TRUE : FALSE;
        rt.SrcBlend = ToD3DColorBlend(desc.srcBlend);
        rt.DestBlend = ToD3DColorBlend(desc.destBlend);
        rt.BlendOp = ToD3DBlendOp(desc.blendOp);
        if (desc.separateAlphaBlend) {
            rt.SrcBlendAlpha = ToD3DAlphaBlend(desc.srcBlendAlpha);
            rt.DestBlendAlpha = ToD3DAlphaBlend(desc.destBlendAlpha);
            rt.BlendOpAlpha = ToD3DBlendOp(desc.blendOpAlpha);
        } else {
            rt.SrcBlendAlpha = ToD3DAlphaBlend(desc.srcBlend);
            rt.DestBlendAlpha = ToD3DAlphaBlend(desc.destBlend);
            rt.BlendOpAlpha = ToD3DBlendOp(desc.blendOp);
        }
        rt.RenderTargetWriteMask = desc.colorWriteMask & 0x0Fu;

        Microsoft::WRL::ComPtr<ID3D11BlendState> state;
        if (FAILED(device_->CreateBlendState(&d, &state))) return;
        resolved = blendCache_.Insert(hash, key, std::move(state));
        if (!resolved) return;
    }

    const Float4 f = UnpackArgbColor(desc.blendFactorArgb);
    const float blendFactor[4] = {f.x, f.y, f.z, f.w};
    ctx->OMSetBlendState(resolved, blendFactor, 0xFFFFFFFFu);
    if (perfCounters_) ++perfCounters_->blendStateChanges;
    lastBlendDesc_ = desc;
    lastBlendHash_ = hash;
    lastBlendFactorArgb_ = desc.blendFactorArgb;
    hasBoundBlend_ = true;
}

void D3D11StateCache::ApplySamplerStates(ID3D11DeviceContext* ctx,
                                           uint32_t startSlot,
                                           uint32_t count,
                                           const SamplerStateDesc* descs,
                                           uint32_t activeMask) {
    if (!device_ || !ctx || !descs || startSlot >= 8) return;
    const uint32_t clampedCount = (std::min)(count, 8u - startSlot);
    uint32_t firstChanged = clampedCount;
    uint32_t lastChanged = 0;

    for (uint32_t i = 0; i < clampedCount; ++i) {
        const uint32_t slot = startSlot + i;
        const uint8_t bit = static_cast<uint8_t>(1u << slot);
        const bool slotBound = (boundSamplerMask_ & bit) != 0;
        // FF uber pixel shader declares samplers s0..s3; ensure each of those 4 slots is bound at least once.
        if ((activeMask & bit) == 0 && !(slot < 4u && !slotBound)) {
            continue;
        }

        const SamplerStateDesc& s = descs[i];
        if (slotBound && s == lastSamplerDescs_[slot]) {
            continue;
        }

        const bool upgradeAniso = forceAniso16x_ &&
            (s.minFilter == TextureFilter::Linear || s.magFilter == TextureFilter::Linear ||
             s.minFilter == TextureFilter::Anisotropic || s.magFilter == TextureFilter::Anisotropic);

        SamplerKeyData key{};
        std::memset(&key, 0, sizeof(key));
        key.addressU = s.addressU;
        key.addressV = s.addressV;
        key.addressW = s.addressW;
        key.magFilter = s.magFilter;
        key.minFilter = s.minFilter;
        key.mipFilter = s.mipFilter;
        key.forceAniso16x = upgradeAniso ? uint8_t{1} : uint8_t{0};
        key.mipLodBias = s.mipLodBias;
        key.maxMipLevel = s.maxMipLevel;
        key.maxAnisotropy = upgradeAniso ? 16u : s.maxAnisotropy;
        key.borderColorArgb = s.borderColorArgb;

        const uint64_t hash = HashBytes(&key, sizeof(key));
        if (slotBound && lastSamplerHashes_[slot] == hash && s == lastSamplerDescs_[slot]) {
            lastSamplerDescs_[slot] = s;
            continue;
        }

        ID3D11SamplerState* sampler = samplerCache_.Find(hash, key);
        if (!sampler) {
            D3D11_SAMPLER_DESC d{};
            d.Filter = upgradeAniso ? D3D11_FILTER_ANISOTROPIC : ToD3DFilter(s.minFilter, s.magFilter, s.mipFilter);
            d.AddressU = ToD3DAddress(s.addressU);
            d.AddressV = ToD3DAddress(s.addressV);
            d.AddressW = ToD3DAddress(s.addressW);
            d.MipLODBias = upgradeAniso ? (std::max)(-0.5f, (std::min)(s.mipLodBias, 1.0f)) : s.mipLodBias;
            d.MaxAnisotropy = upgradeAniso ? 16u : (std::max)(1u, (std::min)(s.maxAnisotropy, 16u));
            d.ComparisonFunc = D3D11_COMPARISON_NEVER;
            const Float4 bc = UnpackArgbColor(s.borderColorArgb);
            d.BorderColor[0] = bc.x;
            d.BorderColor[1] = bc.y;
            d.BorderColor[2] = bc.z;
            d.BorderColor[3] = bc.w;
            d.MinLOD = static_cast<float>(s.maxMipLevel);
            d.MaxLOD = (s.mipFilter == TextureFilter::None && !upgradeAniso)
                           ? static_cast<float>(s.maxMipLevel)
                           : D3D11_FLOAT32_MAX;

            Microsoft::WRL::ComPtr<ID3D11SamplerState> state;
            if (FAILED(device_->CreateSamplerState(&d, &state))) continue;
            sampler = samplerCache_.Insert(hash, key, std::move(state));
            if (!sampler) continue;
        }

        lastSamplerHashes_[slot] = hash;
        lastSamplerDescs_[slot] = s;
        if (!slotBound || boundSamplers_[slot] != sampler) {
            boundSamplers_[slot] = sampler;
            boundSamplerMask_ |= bit;
            if (i < firstChanged) firstChanged = i;
            if (i > lastChanged) lastChanged = i;
        }
    }

    if (firstChanged <= lastChanged && firstChanged < clampedCount) {
        ctx->PSSetSamplers(startSlot + firstChanged,
                           lastChanged - firstChanged + 1,
                           &boundSamplers_[startSlot + firstChanged]);
        if (perfCounters_) ++perfCounters_->samplerStateChanges;
    }
}

} // namespace Synaptix::Renderer
