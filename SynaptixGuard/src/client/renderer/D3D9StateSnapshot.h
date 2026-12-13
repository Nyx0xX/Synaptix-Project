#pragma once

#include <d3d9.h>
#include <array>
#include <cstdint>
#include <cstring>

namespace Synaptix::Client::Renderer {

static constexpr uint32_t kMaxD3D9RenderStates = 256;
static constexpr uint32_t kMaxD3D9Stages = 8;
static constexpr uint32_t kMaxD3D9Tss = 33;
static constexpr uint32_t kMaxD3D9SamplerStates = 14;
static constexpr uint32_t kMaxD3D9Streams = 4;
static constexpr uint32_t kMaxD3D9Lights = 8;

struct D3D9StreamSlot {
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT offsetInBytes = 0;
    UINT stride = 0;
    UINT freq = 1;
};

struct D3D9StateMask {
    bool isAll = false;
    bool renderState[kMaxD3D9RenderStates]{};
    bool tss[kMaxD3D9Stages][kMaxD3D9Tss]{};
    bool sampler[kMaxD3D9Stages][kMaxD3D9SamplerStates]{};
    bool texture[kMaxD3D9Stages]{};
    bool world = false;
    bool view = false;
    bool projection = false;
    bool texTransform[kMaxD3D9Stages]{};
    bool material = false;
    bool lightData[kMaxD3D9Lights]{};
    bool lightEnable[kMaxD3D9Lights]{};
    bool stream[kMaxD3D9Streams]{};
    bool streamFreq[kMaxD3D9Streams]{};
    bool indexBuffer = false;
    bool fvf = false;
    bool vertexDecl = false;
    bool vertexShader = false;
    bool pixelShader = false;
    bool viewport = false;
    bool scissorRect = false;
};

struct D3D9StateSnapshot {
    uint32_t renderStates[kMaxD3D9RenderStates]{};
    uint32_t tss[kMaxD3D9Stages][kMaxD3D9Tss]{};
    uint32_t samplers[kMaxD3D9Stages][kMaxD3D9SamplerStates]{};
    IDirect3DBaseTexture9* textures[kMaxD3D9Stages]{};

    D3DMATRIX world{};
    D3DMATRIX view{};
    D3DMATRIX projection{};
    D3DMATRIX texTransforms[kMaxD3D9Stages]{};

    D3DMATERIAL9 material{};
    D3DLIGHT9 lights[kMaxD3D9Lights]{};
    BOOL lightEnabled[kMaxD3D9Lights]{};

    D3D9StreamSlot streams[kMaxD3D9Streams]{};
    IDirect3DIndexBuffer9* indexBuffer = nullptr;
    DWORD fvf = 0;
    IDirect3DVertexDeclaration9* vertexDecl = nullptr;
    IDirect3DVertexShader9* vertexShader = nullptr;
    IDirect3DPixelShader9* pixelShader = nullptr;

    D3DVIEWPORT9 viewport{};
    RECT scissorRect{};
    float vsConstF[256 * 4]{};
    float psConstF[224 * 4]{};

    D3D9StateSnapshot() = default;
    ~D3D9StateSnapshot() { ReleaseAllInterfaces(); }
    D3D9StateSnapshot(const D3D9StateSnapshot&) = delete;
    D3D9StateSnapshot& operator=(const D3D9StateSnapshot&) = delete;

    void ReleaseAllInterfaces() {
        for (auto*& tex : textures) {
            if (tex) { tex->Release(); tex = nullptr; }
        }
        for (auto& s : streams) {
            if (s.vb) { s.vb->Release(); s.vb = nullptr; }
        }
        if (indexBuffer) { indexBuffer->Release(); indexBuffer = nullptr; }
        if (vertexDecl) { vertexDecl->Release(); vertexDecl = nullptr; }
        if (vertexShader) { vertexShader->Release(); vertexShader = nullptr; }
        if (pixelShader) { pixelShader->Release(); pixelShader = nullptr; }
    }
};

inline D3DMATRIX MakeIdentityD3DMatrix() {
    D3DMATRIX m{};
    m._11 = 1.0f;
    m._22 = 1.0f;
    m._33 = 1.0f;
    m._44 = 1.0f;
    return m;
}

inline void InitializeDefaultD3D9State(D3D9StateSnapshot& s, uint32_t width, uint32_t height, bool hasDepth) {
    s.ReleaseAllInterfaces();
    std::memset(s.renderStates, 0, sizeof(s.renderStates));
    std::memset(s.tss, 0, sizeof(s.tss));
    std::memset(s.samplers, 0, sizeof(s.samplers));

    s.renderStates[D3DRS_ZENABLE] = hasDepth ? D3DZB_TRUE : D3DZB_FALSE;
    s.renderStates[D3DRS_FILLMODE] = D3DFILL_SOLID;
    s.renderStates[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
    s.renderStates[D3DRS_ZWRITEENABLE] = TRUE;
    s.renderStates[D3DRS_ALPHATESTENABLE] = FALSE;
    s.renderStates[D3DRS_LASTPIXEL] = TRUE;
    s.renderStates[D3DRS_SRCBLEND] = D3DBLEND_ONE;
    s.renderStates[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
    s.renderStates[D3DRS_CULLMODE] = D3DCULL_CCW;
    s.renderStates[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
    s.renderStates[D3DRS_ALPHAREF] = 0;
    s.renderStates[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
    s.renderStates[D3DRS_ALPHABLENDENABLE] = FALSE;
    s.renderStates[D3DRS_FOGENABLE] = FALSE;
    s.renderStates[D3DRS_SPECULARENABLE] = FALSE;
    s.renderStates[D3DRS_STENCILENABLE] = FALSE;
    s.renderStates[D3DRS_STENCILFAIL] = D3DSTENCILOP_KEEP;
    s.renderStates[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
    s.renderStates[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
    s.renderStates[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
    s.renderStates[D3DRS_STENCILREF] = 0;
    s.renderStates[D3DRS_STENCILMASK] = 0xFFFFFFFFu;
    s.renderStates[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFFu;
    s.renderStates[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFFu;
    s.renderStates[D3DRS_CLIPPING] = TRUE;
    s.renderStates[D3DRS_LIGHTING] = TRUE;
    s.renderStates[D3DRS_AMBIENT] = 0;
    s.renderStates[D3DRS_FOGVERTEXMODE] = D3DFOG_NONE;
    s.renderStates[D3DRS_FOGTABLEMODE] = D3DFOG_NONE;
    s.renderStates[D3DRS_COLORVERTEX] = TRUE;
    s.renderStates[D3DRS_LOCALVIEWER] = TRUE;
    s.renderStates[D3DRS_NORMALIZENORMALS] = FALSE;
    s.renderStates[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
    s.renderStates[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
    s.renderStates[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
    s.renderStates[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
    s.renderStates[D3DRS_COLORWRITEENABLE] = 0x0Fu;
    s.renderStates[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
    s.renderStates[D3DRS_SCISSORTESTENABLE] = FALSE;
    s.renderStates[D3DRS_BLENDFACTOR] = 0xFFFFFFFFu;
    s.renderStates[D3DRS_SEPARATEALPHABLENDENABLE] = FALSE;
    s.renderStates[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;
    s.renderStates[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
    s.renderStates[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;

    for (uint32_t st = 0; st < kMaxD3D9Stages; ++st) {
        s.tss[st][D3DTSS_COLOROP] = (st == 0) ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        s.tss[st][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
        s.tss[st][D3DTSS_COLORARG2] = D3DTA_CURRENT;
        s.tss[st][D3DTSS_COLORARG0] = D3DTA_CURRENT;
        s.tss[st][D3DTSS_ALPHAOP] = (st == 0) ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        s.tss[st][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
        s.tss[st][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        s.tss[st][D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
        s.tss[st][D3DTSS_TEXCOORDINDEX] = st;
        s.tss[st][D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;
        s.tss[st][D3DTSS_RESULTARG] = D3DTA_CURRENT;

        s.samplers[st][D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
        s.samplers[st][D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
        s.samplers[st][D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
        s.samplers[st][D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
        s.samplers[st][D3DSAMP_MINFILTER] = D3DTEXF_POINT;
        s.samplers[st][D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
        s.samplers[st][D3DSAMP_MAXANISOTROPY] = 1;
        s.texTransforms[st] = MakeIdentityD3DMatrix();
    }

    s.world = MakeIdentityD3DMatrix();
    s.view = MakeIdentityD3DMatrix();
    s.projection = MakeIdentityD3DMatrix();
    s.material = {};
    s.material.Diffuse = {1.0f, 1.0f, 1.0f, 1.0f};

    std::memset(s.lights, 0, sizeof(s.lights));
    std::memset(s.lightEnabled, 0, sizeof(s.lightEnabled));
    for (auto& stream : s.streams) {
        stream = {};
        stream.freq = 1;
    }

    s.fvf = 0;
    s.viewport = {0, 0, width ? width : 1, height ? height : 1, 0.0f, 1.0f};
    s.scissorRect = {0, 0, static_cast<LONG>(width ? width : 1), static_cast<LONG>(height ? height : 1)};
}

template <typename T>
inline void AssignInterfaceSlot(T*& dst, T* src) {
    if (dst == src) return;
    if (src) src->AddRef();
    if (dst) dst->Release();
    dst = src;
}

inline void BuildStateBlockMask(D3DSTATEBLOCKTYPE type, D3D9StateMask& mask) {
    mask = {};
    if (type == D3DSBT_ALL) {
        mask.isAll = true;
        std::memset(mask.renderState, 1, sizeof(mask.renderState));
        std::memset(mask.tss, 1, sizeof(mask.tss));
        std::memset(mask.sampler, 1, sizeof(mask.sampler));
        std::memset(mask.texture, 1, sizeof(mask.texture));
        mask.world = mask.view = mask.projection = true;
        std::memset(mask.texTransform, 1, sizeof(mask.texTransform));
        mask.material = true;
        std::memset(mask.lightData, 1, sizeof(mask.lightData));
        std::memset(mask.lightEnable, 1, sizeof(mask.lightEnable));
        std::memset(mask.stream, 1, sizeof(mask.stream));
        std::memset(mask.streamFreq, 1, sizeof(mask.streamFreq));
        mask.indexBuffer = true;
        mask.fvf = true;
        mask.vertexDecl = true;
        mask.vertexShader = true;
        mask.pixelShader = true;
        mask.viewport = true;
        mask.scissorRect = true;
        return;
    }

    if (type == D3DSBT_PIXELSTATE) {
        static const DWORD pixelRs[] = {
            D3DRS_ZENABLE, D3DRS_FILLMODE, D3DRS_SHADEMODE, D3DRS_ZWRITEENABLE, D3DRS_ALPHATESTENABLE,
            D3DRS_LASTPIXEL, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_ZFUNC, D3DRS_ALPHAREF,
            D3DRS_ALPHAFUNC, D3DRS_DITHERENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_FOGSTART, D3DRS_FOGEND,
            D3DRS_FOGDENSITY, D3DRS_STENCILENABLE, D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS,
            D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK,
            D3DRS_TEXTUREFACTOR, D3DRS_WRAP0, D3DRS_WRAP1, D3DRS_WRAP2, D3DRS_WRAP3,
            D3DRS_COLORWRITEENABLE, D3DRS_BLENDOP, D3DRS_SCISSORTESTENABLE, D3DRS_SLOPESCALEDEPTHBIAS,
            D3DRS_DEPTHBIAS, D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA,
            D3DRS_BLENDOPALPHA, D3DRS_SRGBWRITEENABLE
        };
        for (DWORD rs : pixelRs) {
            if (rs < kMaxD3D9RenderStates) mask.renderState[rs] = true;
        }
        std::memset(mask.tss, 1, sizeof(mask.tss));
        std::memset(mask.sampler, 1, sizeof(mask.sampler));
        mask.pixelShader = true;
        return;
    }

    if (type == D3DSBT_VERTEXSTATE) {
        static const DWORD vertexRs[] = {
            D3DRS_CULLMODE, D3DRS_FOGENABLE, D3DRS_FOGCOLOR, D3DRS_FOGTABLEMODE, D3DRS_FOGSTART,
            D3DRS_FOGEND, D3DRS_FOGDENSITY, D3DRS_RANGEFOGENABLE, D3DRS_AMBIENT, D3DRS_COLORVERTEX,
            D3DRS_FOGVERTEXMODE, D3DRS_CLIPPING, D3DRS_LIGHTING, D3DRS_SPECULARENABLE,
            D3DRS_LOCALVIEWER, D3DRS_NORMALIZENORMALS, D3DRS_DIFFUSEMATERIALSOURCE,
            D3DRS_SPECULARMATERIALSOURCE, D3DRS_AMBIENTMATERIALSOURCE, D3DRS_EMISSIVEMATERIALSOURCE,
            D3DRS_VERTEXBLEND, D3DRS_CLIPPLANEENABLE, D3DRS_POINTSIZE, D3DRS_POINTSIZE_MIN,
            D3DRS_POINTSPRITEENABLE, D3DRS_POINTSCALEENABLE, D3DRS_POINTSIZE_MAX, D3DRS_MULTISAMPLEANTIALIAS
        };
        for (DWORD rs : vertexRs) {
            if (rs < kMaxD3D9RenderStates) mask.renderState[rs] = true;
        }
        for (uint32_t s = 0; s < kMaxD3D9Stages; ++s) {
            mask.tss[s][D3DTSS_TEXCOORDINDEX] = true;
            mask.tss[s][D3DTSS_TEXTURETRANSFORMFLAGS] = true;
        }
        std::memset(mask.lightData, 1, sizeof(mask.lightData));
        std::memset(mask.lightEnable, 1, sizeof(mask.lightEnable));
        mask.fvf = true;
        mask.vertexDecl = true;
        mask.vertexShader = true;
    }
}

inline void ApplyMaskedSnapshot(D3D9StateSnapshot& dst, const D3D9StateSnapshot& src, const D3D9StateMask& mask) {
    if (mask.isAll) {
        std::memcpy(dst.renderStates, src.renderStates, sizeof(dst.renderStates));
        std::memcpy(dst.tss, src.tss, sizeof(dst.tss));
        std::memcpy(dst.samplers, src.samplers, sizeof(dst.samplers));
        for (uint32_t s = 0; s < kMaxD3D9Stages; ++s) {
            AssignInterfaceSlot(dst.textures[s], src.textures[s]);
        }
        dst.world = src.world;
        dst.view = src.view;
        dst.projection = src.projection;
        std::memcpy(dst.texTransforms, src.texTransforms, sizeof(dst.texTransforms));
        dst.material = src.material;
        std::memcpy(dst.lights, src.lights, sizeof(dst.lights));
        std::memcpy(dst.lightEnabled, src.lightEnabled, sizeof(dst.lightEnabled));
        for (uint32_t i = 0; i < kMaxD3D9Streams; ++i) {
            AssignInterfaceSlot(dst.streams[i].vb, src.streams[i].vb);
            dst.streams[i].offsetInBytes = src.streams[i].offsetInBytes;
            dst.streams[i].stride = src.streams[i].stride;
            dst.streams[i].freq = src.streams[i].freq;
        }
        AssignInterfaceSlot(dst.indexBuffer, src.indexBuffer);
        dst.fvf = src.fvf;
        AssignInterfaceSlot(dst.vertexDecl, src.vertexDecl);
        AssignInterfaceSlot(dst.vertexShader, src.vertexShader);
        AssignInterfaceSlot(dst.pixelShader, src.pixelShader);
        dst.viewport = src.viewport;
        dst.scissorRect = src.scissorRect;
        return;
    }

    for (uint32_t i = 0; i < kMaxD3D9RenderStates; ++i) {
        if (mask.renderState[i]) dst.renderStates[i] = src.renderStates[i];
    }
    for (uint32_t s = 0; s < kMaxD3D9Stages; ++s) {
        for (uint32_t k = 0; k < kMaxD3D9Tss; ++k) {
            if (mask.tss[s][k]) dst.tss[s][k] = src.tss[s][k];
        }
        for (uint32_t k = 0; k < kMaxD3D9SamplerStates; ++k) {
            if (mask.sampler[s][k]) dst.samplers[s][k] = src.samplers[s][k];
        }
        if (mask.texture[s]) AssignInterfaceSlot(dst.textures[s], src.textures[s]);
        if (mask.texTransform[s]) dst.texTransforms[s] = src.texTransforms[s];
    }
    if (mask.world) dst.world = src.world;
    if (mask.view) dst.view = src.view;
    if (mask.projection) dst.projection = src.projection;
    if (mask.material) dst.material = src.material;
    for (uint32_t i = 0; i < kMaxD3D9Lights; ++i) {
        if (mask.lightData[i]) dst.lights[i] = src.lights[i];
        if (mask.lightEnable[i]) dst.lightEnabled[i] = src.lightEnabled[i];
    }
    for (uint32_t i = 0; i < kMaxD3D9Streams; ++i) {
        if (mask.stream[i]) {
            AssignInterfaceSlot(dst.streams[i].vb, src.streams[i].vb);
            dst.streams[i].offsetInBytes = src.streams[i].offsetInBytes;
            dst.streams[i].stride = src.streams[i].stride;
        }
        if (mask.streamFreq[i]) dst.streams[i].freq = src.streams[i].freq;
    }
    if (mask.indexBuffer) AssignInterfaceSlot(dst.indexBuffer, src.indexBuffer);
    if (mask.fvf) dst.fvf = src.fvf;
    if (mask.vertexDecl) AssignInterfaceSlot(dst.vertexDecl, src.vertexDecl);
    if (mask.vertexShader) AssignInterfaceSlot(dst.vertexShader, src.vertexShader);
    if (mask.pixelShader) AssignInterfaceSlot(dst.pixelShader, src.pixelShader);
    if (mask.viewport) dst.viewport = src.viewport;
    if (mask.scissorRect) dst.scissorRect = src.scissorRect;
}

} // namespace Synaptix::Client::Renderer
