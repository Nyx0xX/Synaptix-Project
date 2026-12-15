#include "renderer/FrontendDevice9.h"
#include "renderer/D3D9Bridge.h"
#include "renderer/D3D9ShaderTranslator.h"
#include "renderer/MantaMaterial.h"
#include "nativefix/RefractionSurfaceLeak.h"

#include <intrin.h>
#include <emmintrin.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <DirectXMath.h>

namespace Synaptix::Client::Renderer {

namespace {

std::shared_ptr<GpuTexture> LoadMantaMap(D3D11Renderer& renderer, const wchar_t* filename) {
    wchar_t exe[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!length || length >= MAX_PATH) return {};
    const auto root = std::filesystem::path(exe).parent_path();
    auto path = root / L"Synaptix" / L"Assets" / L"Mounts" / L"Manta" / L"Tex" / filename;
    if (!std::filesystem::exists(path)) {
        path = root / L"item" / L"Mount" / L"Tex" / filename;
    }
    std::ifstream file(path, std::ios::binary);
    std::array<uint32_t,32> header{};
    if (!file.read(reinterpret_cast<char*>(header.data()),sizeof(header)) ||
        header[0] != 0x20534444 || header[1] != 124 || header[3] != 2048 || header[4] != 2048 ||
        header[5] != 8192 || header[7] != 0 || header[19] != 32 || header[20] != 0x41 ||
        header[21] != 0 || header[22] != 32 || header[23] != 0xff0000 || header[24] != 0xff00 ||
        header[25] != 0xff || header[26] != 0xff000000) return {};
    TextureDesc desc{};
    desc.width = desc.height = 2048;
    desc.mipLevels = 0;
    auto texture = renderer.CreateTexture(desc);
    if (!texture) return {};
    // The RF file has a single mip. Build the sampling pyramid in memory
    // to keep the engraving and filigree stable at ordinary riding distance.
    std::vector<uint8_t> pixels(2048 * 8192);
    if (!file.read(reinterpret_cast<char*>(pixels.data()),pixels.size())) return {};
    uint32_t size = 2048;
    renderer.DrainForResourceAccess();
    for (uint32_t level = 0; level < texture->Desc().mipLevels; ++level) {
        renderer.Context()->UpdateSubresource(texture->NativeTexture(),level,nullptr,pixels.data(),size*4,0);
        if (size == 1) break;
        const auto next = size / 2;
        for (uint32_t y=0; y<next; ++y) {
            for (uint32_t x=0; x<next; ++x) {
                const auto* p = &pixels[(2*y*size+2*x)*4];
                auto* out = &pixels[(y*next+x)*4];
                for (unsigned c=0;c<4;++c) out[c] = uint8_t((p[c]+p[c+4]+p[c+4*size]+p[c+4*size+4]+2)/4);
            }
        }
        size = next;
    }
    return texture;
}


// --- Zero-overhead F10 1-Frame Forensic 3D Draw Dumper (Synaptix_DrawDump.log) ---
struct ForensicDrawDumper {
    bool keyWasDown = false;
    bool armed = false;
    bool active = false;
    uint32_t captureIndex = 0;
    uint32_t drawIndex = 0;
    uint32_t skipped2D = 0;
    std::ofstream out;

    static std::filesystem::path GetDumpPath() {
        wchar_t exe[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (!length || length >= MAX_PATH) return L"Synaptix_DrawDump.log";
        return std::filesystem::path(exe).parent_path() / L"Synaptix_DrawDump.log";
    }

    void OnPresent(const D3D9StateSnapshot& st) {
        if (active) {
            char footer[192]{};
            std::snprintf(footer, sizeof(footer),
                "=== END CAPTURE #%u (3dDraws=%u, skipped2D=%u) ===\n\n",
                captureIndex, drawIndex, skipped2D);
            out << footer;
            out.flush();
            out.close();
            active = false;
        }
        const bool keyDown = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
        if (keyDown && !keyWasDown) {
            armed = true;
        }
        keyWasDown = keyDown;

        if (armed) {
            armed = false;
            ++captureIndex;
            drawIndex = 0;
            skipped2D = 0;
            out.open(GetDumpPath(), std::ios::out | std::ios::app);
            if (out.is_open()) {
                active = true;
                const auto& v = st.view;
                char hdr[256]{};
                std::snprintf(hdr, sizeof(hdr),
                    "=== SYNAPTIX D3D11 FORENSIC DRAW CAPTURE #%u (viewT=(%.2f,%.2f,%.2f)) ===\n",
                    captureIndex, v._41, v._42, v._43);
                out << hdr;
            }
        }
    }

    void LogDraw(const char* kind,
                 uint32_t primCount,
                 int32_t baseVertex,
                 uint32_t startIndex,
                 const VertexLayoutDesc& layout,
                 const D3D9StateSnapshot& st,
                 const RasterStateDesc& raster,
                 const DepthStencilStateDesc& depth,
                 const BlendStateDesc& blend,
                 const FixedFunctionState& ff,
                 GpuTexture* const* textures,
                 const SamplerStateDesc* samplers,
                 const ProgrammableDrawDesc* prog) {
        if (!active || !out.is_open()) return;
        for (uint32_t i = 0; i < layout.count; ++i) {
            if (layout.elements[i].usage == VertexUsage::PositionT) {
                ++skipped2D;
                return;
            }
        }
        ++drawIndex;
        if (drawIndex > 2500u) return;

        uint64_t vsHash = 0;
        uint64_t psHash = 0;
        if (st.vertexShader) vsHash = static_cast<FrontendVertexShader9*>(st.vertexShader)->TokenHash();
        if (st.pixelShader) psHash = static_cast<FrontendPixelShader9*>(st.pixelShader)->TokenHash();

        float rawDepthBias = 0.0f;
        float rawSlopeBias = 0.0f;
        std::memcpy(&rawDepthBias, &st.renderStates[D3DRS_DEPTHBIAS], sizeof(float));
        std::memcpy(&rawSlopeBias, &st.renderStates[D3DRS_SLOPESCALEDEPTHBIAS], sizeof(float));

        char line[1024]{};
        std::snprintf(line, sizeof(line),
            "#%04u %s prim=%u bv=%d si=%u fvf=0x%lX vs=%s%llX ps=%s%llX "
            "z=(%u,%u,%u) bias=(%.6g,%d,%.4g) cull=%u "
            "bl=(%u,%u,%u,%u) at=(%u,%u,%u) "
            "ff=(lit=%u,spec=%u,fog=%u,tf=0x%08lX,amb=0x%08lX,matD=(%.2f,%.2f,%.2f,%.2f),matE=(%.2f,%.2f,%.2f))",
            drawIndex, kind, primCount, baseVertex, startIndex,
            static_cast<unsigned long>(st.fvf),
            (prog && prog->vertexShader) ? "0x" : "FF:",
            static_cast<unsigned long long>(vsHash),
            (prog && prog->pixelShader) ? "0x" : "FF:",
            static_cast<unsigned long long>(psHash),
            depth.depthEnable ? 1u : 0u,
            depth.depthWriteEnable ? 1u : 0u,
            static_cast<unsigned>(depth.depthFunc),
            rawDepthBias, raster.depthBias, rawSlopeBias,
            static_cast<unsigned>(raster.cullMode),
            blend.blendEnable ? 1u : 0u,
            static_cast<unsigned>(blend.srcBlend),
            static_cast<unsigned>(blend.destBlend),
            static_cast<unsigned>(blend.blendOp),
            ff.alphaTestEnabled ? 1u : 0u,
            static_cast<unsigned>(ff.alphaFunc),
            static_cast<unsigned>(ff.alphaRef),
            ff.lightingEnabled ? 1u : 0u,
            ff.specularEnabled ? 1u : 0u,
            ff.fogEnabled ? 1u : 0u,
            static_cast<unsigned long>(st.renderStates[D3DRS_TEXTUREFACTOR]),
            static_cast<unsigned long>(st.renderStates[D3DRS_AMBIENT]),
            st.material.Diffuse.r, st.material.Diffuse.g, st.material.Diffuse.b, st.material.Diffuse.a,
            st.material.Emissive.r, st.material.Emissive.g, st.material.Emissive.b);
        out << line;

        for (uint32_t s = 0; s < 4u; ++s) {
            const DWORD cOp = st.tss[s][D3DTSS_COLOROP];
            if (cOp == D3DTOP_DISABLE && !textures[s]) continue;
            const auto* tex = textures[s];
            char sbuf[320]{};
            if (tex) {
                const auto& td = tex->Desc();
                std::snprintf(sbuf, sizeof(sbuf),
                    " | S%u[tex=%p(%ux%u,m=%u,f=%u) c=%lu(%lu,%lu,%lu) a=%lu(%lu,%lu) tci=0x%lX ttf=0x%lX flt=(%u,%u,%u)]",
                    s, static_cast<const void*>(tex), td.width, td.height, td.mipLevels, static_cast<unsigned>(td.format),
                    static_cast<unsigned long>(cOp),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG1]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG2]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG0]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAOP]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAARG1]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAARG2]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_TEXCOORDINDEX]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_TEXTURETRANSFORMFLAGS]),
                    static_cast<unsigned>(samplers[s].minFilter),
                    static_cast<unsigned>(samplers[s].magFilter),
                    static_cast<unsigned>(samplers[s].mipFilter));
            } else {
                std::snprintf(sbuf, sizeof(sbuf),
                    " | S%u[tex=null c=%lu(%lu,%lu,%lu) a=%lu(%lu,%lu) tci=0x%lX ttf=0x%lX]",
                    s,
                    static_cast<unsigned long>(cOp),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG1]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG2]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_COLORARG0]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAOP]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAARG1]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_ALPHAARG2]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_TEXCOORDINDEX]),
                    static_cast<unsigned long>(st.tss[s][D3DTSS_TEXTURETRANSFORMFLAGS]));
            }
            out << sbuf;
        }
        out << "\n";
    }
};

ForensicDrawDumper g_forensicDumper;

// {7E92A4C1-4B8F-48A1-9E32-6F1C8B2D4E91}
static constexpr GUID IID_SynaptixFrontendDevice9 = {
    0x7e92a4c1, 0x4b8f, 0x48a1, {0x9e, 0x32, 0x6f, 0x1c, 0x8b, 0x2d, 0x4e, 0x91}
};

std::vector<DWORD> ExtractShaderBytecode(const DWORD* pFunction) {
    std::vector<DWORD> out;
    if (!pFunction) return out;
    out.push_back(pFunction[0]); // Version token
    size_t i = 1;
    constexpr size_t kMaxTokens = 65536;
    while (i < kMaxTokens) {
        const DWORD tok = pFunction[i];
        out.push_back(tok);
        ++i;
        if (tok == 0x0000FFFFu) {
            break;
        }
        if ((tok & 0xFFFFu) == 0xFFFEu) { // Comment token
            const size_t commentDwords = (tok >> 16u) & 0xFFFFu;
            for (size_t c = 0; c < commentDwords && i < kMaxTokens; ++c, ++i) {
                out.push_back(pFunction[i]);
            }
        }
    }
    return out;
}

void ResolvePresentationDimensions(HWND focusWindow, D3DPRESENT_PARAMETERS& pp) {
    if (pp.Windowed && (pp.BackBufferWidth == 0 || pp.BackBufferHeight == 0)) {
        HWND target = pp.hDeviceWindow ? pp.hDeviceWindow : focusWindow;
        RECT rc{};
        if (target && GetClientRect(target, &rc)) {
            if (pp.BackBufferWidth == 0) pp.BackBufferWidth = static_cast<UINT>((std::max<LONG>)(1, rc.right - rc.left));
            if (pp.BackBufferHeight == 0) pp.BackBufferHeight = static_cast<UINT>((std::max<LONG>)(1, rc.bottom - rc.top));
        }
    }
    if (pp.BackBufferWidth == 0) pp.BackBufferWidth = 800;
    if (pp.BackBufferHeight == 0) pp.BackBufferHeight = 600;
    if (pp.BackBufferFormat == D3DFMT_UNKNOWN) pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    if (pp.BackBufferCount == 0) pp.BackBufferCount = 1;
    if (pp.EnableAutoDepthStencil && pp.AutoDepthStencilFormat == D3DFMT_UNKNOWN) {
        pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    }
}

void MultiplyRowMajor(D3DMATRIX& dst, const D3DMATRIX& a, const D3DMATRIX& b) {
    D3DMATRIX r{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
        }
    }
    dst = r;
}

struct RenderStateDirtyRule {
    uint16_t dirtyBits = 0;
    uint8_t bumpsVs = 0;
    uint8_t bumpsPs = 0;
};

const std::array<RenderStateDirtyRule, kMaxD3D9RenderStates>& GetRenderStateDirtyRules() {
    static const std::array<RenderStateDirtyRule, kMaxD3D9RenderStates> kRules = []() {
        std::array<RenderStateDirtyRule, kMaxD3D9RenderStates> r{};
        auto set = [&](DWORD rs, uint16_t bits, bool vs, bool ps) {
            if (rs < kMaxD3D9RenderStates) {
                r[rs] = {bits, vs ? uint8_t{1} : uint8_t{0}, ps ? uint8_t{1} : uint8_t{0}};
            }
        };
        const uint16_t kRaster = 1u << 0;
        const uint16_t kDepth = 1u << 1;
        const uint16_t kBlend = 1u << 2;
        const uint16_t kFfLight = 1u << 4;
        const uint16_t kFfPs = 1u << 12;

        set(D3DRS_FILLMODE, kRaster, false, false);
        set(D3DRS_CULLMODE, kRaster, false, false);
        set(D3DRS_SCISSORTESTENABLE, kRaster, false, false);
        set(D3DRS_MULTISAMPLEANTIALIAS, kRaster, false, false);
        set(D3DRS_DEPTHBIAS, kRaster, false, false);
        set(D3DRS_SLOPESCALEDEPTHBIAS, kRaster, false, false);

        set(D3DRS_ZENABLE, kDepth, false, false);
        set(D3DRS_ZWRITEENABLE, kDepth, false, false);
        set(D3DRS_ZFUNC, kDepth, false, false);
        set(D3DRS_STENCILENABLE, kDepth, false, false);
        set(D3DRS_STENCILMASK, kDepth, false, false);
        set(D3DRS_STENCILWRITEMASK, kDepth, false, false);
        set(D3DRS_STENCILREF, kDepth, false, false);
        set(D3DRS_STENCILFAIL, kDepth, false, false);
        set(D3DRS_STENCILZFAIL, kDepth, false, false);
        set(D3DRS_STENCILPASS, kDepth, false, false);
        set(D3DRS_STENCILFUNC, kDepth, false, false);
        set(D3DRS_TWOSIDEDSTENCILMODE, kDepth, false, false);
        set(D3DRS_CCW_STENCILFAIL, kDepth, false, false);
        set(D3DRS_CCW_STENCILZFAIL, kDepth, false, false);
        set(D3DRS_CCW_STENCILPASS, kDepth, false, false);
        set(D3DRS_CCW_STENCILFUNC, kDepth, false, false);

        set(D3DRS_ALPHABLENDENABLE, kBlend, false, false);
        set(D3DRS_SRCBLEND, kBlend, false, false);
        set(D3DRS_DESTBLEND, kBlend, false, false);
        set(D3DRS_BLENDOP, kBlend, false, false);
        set(D3DRS_SEPARATEALPHABLENDENABLE, kBlend, false, false);
        set(D3DRS_SRCBLENDALPHA, kBlend, false, false);
        set(D3DRS_DESTBLENDALPHA, kBlend, false, false);
        set(D3DRS_BLENDOPALPHA, kBlend, false, false);
        set(D3DRS_COLORWRITEENABLE, kBlend, false, false);
        set(D3DRS_BLENDFACTOR, kBlend, false, false);

        set(D3DRS_LIGHTING, kFfLight, true, false);
        set(D3DRS_COLORVERTEX, kFfLight, true, false);
        set(D3DRS_NORMALIZENORMALS, kFfLight, true, false);
        set(D3DRS_AMBIENT, kFfLight, true, false);
        set(D3DRS_DIFFUSEMATERIALSOURCE, kFfLight, true, false);
        set(D3DRS_SPECULARMATERIALSOURCE, kFfLight, true, false);
        set(D3DRS_AMBIENTMATERIALSOURCE, kFfLight, true, false);
        set(D3DRS_EMISSIVEMATERIALSOURCE, kFfLight, true, false);
        set(D3DRS_FOGVERTEXMODE, kFfLight, true, false);
        set(D3DRS_FOGTABLEMODE, kFfLight, true, false);
        set(D3DRS_FOGSTART, kFfLight, true, false);
        set(D3DRS_FOGEND, kFfLight, true, false);
        set(D3DRS_FOGDENSITY, kFfLight, true, false);
        set(D3DRS_RANGEFOGENABLE, kFfLight, true, false);

        set(D3DRS_SPECULARENABLE, kFfLight | kFfPs, true, true);
        set(D3DRS_FOGENABLE, kFfLight | kFfPs, true, true);

        set(D3DRS_TEXTUREFACTOR, kFfPs, false, true);
        set(D3DRS_FOGCOLOR, kFfPs, false, true);
        set(D3DRS_ALPHATESTENABLE, kFfPs, false, true);
        set(D3DRS_ALPHAFUNC, kFfPs, false, true);
        set(D3DRS_ALPHAREF, kFfPs, false, true);
        return r;
    }();
    return kRules;
}

struct ScopedDeviceCycleTimer {
    D3D11Renderer* backend = nullptr;
    void (D3D11Renderer::*addFn)(uint64_t) = nullptr;
    uint64_t startTsc = 0;

    ScopedDeviceCycleTimer(bool enabled, D3D11Renderer* b, void (D3D11Renderer::*fn)(uint64_t))
        : backend(enabled ? b : nullptr), addFn(fn), startTsc(enabled ? __rdtsc() : 0) {}
    ~ScopedDeviceCycleTimer() {
        if (backend) {
            (backend->*addFn)(__rdtsc() - startTsc);
        }
    }
};

template <typename ConcreteT, typename BaseT>
__forceinline void AssignInterfaceSlotFast(BaseT*& slot, BaseT* value) noexcept {
    if (slot == value) return;
    if (value) static_cast<ConcreteT*>(value)->AddRefFast();
    if (slot) static_cast<ConcreteT*>(slot)->ReleaseFast();
    slot = value;
}

inline bool UpdateShaderConstF(float* dst, const float* src, uint32_t floatCount, uint64_t& version) {
    auto* dstU = reinterpret_cast<uint32_t*>(dst);
    const auto* srcU = reinterpret_cast<const uint32_t*>(src);
    bool changed = false;
    uint32_t i = 0;
    const __m128i expMask = _mm_set1_epi32(0x7F800000);
    __m128i diffAccum = _mm_setzero_si128();
    for (; i + 4u <= floatCount; i += 4u) {
        const __m128i s = _mm_loadu_si128(reinterpret_cast<const __m128i*>(srcU + i));
        const __m128i isBad = _mm_cmpeq_epi32(_mm_and_si128(s, expMask), expMask);
        const __m128i clean = _mm_andnot_si128(isBad, s);
        const __m128i d = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dstU + i));
        diffAccum = _mm_or_si128(diffAccum, _mm_xor_si128(d, clean));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dstU + i), clean);
    }
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(diffAccum, _mm_setzero_si128())) != 0xFFFF) {
        changed = true;
    }
    for (; i < floatCount; ++i) {
        const uint32_t bits = srcU[i];
        const uint32_t cleanBits = ((bits & 0x7F800000u) == 0x7F800000u) ? 0u : bits;
        if (dstU[i] != cleanBits) {
            dstU[i] = cleanBits;
            changed = true;
        }
    }
    if (changed) {
        ++version;
    }
    return changed;
}

inline void WriteShaderConstFNoDiff(float* dst, const float* src, uint32_t floatCount, uint64_t& version) {
    auto* dstU = reinterpret_cast<uint32_t*>(dst);
    const auto* srcU = reinterpret_cast<const uint32_t*>(src);
    uint32_t i = 0;
    const __m128i expMask = _mm_set1_epi32(0x7F800000);
    for (; i + 4u <= floatCount; i += 4u) {
        const __m128i s = _mm_loadu_si128(reinterpret_cast<const __m128i*>(srcU + i));
        const __m128i isBad = _mm_cmpeq_epi32(_mm_and_si128(s, expMask), expMask);
        const __m128i clean = _mm_andnot_si128(isBad, s);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dstU + i), clean);
    }
    for (; i < floatCount; ++i) {
        const uint32_t bits = srcU[i];
        dstU[i] = ((bits & 0x7F800000u) == 0x7F800000u) ? 0u : bits;
    }
    ++version;
}

inline uint64_t HashBytesFnv1a64(uint64_t h, const void* ptr, size_t bytes) {
    // Stage F: 2-lane unrolled 64-bit hash to break serial imul dependency chain.
    const auto* qwords = reinterpret_cast<const uint64_t*>(ptr);
    const size_t qcount = bytes / sizeof(uint64_t);
    uint64_t h0 = h;
    uint64_t h1 = h ^ 0x9E3779B97F4A7C15ull;
    size_t i = 0;
    for (; i + 1u < qcount; i += 2u) {
        h0 ^= qwords[i];
        h0 *= 1099511628211ull;
        h1 ^= qwords[i + 1u];
        h1 *= 1099511628211ull;
    }
    if (i < qcount) {
        h0 ^= qwords[i];
        h0 *= 1099511628211ull;
    }
    h = h0 ^ (h1 * 0x9E3779B97F4A7C15ull);
    const auto* tail = reinterpret_cast<const uint8_t*>(ptr) + qcount * sizeof(uint64_t);
    for (size_t t = qcount * sizeof(uint64_t); t < bytes; ++t) {
        h ^= tail[t - qcount * sizeof(uint64_t)];
        h *= 1099511628211ull;
    }
    return h;
}

} // namespace

FrontendDevice9::FrontendDevice9() {
    std::memset(crowdHashSlots_, 0xFF, sizeof(crowdHashSlots_));
    for (int i = 0; i < 256; ++i) {
        const WORD v = static_cast<WORD>(i * 257);
        gammaRamp_.red[i] = v;
        gammaRamp_.green[i] = v;
        gammaRamp_.blue[i] = v;
    }
}

FrontendDevice9::~FrontendDevice9() {
    ReleaseCrowdBucketsWithoutDraw();
    if (tracker_) {
        tracker_->device = nullptr;
    }
    state_.ReleaseAllInterfaces();
    recorded_.ReleaseAllInterfaces();
    for (auto*& rt : activeRts_) {
        if (rt) { rt->Release(); rt = nullptr; }
    }
    if (activeDsv_) { activeDsv_->Release(); activeDsv_ = nullptr; }
    if (backBufferCom_) { backBufferCom_->Release(); backBufferCom_ = nullptr; }
    if (autoDepthCom_) { autoDepthCom_->Release(); autoDepthCom_ = nullptr; }
    if (tracker_ && tracker_->backend) {
        tracker_->backend->Shutdown();
    }
    if (parentDirect3D_) {
        parentDirect3D_->Release();
        parentDirect3D_ = nullptr;
    }
}

HRESULT FrontendDevice9::Initialize(const DeviceCreateConfig& config,
                                    D3DPRESENT_PARAMETERS* ioPresentParams,
                                    std::string* outError) {
    if (!ioPresentParams) return D3DERR_INVALIDCALL;
    config_ = config;
    presentParams_ = *ioPresentParams;
    caps_ = config.caps;
    parentDirect3D_ = config.parentDirect3D;
    if (parentDirect3D_) parentDirect3D_->AddRef();

    HWND hwnd = presentParams_.hDeviceWindow ? presentParams_.hDeviceWindow : config_.focusWindow;
    ResolvePresentationDimensions(hwnd, presentParams_);
    *ioPresentParams = presentParams_;

    tracker_ = std::make_shared<DevicePoolTracker>();
    tracker_->device = this;
    tracker_->backend = std::make_shared<D3D11Renderer>();
    tracker_->unimplementedLog = config_.unimplementedLog;

    RendererInitParams rp{};
    rp.hwnd = hwnd;
    rp.width = presentParams_.BackBufferWidth;
    rp.height = presentParams_.BackBufferHeight;
    rp.windowed = presentParams_.Windowed != FALSE;
    rp.backBufferFormat = ToPixelFormat(presentParams_.BackBufferFormat);
    if (rp.backBufferFormat == PixelFormat::Unknown) rp.backBufferFormat = PixelFormat::B8G8R8X8_UNORM;
    rp.autoDepthStencil = presentParams_.EnableAutoDepthStencil != FALSE;
    rp.depthStencilFormat = ToPixelFormat(presentParams_.AutoDepthStencilFormat);
    if (rp.depthStencilFormat == PixelFormat::Unknown) rp.depthStencilFormat = PixelFormat::D24_UNORM_S8_UINT;
    rp.enableDebugLayer = config_.enableDebugLayer;

    if (!tracker_->backend->Init(rp, outError)) {
        return D3DERR_NOTAVAILABLE;
    }

    backBufferCom_ = new FrontendSurface9(
        tracker_,
        tracker_->backend->DefaultBackBuffer(),
        D3DPOOL_DEFAULT,
        D3DUSAGE_RENDERTARGET,
        presentParams_.BackBufferFormat,
        false);
    if (rp.autoDepthStencil && tracker_->backend->DefaultDepthStencil()) {
        autoDepthCom_ = new FrontendSurface9(
            tracker_,
            tracker_->backend->DefaultDepthStencil(),
            D3DPOOL_DEFAULT,
            D3DUSAGE_DEPTHSTENCIL,
            presentParams_.AutoDepthStencilFormat,
            false);
    }

    activeRts_[0] = backBufferCom_;
    if (activeRts_[0]) activeRts_[0]->AddRef();
    activeDsv_ = autoDepthCom_;
    if (activeDsv_) activeDsv_->AddRef();

    InitializeDefaultD3D9State(state_, presentParams_.BackBufferWidth, presentParams_.BackBufferHeight, rp.autoDepthStencil);
    dirtyFlags_ = kDirtyAll;
    pendingSyncMask_ = kSyncAll;
    samplerDirtyMask_ = 0xFFu;
    curMaxActiveTextureSlot_ = kMaxSamplerSlots;
    prevMaxActiveTextureSlot_ = kMaxSamplerSlots;
    prevMaxActiveStream_ = kMaxD3D9Streams;
    targetsDirty_ = false;
    ++ffWorldVersion_;
    ++ffVsVersion_;
    ++ffPsVersion_;
    ++progVsConstVersion_;
    ++progPsConstVersion_;
    baseVsConstHighWater_ = 0u;
    activeBoneEndReg_ = 0u;
    SyncTargetsToBackend();
    return D3D_OK;
}

void FrontendDevice9::SetTimingEnabled(bool enabled) {
    timingEnabled_ = enabled;
    if (tracker_) {
        tracker_->timingEnabled = enabled;
        if (tracker_->backend) {
            tracker_->backend->SetTimingEnabled(enabled);
        }
    }
}

void FrontendDevice9::SetSuppressBridgeTiming(bool suppress) {
    if (tracker_) {
        tracker_->suppressBridgeTiming = suppress;
    }
}

void FrontendDevice9::BeginSceneScale(float scale) {
    if (!tracker_ || !tracker_->backend) return;
    FlushDirtyTargets();
    tracker_->backend->Begin3DSceneScale(scale);
}

void FrontendDevice9::ResolveSceneScale() {
    if (!tracker_ || !tracker_->backend) return;
    FlushDirtyTargets();
    tracker_->backend->Resolve3DSceneScale();
}

float FrontendDevice9::SceneScale() const {
    if (!tracker_ || !tracker_->backend) return 1.0f;
    return tracker_->backend->SceneRenderScale();
}

bool FrontendDevice9::BackBufferSize(uint32_t& outWidth, uint32_t& outHeight) const {
    if (!tracker_ || !tracker_->backend) {
        outWidth = 0;
        outHeight = 0;
        return false;
    }
    outWidth = tracker_->backend->Width();
    outHeight = tracker_->backend->Height();
    return outWidth > 0 && outHeight > 0;
}

void FrontendDevice9::SetForceAnisotropic16x(bool enabled) {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->SetForceAnisotropic16x(enabled);
    }
}

void FrontendDevice9::PrewarmShaders() {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->PrewarmCommonShaders();
    }
}

bool FrontendDevice9::QueryD3D11Handles(ID3D11Device** outDevice,
                                         ID3D11DeviceContext** outContext,
                                         ID3D11RenderTargetView** outBackBufferRtv) {
    if (!tracker_ || !tracker_->backend) return false;
    return tracker_->backend->QueryD3D11Handles(outDevice, outContext, outBackBufferRtv);
}

void FrontendDevice9::BeginImGuiDX11Pass() {
    if (!tracker_ || !tracker_->backend) return;
    FlushDirtyTargets();
    tracker_->backend->BeginImGuiDX11Pass();
}

void FrontendDevice9::EndImGuiDX11Pass() {
    if (!tracker_ || !tracker_->backend) return;
    tracker_->backend->EndImGuiDX11Pass();
    targetsDirty_ = true;
    dirtyFlags_ |= kDirtyAll;
    pendingSyncMask_ |= Synaptix::Renderer::kSyncAll;
}

void FrontendDevice9::SetCommandRingEnabled(bool enabled) {
    if (!tracker_ || !tracker_->backend) return;
    FlushDirtyTargets();
    tracker_->backend->SetCommandRingEnabled(enabled);
}

bool FrontendDevice9::IsCommandRingEnabled() const {
    return tracker_ && tracker_->backend && tracker_->backend->IsCommandRingEnabled();
}

void FrontendDevice9::DrainCommandRing() {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->DrainCommandRing();
    }
}

uint32_t FrontendDevice9::UploadCrowdBones(const D3DMATRIX* matrices, uint32_t matrixCount) {
    if (!tracker_ || !tracker_->backend || !matrices || matrixCount == 0) return UINT32_MAX;
    constexpr uint32_t kStackMax = 128u;
    Float4x4 stackBuf[kStackMax]{};
    std::vector<Float4x4> heapBuf;
    Float4x4* converted = stackBuf;
    if (matrixCount > kStackMax) {
        heapBuf.resize(matrixCount);
        converted = heapBuf.data();
    }
    for (uint32_t i = 0; i < matrixCount; ++i) {
        converted[i] = FromD3DMatrix(matrices[i]);
    }
    return tracker_->backend->UploadCrowdBoneAtlas(converted, matrixCount);
}

void FrontendDevice9::ResetCrowdBones() {
    if (tracker_ && tracker_->backend) {
        tracker_->backend->ResetCrowdBoneAtlas();
    }
}

bool FrontendDevice9::SubmitCrowdBatch(const BridgeCrowdMeshPacket& packet,
                                       const BridgeCrowdInstance* instances,
                                       uint32_t instanceCount) {
    if (!tracker_ || !tracker_->backend || !packet.vertexBuffer || !packet.indexBuffer ||
        !instances || instanceCount == 0 || packet.primCount == 0) {
        return false;
    }

    FlushDirtyTargets();
    EnsureDrawStateSynced();

    CrowdBatchDesc desc{};
    desc.primType = PrimitiveType::TriangleList;
    desc.baseVertexIndex = packet.baseVertexIndex;
    desc.startIndex = packet.startIndex;
    desc.primCount = packet.primCount;
    desc.vertexStride = packet.vertexStride;
    desc.vertexOffset = packet.vertexOffset;
    desc.indexIs32Bit = packet.indexIs32Bit;

    if (packet.vertexDecl) {
        desc.layout = static_cast<FrontendVertexDeclaration9*>(packet.vertexDecl)->Layout();
    } else if (packet.fvf != 0) {
        uint32_t fvfStride = 0;
        if (!ConvertFvfToLayout(packet.fvf, desc.layout, fvfStride)) {
            return false;
        }
        if (desc.vertexStride == 0) {
            desc.vertexStride = fvfStride;
        }
    } else {
        if (!EnsureLayoutResolved()) {
            return false;
        }
        desc.layout = cachedLayout_;
    }

    if (desc.layout.count == 0 || desc.vertexStride == 0) {
        return false;
    }

    for (uint32_t i = 0; i < desc.layout.count; ++i) {
        const VertexElement& elem = desc.layout.elements[i];
        if (elem.usage == VertexUsage::BlendWeight && desc.boneWeightOffset == 0xFFFFFFFFu) {
            desc.boneWeightOffset = elem.offset;
        } else if (elem.usage == VertexUsage::BlendIndices && desc.boneIndexOffset == 0xFFFFFFFFu) {
            desc.boneIndexOffset = elem.offset;
        }
    }

    desc.raster = cachedRaster_;
    desc.depthStencil = cachedDepth_;
    desc.blend = cachedBlend_;
    desc.blend.blendEnable = packet.alphaBlend;
    if (packet.alphaBlend && !cachedBlend_.blendEnable) {
        desc.blend.srcBlend = BlendFactor::SrcAlpha;
        desc.blend.destBlend = BlendFactor::InvSrcAlpha;
        desc.blend.blendOp = BlendOp::Add;
    }
    desc.ffState = cachedFF_;
    desc.ffState.alphaTestEnabled = packet.alphaTest;
    if (packet.alphaTest) {
        if (!cachedFF_.alphaTestEnabled) {
            desc.ffState.alphaFunc = CompareFunc::GreaterEqual;
        }
        desc.ffState.alphaRef = packet.alphaRef;
    }
    desc.viewport = cachedViewport_;
    desc.scissor = cachedScissor_;

    GpuTexture* textures[4]{};
    for (uint32_t s = 0; s < 4u; ++s) {
        if (packet.textures[s] && packet.textures[s]->GetType() == D3DRTYPE_TEXTURE) {
            textures[s] = static_cast<FrontendTexture9*>(packet.textures[s])->BackingRaw();
        }
    }

    constexpr uint32_t kStackInstMax = 64u;
    CrowdInstanceData stackInst[kStackInstMax]{};
    std::vector<CrowdInstanceData> heapInst;
    CrowdInstanceData* outInst = stackInst;
    if (instanceCount > kStackInstMax) {
        heapInst.resize(instanceCount);
        outInst = heapInst.data();
    }
    for (uint32_t i = 0; i < instanceCount; ++i) {
        outInst[i].world = FromD3DMatrix(instances[i].world);
        outInst[i].boneOffset = instances[i].boneOffset;
        outInst[i].boneCount = instances[i].boneCount;
        outInst[i].tintArgb = instances[i].tintArgb;
        outInst[i].flags = instances[i].flags;
    }

    auto* vb = static_cast<FrontendVertexBuffer9*>(packet.vertexBuffer)->BackingRaw();
    auto* ib = static_cast<FrontendIndexBuffer9*>(packet.indexBuffer)->BackingRaw();
    return tracker_->backend->DrawIndexedInstancedCrowd(
        desc, vb, ib, textures, cachedSamplers_, 4u, outInst, instanceCount);
}

void FrontendDevice9::SyncTargetsToBackend() {
    if (!tracker_ || !tracker_->backend) return;
    GpuSurface* rts[4]{};
    for (uint32_t i = 0; i < 4; ++i) {
        if (activeRts_[i]) rts[i] = activeRts_[i]->BackingRaw();
    }
    GpuSurface* dsv = activeDsv_ ? activeDsv_->BackingRaw() : nullptr;
    tracker_->backend->SetRenderTargetsRaw(4, rts, dsv);
}

void FrontendDevice9::FlushDirtyTargets() {
    if (targetsDirty_) {
        SyncTargetsToBackend();
        targetsDirty_ = false;
    }
}

void FrontendDevice9::CaptureStateBlock(D3D9StateSnapshot& target, const D3D9StateMask& mask) const {
    ApplyMaskedSnapshot(target, state_, mask);
}

void FrontendDevice9::ApplyStateBlock(const D3D9StateSnapshot& source, const D3D9StateMask& mask) {
    if (tracker_ && tracker_->backend) tracker_->backend->RecordStateBlockApply();
    const auto& rsRules = GetRenderStateDirtyRules();
    bool bumpVs = false;
    bool bumpPs = false;
    bool bumpWorld = false;
    uint32_t addedDirty = 0u;

    const bool all = mask.isAll;
    {
        uint32_t i = 0u;
        for (; i + 4u <= kMaxD3D9RenderStates; i += 4u) {
            const __m128i cur = _mm_loadu_si128(reinterpret_cast<const __m128i*>(&state_.renderStates[i]));
            const __m128i src = _mm_loadu_si128(reinterpret_cast<const __m128i*>(&source.renderStates[i]));
            if (_mm_movemask_epi8(_mm_cmpeq_epi32(cur, src)) != 0xFFFF) {
                for (uint32_t j = 0u; j < 4u; ++j) {
                    const uint32_t idx = i + j;
                    if ((all || mask.renderState[idx]) && state_.renderStates[idx] != source.renderStates[idx]) {
                        state_.renderStates[idx] = source.renderStates[idx];
                        const RenderStateDirtyRule& rule = rsRules[idx];
                        addedDirty |= rule.dirtyBits;
                        if (rule.bumpsVs) bumpVs = true;
                        if (rule.bumpsPs) bumpPs = true;
                    }
                }
            }
        }
        for (; i < kMaxD3D9RenderStates; ++i) {
            if ((all || mask.renderState[i]) && state_.renderStates[i] != source.renderStates[i]) {
                state_.renderStates[i] = source.renderStates[i];
                const RenderStateDirtyRule& rule = rsRules[i];
                addedDirty |= rule.dirtyBits;
                if (rule.bumpsVs) bumpVs = true;
                if (rule.bumpsPs) bumpPs = true;
            }
        }
    }
    for (uint32_t s = 0; s < kMaxD3D9Stages; ++s) {
        bool stageTssChanged = false;
        for (uint32_t k = 0; k < kMaxD3D9Tss; ++k) {
            if ((all || mask.tss[s][k]) && state_.tss[s][k] != source.tss[s][k]) {
                state_.tss[s][k] = source.tss[s][k];
                if (s < 4u) {
                    stageTssChanged = true;
                    if (k == D3DTSS_TEXCOORDINDEX || k == D3DTSS_TEXTURETRANSFORMFLAGS) bumpVs = true;
                    bumpPs = true;
                }
            }
        }
        if (stageTssChanged) {
            addedDirty |= kDirtyFfStages;
            dirtyStageMask_ |= static_cast<uint8_t>(1u << s);
        }
        bool stageSampChanged = false;
        for (uint32_t k = 0; k < kMaxD3D9SamplerStates; ++k) {
            if ((all || mask.sampler[s][k]) && state_.samplers[s][k] != source.samplers[s][k]) {
                state_.samplers[s][k] = source.samplers[s][k];
                stageSampChanged = true;
            }
        }
        if (stageSampChanged) {
            addedDirty |= kDirtySamplers;
            samplerDirtyMask_ |= static_cast<uint8_t>(1u << s);
        }
        if ((all || mask.texture[s]) && state_.textures[s] != source.textures[s]) {
            const bool hadTex = (state_.textures[s] != nullptr);
            const bool hasTex = (source.textures[s] != nullptr);
            AssignInterfaceSlotFast<FrontendTexture9>(state_.textures[s], source.textures[s]);
            addedDirty |= kDirtyTextures;
            dirtyTextureMask_ |= static_cast<uint8_t>(1u << s);
            if (hadTex != hasTex) bumpPs = true;
        }
        if ((all || mask.texTransform[s]) && std::memcmp(&state_.texTransforms[s], &source.texTransforms[s], sizeof(D3DMATRIX)) != 0) {
            state_.texTransforms[s] = source.texTransforms[s];
            addedDirty |= kDirtyFfTransforms;
            bumpVs = true;
        }
    }
    if ((all || mask.world) && std::memcmp(&state_.world, &source.world, sizeof(D3DMATRIX)) != 0) {
        state_.world = source.world;
        addedDirty |= kDirtyFfWorld;
        bumpWorld = true;
    }
    if ((all || mask.view) && std::memcmp(&state_.view, &source.view, sizeof(D3DMATRIX)) != 0) {
        state_.view = source.view;
        addedDirty |= kDirtyFfTransforms;
        bumpVs = true;
    }
    if ((all || mask.projection) && std::memcmp(&state_.projection, &source.projection, sizeof(D3DMATRIX)) != 0) {
        state_.projection = source.projection;
        addedDirty |= kDirtyFfTransforms;
        bumpVs = true;
    }
    if ((all || mask.material) && std::memcmp(&state_.material, &source.material, sizeof(D3DMATERIAL9)) != 0) {
        state_.material = source.material;
        addedDirty |= kDirtyFfLighting;
        bumpVs = true;
    }
    for (uint32_t i = 0; i < kMaxD3D9Lights; ++i) {
        if ((all || mask.lightData[i]) && std::memcmp(&state_.lights[i], &source.lights[i], sizeof(D3DLIGHT9)) != 0) {
            state_.lights[i] = source.lights[i];
            addedDirty |= kDirtyFfLighting;
            bumpVs = true;
        }
        if ((all || mask.lightEnable[i]) && state_.lightEnabled[i] != source.lightEnabled[i]) {
            state_.lightEnabled[i] = source.lightEnabled[i];
            addedDirty |= kDirtyFfLighting;
            bumpVs = true;
        }
    }
    for (uint32_t i = 0; i < kMaxD3D9Streams; ++i) {
        if (all || mask.stream[i]) {
            AssignInterfaceSlotFast<FrontendVertexBuffer9>(state_.streams[i].vb, source.streams[i].vb);
            state_.streams[i].offsetInBytes = source.streams[i].offsetInBytes;
            state_.streams[i].stride = source.streams[i].stride;
        }
        if (all || mask.streamFreq[i]) {
            state_.streams[i].freq = source.streams[i].freq;
        }
    }
    if (all || mask.indexBuffer) AssignInterfaceSlotFast<FrontendIndexBuffer9>(state_.indexBuffer, source.indexBuffer);
    if ((all || mask.fvf) && state_.fvf != source.fvf) {
        state_.fvf = source.fvf;
        addedDirty |= kDirtyLayout;
        cachedLayoutValid_ = false;
    }
    if ((all || mask.vertexDecl) && state_.vertexDecl != source.vertexDecl) {
        AssignInterfaceSlotFast<FrontendVertexDeclaration9>(state_.vertexDecl, source.vertexDecl);
        addedDirty |= kDirtyLayout;
        cachedLayoutValid_ = false;
    }
    if ((all || mask.vertexShader) && state_.vertexShader != source.vertexShader) {
        AssignInterfaceSlotFast<FrontendVertexShader9>(state_.vertexShader, source.vertexShader);
        lastInstVsObj_ = nullptr;
        lastInstGpuVs_ = nullptr;
    }
    if ((all || mask.pixelShader) && state_.pixelShader != source.pixelShader) {
        AssignInterfaceSlotFast<FrontendPixelShader9>(state_.pixelShader, source.pixelShader);
    }
    if ((all || mask.viewport) && std::memcmp(&state_.viewport, &source.viewport, sizeof(D3DVIEWPORT9)) != 0) {
        state_.viewport = source.viewport;
        addedDirty |= kDirtyViewport;
    }
    if ((all || mask.scissorRect) && std::memcmp(&state_.scissorRect, &source.scissorRect, sizeof(RECT)) != 0) {
        state_.scissorRect = source.scissorRect;
        addedDirty |= kDirtyScissor;
    }
    dirtyFlags_ |= addedDirty;
    if (bumpWorld) ++ffWorldVersion_;
    if (bumpVs) ++ffVsVersion_;
    if (bumpPs) ++ffPsVersion_;
    if (addedDirty & (kDirtyRaster | kDirtyDepth | kDirtyBlend | kDirtySamplers | kDirtyViewport | kDirtyScissor)) {
        crowdRenderStateDirty_ = true;
    }
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDirect3DDevice9) ||
        riid == IID_SynaptixFrontendDevice9) {
        *ppvObj = this;
        AddRef();
        return S_OK;
    }
    *ppvObj = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE FrontendDevice9::AddRef() { return ++refCount_; }
ULONG STDMETHODCALLTYPE FrontendDevice9::Release() {
    const ULONG c = --refCount_;
    if (c == 0) delete this;
    return c;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::TestCooperativeLevel() {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (!tracker_->backend->IsDeviceLost()) return D3D_OK;
    HWND hwnd = presentParams_.hDeviceWindow ? presentParams_.hDeviceWindow : config_.focusWindow;
    if (!tracker_->backend->IsDeviceResetReady() || (hwnd && IsIconic(hwnd))) {
        return D3DERR_DEVICELOST;
    }
    return D3DERR_DEVICENOTRESET;
}
UINT STDMETHODCALLTYPE FrontendDevice9::GetAvailableTextureMem() { return 1024u * 1024u * 1024u; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::EvictManagedResources() { return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetDirect3D(IDirect3D9** ppD3D9) {
    if (!ppD3D9 || !parentDirect3D_) return D3DERR_INVALIDCALL;
    parentDirect3D_->AddRef();
    *ppD3D9 = parentDirect3D_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetDeviceCaps(D3DCAPS9* pCaps) {
    if (!pCaps) return D3DERR_INVALIDCALL;
    *pCaps = caps_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetDisplayMode(UINT, D3DDISPLAYMODE* pMode) {
    if (!pMode) return D3DERR_INVALIDCALL;
    pMode->Width = presentParams_.BackBufferWidth;
    pMode->Height = presentParams_.BackBufferHeight;
    pMode->RefreshRate = 60;
    pMode->Format = (presentParams_.BackBufferFormat == D3DFMT_UNKNOWN) ? D3DFMT_X8R8G8B8 : presentParams_.BackBufferFormat;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* pParameters) {
    if (!pParameters) return D3DERR_INVALIDCALL;
    pParameters->AdapterOrdinal = config_.adapter;
    pParameters->DeviceType = config_.deviceType;
    pParameters->hFocusWindow = config_.focusWindow;
    pParameters->BehaviorFlags = config_.behaviorFlags;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetCursorProperties(UINT, UINT, IDirect3DSurface9*) { return D3D_OK; }
void STDMETHODCALLTYPE FrontendDevice9::SetCursorPosition(int, int, DWORD) {}
BOOL STDMETHODCALLTYPE FrontendDevice9::ShowCursor(BOOL) { return TRUE; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::CreateAdditionalSwapChain");
    return E_NOTIMPL;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetSwapChain(UINT, IDirect3DSwapChain9**) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::GetSwapChain");
    return E_NOTIMPL;
}
UINT STDMETHODCALLTYPE FrontendDevice9::GetNumberOfSwapChains() { return 1; }

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDevice9::Reset(D3DPRESENT_PARAMETERS* pPresentationParameters) {
    if (!pPresentationParameters || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ReleaseCrowdBucketsWithoutDraw();
    crowdPassActive_ = false;

    tracker_->backend->DrainForResourceAccess();
    tracker_->backend->FlushPendingBatch();
    recordingStateBlock_ = false;
    recorded_.ReleaseAllInterfaces();
    state_.ReleaseAllInterfaces();

    for (auto*& rt : activeRts_) {
        if (rt) { rt->Release(); rt = nullptr; }
    }
    if (activeDsv_) { activeDsv_->Release(); activeDsv_ = nullptr; }

    // Enforce D3D9 contract: user-held D3DPOOL_DEFAULT resources must be released prior to Reset.
    if (tracker_->userDefaultPoolCount.load() > 0) {
        activeRts_[0] = backBufferCom_;
        if (activeRts_[0]) activeRts_[0]->AddRef();
        activeDsv_ = autoDepthCom_;
        if (activeDsv_) activeDsv_->AddRef();
        if (!tracker_->backend->IsDeviceLost()) {
            SyncTargetsToBackend();
        }
        return D3DERR_INVALIDCALL;
    }

    D3DPRESENT_PARAMETERS resolved = *pPresentationParameters;
    HWND hwnd = resolved.hDeviceWindow ? resolved.hDeviceWindow : config_.focusWindow;
    ResolvePresentationDimensions(hwnd, resolved);

    PixelFormat backFmt = ToPixelFormat(resolved.BackBufferFormat);
    if (backFmt == PixelFormat::Unknown) backFmt = PixelFormat::B8G8R8X8_UNORM;
    PixelFormat depthFmt = ToPixelFormat(resolved.AutoDepthStencilFormat);
    if (depthFmt == PixelFormat::Unknown) depthFmt = PixelFormat::D24_UNORM_S8_UINT;
    const bool hasDepth = resolved.EnableAutoDepthStencil != FALSE;

    if (tracker_->backend->IsDeviceLost()) {
        manta_ = {};
        mantaSlotsActive_ = false;
        tracker_->InvalidateAllShaders();
        if (!tracker_->backend->RecreateDevice(hwnd,
                                               resolved.BackBufferWidth,
                                               resolved.BackBufferHeight,
                                               resolved.Windowed != FALSE,
                                               backFmt,
                                               hasDepth,
                                               depthFmt,
                                               nullptr)) {
            return D3DERR_DEVICELOST;
        }
        std::memset(cachedTextures_, 0, sizeof(cachedTextures_));
    } else if (!tracker_->backend->Resize(resolved.BackBufferWidth, resolved.BackBufferHeight, backFmt, hasDepth, depthFmt, nullptr)) {
        return D3DERR_INVALIDCALL;
    }

    presentParams_ = resolved;
    *pPresentationParameters = resolved;

    if (backBufferCom_) {
        backBufferCom_->ReplaceBacking(tracker_->backend->DefaultBackBuffer(), presentParams_.BackBufferFormat);
    }
    if (hasDepth && tracker_->backend->DefaultDepthStencil()) {
        if (!autoDepthCom_) {
            autoDepthCom_ = new FrontendSurface9(
                tracker_, tracker_->backend->DefaultDepthStencil(), D3DPOOL_DEFAULT,
                D3DUSAGE_DEPTHSTENCIL, presentParams_.AutoDepthStencilFormat, false);
        } else {
            autoDepthCom_->ReplaceBacking(tracker_->backend->DefaultDepthStencil(), presentParams_.AutoDepthStencilFormat);
        }
    } else if (autoDepthCom_) {
        autoDepthCom_->Release();
        autoDepthCom_ = nullptr;
    }

    activeRts_[0] = backBufferCom_;
    if (activeRts_[0]) activeRts_[0]->AddRef();
    activeDsv_ = autoDepthCom_;
    if (activeDsv_) activeDsv_->AddRef();

    InitializeDefaultD3D9State(state_, presentParams_.BackBufferWidth, presentParams_.BackBufferHeight, hasDepth);
    dirtyFlags_ = kDirtyAll;
    pendingSyncMask_ = kSyncAll;
    samplerDirtyMask_ = 0xFFu;
    curMaxActiveTextureSlot_ = kMaxSamplerSlots;
    prevMaxActiveTextureSlot_ = kMaxSamplerSlots;
    prevMaxActiveStream_ = kMaxD3D9Streams;
    targetsDirty_ = false;
    ++ffWorldVersion_;
    ++ffVsVersion_;
    ++ffPsVersion_;
    ++progVsConstVersion_;
    ++progPsConstVersion_;
    baseVsConstHighWater_ = 0u;
    activeBoneEndReg_ = 0u;
    dirtyTextureMask_ = 0xFFu;
    dirtyStageMask_ = 0x0Fu;
    crowdRenderStateDirty_ = true;
    lastInstVsObj_ = nullptr;
    lastInstGpuVs_ = nullptr;
    SyncTargetsToBackend();
    inScene_ = false;
    return D3D_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDevice9::Present(const RECT*, const RECT*, HWND, const RGNDATA*) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u) FlushCrowdPass();
    if (tracker_->backend->IsDeviceLost()) return D3DERR_DEVICELOST;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesPresent);
    FlushDirtyTargets();
    ++presentCount_;
    UINT sync = 1u;
    if (config_.forcePresentInterval >= 0) {
        sync = static_cast<UINT>(config_.forcePresentInterval);
    } else {
        switch (presentParams_.PresentationInterval) {
        case D3DPRESENT_INTERVAL_IMMEDIATE: sync = 0u; break;
        case D3DPRESENT_INTERVAL_TWO: sync = 2u; break;
        case D3DPRESENT_INTERVAL_THREE: sync = 3u; break;
        case D3DPRESENT_INTERVAL_FOUR: sync = 4u; break;
        case D3DPRESENT_INTERVAL_DEFAULT:
        case D3DPRESENT_INTERVAL_ONE:
        default: sync = 1u; break;
        }
    }
    g_forensicDumper.OnPresent(state_);
    const long res = tracker_->backend->Present(sync);
    if (tracker_->backend->IsDeviceLost()) return D3DERR_DEVICELOST;
    return SUCCEEDED(res) ? D3D_OK : static_cast<HRESULT>(res);
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetBackBuffer(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE, IDirect3DSurface9** ppBackBuffer) {
    if (!ppBackBuffer || iSwapChain != 0 || iBackBuffer != 0 || !backBufferCom_) return D3DERR_INVALIDCALL;
    backBufferCom_->AddRef();
    *ppBackBuffer = backBufferCom_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetRasterStatus(UINT, D3DRASTER_STATUS* pRasterStatus) {
    if (!pRasterStatus) return D3DERR_INVALIDCALL;
    pRasterStatus->InVBlank = FALSE;
    pRasterStatus->ScanLine = 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetDialogBoxMode(BOOL) { return D3D_OK; }
void STDMETHODCALLTYPE FrontendDevice9::SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP* pRamp) {
    if (pRamp) gammaRamp_ = *pRamp;
}
void STDMETHODCALLTYPE FrontendDevice9::GetGammaRamp(UINT, D3DGAMMARAMP* pRamp) {
    if (pRamp) *pRamp = gammaRamp_;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateTexture(UINT Width,
                                                       UINT Height,
                                                       UINT Levels,
                                                       DWORD Usage,
                                                       D3DFORMAT Format,
                                                       D3DPOOL Pool,
                                                       IDirect3DTexture9** ppTexture,
                                                       HANDLE*) {
    if (!ppTexture || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    const PixelFormat pf = ToPixelFormat(Format);
    if (pf == PixelFormat::Unknown) return D3DERR_NOTAVAILABLE;

    TextureDesc td{};
    td.width = Width;
    td.height = Height;
    td.mipLevels = Levels;
    td.format = pf;
    td.usage = ToTextureUsage(Usage);
    td.keepCpuShadow = (Pool == D3DPOOL_SYSTEMMEM) || ((Usage & D3DUSAGE_DYNAMIC) != 0);

    auto gpuTex = tracker_->backend->CreateTexture(td);
    if (!gpuTex) return D3DERR_OUTOFVIDEOMEMORY;

    *ppTexture = new FrontendTexture9(tracker_, std::move(gpuTex), Pool, Usage, Format);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**, HANDLE*) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::CreateVolumeTexture");
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateCubeTexture(UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::CreateCubeTexture");
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateVertexBuffer(UINT Length,
                                                            DWORD Usage,
                                                            DWORD FVF,
                                                            D3DPOOL Pool,
                                                            IDirect3DVertexBuffer9** ppVertexBuffer,
                                                            HANDLE*) {
    if (!ppVertexBuffer || !tracker_ || !tracker_->backend || Length == 0) return D3DERR_INVALIDCALL;
    const BufferUsage bu = (Usage & D3DUSAGE_DYNAMIC) ? BufferUsage::Dynamic : BufferUsage::Default;
    const bool keepShadow = (Pool == D3DPOOL_SYSTEMMEM);
    auto gpuBuf = tracker_->backend->CreateBuffer(BufferBind::Vertex, bu, Length, keepShadow);
    if (!gpuBuf) return D3DERR_OUTOFVIDEOMEMORY;
    *ppVertexBuffer = new FrontendVertexBuffer9(tracker_, std::move(gpuBuf), Usage, FVF, Pool);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateIndexBuffer(UINT Length,
                                                           DWORD Usage,
                                                           D3DFORMAT Format,
                                                           D3DPOOL Pool,
                                                           IDirect3DIndexBuffer9** ppIndexBuffer,
                                                           HANDLE*) {
    if (!ppIndexBuffer || !tracker_ || !tracker_->backend || Length == 0) return D3DERR_INVALIDCALL;
    if (Format != D3DFMT_INDEX16 && Format != D3DFMT_INDEX32) return D3DERR_INVALIDCALL;
    const BufferUsage bu = (Usage & D3DUSAGE_DYNAMIC) ? BufferUsage::Dynamic : BufferUsage::Default;
    const bool keepShadow = (Pool == D3DPOOL_SYSTEMMEM);
    auto gpuBuf = tracker_->backend->CreateBuffer(BufferBind::Index, bu, Length, keepShadow);
    if (!gpuBuf) return D3DERR_OUTOFVIDEOMEMORY;
    *ppIndexBuffer = new FrontendIndexBuffer9(tracker_, std::move(gpuBuf), Usage, Format, Pool);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateRenderTarget(UINT Width,
                                                            UINT Height,
                                                            D3DFORMAT Format,
                                                            D3DMULTISAMPLE_TYPE,
                                                            DWORD,
                                                            BOOL,
                                                            IDirect3DSurface9** ppSurface,
                                                            HANDLE*) {
    if (!ppSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    const PixelFormat pf = ToPixelFormat(Format);
    if (pf == PixelFormat::Unknown) return D3DERR_NOTAVAILABLE;
    auto gpuSurf = tracker_->backend->CreateRenderTarget(Width, Height, pf);
    if (!gpuSurf) return D3DERR_INVALIDCALL;
    *ppSurface = new FrontendSurface9(tracker_, std::move(gpuSurf), D3DPOOL_DEFAULT, D3DUSAGE_RENDERTARGET, Format, true);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateDepthStencilSurface(UINT Width,
                                                                   UINT Height,
                                                                   D3DFORMAT Format,
                                                                   D3DMULTISAMPLE_TYPE,
                                                                   DWORD,
                                                                   BOOL,
                                                                   IDirect3DSurface9** ppSurface,
                                                                   HANDLE*) {
    if (!ppSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    const PixelFormat pf = ToPixelFormat(Format);
    if (pf == PixelFormat::Unknown) return D3DERR_NOTAVAILABLE;
    auto gpuSurf = tracker_->backend->CreateDepthStencil(Width, Height, pf);
    if (!gpuSurf) return D3DERR_INVALIDCALL;
    *ppSurface = new FrontendSurface9(tracker_, std::move(gpuSurf), D3DPOOL_DEFAULT, D3DUSAGE_DEPTHSTENCIL, Format, true);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateOffscreenPlainSurface(UINT Width,
                                                                     UINT Height,
                                                                     D3DFORMAT Format,
                                                                     D3DPOOL Pool,
                                                                     IDirect3DSurface9** ppSurface,
                                                                     HANDLE*) {
    if (!ppSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    const PixelFormat pf = ToPixelFormat(Format);
    if (pf == PixelFormat::Unknown) return D3DERR_NOTAVAILABLE;
    auto gpuSurf = tracker_->backend->CreateOffscreenPlain(Width, Height, pf);
    if (!gpuSurf) return D3DERR_INVALIDCALL;
    *ppSurface = new FrontendSurface9(tracker_, std::move(gpuSurf), Pool, 0, Format, Pool == D3DPOOL_DEFAULT);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::UpdateSurface(IDirect3DSurface9* pSourceSurface,
                                                         const RECT* pSourceRect,
                                                         IDirect3DSurface9* pDestinationSurface,
                                                         const POINT* pDestPoint) {
    if (!pSourceSurface || !pDestinationSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* src = static_cast<FrontendSurface9*>(pSourceSurface);
    auto* dst = static_cast<FrontendSurface9*>(pDestinationSurface);
    Rect sr{};
    const Rect* pSr = nullptr;
    if (pSourceRect) {
        sr = {pSourceRect->left, pSourceRect->top, pSourceRect->right, pSourceRect->bottom};
        pSr = &sr;
    }
    const int32_t dx = pDestPoint ? pDestPoint->x : 0;
    const int32_t dy = pDestPoint ? pDestPoint->y : 0;
    return tracker_->backend->UpdateSurfaceRaw(src->BackingRaw(), pSr, dst->BackingRaw(), dx, dy) ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::UpdateTexture(IDirect3DBaseTexture9* pSourceTexture,
                                                         IDirect3DBaseTexture9* pDestinationTexture) {
    if (!pSourceTexture || !pDestinationTexture || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (pSourceTexture->GetType() != D3DRTYPE_TEXTURE || pDestinationTexture->GetType() != D3DRTYPE_TEXTURE) {
        return D3DERR_INVALIDCALL;
    }
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* src = static_cast<FrontendTexture9*>(pSourceTexture);
    auto* dst = static_cast<FrontendTexture9*>(pDestinationTexture);
    return tracker_->backend->CopyTexture(src->Backing(), dst->Backing()) ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetRenderTargetData(IDirect3DSurface9* pRenderTarget, IDirect3DSurface9* pDestSurface) {
    if (!pRenderTarget || !pDestSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* src = static_cast<FrontendSurface9*>(pRenderTarget);
    auto* dst = static_cast<FrontendSurface9*>(pDestSurface);
    return tracker_->backend->GetRenderTargetDataRaw(src->BackingRaw(), dst->BackingRaw()) ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetFrontBufferData(UINT, IDirect3DSurface9* pDestSurface) {
    if (!pDestSurface || !backBufferCom_ || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* dst = static_cast<FrontendSurface9*>(pDestSurface);
    return tracker_->backend->GetRenderTargetDataRaw(backBufferCom_->BackingRaw(), dst->BackingRaw()) ? D3D_OK : D3DERR_INVALIDCALL;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDevice9::StretchRect(IDirect3DSurface9* pSourceSurface,
                                                                            const RECT* pSourceRect,
                                                                            IDirect3DSurface9* pDestSurface,
                                                                            const RECT* pDestRect,
                                                                            D3DTEXTUREFILTERTYPE Filter) {
    if (!pSourceSurface || !pDestSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u) FlushCrowdPass();
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    FlushDirtyTargets();
    auto* src = static_cast<FrontendSurface9*>(pSourceSurface);
    auto* dst = static_cast<FrontendSurface9*>(pDestSurface);
    Rect sR{}, dR{};
    const Rect* psR = nullptr;
    const Rect* pdR = nullptr;
    if (pSourceRect) { sR = {pSourceRect->left, pSourceRect->top, pSourceRect->right, pSourceRect->bottom}; psR = &sR; }
    if (pDestRect) { dR = {pDestRect->left, pDestRect->top, pDestRect->right, pDestRect->bottom}; pdR = &dR; }
    const bool linear = (Filter == D3DTEXF_LINEAR);
    const bool ok = tracker_->backend->StretchRectRaw(src->BackingRaw(), psR, dst->BackingRaw(), pdR, linear);
    NativeFix::RefractionSurfaceLeak::ReleaseLeakedStretchRectArgs(_ReturnAddress(), pSourceSurface, pDestSurface);
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::ColorFill(IDirect3DSurface9* pSurface, const RECT* pRect, D3DCOLOR color) {
    if (!pSurface || !tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* surf = static_cast<FrontendSurface9*>(pSurface);
    Rect r{};
    if (pRect) r = {pRect->left, pRect->top, pRect->right, pRect->bottom};
    return tracker_->backend->ClearRaw(surf->BackingRaw(), nullptr, true, color, false, 1.0f, false, 0, pRect ? &r : nullptr, pRect ? 1u : 0u)
               ? D3D_OK
               : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9* pRenderTarget) {
    if (RenderTargetIndex >= 4) return D3DERR_INVALIDCALL;
    if (RenderTargetIndex == 0 && !pRenderTarget) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* next = static_cast<FrontendSurface9*>(pRenderTarget);
    if (activeRts_[RenderTargetIndex] != next) {
        if (crowdBucketCount_ > 0u) FlushCrowdPass();
        if (next) next->AddRef();
        if (activeRts_[RenderTargetIndex]) activeRts_[RenderTargetIndex]->Release();
        activeRts_[RenderTargetIndex] = next;
        targetsDirty_ = true;
    }
    if (RenderTargetIndex == 0 && next && next->Backing()) {
        state_.viewport = {0, 0, next->Backing()->Width(), next->Backing()->Height(), 0.0f, 1.0f};
        state_.scissorRect = {0, 0, static_cast<LONG>(next->Backing()->Width()), static_cast<LONG>(next->Backing()->Height())};
        dirtyFlags_ |= kDirtyViewport | kDirtyScissor;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetRenderTarget(DWORD RenderTargetIndex, IDirect3DSurface9** ppRenderTarget) {
    if (!ppRenderTarget || RenderTargetIndex >= 4) return D3DERR_INVALIDCALL;
    if (!activeRts_[RenderTargetIndex]) {
        *ppRenderTarget = nullptr;
        return D3DERR_NOTFOUND;
    }
    activeRts_[RenderTargetIndex]->AddRef();
    *ppRenderTarget = activeRts_[RenderTargetIndex];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetDepthStencilSurface(IDirect3DSurface9* pNewZStencil) {
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesCopyClearRt);
    auto* next = static_cast<FrontendSurface9*>(pNewZStencil);
    if (activeDsv_ != next) {
        if (crowdBucketCount_ > 0u) FlushCrowdPass();
        const bool hadDsv = (activeDsv_ != nullptr);
        if (next) next->AddRef();
        if (activeDsv_) activeDsv_->Release();
        activeDsv_ = next;
        targetsDirty_ = true;
        if (hadDsv != (next != nullptr)) {
            dirtyFlags_ |= kDirtyDepth;
        }
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetDepthStencilSurface(IDirect3DSurface9** ppZStencilSurface) {
    if (!ppZStencilSurface) return D3DERR_INVALIDCALL;
    if (!activeDsv_) {
        *ppZStencilSurface = nullptr;
        return D3DERR_NOTFOUND;
    }
    activeDsv_->AddRef();
    *ppZStencilSurface = activeDsv_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::BeginScene() {
    inScene_ = true;
    ++sceneCount_;
    return D3D_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDevice9::EndScene() {
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesDraw);
    if (crowdBucketCount_ > 0u) FlushCrowdPass();
    inScene_ = false;
    if (tracker_ && tracker_->backend) {
        tracker_->backend->DrainForResourceAccess();
    tracker_->backend->FlushPendingBatch();
    }
    const uint32_t next = ++sceneEndCount_;
    return (next != 0u || (tracker_ && tracker_->backend)) ? D3D_OK : D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::Clear(DWORD Count, const D3DRECT* pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u) FlushCrowdPass();
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesCopyClearRt);
    FlushDirtyTargets();
    Rect stackRects[16]{};
    std::vector<Rect> heapRects;
    const Rect* rectPtr = nullptr;
    uint32_t rectCount = 0;
    if (Count > 0 && pRects) {
        if (Count <= 16) {
            for (DWORD i = 0; i < Count; ++i) {
                stackRects[i] = {pRects[i].x1, pRects[i].y1, pRects[i].x2, pRects[i].y2};
            }
            rectPtr = stackRects;
        } else {
            heapRects.resize(Count);
            for (DWORD i = 0; i < Count; ++i) {
                heapRects[i] = {pRects[i].x1, pRects[i].y1, pRects[i].x2, pRects[i].y2};
            }
            rectPtr = heapRects.data();
        }
        rectCount = static_cast<uint32_t>(Count);
    }
    GpuSurface* activeRt = activeRts_[0] ? activeRts_[0]->BackingRaw() : nullptr;
    GpuSurface* activeDsv = activeDsv_ ? activeDsv_->BackingRaw() : nullptr;
    const bool clearColor = (Flags & D3DCLEAR_TARGET) != 0;
    const bool clearDepth = (Flags & D3DCLEAR_ZBUFFER) != 0 && activeDsv != nullptr;
    const bool clearStencil = (Flags & D3DCLEAR_STENCIL) != 0 && activeDsv != nullptr;
    return tracker_->backend->ClearRaw(
               activeRt,
               activeDsv,
               clearColor,
               Color,
               clearDepth,
               Z,
               clearStencil,
               static_cast<uint8_t>(Stencil & 0xFFu),
               rectPtr,
               rectCount)
               ? D3D_OK
               : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* pMatrix) {
    if (!pMatrix) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_) {
        if (State == D3DTS_WORLD) {
            if (std::memcmp(&state_.world, pMatrix, sizeof(D3DMATRIX)) == 0) return D3D_OK;
        } else if (State == D3DTS_VIEW) {
            if (std::memcmp(&state_.view, pMatrix, sizeof(D3DMATRIX)) == 0) return D3D_OK;
        } else if (State == D3DTS_PROJECTION) {
            if (std::memcmp(&state_.projection, pMatrix, sizeof(D3DMATRIX)) == 0) return D3D_OK;
        } else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) {
            const uint32_t idx = static_cast<uint32_t>(State - D3DTS_TEXTURE0);
            if (std::memcmp(&state_.texTransforms[idx], pMatrix, sizeof(D3DMATRIX)) == 0) return D3D_OK;
        } else {
            return D3D_OK;
        }
    }
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        if (State == D3DTS_WORLD) {
            recorded_.world = *pMatrix;
            recordedMask_.world = true;
        } else if (State == D3DTS_VIEW) {
            recorded_.view = *pMatrix;
            recordedMask_.view = true;
        } else if (State == D3DTS_PROJECTION) {
            recorded_.projection = *pMatrix;
            recordedMask_.projection = true;
        } else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) {
            const uint32_t idx = static_cast<uint32_t>(State - D3DTS_TEXTURE0);
            recorded_.texTransforms[idx] = *pMatrix;
            recordedMask_.texTransform[idx] = true;
        }
        return D3D_OK;
    }

    if (State == D3DTS_WORLD) {
        state_.world = *pMatrix;
        dirtyFlags_ |= kDirtyFfWorld;
        ++ffWorldVersion_;
        return D3D_OK;
    }

    D3DMATRIX* dst = nullptr;
    bool affectsFfVs = true;
    if (State == D3DTS_VIEW) {
        dst = &state_.view;
    } else if (State == D3DTS_PROJECTION) {
        dst = &state_.projection;
    } else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) {
        const uint32_t idx = static_cast<uint32_t>(State - D3DTS_TEXTURE0);
        dst = &state_.texTransforms[idx];
        affectsFfVs = (idx < kMaxTextureStages);
    } else {
        return D3D_OK;
    }
    *dst = *pMatrix;
    if (affectsFfVs) {
        dirtyFlags_ |= kDirtyFfTransforms;
        ++ffVsVersion_;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX* pMatrix) {
    if (!pMatrix) return D3DERR_INVALIDCALL;
    if (State == D3DTS_WORLD) *pMatrix = state_.world;
    else if (State == D3DTS_VIEW) *pMatrix = state_.view;
    else if (State == D3DTS_PROJECTION) *pMatrix = state_.projection;
    else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) {
        *pMatrix = state_.texTransforms[State - D3DTS_TEXTURE0];
    } else {
        *pMatrix = MakeIdentityD3DMatrix();
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::MultiplyTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX* pMatrix) {
    if (!pMatrix) return D3DERR_INVALIDCALL;
    D3DMATRIX cur{};
    GetTransform(State, &cur);
    D3DMATRIX next{};
    MultiplyRowMajor(next, *pMatrix, cur);
    return SetTransform(State, &next);
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetViewport(const D3DVIEWPORT9* pViewport) {
    if (!pViewport) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && std::memcmp(&state_.viewport, pViewport, sizeof(D3DVIEWPORT9)) == 0) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.viewport = *pViewport;
        recordedMask_.viewport = true;
        return D3D_OK;
    }
    state_.viewport = *pViewport;
    dirtyFlags_ |= kDirtyViewport;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetViewport(D3DVIEWPORT9* pViewport) {
    if (!pViewport) return D3DERR_INVALIDCALL;
    *pViewport = state_.viewport;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetMaterial(const D3DMATERIAL9* pMaterial) {
    if (!pMaterial) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && std::memcmp(&state_.material, pMaterial, sizeof(D3DMATERIAL9)) == 0) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.material = *pMaterial;
        recordedMask_.material = true;
        return D3D_OK;
    }
    state_.material = *pMaterial;
    dirtyFlags_ |= kDirtyFfLighting;
    ++ffVsVersion_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetMaterial(D3DMATERIAL9* pMaterial) {
    if (!pMaterial) return D3DERR_INVALIDCALL;
    *pMaterial = state_.material;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetLight(DWORD Index, const D3DLIGHT9* pLight) {
    if (!pLight || Index >= kMaxD3D9Lights) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && std::memcmp(&state_.lights[Index], pLight, sizeof(D3DLIGHT9)) == 0) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.lights[Index] = *pLight;
        recordedMask_.lightData[Index] = true;
        return D3D_OK;
    }
    state_.lights[Index] = *pLight;
    dirtyFlags_ |= kDirtyFfLighting;
    ++ffVsVersion_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetLight(DWORD Index, D3DLIGHT9* pLight) {
    if (!pLight || Index >= kMaxD3D9Lights) return D3DERR_INVALIDCALL;
    *pLight = state_.lights[Index];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::LightEnable(DWORD Index, BOOL Enable) {
    if (Index >= kMaxD3D9Lights) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ &&
        (state_.lightEnabled[Index] != FALSE) == (Enable != FALSE) &&
        state_.lightEnabled[Index] == Enable) {
        return D3D_OK;
    }
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.lightEnabled[Index] = Enable;
        recordedMask_.lightEnable[Index] = true;
        return D3D_OK;
    }
    state_.lightEnabled[Index] = Enable;
    dirtyFlags_ |= kDirtyFfLighting;
    ++ffVsVersion_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetLightEnable(DWORD Index, BOOL* pEnable) {
    if (!pEnable || Index >= kMaxD3D9Lights) return D3DERR_INVALIDCALL;
    *pEnable = state_.lightEnabled[Index];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetClipPlane(DWORD, const float*) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetClipPlane(DWORD, float*) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetRenderState(D3DRENDERSTATETYPE State, DWORD Value) {
    const uint32_t idx = static_cast<uint32_t>(State);
    if (idx >= kMaxD3D9RenderStates) return D3D_OK;
    if (!recordingStateBlock_ && state_.renderStates[idx] == Value) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.renderStates[idx] = Value;
        recordedMask_.renderState[idx] = true;
        return D3D_OK;
    }
    state_.renderStates[idx] = Value;
    const RenderStateDirtyRule& rule = GetRenderStateDirtyRules()[idx];
    dirtyFlags_ |= rule.dirtyBits;
    if (rule.bumpsVs) ++ffVsVersion_;
    if (rule.bumpsPs) ++ffPsVersion_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetRenderState(D3DRENDERSTATETYPE State, DWORD* pValue) {
    if (!pValue) return D3DERR_INVALIDCALL;
    const uint32_t idx = static_cast<uint32_t>(State);
    *pValue = (idx < kMaxD3D9RenderStates) ? state_.renderStates[idx] : 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9** ppSB) {
    if (!ppSB) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateMask mask{};
    BuildStateBlockMask(Type, mask);
    *ppSB = new FrontendStateBlock9(this, tracker_, state_, mask);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::BeginStateBlock() {
    if (recordingStateBlock_) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    recorded_.ReleaseAllInterfaces();
    recordedMask_ = {};
    recordingStateBlock_ = true;
    return D3D_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE FrontendDevice9::EndStateBlock(IDirect3DStateBlock9** ppSB) {
    if (!recordingStateBlock_ || !ppSB) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    recordingStateBlock_ = false;
    *ppSB = new FrontendStateBlock9(this, tracker_, recorded_, recordedMask_);
    recorded_.ReleaseAllInterfaces();
    recordedMask_ = {};
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetClipStatus(const D3DCLIPSTATUS9*) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetClipStatus(D3DCLIPSTATUS9*) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetTexture(DWORD Stage, IDirect3DBaseTexture9** ppTexture) {
    if (!ppTexture || Stage >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    *ppTexture = state_.textures[Stage];
    if (*ppTexture) (*ppTexture)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetTexture(DWORD Stage, IDirect3DBaseTexture9* pTexture) {
    if (Stage >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && state_.textures[Stage] == pTexture) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        AssignInterfaceSlotFast<FrontendTexture9>(recorded_.textures[Stage], pTexture);
        recordedMask_.texture[Stage] = true;
        return D3D_OK;
    }
    AssignInterfaceSlotFast<FrontendTexture9>(state_.textures[Stage], pTexture);
    dirtyFlags_ |= kDirtyTextures;
    dirtyTextureMask_ |= static_cast<uint8_t>(1u << Stage);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD* pValue) {
    if (!pValue || Stage >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    const uint32_t t = static_cast<uint32_t>(Type);
    *pValue = (t < kMaxD3D9Tss) ? state_.tss[Stage][t] : 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) {
    if (Stage >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    const uint32_t t = static_cast<uint32_t>(Type);
    if (t >= kMaxD3D9Tss) return D3D_OK;
    if (!recordingStateBlock_ && state_.tss[Stage][t] == Value) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.tss[Stage][t] = Value;
        recordedMask_.tss[Stage][t] = true;
        return D3D_OK;
    }
    state_.tss[Stage][t] = Value;
    if (Stage < kMaxTextureStages) {
        dirtyFlags_ |= kDirtyFfStages;
        dirtyStageMask_ |= static_cast<uint8_t>(1u << Stage);
        if (Type == D3DTSS_TEXCOORDINDEX || Type == D3DTSS_TEXTURETRANSFORMFLAGS) {
            ++ffVsVersion_;
        } else if (Type == D3DTSS_COLOROP) {
            // D3DTSS_COLOROP (DISABLE vs active) changes BuildVSKey activeStageMask / texGenMask / texTransformMask
            ++ffVsVersion_;
            ++ffPsVersion_;
        } else {
            ++ffPsVersion_;
        }
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD* pValue) {
    if (!pValue || Sampler >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    const uint32_t t = static_cast<uint32_t>(Type);
    *pValue = (t < kMaxD3D9SamplerStates) ? state_.samplers[Sampler][t] : 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) {
    if (Sampler >= kMaxD3D9Stages) return D3DERR_INVALIDCALL;
    const uint32_t t = static_cast<uint32_t>(Type);
    if (t >= kMaxD3D9SamplerStates) return D3D_OK;
    if (!recordingStateBlock_ && state_.samplers[Sampler][t] == Value) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.samplers[Sampler][t] = Value;
        recordedMask_.sampler[Sampler][t] = true;
        return D3D_OK;
    }
    state_.samplers[Sampler][t] = Value;
    dirtyFlags_ |= kDirtySamplers;
    samplerDirtyMask_ |= static_cast<uint8_t>(1u << Sampler);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::ValidateDevice(DWORD* pNumPasses) {
    if (pNumPasses) *pNumPasses = 1;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetPaletteEntries(UINT, const PALETTEENTRY*) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetPaletteEntries(UINT, PALETTEENTRY*) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetCurrentTexturePalette(UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetCurrentTexturePalette(UINT* p) { if (p) *p = 0; return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetScissorRect(const RECT* pRect) {
    if (!pRect) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && std::memcmp(&state_.scissorRect, pRect, sizeof(RECT)) == 0) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.scissorRect = *pRect;
        recordedMask_.scissorRect = true;
        return D3D_OK;
    }
    state_.scissorRect = *pRect;
    dirtyFlags_ |= kDirtyScissor;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetScissorRect(RECT* pRect) {
    if (!pRect) return D3DERR_INVALIDCALL;
    *pRect = state_.scissorRect;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetSoftwareVertexProcessing(BOOL bSoftware) {
    softwareVertexProcessing_ = (bSoftware != FALSE);
    return D3D_OK;
}
BOOL STDMETHODCALLTYPE FrontendDevice9::GetSoftwareVertexProcessing() { return softwareVertexProcessing_ ? TRUE : FALSE; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetNPatchMode(float) { return D3D_OK; }
float STDMETHODCALLTYPE FrontendDevice9::GetNPatchMode() { return 0.0f; }

bool FrontendDevice9::EnsureLayoutResolved() {
    if (dirtyFlags_ & kDirtyLayout) {
        if (state_.vertexDecl) {
            const auto* decl = static_cast<FrontendVertexDeclaration9*>(state_.vertexDecl);
            cachedLayout_ = decl->Layout();
            cachedLayoutValid_ = cachedLayout_.count > 0;
            cachedLayoutSig_ = decl->LayoutSig();
        } else if (state_.fvf != 0) {
            cachedLayout_ = {};
            uint32_t unusedStride = 0;
            cachedLayoutValid_ = ConvertFvfToLayout(state_.fvf, cachedLayout_, unusedStride);
            cachedLayoutSig_ = cachedLayoutValid_ ? ComputeShaderLayoutSignature(cachedLayout_) : 0;
        } else {
            cachedLayout_ = {};
            cachedLayoutValid_ = false;
            cachedLayoutSig_ = 0;
        }
        dirtyFlags_ &= ~kDirtyLayout;
    }
    return cachedLayoutValid_;
}

void FrontendDevice9::EnsureDrawStateSynced() {
    const uint32_t flags = dirtyFlags_;
    if (flags == 0u || (flags == kDirtyFfLighting && state_.vertexShader != nullptr)) return;

    const auto* rs = state_.renderStates;
    if (flags & kDirtyRaster) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncRaster;
        crowdRenderStateDirty_ = true;
        cachedRaster_.fillMode = ToFillMode(rs[D3DRS_FILLMODE]);
        cachedRaster_.cullMode = ToCullMode(rs[D3DRS_CULLMODE]);
        cachedRaster_.scissorEnable = rs[D3DRS_SCISSORTESTENABLE] != FALSE;
        cachedRaster_.multisampleEnable = rs[D3DRS_MULTISAMPLEANTIALIAS] != FALSE;
        if (rs[D3DRS_DEPTHBIAS] == 0u && rs[D3DRS_SLOPESCALEDEPTHBIAS] == 0u) {
            cachedRaster_.depthBias = 0;
            cachedRaster_.slopeScaledDepthBias = 0.0f;
        } else {
            float rawDepthBias = 0.0f;
            float rawSlopeBias = 0.0f;
            std::memcpy(&rawDepthBias, &rs[D3DRS_DEPTHBIAS], sizeof(float));
            std::memcpy(&rawSlopeBias, &rs[D3DRS_SLOPESCALEDEPTHBIAS], sizeof(float));
            if (!std::isfinite(rawDepthBias)) rawDepthBias = 0.0f;
            if (!std::isfinite(rawSlopeBias)) rawSlopeBias = 0.0f;
            const double scaledBias = static_cast<double>(rawDepthBias) * 16777215.0;
            if (scaledBias > 1000000.0) cachedRaster_.depthBias = 1000000;
            else if (scaledBias < -1000000.0) cachedRaster_.depthBias = -1000000;
            else cachedRaster_.depthBias = static_cast<int32_t>(scaledBias >= 0.0 ? (scaledBias + 0.5) : (scaledBias - 0.5));
            cachedRaster_.slopeScaledDepthBias = rawSlopeBias;
        }
    }

    if (flags & kDirtyDepth) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncDepth;
        crowdRenderStateDirty_ = true;
        cachedDepth_.depthEnable = (rs[D3DRS_ZENABLE] != D3DZB_FALSE) && (activeDsv_ != nullptr);
        cachedDepth_.depthWriteEnable = rs[D3DRS_ZWRITEENABLE] != FALSE;
        cachedDepth_.depthFunc = ToCompareFunc(rs[D3DRS_ZFUNC]);
        const bool stencilOn = (rs[D3DRS_STENCILENABLE] != FALSE);
        cachedDepth_.stencilEnable = stencilOn;
        if (stencilOn) {
            cachedDepth_.stencilReadMask = static_cast<uint8_t>(rs[D3DRS_STENCILMASK] & 0xFFu);
            cachedDepth_.stencilWriteMask = static_cast<uint8_t>(rs[D3DRS_STENCILWRITEMASK] & 0xFFu);
            cachedDepth_.stencilRef = static_cast<uint8_t>(rs[D3DRS_STENCILREF] & 0xFFu);
            cachedDepth_.stencilFail = ToStencilOp(rs[D3DRS_STENCILFAIL]);
            cachedDepth_.stencilZFail = ToStencilOp(rs[D3DRS_STENCILZFAIL]);
            cachedDepth_.stencilPass = ToStencilOp(rs[D3DRS_STENCILPASS]);
            cachedDepth_.stencilFunc = ToCompareFunc(rs[D3DRS_STENCILFUNC]);
            cachedDepth_.twoSidedStencil = rs[D3DRS_TWOSIDEDSTENCILMODE] != FALSE;
            cachedDepth_.ccwStencilFail = ToStencilOp(rs[D3DRS_CCW_STENCILFAIL]);
            cachedDepth_.ccwStencilZFail = ToStencilOp(rs[D3DRS_CCW_STENCILZFAIL]);
            cachedDepth_.ccwStencilPass = ToStencilOp(rs[D3DRS_CCW_STENCILPASS]);
            cachedDepth_.ccwStencilFunc = ToCompareFunc(rs[D3DRS_CCW_STENCILFUNC]);
        }
    }

    if (flags & kDirtyBlend) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncBlend;
        crowdRenderStateDirty_ = true;
        cachedBlend_.blendEnable = rs[D3DRS_ALPHABLENDENABLE] != FALSE;
        if (rs[D3DRS_SRCBLEND] == D3DBLEND_BOTHSRCALPHA) {
            cachedBlend_.srcBlend = BlendFactor::SrcAlpha;
            cachedBlend_.destBlend = BlendFactor::InvSrcAlpha;
        } else if (rs[D3DRS_SRCBLEND] == D3DBLEND_BOTHINVSRCALPHA) {
            cachedBlend_.srcBlend = BlendFactor::InvSrcAlpha;
            cachedBlend_.destBlend = BlendFactor::SrcAlpha;
        } else {
            cachedBlend_.srcBlend = ToBlendFactor(rs[D3DRS_SRCBLEND]);
            cachedBlend_.destBlend = ToBlendFactor(rs[D3DRS_DESTBLEND]);
        }
        cachedBlend_.blendOp = ToBlendOp(rs[D3DRS_BLENDOP]);
        cachedBlend_.separateAlphaBlend = rs[D3DRS_SEPARATEALPHABLENDENABLE] != FALSE;
        cachedBlend_.srcBlendAlpha = ToBlendFactor(rs[D3DRS_SRCBLENDALPHA]);
        cachedBlend_.destBlendAlpha = ToBlendFactor(rs[D3DRS_DESTBLENDALPHA]);
        cachedBlend_.blendOpAlpha = ToBlendOp(rs[D3DRS_BLENDOPALPHA]);
        cachedBlend_.colorWriteMask = static_cast<uint8_t>(rs[D3DRS_COLORWRITEENABLE] & 0x0Fu);
        cachedBlend_.blendFactorArgb = rs[D3DRS_BLENDFACTOR];
    }

    if (flags & kDirtyFfWorld) {
        cachedFF_.world = FromD3DMatrix(state_.world);
    }

    if (flags & kDirtyFfTransforms) {
        cachedFF_.view = FromD3DMatrix(state_.view);
        cachedFF_.projection = FromD3DMatrix(state_.projection);
        for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
            cachedFF_.textureTransform[s] = FromD3DMatrix(state_.texTransforms[s]);
        }
    }

    if (flags & kDirtyFfPsState) {
        cachedFF_.textureFactor = rs[D3DRS_TEXTUREFACTOR];
        cachedFF_.specularEnabled = rs[D3DRS_SPECULARENABLE] != FALSE;
        cachedFF_.alphaTestEnabled = rs[D3DRS_ALPHATESTENABLE] != FALSE;
        cachedFF_.alphaFunc = ToCompareFunc(rs[D3DRS_ALPHAFUNC]);
        cachedFF_.alphaRef = static_cast<uint8_t>(rs[D3DRS_ALPHAREF] & 0xFFu);
        cachedFF_.fogEnabled = rs[D3DRS_FOGENABLE] != FALSE;
        cachedFF_.fogColor = rs[D3DRS_FOGCOLOR];
    }

    uint32_t deferredDirtyFlags = 0u;
    if (flags & kDirtyFfLighting) {
        if (state_.vertexShader != nullptr) {
            deferredDirtyFlags |= kDirtyFfLighting;
        } else {
            cachedFF_.lightingEnabled = rs[D3DRS_LIGHTING] != FALSE;
            cachedFF_.colorVertexEnabled = rs[D3DRS_COLORVERTEX] != FALSE;
            cachedFF_.normalizeNormals = rs[D3DRS_NORMALIZENORMALS] != FALSE;
            cachedFF_.ambientColor = rs[D3DRS_AMBIENT];
            cachedFF_.diffuseSource = ToMaterialSource(rs[D3DRS_DIFFUSEMATERIALSOURCE]);
            cachedFF_.specularSource = ToMaterialSource(rs[D3DRS_SPECULARMATERIALSOURCE]);
            cachedFF_.ambientSource = ToMaterialSource(rs[D3DRS_AMBIENTMATERIALSOURCE]);
            cachedFF_.emissiveSource = ToMaterialSource(rs[D3DRS_EMISSIVEMATERIALSOURCE]);
            cachedFF_.material = FromD3DMaterial(state_.material);
            for (uint32_t l = 0; l < kMaxLights; ++l) {
                cachedFF_.lightEnabled[l] = state_.lightEnabled[l] != FALSE;
                if (cachedFF_.lightEnabled[l]) {
                    cachedFF_.lights[l] = FromD3DLight(state_.lights[l]);
                }
            }
            cachedFF_.fogVertexMode = ToFogMode(rs[D3DRS_FOGVERTEXMODE]);
            cachedFF_.fogTableMode = ToFogMode(rs[D3DRS_FOGTABLEMODE]);
            std::memcpy(&cachedFF_.fogStart, &rs[D3DRS_FOGSTART], sizeof(float));
            std::memcpy(&cachedFF_.fogEnd, &rs[D3DRS_FOGEND], sizeof(float));
            std::memcpy(&cachedFF_.fogDensity, &rs[D3DRS_FOGDENSITY], sizeof(float));
            cachedFF_.rangeFogEnabled = rs[D3DRS_RANGEFOGENABLE] != FALSE;
        }
    }

    if (flags & kDirtyFfStages) {
        const uint8_t smask = dirtyStageMask_ ? dirtyStageMask_ : 0x0Fu;
        for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
            if ((smask & (1u << s)) == 0) continue;
            cachedFF_.stages[s].colorOp = ToTextureOp(state_.tss[s][D3DTSS_COLOROP]);
            cachedFF_.stages[s].colorArg1 = state_.tss[s][D3DTSS_COLORARG1];
            cachedFF_.stages[s].colorArg2 = state_.tss[s][D3DTSS_COLORARG2];
            cachedFF_.stages[s].colorArg0 = state_.tss[s][D3DTSS_COLORARG0];
            cachedFF_.stages[s].alphaOp = ToTextureOp(state_.tss[s][D3DTSS_ALPHAOP]);
            cachedFF_.stages[s].alphaArg1 = state_.tss[s][D3DTSS_ALPHAARG1];
            cachedFF_.stages[s].alphaArg2 = state_.tss[s][D3DTSS_ALPHAARG2];
            cachedFF_.stages[s].alphaArg0 = state_.tss[s][D3DTSS_ALPHAARG0];
            cachedFF_.stages[s].texCoordIndex = state_.tss[s][D3DTSS_TEXCOORDINDEX];
            cachedFF_.stages[s].texTransformFlags = state_.tss[s][D3DTSS_TEXTURETRANSFORMFLAGS];
            cachedFF_.stages[s].resultArg = state_.tss[s][D3DTSS_RESULTARG];
        }
        dirtyStageMask_ = 0u;
    }

    if (flags & kDirtyTextures) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncTextures;
        const uint32_t oldMask = cachedFF_.boundTextureMask;
        uint32_t newMask = oldMask;
        unsigned long tmask = dirtyTextureMask_ ? dirtyTextureMask_ : 0xFFu;
        unsigned long sIdx = 0;
        while (_BitScanForward(&sIdx, tmask)) {
            tmask &= (tmask - 1u);
            if (state_.textures[sIdx]) {
                // Stage F: FrontendTexture9 is the sole IDirect3DBaseTexture9 implementation (skip virtual GetType()).
                cachedTextures_[sIdx] = static_cast<FrontendTexture9*>(state_.textures[sIdx])->BackingRaw();
                if (sIdx < kMaxTextureStages) newMask |= (1u << sIdx);
            } else {
                cachedTextures_[sIdx] = nullptr;
                if (sIdx < kMaxTextureStages) newMask &= ~(1u << sIdx);
            }
        }
        dirtyTextureMask_ = 0u;
        uint32_t maxSlot = 0;
        if (newMask != 0u) {
            unsigned long hiBit = 0;
            _BitScanReverse(&hiBit, newMask);
            maxSlot = static_cast<uint32_t>(hiBit) + 1u;
        }
        for (uint32_t s = kMaxTextureStages; s < kMaxSamplerSlots; ++s) {
            if (cachedTextures_[s]) maxSlot = s + 1u;
        }
        curMaxActiveTextureSlot_ = maxSlot;
        cachedFF_.boundTextureMask = newMask;
        if (newMask != oldMask) {
            ++ffPsVersion_;
            crowdRenderStateDirty_ = true;
        }
    }

    if (flags & kDirtySamplers) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncSamplers;
        crowdRenderStateDirty_ = true;
        uint8_t mask = samplerDirtyMask_;
        for (uint32_t s = 0; s < kMaxSamplerSlots; ++s) {
            if ((mask & (1u << s)) == 0) continue;
            SamplerStateDesc& smp = cachedSamplers_[s];
            smp.addressU = ToTextureAddress(state_.samplers[s][D3DSAMP_ADDRESSU]);
            smp.addressV = ToTextureAddress(state_.samplers[s][D3DSAMP_ADDRESSV]);
            smp.addressW = ToTextureAddress(state_.samplers[s][D3DSAMP_ADDRESSW]);
            smp.magFilter = ToTextureFilter(state_.samplers[s][D3DSAMP_MAGFILTER]);
            smp.minFilter = ToTextureFilter(state_.samplers[s][D3DSAMP_MINFILTER]);
            smp.mipFilter = ToTextureFilter(state_.samplers[s][D3DSAMP_MIPFILTER]);
            std::memcpy(&smp.mipLodBias, &state_.samplers[s][D3DSAMP_MIPMAPLODBIAS], sizeof(float));
            smp.maxMipLevel = state_.samplers[s][D3DSAMP_MAXMIPLEVEL];
            smp.maxAnisotropy = state_.samplers[s][D3DSAMP_MAXANISOTROPY];
            smp.borderColorArgb = state_.samplers[s][D3DSAMP_BORDERCOLOR];
        }
        samplerDirtyMask_ = 0;
    }

    if (flags & kDirtyViewport) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncViewport;
        crowdRenderStateDirty_ = true;
        cachedViewport_ = {
            state_.viewport.X, state_.viewport.Y, state_.viewport.Width, state_.viewport.Height,
            state_.viewport.MinZ, state_.viewport.MaxZ
        };
    }

    if (flags & kDirtyScissor) {
        pendingSyncMask_ |= Synaptix::Renderer::kSyncScissor;
        crowdRenderStateDirty_ = true;
        cachedScissor_ = {state_.scissorRect.left, state_.scissorRect.top, state_.scissorRect.right, state_.scissorRect.bottom};
    }

    dirtyFlags_ = (dirtyFlags_ & kDirtyLayout) | deferredDirtyFlags;
}

bool FrontendDevice9::ResolveMantaMaterial(ProgrammableDrawDesc& draw) {
    if (!cachedTextures_[0] || !cachedTextures_[0]->HasMantaAtlas() ||
        cachedBlend_.blendEnable || !(cachedBlend_.colorWriteMask & 7) || activeRts_[1]) return false;
    auto& backend = *tracker_->backend;
    if (!manta_.attempted) {
        manta_.attempted = true;
        manta_.normal = LoadMantaMap(backend,L"Synaptix_Manta_01_NOR.dds");
        manta_.surface = LoadMantaMap(backend,L"Synaptix_Manta_01_REF.dds");
        if (manta_.normal && manta_.surface) {
            manta_.pixel = backend.CreatePixelShaderFromHlsl(kMantaPixelShader,sizeof(kMantaPixelShader)-1);
        }
        if (!manta_.pixel) ReportUnimplementedSlot(tracker_,"MantaMaterial::LoadFailed");
    }
    if (!manta_.pixel) return false;
    auto* gameVS = static_cast<FrontendVertexShader9*>(state_.vertexShader);
    auto key = std::make_pair(cachedLayoutSig_,gameVS ? gameVS->TokenHash() : uint64_t(0));
    auto [it,inserted] = manta_.vertices.try_emplace(key);
    if (inserted) {
        std::string source, error;
        uint32_t vecs = 4;
        if (TranslateD3D9VertexShaderToHlsl(gameVS ? gameVS->Tokens().data() : nullptr,
                gameVS ? gameVS->Tokens().size() : 0, cachedLayout_, {}, source, &error, &vecs, true)) {
            it->second = backend.CreateVertexShaderFromHlsl(source.c_str(),source.size(),cachedLayout_,&error);
            if (it->second) it->second->SetMaxConstVecs(vecs);
        }
        if (!it->second) ReportUnimplementedSlot(tracker_,"MantaMaterial::VertexVariantUnavailable");
    }
    if (!it->second) return false;
    draw = {};
    draw.rawVertexShader = it->second.get();
    draw.rawPixelShader = manta_.pixel.get();
    if (gameVS) {
        draw.vsConstants = state_.vsConstF;
        draw.vsConstVecCount = it->second->MaxConstVecs();
        draw.vsConstVersion = progVsConstVersion_;
    } else {
        D3DMATRIX worldView{};
        MultiplyRowMajor(worldView,state_.world,state_.view);
        MultiplyRowMajor(manta_.wvp,worldView,state_.projection);
        draw.vsConstants = &manta_.wvp.m[0][0];
        draw.vsConstVecCount = 4;
    }
    DirectX::XMFLOAT4X4 projection;
    std::memcpy(&projection,state_.projection.m,sizeof(projection));
    DirectX::XMVECTOR determinant;
    auto inv = DirectX::XMMatrixInverse(&determinant,DirectX::XMLoadFloat4x4(&projection));
    if (std::abs(DirectX::XMVectorGetX(determinant)) < 1e-12f) return false;
    DirectX::XMStoreFloat4x4(&projection,inv);
    auto* constants = manta_.pixelConstants;
    std::memcpy(constants,&projection,sizeof(projection));
    auto fog = UnpackArgbColor(cachedFF_.fogColor);
    std::memcpy(constants+16,&fog,16);
    constants[20] = cachedFF_.fogStart;
    constants[21] = cachedFF_.fogEnd;
    constants[22] = cachedFF_.fogDensity;
    constants[23] = cachedFF_.fogEnabled ? float(state_.renderStates[D3DRS_FOGTABLEMODE] ?
        state_.renderStates[D3DRS_FOGTABLEMODE] : state_.renderStates[D3DRS_FOGVERTEXMODE]) : 0;
    draw.psConstants = constants;
    draw.psConstVecCount = 6;
    cachedTextures_[2] = manta_.normal.get();
    cachedTextures_[3] = manta_.surface.get();
    return true;
}

void FrontendDevice9::MaterializeDirectBonesToState() {
    if (!crowdDirectBoneValid_) return;
    if (crowdDirectBoneVecCount_ > 0u && crowdBoneRegsBuf_) {
        const uint32_t vecs = (std::min)(crowdDirectBoneVecCount_, 156u);
        std::memcpy(&state_.vsConstF[100u * 4u],
                    crowdBoneRegsBuf_.get() + static_cast<size_t>(crowdDirectBoneOffset_) * 4u,
                    static_cast<size_t>(vecs) * 16u);
    }
    if (!crowdDirectBoneConsumed_ &&
        crowdBoneRegsCount_ == static_cast<size_t>(crowdDirectBoneOffset_ + crowdDirectBoneVecCount_) * 4u) {
        crowdBoneRegsCount_ = static_cast<size_t>(crowdDirectBoneOffset_) * 4u;
    }
    crowdDirectBoneValid_ = false;
    crowdDirectBoneConsumed_ = false;
}

const ProgrammableDrawDesc* FrontendDevice9::ResolveProgrammableDraw(ProgrammableDrawDesc& outDesc) {
    if (crowdDirectBoneValid_) {
        if (!crowdDirectBoneConsumed_) {
            const size_t directEnd = (static_cast<size_t>(crowdDirectBoneOffset_) + crowdDirectBoneVecCount_) * 4u;
            if (crowdBoneRegsCount_ == directEnd) {
                crowdBoneRegsCount_ = static_cast<size_t>(crowdDirectBoneOffset_) * 4u;
            }
        }
        crowdDirectBoneValid_ = false;
        crowdDirectBoneConsumed_ = false;
    }
    const bool useManta = ResolveMantaMaterial(outDesc);
    if (useManta != mantaSlotsActive_) {
        pendingSyncMask_ |= kSyncTextures;
        if (!useManta) {
            for (unsigned slot : {2u,3u}) {
                auto* t = state_.textures[slot];
                cachedTextures_[slot] = t && t->GetType()==D3DRTYPE_TEXTURE ? static_cast<FrontendTexture9*>(t)->BackingRaw() : nullptr;
            }
        }
        mantaSlotsActive_ = useManta;
    }
    if (useManta) return &outDesc;
    if (!state_.vertexShader && !state_.pixelShader) {
        return nullptr;
    }
    outDesc = {};
    auto* ps9 = static_cast<FrontendPixelShader9*>(state_.pixelShader);
    if (state_.vertexShader) {
        bool newlyFailed = false;
        outDesc.rawVertexShader =
            static_cast<FrontendVertexShader9*>(state_.vertexShader)->GetOrCompileRaw(cachedLayout_, cachedLayoutSig_, ps9, &newlyFailed);
        if (newlyFailed) {
            ReportUnimplementedSlot(tracker_, "ProgrammableVertexShader::CompileFailed");
        }
        outDesc.vsConstants = state_.vsConstF;
        const uint32_t rawMax = outDesc.rawVertexShader ? outDesc.rawVertexShader->MaxConstVecs() : 256u;
        const uint32_t effectiveHighWater = (std::max)(baseVsConstHighWater_, activeBoneEndReg_);
        outDesc.vsConstVecCount = (rawMax == 256u && effectiveHighWater > 0u)
            ? (std::min)(rawMax, (std::max)(effectiveHighWater, 16u))
            : rawMax;
        outDesc.vsConstVersion = progVsConstVersion_;
    }
    if (ps9) {
        bool newlyFailed = false;
        outDesc.rawPixelShader = ps9->GetOrCompileRaw(&newlyFailed);
        if (newlyFailed) {
            ReportUnimplementedSlot(tracker_, "ProgrammablePixelShader::CompileFailed");
        }
        outDesc.psConstants = state_.psConstF;
        outDesc.psConstVecCount = outDesc.rawPixelShader ? outDesc.rawPixelShader->MaxConstVecs() : 224u;
        outDesc.psConstVersion = progPsConstVersion_;
    }
    return (outDesc.rawVertexShader || outDesc.rawPixelShader) ? &outDesc : nullptr;
}

uint32_t FrontendDevice9::ComputeSyncTextureSlotCount(uint32_t syncMask) const {
    if (syncMask & Synaptix::Renderer::kSyncSamplers) {
        return kMaxSamplerSlots;
    }
    if (syncMask & Synaptix::Renderer::kSyncTextures) {
        return (std::max)({curMaxActiveTextureSlot_, prevMaxActiveTextureSlot_, mantaSlotsActive_ ? 4u : 0u});
    }
    return curMaxActiveTextureSlot_;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawPrimitive(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u && state_.renderStates[D3DRS_ZWRITEENABLE] == 0) FlushCrowdPass();
    if (PrimitiveCount == 0) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesDraw);

    FlushDirtyTargets();
    if (!EnsureLayoutResolved()) return D3DERR_INVALIDCALL;
    EnsureDrawStateSynced();

    GpuBuffer* streams[kMaxD3D9Streams]{};
    uint32_t strides[kMaxD3D9Streams]{};
    uint32_t offsets[kMaxD3D9Streams]{};
    uint32_t curMaxStream = 0;
    for (uint32_t i = 0; i < kMaxD3D9Streams; ++i) {
        if (state_.streams[i].vb) {
            streams[i] = static_cast<FrontendVertexBuffer9*>(state_.streams[i].vb)->BackingRaw();
            strides[i] = state_.streams[i].stride;
            offsets[i] = state_.streams[i].offsetInBytes;
            curMaxStream = i + 1u;
        }
    }

    ProgrammableDrawDesc prog{};
    const ProgrammableDrawDesc* pProg = ResolveProgrammableDraw(prog);
    const uint32_t syncMask = pendingSyncMask_;
    const uint32_t maxTexSlots = ComputeSyncTextureSlotCount(syncMask);
    const uint32_t syncStreams = (std::max)(curMaxStream, prevMaxActiveStream_);

    if (g_forensicDumper.active) {
        g_forensicDumper.LogDraw("DP", PrimitiveCount, static_cast<int32_t>(StartVertex), 0,
                                 cachedLayout_, state_, cachedRaster_, cachedDepth_, cachedBlend_,
                                 cachedFF_, cachedTextures_, cachedSamplers_, pProg);
    }
    const bool ok = tracker_->backend->DrawPrimitiveRaw(
        ToPrimitiveType(PrimitiveType), StartVertex, PrimitiveCount,
        cachedLayout_, streams, strides, offsets, kMaxD3D9Streams,
        cachedTextures_, cachedSamplers_, kMaxSamplerSlots,
        cachedRaster_, cachedDepth_, cachedBlend_, cachedFF_,
        cachedViewport_, cachedScissor_, pProg,
        ffVsVersion_, ffPsVersion_, ffWorldVersion_,
        syncMask, maxTexSlots, syncStreams);
    if (ok) {
        if (syncMask & Synaptix::Renderer::kSyncTextures) prevMaxActiveTextureSlot_ = (std::max)(curMaxActiveTextureSlot_, mantaSlotsActive_ ? 4u : 0u);
        prevMaxActiveStream_ = curMaxStream;
        pendingSyncMask_ = 0;
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawIndexedPrimitive(D3DPRIMITIVETYPE PrimitiveType,
                                                                INT BaseVertexIndex,
                                                                UINT,
                                                                UINT,
                                                                UINT startIndex,
                                                                UINT primCount) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (primCount == 0) return D3D_OK;
    if (!state_.indexBuffer) return D3DERR_INVALIDCALL;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesDraw);

    FlushDirtyTargets();
    if (!EnsureLayoutResolved()) return D3DERR_INVALIDCALL;
    EnsureDrawStateSynced();

    if (crowdPassActive_ && !g_forensicDumper.active) {
        const bool eligible =
            (PrimitiveType == D3DPT_TRIANGLELIST) &&
            (state_.vertexShader != nullptr) &&
            (state_.pixelShader == nullptr) &&
            !mantaSlotsActive_ &&
            cachedDepth_.depthWriteEnable &&
            (activeBoneEndReg_ > 100u) &&
            (state_.streams[0].vb != nullptr) &&
            (state_.streams[1].vb == nullptr) &&
            (state_.streams[2].vb == nullptr) &&
            (state_.streams[3].vb == nullptr);
        if (eligible) {
            auto* vs9 = static_cast<FrontendVertexShader9*>(state_.vertexShader);
            const uint64_t vsTokHash = vs9->TokenHash();
            GpuVertexShader* instVs = nullptr;
            const CrowdBaseLayout* baseLayoutPtr = nullptr;
            if (lastInstVsObj_ == state_.vertexShader && lastInstVsTokenHash_ == vsTokHash &&
                lastInstLayoutSig_ == cachedLayoutSig_ && lastInstGpuVs_) {
                instVs = lastInstGpuVs_;
                baseLayoutPtr = &lastInstBaseLayout_;
            } else {
                CrowdBaseLayout bl{};
                instVs = vs9->GetOrCompileInstancedRaw(cachedLayout_, cachedLayoutSig_, nullptr, nullptr, &bl);
                if (instVs) {
                    lastInstVsObj_ = state_.vertexShader;
                    lastInstVsTokenHash_ = vsTokHash;
                    lastInstLayoutSig_ = cachedLayoutSig_;
                    lastInstGpuVs_ = instVs;
                    lastInstBaseLayout_ = bl;
                    baseLayoutPtr = &lastInstBaseLayout_;
                }
            }
            if (instVs && baseLayoutPtr) {
                auto* vb9 = static_cast<FrontendVertexBuffer9*>(state_.streams[0].vb);
                auto* ib9 = static_cast<FrontendIndexBuffer9*>(state_.indexBuffer);
                GpuBuffer* vbRaw = vb9->BackingRaw();
                GpuBuffer* ibRaw = ib9->BackingRaw();
                if (vbRaw && ibRaw) {
                    if (crowdBucketCount_ >= 1536u) {
                        FlushCrowdPass();
                    }
                    const uint32_t baseVecCount = (baseLayoutPtr->count > 0u) ? (std::min)(static_cast<uint32_t>(baseLayoutPtr->count), 100u) : 1u;
                    crowdLastBaseVecCount_ = baseVecCount;
                    uint32_t baseOffset = 0u;
                    uint64_t baseHash = 0ull;
                    CrowdVsBaseSlot* lruSlot = nullptr;
                    for (uint32_t li = 0u; li < kCrowdVsBaseLruSize; ++li) {
                        if (crowdVsBaseLru_[li].gen == crowdVsBaseLruGen_ && crowdVsBaseLru_[li].instVs == instVs) {
                            lruSlot = &crowdVsBaseLru_[li];
                            break;
                        }
                    }
                    const bool baseUntouched =
                        (lruSlot != nullptr) &&
                        (lruSlot->lastBaseVer == baseVsConstVersion_ ||
                         (((lruSlot->dirtyMaskLo & baseLayoutPtr->regMaskLo) == 0ull) &&
                          ((lruSlot->dirtyMaskHi & baseLayoutPtr->regMaskHi) == 0ull)));
                    if (baseUntouched) {
                        baseOffset = lruSlot->lastBaseOffset;
                        baseHash = lruSlot->lastBaseHash;
                    } else {
                        float packedBuf[100 * 4];
                        const float* srcBase = state_.vsConstF;
                        if (!baseLayoutPtr->isIdentity) {
                            for (uint32_t bi = 0; bi < baseVecCount; ++bi) {
                                _mm_storeu_ps(&packedBuf[bi * 4u],
                                              _mm_loadu_ps(&state_.vsConstF[static_cast<size_t>(baseLayoutPtr->regs[bi]) * 4u]));
                            }
                            srcBase = packedBuf;
                        }
                        const size_t baseBytes = static_cast<size_t>(baseVecCount) * 16u;
                        const uint64_t bh = HashBytesFnv1a64(14695981039346656037ull ^ static_cast<uint64_t>(baseVecCount), srcBase, baseBytes);
                        baseHash = bh;
                        uint32_t dSlot = static_cast<uint32_t>(bh ^ (bh >> 32)) & kCrowdBaseDedupMask;
                        uint32_t emptyDSlot = UINT32_MAX;
                        bool dedupHit = false;
                        for (uint32_t probe = 0; probe < 8u; ++probe) {
                            const CrowdBaseDedupEntry& e = crowdBaseDedup_[dSlot];
                            if (e.gen != crowdBaseDedupGen_) {
                                emptyDSlot = dSlot;
                                break;
                            }
                            if (e.hash == bh && e.count == static_cast<uint8_t>(baseVecCount) &&
                                std::memcmp(srcBase, crowdBoneRegsBuf_.get() + static_cast<size_t>(e.offset) * 4u, baseBytes) == 0) {
                                baseOffset = e.offset;
                                dedupHit = true;
                                break;
                            }
                            dSlot = (dSlot + 1u) & kCrowdBaseDedupMask;
                        }
                        if (!dedupHit) {
                            baseOffset = static_cast<uint32_t>(crowdBoneRegsCount_ / 4u);
                            AppendCrowdBoneRegs(srcBase, static_cast<size_t>(baseVecCount) * 4u);
                            crowdBaseBytesThisFlush_ += baseBytes;
                            ++crowdBaseUploadsThisFlush_;
                            if (emptyDSlot != UINT32_MAX) {
                                crowdBaseDedup_[emptyDSlot] = {crowdBaseDedupGen_, baseOffset, bh, static_cast<uint8_t>(baseVecCount)};
                            }
                        }
                        if (!lruSlot) {
                            lruSlot = &crowdVsBaseLru_[crowdVsBaseLruNext_++ & (kCrowdVsBaseLruSize - 1u)];
                        }
                        lruSlot->instVs = instVs;
                        lruSlot->lastBaseVer = baseVsConstVersion_;
                        lruSlot->lastBaseHash = baseHash;
                        lruSlot->dirtyMaskLo = 0ull;
                        lruSlot->dirtyMaskHi = 0ull;
                        lruSlot->lastBaseOffset = baseOffset;
                        lruSlot->gen = crowdVsBaseLruGen_;
                        dirtyBaseMaskLo_ = 0ull;
                        dirtyBaseMaskHi_ = 0ull;
                    }

                    uint32_t boneOffset = 0u;
                    if (crowdDirectBoneValid_) {
                        // Stage F: Direct-to-staging zero-copy bone upload already resides at crowdDirectBoneOffset_.
                        boneOffset = crowdDirectBoneOffset_;
                        if (!crowdDirectBoneConsumed_) {
                            crowdDirectBoneConsumed_ = true;
                            crowdBoneBytesThisFlush_ += static_cast<uint64_t>(crowdDirectBoneVecCount_) * 16u;
                            ++crowdBoneUploadsThisFlush_;
                        }
                        lastCrowdBoneValid_ = true;
                        lastCrowdBoneVer_ = boneVsConstVersion_;
                        lastCrowdBoneOffset_ = boneOffset;
                    } else if (lastCrowdBoneValid_ && lastCrowdBoneVer_ == boneVsConstVersion_) {
                        boneOffset = lastCrowdBoneOffset_;
                    } else {
                        boneOffset = static_cast<uint32_t>(crowdBoneRegsCount_ / 4u);
                        const uint32_t boneVecCount = (std::min)(activeBoneEndReg_, 256u) - 100u;
                        AppendCrowdBoneRegs(&state_.vsConstF[100u * 4u], static_cast<size_t>(boneVecCount) * 4u);
                        crowdBoneBytesThisFlush_ += static_cast<uint64_t>(boneVecCount) * 16u;
                        ++crowdBoneUploadsThisFlush_;
                        lastCrowdBoneValid_ = true;
                        lastCrowdBoneVer_ = boneVsConstVersion_;
                        lastCrowdBoneOffset_ = boneOffset;
                    }

                    if (cachedCrowdFfPsVer_ != ffPsVersion_) {
                        std::memset(&cachedCrowdFfPsKey_, 0, sizeof(cachedCrowdFfPsKey_));
                        for (uint32_t s = 0; s < kMaxTextureStages; ++s) {
                            if (cachedFF_.stages[s].colorOp == TextureOp::Disable) {
                                cachedCrowdFfPsKey_.stages[s].colorOp = TextureOp::Disable;
                                break;
                            }
                            cachedCrowdFfPsKey_.stages[s] = cachedFF_.stages[s];
                        }
                        cachedCrowdFfPsKey_.boundTextureMask = cachedFF_.boundTextureMask;
                        cachedCrowdFfPsKey_.textureFactor = cachedFF_.textureFactor;
                        cachedCrowdFfPsKey_.fogEnabled = cachedFF_.fogEnabled ? 1u : 0u;
                        cachedCrowdFfPsKey_.fogColor = cachedFF_.fogEnabled ? cachedFF_.fogColor : 0u;
                        cachedCrowdFfPsKey_.alphaTestEnabled = cachedFF_.alphaTestEnabled ? 1u : 0u;
                        cachedCrowdFfPsKey_.alphaFunc = cachedFF_.alphaTestEnabled ? cachedFF_.alphaFunc : CompareFunc::Always;
                        cachedCrowdFfPsKey_.alphaRef = cachedFF_.alphaTestEnabled ? cachedFF_.alphaRef : 0u;
                        cachedCrowdFfPsKey_.specularEnabled = cachedFF_.specularEnabled ? 1u : 0u;
                        cachedCrowdFfPsHash_ = HashBytesFnv1a64(14695981039346656037ull, &cachedCrowdFfPsKey_, sizeof(CrowdFfPsKey));
                        cachedCrowdFfPsVer_ = ffPsVersion_;
                    }
                    if (crowdRenderStateDirty_) {
                        uint64_t sh = 14695981039346656037ull;
                        for (uint32_t ti = 0; ti < 4u; ++ti) {
                            if (cachedTextures_[ti]) {
                                sh = HashBytesFnv1a64(sh, &cachedSamplers_[ti], sizeof(SamplerStateDesc));
                            }
                        }
                        sh = HashBytesFnv1a64(sh, &cachedRaster_, sizeof(RasterStateDesc));
                        DepthStencilStateDesc dKey = cachedDepth_;
                        if (!dKey.stencilEnable) {
                            dKey.stencilReadMask = 0; dKey.stencilWriteMask = 0; dKey.stencilRef = 0;
                            dKey.stencilFail = StencilOp::Keep; dKey.stencilZFail = StencilOp::Keep;
                            dKey.stencilPass = StencilOp::Keep; dKey.stencilFunc = CompareFunc::Always;
                            dKey.twoSidedStencil = false;
                            dKey.ccwStencilFail = StencilOp::Keep; dKey.ccwStencilZFail = StencilOp::Keep;
                            dKey.ccwStencilPass = StencilOp::Keep; dKey.ccwStencilFunc = CompareFunc::Always;
                        }
                        sh = HashBytesFnv1a64(sh, &dKey, sizeof(DepthStencilStateDesc));
                        BlendStateDesc bKey = cachedBlend_;
                        if (!bKey.blendEnable) {
                            bKey.srcBlend = BlendFactor::One; bKey.destBlend = BlendFactor::Zero;
                            bKey.blendOp = BlendOp::Add; bKey.separateAlphaBlend = false;
                            bKey.srcBlendAlpha = BlendFactor::One; bKey.destBlendAlpha = BlendFactor::Zero;
                            bKey.blendOpAlpha = BlendOp::Add; bKey.blendFactorArgb = 0u;
                        }
                        sh = HashBytesFnv1a64(sh, &bKey, sizeof(BlendStateDesc));
                        sh = HashBytesFnv1a64(sh, &cachedViewport_, sizeof(ViewportDesc));
                        if (cachedRaster_.scissorEnable) {
                            sh = HashBytesFnv1a64(sh, &cachedScissor_, sizeof(Rect));
                        }
                        cachedCrowdStateHash_ = sh;
                        crowdRenderStateDirty_ = false;
                    }
                    const uint64_t ffHash = cachedCrowdFfPsHash_;
                    const uint64_t stateHash = cachedCrowdStateHash_;

                    // Stage F: 2-lane bucket key hash to break 15-step serial imul chain.
                    uint64_t h0 = 14695981039346656037ull;
                    uint64_t h1 = 0x9E3779B97F4A7C15ull;
                    auto mix0 = [&h0](uint64_t v) { h0 ^= v; h0 *= 1099511628211ull; };
                    auto mix1 = [&h1](uint64_t v) { h1 ^= v; h1 *= 1099511628211ull; };
                    mix0(reinterpret_cast<uintptr_t>(instVs));
                    mix1(cachedLayoutSig_);
                    mix0(reinterpret_cast<uintptr_t>(vbRaw));
                    mix1((static_cast<uint64_t>(state_.streams[0].offsetInBytes) << 32) | state_.streams[0].stride);
                    mix0(reinterpret_cast<uintptr_t>(ibRaw));
                    mix1((static_cast<uint64_t>(static_cast<uint32_t>(BaseVertexIndex)) << 32) | startIndex);
                    mix0(primCount);
                    mix1(ffHash);
                    mix0(stateHash);
                    mix1(reinterpret_cast<uintptr_t>(cachedTextures_[0]));
                    mix0(reinterpret_cast<uintptr_t>(cachedTextures_[1]));
                    mix1(reinterpret_cast<uintptr_t>(cachedTextures_[2]));
                    mix0(reinterpret_cast<uintptr_t>(cachedTextures_[3]));
                    const uint64_t h = h0 ^ (h1 * 0x9E3779B97F4A7C15ull);

                    uint32_t matchedIdx = UINT32_MAX;
                    uint32_t emptySlot = UINT32_MAX;
                    uint32_t slot = static_cast<uint32_t>(h ^ (h >> 32)) & kCrowdHashMask;
                    for (uint32_t probe = 0; probe < kCrowdHashCap; ++probe) {
                        const uint32_t idx = crowdHashSlots_[slot];
                        if (idx == UINT32_MAX) {
                            emptySlot = slot;
                            break;
                        }
                        if (crowdHashKeys_[slot] == h) {
                            const CrowdInstBucketHot& bh = crowdBucketsHot_[idx];
                            if (bh.instVs == instVs &&
                                bh.layoutSig == cachedLayoutSig_ &&
                                bh.vbRaw == vbRaw &&
                                bh.vbOffset == state_.streams[0].offsetInBytes &&
                                bh.vbStride == state_.streams[0].stride &&
                                bh.ibRaw == ibRaw &&
                                bh.indexIs32Bit == ib9->Is32Bit() &&
                                bh.baseVertexIndex == BaseVertexIndex &&
                                bh.startIndex == startIndex &&
                                bh.primCount == primCount &&
                                bh.ffPsHash == ffHash &&
                                bh.stateHash == stateHash &&
                                bh.textures[0] == cachedTextures_[0] &&
                                bh.textures[1] == cachedTextures_[1] &&
                                bh.textures[2] == cachedTextures_[2] &&
                                bh.textures[3] == cachedTextures_[3]) {
                                matchedIdx = idx;
                                break;
                            }
                        }
                        slot = (slot + 1u) & kCrowdHashMask;
                    }

                    if (matchedIdx == UINT32_MAX) {
                        matchedIdx = crowdBucketCount_++;
                        if (crowdBucketsHot_.size() < crowdBucketCount_) {
                            crowdBucketsHot_.resize(crowdBucketCount_);
                            crowdBucketsCold_.resize(crowdBucketCount_);
                            crowdBucketsHot_[matchedIdx].instOffsetPairs.reserve(64u);
                        }
                        CrowdInstBucketHot& bHot = crowdBucketsHot_[matchedIdx];
                        CrowdInstBucketCold& bCold = crowdBucketsCold_[matchedIdx];
                        bHot.instOffsetPairs.clear();
                        bHot.instVs = instVs;
                        bHot.layoutSig = cachedLayoutSig_;
                        bHot.ffPsHash = ffHash;
                        bHot.stateHash = stateHash;
                        bHot.vbRaw = vbRaw;
                        bHot.vbOffset = state_.streams[0].offsetInBytes;
                        bHot.vbStride = state_.streams[0].stride;
                        bHot.ibRaw = ibRaw;
                        bHot.baseVertexIndex = BaseVertexIndex;
                        bHot.startIndex = startIndex;
                        bHot.primCount = primCount;
                        bHot.indexIs32Bit = ib9->Is32Bit();

                        bCold.vsRef = state_.vertexShader;
                        if (bCold.vsRef) static_cast<FrontendVertexShader9*>(bCold.vsRef)->AddRefFast();
                        bCold.layout = cachedLayout_;
                        bCold.vbRef = state_.streams[0].vb;
                        if (bCold.vbRef) static_cast<FrontendVertexBuffer9*>(bCold.vbRef)->AddRefFast();
                        bCold.ibRef = state_.indexBuffer;
                        if (bCold.ibRef) static_cast<FrontendIndexBuffer9*>(bCold.ibRef)->AddRefFast();
                        for (uint32_t ti = 0; ti < 4u; ++ti) {
                            bCold.texRefs[ti] = state_.textures[ti];
                            if (bCold.texRefs[ti]) static_cast<FrontendTexture9*>(bCold.texRefs[ti])->AddRefFast();
                            bHot.textures[ti] = cachedTextures_[ti];
                            bCold.samplers[ti] = cachedSamplers_[ti];
                        }
                        bCold.raster = cachedRaster_;
                        bCold.depth = cachedDepth_;
                        bCold.blend = cachedBlend_;
                        bCold.viewport = cachedViewport_;
                        bCold.scissor = cachedScissor_;
                        bCold.ffPsKey = cachedCrowdFfPsKey_;
                        bCold.ffVsVersion = ffVsVersion_;
                        bCold.ffWorldVersion = ffWorldVersion_;
                        if (emptySlot != UINT32_MAX) {
                            crowdHashSlots_[emptySlot] = matchedIdx;
                            crowdHashKeys_[emptySlot] = h;
                        }
                    }
                    crowdBucketsHot_[matchedIdx].instOffsetPairs.push_back(baseOffset);
                    crowdBucketsHot_[matchedIdx].instOffsetPairs.push_back(boneOffset);
                    if (crowdCaptureDraws_ && crowdCaptureCount_) {
                        if (*crowdCaptureCount_ < crowdCaptureMax_) {
                            BridgeCrowdDirectDrawInfo& info = crowdCaptureDraws_[(*crowdCaptureCount_)++];
                            info.bucketIdx = matchedIdx;
                            info.baseOffset = baseOffset;
                            info.baseHash = baseHash;
                            info.accepted = true;
                        } else if (crowdCaptureSawFallback_) {
                            *crowdCaptureSawFallback_ = true;
                        }
                    }
                    return D3D_OK;
                }
            }
        }
        if (crowdCaptureSawFallback_) {
            *crowdCaptureSawFallback_ = true;
        }
        if (crowdBucketCount_ > 0u && !cachedDepth_.depthWriteEnable) {
            FlushCrowdPass();
        }
    }

    GpuBuffer* streams[kMaxD3D9Streams]{};
    uint32_t strides[kMaxD3D9Streams]{};
    uint32_t offsets[kMaxD3D9Streams]{};
    uint32_t curMaxStream = 0;
    for (uint32_t i = 0; i < kMaxD3D9Streams; ++i) {
        if (state_.streams[i].vb) {
            streams[i] = static_cast<FrontendVertexBuffer9*>(state_.streams[i].vb)->BackingRaw();
            strides[i] = state_.streams[i].stride;
            offsets[i] = state_.streams[i].offsetInBytes;
            curMaxStream = i + 1u;
        }
    }

    ProgrammableDrawDesc prog{};
    const ProgrammableDrawDesc* pProg = ResolveProgrammableDraw(prog);
    const uint32_t syncMask = pendingSyncMask_;
    const uint32_t maxTexSlots = ComputeSyncTextureSlotCount(syncMask);
    const uint32_t syncStreams = (std::max)(curMaxStream, prevMaxActiveStream_);

    auto* ib = static_cast<FrontendIndexBuffer9*>(state_.indexBuffer);
    if (g_forensicDumper.active) {
        g_forensicDumper.LogDraw("DIP", primCount, BaseVertexIndex, startIndex,
                                 cachedLayout_, state_, cachedRaster_, cachedDepth_, cachedBlend_,
                                 cachedFF_, cachedTextures_, cachedSamplers_, pProg);
    }
    const bool ok = tracker_->backend->DrawIndexedPrimitiveRaw(
        ToPrimitiveType(PrimitiveType), BaseVertexIndex, startIndex, primCount,
        cachedLayout_, streams, strides, offsets, kMaxD3D9Streams,
        ib->BackingRaw(), ib->Is32Bit(),
        cachedTextures_, cachedSamplers_, kMaxSamplerSlots,
        cachedRaster_, cachedDepth_, cachedBlend_, cachedFF_,
        cachedViewport_, cachedScissor_, pProg,
        ffVsVersion_, ffPsVersion_, ffWorldVersion_,
        syncMask, maxTexSlots, syncStreams);
    if (ok) {
        if (syncMask & Synaptix::Renderer::kSyncTextures) prevMaxActiveTextureSlot_ = (std::max)(curMaxActiveTextureSlot_, mantaSlotsActive_ ? 4u : 0u);
        prevMaxActiveStream_ = curMaxStream;
        pendingSyncMask_ = 0;
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawPrimitiveUP(D3DPRIMITIVETYPE PrimitiveType,
                                                           UINT PrimitiveCount,
                                                           const void* pVertexStreamZeroData,
                                                           UINT VertexStreamZeroStride) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u && state_.renderStates[D3DRS_ZWRITEENABLE] == 0) FlushCrowdPass();
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesDraw);
    AssignInterfaceSlotFast<FrontendVertexBuffer9>(state_.streams[0].vb, static_cast<IDirect3DVertexBuffer9*>(nullptr));
    state_.streams[0].offsetInBytes = 0;
    state_.streams[0].stride = 0;
    if (PrimitiveCount == 0) return D3D_OK;

    FlushDirtyTargets();
    if (!EnsureLayoutResolved()) return D3DERR_INVALIDCALL;
    EnsureDrawStateSynced();

    ProgrammableDrawDesc prog{};
    const ProgrammableDrawDesc* pProg = ResolveProgrammableDraw(prog);
    const uint32_t syncMask = pendingSyncMask_;
    const uint32_t maxTexSlots = ComputeSyncTextureSlotCount(syncMask);

    if (g_forensicDumper.active) {
        g_forensicDumper.LogDraw("DPUP", PrimitiveCount, 0, 0,
                                 cachedLayout_, state_, cachedRaster_, cachedDepth_, cachedBlend_,
                                 cachedFF_, cachedTextures_, cachedSamplers_, pProg);
    }
    const bool ok = tracker_->backend->DrawPrimitiveUPRaw(
        ToPrimitiveType(PrimitiveType), PrimitiveCount,
        pVertexStreamZeroData, VertexStreamZeroStride,
        cachedLayout_, cachedTextures_, cachedSamplers_, kMaxSamplerSlots,
        cachedRaster_, cachedDepth_, cachedBlend_, cachedFF_,
        cachedViewport_, cachedScissor_, pProg,
        ffVsVersion_, ffPsVersion_, ffWorldVersion_,
        syncMask, maxTexSlots);
    if (ok) {
        if (syncMask & Synaptix::Renderer::kSyncTextures) prevMaxActiveTextureSlot_ = (std::max)(curMaxActiveTextureSlot_, mantaSlotsActive_ ? 4u : 0u);
        pendingSyncMask_ = 0;
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE PrimitiveType,
                                                                  UINT MinVertexIndex,
                                                                  UINT NumVertices,
                                                                  UINT PrimitiveCount,
                                                                  const void* pIndexData,
                                                                  D3DFORMAT IndexDataFormat,
                                                                  const void* pVertexStreamZeroData,
                                                                  UINT VertexStreamZeroStride) {
    if (!tracker_ || !tracker_->backend) return D3DERR_INVALIDCALL;
    if (crowdBucketCount_ > 0u && state_.renderStates[D3DRS_ZWRITEENABLE] == 0) FlushCrowdPass();
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_->backend.get(), &D3D11Renderer::AddCpuCyclesDraw);
    AssignInterfaceSlotFast<FrontendVertexBuffer9>(state_.streams[0].vb, static_cast<IDirect3DVertexBuffer9*>(nullptr));
    state_.streams[0].offsetInBytes = 0;
    state_.streams[0].stride = 0;
    AssignInterfaceSlotFast<FrontendIndexBuffer9>(state_.indexBuffer, static_cast<IDirect3DIndexBuffer9*>(nullptr));
    if (PrimitiveCount == 0) return D3D_OK;

    FlushDirtyTargets();
    if (!EnsureLayoutResolved()) return D3DERR_INVALIDCALL;
    EnsureDrawStateSynced();

    ProgrammableDrawDesc prog{};
    const ProgrammableDrawDesc* pProg = ResolveProgrammableDraw(prog);
    const uint32_t syncMask = pendingSyncMask_;
    const uint32_t maxTexSlots = ComputeSyncTextureSlotCount(syncMask);

    if (g_forensicDumper.active) {
        g_forensicDumper.LogDraw("DIPUP", PrimitiveCount, static_cast<int32_t>(MinVertexIndex), 0,
                                 cachedLayout_, state_, cachedRaster_, cachedDepth_, cachedBlend_,
                                 cachedFF_, cachedTextures_, cachedSamplers_, pProg);
    }
    const bool ok = tracker_->backend->DrawIndexedPrimitiveUPRaw(
        ToPrimitiveType(PrimitiveType), MinVertexIndex, NumVertices, PrimitiveCount,
        pIndexData, IndexDataFormat == D3DFMT_INDEX32,
        pVertexStreamZeroData, VertexStreamZeroStride,
        cachedLayout_, cachedTextures_, cachedSamplers_, kMaxSamplerSlots,
        cachedRaster_, cachedDepth_, cachedBlend_, cachedFF_,
        cachedViewport_, cachedScissor_, pProg,
        ffVsVersion_, ffPsVersion_, ffWorldVersion_,
        syncMask, maxTexSlots);
    if (ok) {
        if (syncMask & Synaptix::Renderer::kSyncTextures) prevMaxActiveTextureSlot_ = (std::max)(curMaxActiveTextureSlot_, mantaSlotsActive_ ? 4u : 0u);
        pendingSyncMask_ = 0;
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::ProcessVertices");
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateVertexDeclaration(const D3DVERTEXELEMENT9* pVertexElements,
                                                                   IDirect3DVertexDeclaration9** ppDecl) {
    if (!pVertexElements || !ppDecl) return D3DERR_INVALIDCALL;
    size_t count = 0;
    while (count < 64) {
        ++count;
        if (pVertexElements[count - 1].Stream == 0xFF || pVertexElements[count - 1].Type == D3DDECLTYPE_UNUSED) {
            break;
        }
    }
    *ppDecl = new FrontendVertexDeclaration9(tracker_, pVertexElements, count);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetVertexDeclaration(IDirect3DVertexDeclaration9* pDecl) {
    if (!recordingStateBlock_ && state_.vertexDecl == pDecl && (!pDecl || state_.fvf == 0)) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        AssignInterfaceSlotFast<FrontendVertexDeclaration9>(recorded_.vertexDecl, pDecl);
        if (pDecl) recorded_.fvf = 0;
        recordedMask_.vertexDecl = true;
        if (pDecl) recordedMask_.fvf = true;
        return D3D_OK;
    }
    AssignInterfaceSlotFast<FrontendVertexDeclaration9>(state_.vertexDecl, pDecl);
    if (pDecl) state_.fvf = 0;
    dirtyFlags_ |= kDirtyLayout;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetVertexDeclaration(IDirect3DVertexDeclaration9** ppDecl) {
    if (!ppDecl) return D3DERR_INVALIDCALL;
    *ppDecl = state_.vertexDecl;
    if (*ppDecl) (*ppDecl)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetFVF(DWORD FVF) {
    if (!recordingStateBlock_ && state_.fvf == FVF && state_.vertexDecl == nullptr) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    if (recordingStateBlock_) {
        recorded_.fvf = FVF;
        AssignInterfaceSlotFast<FrontendVertexDeclaration9>(recorded_.vertexDecl, static_cast<IDirect3DVertexDeclaration9*>(nullptr));
        recordedMask_.fvf = true;
        recordedMask_.vertexDecl = true;
        return D3D_OK;
    }
    state_.fvf = FVF;
    AssignInterfaceSlotFast<FrontendVertexDeclaration9>(state_.vertexDecl, static_cast<IDirect3DVertexDeclaration9*>(nullptr));
    dirtyFlags_ |= kDirtyLayout;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetFVF(DWORD* pFVF) {
    if (!pFVF) return D3DERR_INVALIDCALL;
    *pFVF = state_.fvf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateVertexShader(const DWORD* pFunction, IDirect3DVertexShader9** ppShader) {
    if (!pFunction || !ppShader) return D3DERR_INVALIDCALL;
    *ppShader = new FrontendVertexShader9(tracker_, ExtractShaderBytecode(pFunction));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetVertexShader(IDirect3DVertexShader9* pShader) {
    if (!recordingStateBlock_ && state_.vertexShader == pShader) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateSnapshot& target = recordingStateBlock_ ? recorded_ : state_;
    AssignInterfaceSlotFast<FrontendVertexShader9>(target.vertexShader, pShader);
    if (recordingStateBlock_) recordedMask_.vertexShader = true;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetVertexShader(IDirect3DVertexShader9** ppShader) {
    if (!ppShader) return D3DERR_INVALIDCALL;
    *ppShader = state_.vertexShader;
    if (*ppShader) (*ppShader)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetVertexShaderConstantF(UINT StartRegister, const float* pConstantData, UINT Vector4fCount) {
    if (!pConstantData || StartRegister + Vector4fCount > 256) return D3DERR_INVALIDCALL;
    const uint32_t endReg = (std::min)(256u, static_cast<uint32_t>(StartRegister + Vector4fCount));
    if (StartRegister == 100u) {
        activeBoneEndReg_ = endReg;
    } else if (StartRegister > 100u) {
        activeBoneEndReg_ = (std::max)(activeBoneEndReg_, endReg);
    } else {
        baseVsConstHighWater_ = (std::max)(baseVsConstHighWater_, (std::min)(endReg, 100u));
        if (endReg > 100u) {
            activeBoneEndReg_ = (std::max)(activeBoneEndReg_, endReg);
        }
    }
    if (crowdPassActive_ && StartRegister == 100u && Vector4fCount > 0u) {
        // Stage F: Write bone constants directly into crowdBoneRegsBuf_ (eliminates 1,048 KB/frame double-copy).
        if (crowdDirectBoneValid_ && !crowdDirectBoneConsumed_) {
            crowdBoneRegsCount_ = static_cast<size_t>(crowdDirectBoneOffset_) * 4u;
        }
        const size_t floatCount = static_cast<size_t>(Vector4fCount) * 4u;
        EnsureCrowdBoneRegsCapacity(crowdBoneRegsCount_ + floatCount);
        crowdDirectBoneOffset_ = static_cast<uint32_t>(crowdBoneRegsCount_ / 4u);
        crowdDirectBoneVecCount_ = Vector4fCount;
        WriteShaderConstFNoDiff(crowdBoneRegsBuf_.get() + crowdBoneRegsCount_, pConstantData, static_cast<uint32_t>(floatCount), progVsConstVersion_);
        crowdBoneRegsCount_ += floatCount;
        crowdDirectBoneValid_ = true;
        crowdDirectBoneConsumed_ = false;
        ++boneVsConstVersion_;
    } else if (crowdPassActive_ && StartRegister > 100u) {
        if (crowdDirectBoneValid_) MaterializeDirectBonesToState();
        WriteShaderConstFNoDiff(&state_.vsConstF[StartRegister * 4], pConstantData, Vector4fCount * 4u, progVsConstVersion_);
        ++boneVsConstVersion_;
    } else {
        if (crowdDirectBoneValid_ && endReg > 100u) MaterializeDirectBonesToState();
        const bool changed = UpdateShaderConstF(&state_.vsConstF[StartRegister * 4], pConstantData, Vector4fCount * 4u, progVsConstVersion_);
        if (changed) {
            if (StartRegister < 100u) {
                ++baseVsConstVersion_;
                const uint32_t loEnd = (std::min)(endReg, 100u);
                uint64_t modLo = 0ull;
                uint64_t modHi = 0ull;
                if (StartRegister < 64u) {
                    const uint32_t cLo = (std::min)(loEnd, 64u) - StartRegister;
                    modLo = ((cLo >= 64u) ? ~0ull : ((1ull << cLo) - 1ull)) << StartRegister;
                    dirtyBaseMaskLo_ |= modLo;
                }
                if (loEnd > 64u) {
                    const uint32_t sHi = (StartRegister > 64u) ? (StartRegister - 64u) : 0u;
                    const uint32_t cHi = (loEnd - 64u) - sHi;
                    modHi = ((cHi >= 64u) ? ~0ull : ((1ull << cHi) - 1ull)) << sHi;
                    dirtyBaseMaskHi_ |= modHi;
                }
                if (crowdPassActive_) {
                    for (uint32_t li = 0u; li < kCrowdVsBaseLruSize; ++li) {
                        if (crowdVsBaseLru_[li].gen == crowdVsBaseLruGen_) {
                            crowdVsBaseLru_[li].dirtyMaskLo |= modLo;
                            crowdVsBaseLru_[li].dirtyMaskHi |= modHi;
                        }
                    }
                }
            }
            if (endReg > 100u) {
                ++boneVsConstVersion_;
            }
        }
    }
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetVertexShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) {
    if (!pConstantData || StartRegister + Vector4fCount > 256) return D3DERR_INVALIDCALL;
    if (crowdDirectBoneValid_ && StartRegister + Vector4fCount > 100u) MaterializeDirectBonesToState();
    std::memcpy(pConstantData, &state_.vsConstF[StartRegister * 4], Vector4fCount * 4 * sizeof(float));
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetVertexShaderConstantI(UINT, const int*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetVertexShaderConstantI(UINT, int*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetVertexShaderConstantB(UINT, const BOOL*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetVertexShaderConstantB(UINT, BOOL*, UINT) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9* pStreamData, UINT OffsetInBytes, UINT Stride) {
    if (StreamNumber >= kMaxD3D9Streams) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && state_.streams[StreamNumber].vb == pStreamData &&
        state_.streams[StreamNumber].offsetInBytes == OffsetInBytes &&
        state_.streams[StreamNumber].stride == Stride) {
        return D3D_OK;
    }
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateSnapshot& target = recordingStateBlock_ ? recorded_ : state_;
    AssignInterfaceSlotFast<FrontendVertexBuffer9>(target.streams[StreamNumber].vb, pStreamData);
    target.streams[StreamNumber].offsetInBytes = OffsetInBytes;
    target.streams[StreamNumber].stride = Stride;
    if (recordingStateBlock_) recordedMask_.stream[StreamNumber] = true;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetStreamSource(UINT StreamNumber, IDirect3DVertexBuffer9** ppStreamData, UINT* pOffsetInBytes, UINT* pStride) {
    if (!ppStreamData || StreamNumber >= kMaxD3D9Streams) return D3DERR_INVALIDCALL;
    *ppStreamData = state_.streams[StreamNumber].vb;
    if (*ppStreamData) (*ppStreamData)->AddRef();
    if (pOffsetInBytes) *pOffsetInBytes = state_.streams[StreamNumber].offsetInBytes;
    if (pStride) *pStride = state_.streams[StreamNumber].stride;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetStreamSourceFreq(UINT StreamNumber, UINT Setting) {
    if (StreamNumber >= kMaxD3D9Streams) return D3DERR_INVALIDCALL;
    if (!recordingStateBlock_ && state_.streams[StreamNumber].freq == Setting) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateSnapshot& target = recordingStateBlock_ ? recorded_ : state_;
    target.streams[StreamNumber].freq = Setting;
    if (recordingStateBlock_) recordedMask_.streamFreq[StreamNumber] = true;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetStreamSourceFreq(UINT StreamNumber, UINT* pSetting) {
    if (!pSetting || StreamNumber >= kMaxD3D9Streams) return D3DERR_INVALIDCALL;
    *pSetting = state_.streams[StreamNumber].freq;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetIndices(IDirect3DIndexBuffer9* pIndexData) {
    if (!recordingStateBlock_ && state_.indexBuffer == pIndexData) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateSnapshot& target = recordingStateBlock_ ? recorded_ : state_;
    AssignInterfaceSlotFast<FrontendIndexBuffer9>(target.indexBuffer, pIndexData);
    if (recordingStateBlock_) recordedMask_.indexBuffer = true;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetIndices(IDirect3DIndexBuffer9** ppIndexData) {
    if (!ppIndexData) return D3DERR_INVALIDCALL;
    *ppIndexData = state_.indexBuffer;
    if (*ppIndexData) (*ppIndexData)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::CreatePixelShader(const DWORD* pFunction, IDirect3DPixelShader9** ppShader) {
    if (!pFunction || !ppShader) return D3DERR_INVALIDCALL;
    *ppShader = new FrontendPixelShader9(tracker_, ExtractShaderBytecode(pFunction));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetPixelShader(IDirect3DPixelShader9* pShader) {
    if (!recordingStateBlock_ && state_.pixelShader == pShader) return D3D_OK;
    ScopedDeviceCycleTimer timer(ShouldTimeBridge(), tracker_ ? tracker_->backend.get() : nullptr, &D3D11Renderer::AddCpuCyclesState);
    D3D9StateSnapshot& target = recordingStateBlock_ ? recorded_ : state_;
    AssignInterfaceSlotFast<FrontendPixelShader9>(target.pixelShader, pShader);
    if (recordingStateBlock_) recordedMask_.pixelShader = true;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::GetPixelShader(IDirect3DPixelShader9** ppShader) {
    if (!ppShader) return D3DERR_INVALIDCALL;
    *ppShader = state_.pixelShader;
    if (*ppShader) (*ppShader)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE FrontendDevice9::SetPixelShaderConstantF(UINT StartRegister, const float* pConstantData, UINT Vector4fCount) {
    if (!pConstantData || StartRegister + Vector4fCount > 224) return D3DERR_INVALIDCALL;
    UpdateShaderConstF(&state_.psConstF[StartRegister * 4], pConstantData, Vector4fCount * 4u, progPsConstVersion_);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetPixelShaderConstantF(UINT StartRegister, float* pConstantData, UINT Vector4fCount) {
    if (!pConstantData || StartRegister + Vector4fCount > 224) return D3DERR_INVALIDCALL;
    std::memcpy(pConstantData, &state_.psConstF[StartRegister * 4], Vector4fCount * 4 * sizeof(float));
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetPixelShaderConstantI(UINT, const int*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetPixelShaderConstantI(UINT, int*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::SetPixelShaderConstantB(UINT, const BOOL*, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE FrontendDevice9::GetPixelShaderConstantB(UINT, BOOL*, UINT) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawRectPatch(UINT, const float*, const D3DRECTPATCH_INFO*) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::DrawRectPatch");
    return E_NOTIMPL;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::DrawTriPatch(UINT, const float*, const D3DTRIPATCH_INFO*) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::DrawTriPatch");
    return E_NOTIMPL;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::DeletePatch(UINT) {
    ReportUnimplementedSlot(tracker_, "IDirect3DDevice9::DeletePatch");
    return E_NOTIMPL;
}
HRESULT STDMETHODCALLTYPE FrontendDevice9::CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9** ppQuery) {
    if (!FrontendQuery9::IsSupportedQueryType(Type)) {
        return D3DERR_NOTAVAILABLE;
    }
    if (!ppQuery) {
        return D3D_OK;
    }
    *ppQuery = nullptr;
    if (!tracker_ || !tracker_->backend) {
        return D3DERR_INVALIDCALL;
    }
    QueryType qType = QueryType::Event;
    switch (Type) {
    case D3DQUERYTYPE_EVENT: qType = QueryType::Event; break;
    case D3DQUERYTYPE_OCCLUSION: qType = QueryType::Occlusion; break;
    case D3DQUERYTYPE_TIMESTAMP: qType = QueryType::Timestamp; break;
    case D3DQUERYTYPE_TIMESTAMPDISJOINT:
    case D3DQUERYTYPE_TIMESTAMPFREQ: qType = QueryType::TimestampDisjoint; break;
    default: return D3DERR_NOTAVAILABLE;
    }
    auto gpuQuery = tracker_->backend->CreateQuery(qType);
    if (!gpuQuery) {
        return D3DERR_NOTAVAILABLE;
    }
    *ppQuery = new FrontendQuery9(tracker_, std::move(gpuQuery), Type);
    return D3D_OK;
}

bool QueryBridgePerfCounters(IDirect3DDevice9* device, Synaptix::Renderer::RendererPerfCounters& outCounters) {
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool ok = (fd->Backend() != nullptr);
    if (ok) {
        outCounters = fd->Backend()->QueryPerfCounters();
    }
    fd->Release();
    return ok;
}

bool ResetBridgePerfCounters(IDirect3DDevice9* device) {
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool ok = (fd->Backend() != nullptr);
    if (ok) {
        fd->Backend()->ResetPerfCounters();
    }
    fd->Release();
    return ok;
}

bool SetBridgeCaptureTimingEnabled(IDirect3DDevice9* device, bool enabled) {
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->SetTimingEnabled(enabled);
    fd->Release();
    return true;
}

void SetBridgeInImGuiPass(IDirect3DDevice9* device, bool inPass) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->SetSuppressBridgeTiming(inPass);
    fd->Release();
}

void AddBridgeImGuiCycles(IDirect3DDevice9* device, uint64_t cycles) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    if (fd->Backend()) {
        fd->Backend()->AddCpuCyclesImGui(cycles);
    }
    fd->Release();
}

void BeginBridge3DSceneScale(IDirect3DDevice9* device, float scale) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->BeginSceneScale(scale);
    fd->Release();
}

void ResolveBridge3DSceneScale(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->ResolveSceneScale();
    fd->Release();
}

float GetBridge3DSceneScale(IDirect3DDevice9* device) {
    if (!device) return 1.0f;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return 1.0f;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const float scale = fd->SceneScale();
    fd->Release();
    return scale;
}

bool GetBridgeBackBufferSize(IDirect3DDevice9* device, uint32_t& outWidth, uint32_t& outHeight) {
    outWidth = 0;
    outHeight = 0;
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool ok = fd->BackBufferSize(outWidth, outHeight);
    fd->Release();
    return ok;
}

void SetBridgeForceAnisotropic16x(IDirect3DDevice9* device, bool enabled) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->SetForceAnisotropic16x(enabled);
    fd->Release();
}

void PrewarmBridgeShaders(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->PrewarmShaders();
    fd->Release();
}

bool QueryBridgeD3D11Handles(IDirect3DDevice9* device,
                              ID3D11Device** outDevice,
                              ID3D11DeviceContext** outContext,
                              ID3D11RenderTargetView** outBackBufferRtv) {
    if (outDevice) *outDevice = nullptr;
    if (outContext) *outContext = nullptr;
    if (outBackBufferRtv) *outBackBufferRtv = nullptr;
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool ok = fd->QueryD3D11Handles(outDevice, outContext, outBackBufferRtv);
    fd->Release();
    return ok;
}

void BeginBridgeImGuiDX11Pass(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->BeginImGuiDX11Pass();
    fd->Release();
}

void EndBridgeImGuiDX11Pass(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->EndImGuiDX11Pass();
    fd->Release();
}

void SetBridgeCommandRingEnabled(IDirect3DDevice9* device, bool enabled) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->SetCommandRingEnabled(enabled);
    fd->Release();
}

bool IsBridgeCommandRingEnabled(IDirect3DDevice9* device) {
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool enabled = fd->IsCommandRingEnabled();
    fd->Release();
    return enabled;
}

void FrontendDevice9::EnsureCrowdBoneRegsCapacity(size_t neededFloats) {
    if (neededFloats <= crowdBoneRegsCap_ && crowdBoneRegsBuf_) return;
    size_t newCap = (crowdBoneRegsCap_ > 0u) ? (crowdBoneRegsCap_ * 2u) : (2u * 1024u * 1024u);
    while (newCap < neededFloats) newCap *= 2u;
    auto newBuf = std::make_unique<float[]>(newCap);
    if (crowdBoneRegsBuf_ && crowdBoneRegsCount_ > 0u) {
        std::memcpy(newBuf.get(), crowdBoneRegsBuf_.get(), crowdBoneRegsCount_ * sizeof(float));
    }
    crowdBoneRegsBuf_ = std::move(newBuf);
    crowdBoneRegsCap_ = newCap;
}

void FrontendDevice9::AppendCrowdBoneRegs(const float* src, size_t floatCount) {
    const size_t needed = crowdBoneRegsCount_ + floatCount;
    if (needed > crowdBoneRegsCap_) {
        EnsureCrowdBoneRegsCapacity(needed);
    }
    std::memcpy(crowdBoneRegsBuf_.get() + crowdBoneRegsCount_, src, floatCount * sizeof(float));
    crowdBoneRegsCount_ = needed;
}

void FrontendDevice9::ReleaseCrowdBucketsWithoutDraw() {
    for (uint32_t i = 0; i < crowdBucketCount_; ++i) {
        CrowdInstBucketHot& bHot = crowdBucketsHot_[i];
        CrowdInstBucketCold& bCold = crowdBucketsCold_[i];
        if (bCold.vsRef) { static_cast<FrontendVertexShader9*>(bCold.vsRef)->ReleaseFast(); bCold.vsRef = nullptr; }
        if (bCold.vbRef) { static_cast<FrontendVertexBuffer9*>(bCold.vbRef)->ReleaseFast(); bCold.vbRef = nullptr; }
        if (bCold.ibRef) { static_cast<FrontendIndexBuffer9*>(bCold.ibRef)->ReleaseFast(); bCold.ibRef = nullptr; }
        for (uint32_t ti = 0; ti < 4u; ++ti) {
            if (bCold.texRefs[ti]) { static_cast<FrontendTexture9*>(bCold.texRefs[ti])->ReleaseFast(); bCold.texRefs[ti] = nullptr; }
        }
        bHot.instOffsetPairs.clear();
    }
    crowdBucketCount_ = 0u;
    std::memset(crowdHashSlots_, 0xFF, sizeof(crowdHashSlots_));
    crowdBoneRegsCount_ = 0u;
    crowdBaseBytesThisFlush_ = 0u;
    crowdBoneBytesThisFlush_ = 0u;
    crowdBaseUploadsThisFlush_ = 0u;
    crowdBoneUploadsThisFlush_ = 0u;
    crowdInstOffsetsStaging_.clear();
    crowdDirectBoneValid_ = false;
    crowdDirectBoneConsumed_ = false;
    lastCrowdBoneValid_ = false;
    if (++crowdFlushEpoch_ == 0u) crowdFlushEpoch_ = 1u;
    if (++crowdBaseDedupGen_ == 0u) {
        std::memset(crowdBaseDedup_, 0, sizeof(crowdBaseDedup_));
        crowdBaseDedupGen_ = 1u;
    }
    if (++crowdVsBaseLruGen_ == 0u) {
        std::memset(crowdVsBaseLru_, 0, sizeof(crowdVsBaseLru_));
        crowdVsBaseLruGen_ = 1u;
    }
    crowdVsBaseLruNext_ = 0u;
}

float* FrontendDevice9::AcquireDirectCrowdBonePtr(uint32_t vec4Count, uint32_t* outBoneOffset) {
    if (!crowdPassActive_ || vec4Count == 0u || vec4Count > 156u) return nullptr;
    if (crowdDirectBoneValid_) MaterializeDirectBonesToState();
    const size_t floatCount = static_cast<size_t>(vec4Count) * 4u;
    EnsureCrowdBoneRegsCapacity(crowdBoneRegsCount_ + floatCount);
    const uint32_t offset = static_cast<uint32_t>(crowdBoneRegsCount_ / 4u);
    float* dst = crowdBoneRegsBuf_.get() + crowdBoneRegsCount_;
    crowdBoneRegsCount_ += floatCount;
    if (outBoneOffset) *outBoneOffset = offset;
    return dst;
}

void FrontendDevice9::CommitDirectCrowdBoneForD3D9(uint32_t boneOffset, uint32_t vec4Count) {
    if (!crowdPassActive_ || vec4Count == 0u || vec4Count > 156u) return;
    crowdDirectBoneOffset_ = boneOffset;
    crowdDirectBoneVecCount_ = vec4Count;
    activeBoneEndReg_ = 100u + vec4Count;
    crowdDirectBoneValid_ = true;
    crowdDirectBoneConsumed_ = false;
    ++boneVsConstVersion_;
    ++progVsConstVersion_;
}

void FrontendDevice9::SetCrowdCaptureSink(BridgeCrowdDirectDrawInfo* outDraws,
                                          uint32_t maxDraws,
                                          uint32_t* outCount,
                                          bool* outSawFallback) {
    crowdCaptureDraws_ = outDraws;
    crowdCaptureMax_ = maxDraws;
    crowdCaptureCount_ = outCount;
    crowdCaptureSawFallback_ = outSawFallback;
}

bool FrontendDevice9::AppendCrowdDirectInstance(uint32_t bucketIdx, uint32_t baseOffset, uint32_t boneOffset) {
    if (!crowdPassActive_ || bucketIdx >= crowdBucketCount_ || baseOffset >= (crowdBoneRegsCount_ / 4u)) return false;
    auto& pairs = crowdBucketsHot_[bucketIdx].instOffsetPairs;
    pairs.push_back(baseOffset);
    pairs.push_back(boneOffset);
    return true;
}

void FrontendDevice9::BeginCrowdPass() {
    if (crowdDirectBoneValid_) MaterializeDirectBonesToState();
    if (crowdBucketCount_ > 0u) {
        FlushCrowdPass();
    }
    crowdPassActive_ = true;
    if (++crowdFlushEpoch_ == 0u) crowdFlushEpoch_ = 1u;
    baseVsConstHighWater_ = 0u;
    lastCrowdBoneValid_ = false;
    dirtyBaseMaskLo_ = ~0ull;
    dirtyBaseMaskHi_ = 0xFFFFFFFFFull;
    crowdDirectBoneValid_ = false;
    crowdDirectBoneConsumed_ = false;
    if (++crowdBaseDedupGen_ == 0u) {
        std::memset(crowdBaseDedup_, 0, sizeof(crowdBaseDedup_));
        crowdBaseDedupGen_ = 1u;
    }
    if (++crowdVsBaseLruGen_ == 0u) {
        std::memset(crowdVsBaseLru_, 0, sizeof(crowdVsBaseLru_));
        crowdVsBaseLruGen_ = 1u;
    }
    crowdVsBaseLruNext_ = 0u;
    EnsureCrowdBoneRegsCapacity(2u * 1024u * 1024u);
    if (crowdInstOffsetsStaging_.capacity() < 32768u) {
        crowdInstOffsetsStaging_.reserve(32768u);
    }
    crowdBoneRegsCount_ = 0u;
    crowdBaseBytesThisFlush_ = 0u;
    crowdBoneBytesThisFlush_ = 0u;
    crowdBaseUploadsThisFlush_ = 0u;
    crowdBoneUploadsThisFlush_ = 0u;
    crowdInstOffsetsStaging_.clear();
    crowdBucketCount_ = 0u;
    std::memset(crowdHashSlots_, 0xFF, sizeof(crowdHashSlots_));
}

void FrontendDevice9::EndCrowdPass() {
    if (crowdDirectBoneValid_) MaterializeDirectBonesToState();
    if (crowdBucketCount_ > 0u) {
        FlushCrowdPass();
    }
    crowdPassActive_ = false;
    crowdCaptureDraws_ = nullptr;
    crowdCaptureMax_ = 0u;
    crowdCaptureCount_ = nullptr;
    crowdCaptureSawFallback_ = nullptr;
    lastCrowdBoneValid_ = false;
    if (++crowdVsBaseLruGen_ == 0u) {
        std::memset(crowdVsBaseLru_, 0, sizeof(crowdVsBaseLru_));
        crowdVsBaseLruGen_ = 1u;
    }
    crowdVsBaseLruNext_ = 0u;
}

void FrontendDevice9::FlushCrowdPass() {
    if (crowdDirectBoneValid_) MaterializeDirectBonesToState();
    if (crowdBucketCount_ == 0u) return;
    if (!tracker_ || !tracker_->backend) {
        ReleaseCrowdBucketsWithoutDraw();
        return;
    }
    const uint64_t flushT0 = __rdtsc();

    // Pad bone register staging with 160 zero float4s so any clamped index stays safely in bounds.
    const size_t padFloats = 160u * 4u;
    EnsureCrowdBoneRegsCapacity(crowdBoneRegsCount_ + padFloats);
    std::memset(crowdBoneRegsBuf_.get() + crowdBoneRegsCount_, 0, padFloats * sizeof(float));
    crowdBoneRegsCount_ += padFloats;

    // Sort bucket indices by pipeline state (VS -> FF PS -> Tex0 -> VB -> IB) to minimize D3D11 state thrashing.
    uint16_t order[2048]{};
    const uint32_t bCount = (std::min)(crowdBucketCount_, 2048u);
    for (uint32_t i = 0; i < bCount; ++i) order[i] = static_cast<uint16_t>(i);
    std::sort(order, order + bCount, [this](uint16_t aIdx, uint16_t bIdx) {
        const CrowdInstBucketHot& a = crowdBucketsHot_[aIdx];
        const CrowdInstBucketHot& b = crowdBucketsHot_[bIdx];
        if (a.instVs != b.instVs) return a.instVs < b.instVs;
        if (a.ffPsHash != b.ffPsHash) return a.ffPsHash < b.ffPsHash;
        if (a.textures[0] != b.textures[0]) return a.textures[0] < b.textures[0];
        if (a.vbRaw != b.vbRaw) return a.vbRaw < b.vbRaw;
        return a.ibRaw < b.ibRaw;
    });

    uint32_t startInstances[2048]{};
    uint32_t instCountTotal = 0u;
    for (uint32_t si = 0; si < bCount; ++si) {
        const CrowdInstBucketHot& b = crowdBucketsHot_[order[si]];
        startInstances[si] = instCountTotal;
        instCountTotal += static_cast<uint32_t>(b.instOffsetPairs.size() / 2u);
    }

    const uint32_t boneFloat4Count = static_cast<uint32_t>(crowdBoneRegsCount_ / 4u);
    uint64_t drawCycles = 0u;
    if (boneFloat4Count > 0u && instCountTotal > 0u) {
        float* mappedBonePtr = nullptr;
        uint32_t* mappedOffPtr = nullptr;
        uint64_t mapStartTsc = 0u;
        if (tracker_->backend->BeginCrowdUpload(boneFloat4Count, instCountTotal, mappedBonePtr, mappedOffPtr, mapStartTsc)) {
            std::memcpy(mappedBonePtr, crowdBoneRegsBuf_.get(), static_cast<size_t>(boneFloat4Count) * 16u);
            uint32_t* offDst = mappedOffPtr;
            for (uint32_t si = 0; si < bCount; ++si) {
                const CrowdInstBucketHot& b = crowdBucketsHot_[order[si]];
                const size_t cnt = b.instOffsetPairs.size();
                if (cnt > 0u) {
                    std::memcpy(offDst, b.instOffsetPairs.data(), cnt * sizeof(uint32_t));
                    offDst += cnt;
                }
            }
            tracker_->backend->EndCrowdUpload(mapStartTsc);
        } else {
            crowdInstOffsetsStaging_.clear();
            for (uint32_t si = 0; si < bCount; ++si) {
                const CrowdInstBucketHot& b = crowdBucketsHot_[order[si]];
                crowdInstOffsetsStaging_.insert(crowdInstOffsetsStaging_.end(), b.instOffsetPairs.begin(), b.instOffsetPairs.end());
            }
            tracker_->backend->UploadCrowdBoneRegsAndOffsets(
                crowdBoneRegsBuf_.get(), boneFloat4Count,
                crowdInstOffsetsStaging_.data(), instCountTotal);
        }

        const uint64_t drawT0 = __rdtsc();
        tracker_->backend->BeginCrowdFlush();
        const bool fastPath = tracker_->backend->IsCrowdFlushActive();

        FixedFunctionState scratchFf{};
        const CrowdInstBucketHot* prevHot = nullptr;
        const CrowdInstBucketCold* prevCold = nullptr;
        for (uint32_t si = 0; si < bCount; ++si) {
            const uint16_t bIdx = order[si];
            const CrowdInstBucketHot& bHot = crowdBucketsHot_[bIdx];
            const CrowdInstBucketCold& bCold = crowdBucketsCold_[bIdx];
            const uint32_t instCount = static_cast<uint32_t>(bHot.instOffsetPairs.size() / 2u);
            if (instCount == 0u) continue;

            uint32_t syncMask = Synaptix::Renderer::kSyncAll;
            if (prevHot != nullptr) {
                syncMask = 0u;
                if (std::memcmp(bHot.textures, prevHot->textures, sizeof(bHot.textures)) != 0) {
                    syncMask |= Synaptix::Renderer::kSyncTextures;
                }
                if (bHot.stateHash != prevHot->stateHash) {
                    if (std::memcmp(bCold.samplers, prevCold->samplers, sizeof(bCold.samplers)) != 0) syncMask |= Synaptix::Renderer::kSyncSamplers;
                    if (std::memcmp(&bCold.raster, &prevCold->raster, sizeof(RasterStateDesc)) != 0) syncMask |= Synaptix::Renderer::kSyncRaster;
                    if (std::memcmp(&bCold.depth, &prevCold->depth, sizeof(DepthStencilStateDesc)) != 0) syncMask |= Synaptix::Renderer::kSyncDepth;
                    if (std::memcmp(&bCold.blend, &prevCold->blend, sizeof(BlendStateDesc)) != 0) syncMask |= Synaptix::Renderer::kSyncBlend;
                    if (std::memcmp(&bCold.viewport, &prevCold->viewport, sizeof(ViewportDesc)) != 0) syncMask |= Synaptix::Renderer::kSyncViewport;
                    if (std::memcmp(&bCold.scissor, &prevCold->scissor, sizeof(Rect)) != 0) syncMask |= Synaptix::Renderer::kSyncScissor;
                }
            }
            if (prevHot == nullptr || bHot.ffPsHash != prevHot->ffPsHash) {
                std::memcpy(scratchFf.stages, bCold.ffPsKey.stages, sizeof(bCold.ffPsKey.stages));
                scratchFf.boundTextureMask = bCold.ffPsKey.boundTextureMask;
                scratchFf.textureFactor = bCold.ffPsKey.textureFactor;
                scratchFf.fogColor = bCold.ffPsKey.fogColor;
                scratchFf.alphaFunc = bCold.ffPsKey.alphaFunc;
                scratchFf.alphaRef = bCold.ffPsKey.alphaRef;
                scratchFf.alphaTestEnabled = bCold.ffPsKey.alphaTestEnabled != 0u;
                scratchFf.specularEnabled = bCold.ffPsKey.specularEnabled != 0u;
                scratchFf.fogEnabled = bCold.ffPsKey.fogEnabled != 0u;
            }
            prevHot = &bHot;
            prevCold = &bCold;

            if (fastPath) {
                Synaptix::Renderer::CrowdFastDrawDesc fastDesc{};
                fastDesc.instVs = bHot.instVs;
                fastDesc.vb = bHot.vbRaw;
                fastDesc.vbStride = bHot.vbStride;
                fastDesc.vbOffset = bHot.vbOffset;
                fastDesc.ib = bHot.ibRaw;
                fastDesc.indexIs32Bit = bHot.indexIs32Bit;
                fastDesc.baseVertexIndex = bHot.baseVertexIndex;
                fastDesc.startIndex = bHot.startIndex;
                fastDesc.primCount = bHot.primCount;
                fastDesc.instanceCount = instCount;
                fastDesc.startInstance = startInstances[si];
                fastDesc.textures = bHot.textures;
                fastDesc.samplers = bCold.samplers;
                fastDesc.raster = &bCold.raster;
                fastDesc.depthStencil = &bCold.depth;
                fastDesc.blend = &bCold.blend;
                fastDesc.ffState = &scratchFf;
                fastDesc.viewport = &bCold.viewport;
                fastDesc.scissor = &bCold.scissor;
                fastDesc.ffPsHash = bHot.ffPsHash;
                fastDesc.syncMask = syncMask;
                tracker_->backend->DrawCrowdBucketFast(fastDesc);
            } else {
                GpuBuffer* streams[kMaxD3D9Streams]{bHot.vbRaw, nullptr, nullptr, nullptr};
                uint32_t strides[kMaxD3D9Streams]{bHot.vbStride, 0u, 0u, 0u};
                uint32_t offsets[kMaxD3D9Streams]{bHot.vbOffset, 0u, 0u, 0u};
                GpuTexture* textures[kMaxSamplerSlots]{bHot.textures[0], bHot.textures[1], bHot.textures[2], bHot.textures[3]};
                SamplerStateDesc samplers[kMaxSamplerSlots]{bCold.samplers[0], bCold.samplers[1], bCold.samplers[2], bCold.samplers[3]};

                ProgrammableDrawDesc prog{};
                prog.rawVertexShader = bHot.instVs;
                prog.vsConstants = nullptr;
                prog.vsConstVecCount = 0u;
                prog.vsConstVersion = 0u;

                tracker_->backend->DrawIndexedPrimitiveRaw(
                    PrimitiveType::TriangleList,
                    bHot.baseVertexIndex,
                    bHot.startIndex,
                    bHot.primCount,
                    bCold.layout,
                    streams,
                    strides,
                    offsets,
                    1u,
                    bHot.ibRaw,
                    bHot.indexIs32Bit,
                    textures,
                    samplers,
                    4u,
                    bCold.raster,
                    bCold.depth,
                    bCold.blend,
                    scratchFf,
                    bCold.viewport,
                    bCold.scissor,
                    &prog,
                    bCold.ffVsVersion,
                    bHot.ffPsHash | (1ull << 62),
                    bCold.ffWorldVersion,
                    syncMask,
                    4u,
                    1u,
                    instCount,
                    startInstances[si],
                    si);
            }
        }
        tracker_->backend->EndCrowdFlush();
        drawCycles = __rdtsc() - drawT0;
    }

    const uint64_t flushCycles = __rdtsc() - flushT0;
    tracker_->backend->AddCrowdFlushTelemetry(
        flushCycles, drawCycles,
        static_cast<uint64_t>(crowdBoneRegsCount_) * sizeof(float),
        crowdBaseBytesThisFlush_, crowdBoneBytesThisFlush_,
        crowdBaseUploadsThisFlush_, crowdBoneUploadsThisFlush_,
        crowdLastBaseVecCount_);

    ReleaseCrowdBucketsWithoutDraw();
    pendingSyncMask_ = Synaptix::Renderer::kSyncAll;
    prevMaxActiveTextureSlot_ = kMaxSamplerSlots;
    prevMaxActiveStream_ = kMaxD3D9Streams;
}

void BeginBridgeCrowdPass(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->BeginCrowdPass();
    fd->Release();
}

void EndBridgeCrowdPass(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->EndCrowdPass();
    fd->Release();
}

void DrainBridgeCommandRing(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->DrainCommandRing();
    fd->Release();
}

uint32_t UploadBridgeCrowdBones(IDirect3DDevice9* device, const D3DMATRIX* matrices, uint32_t matrixCount) {
    if (!device) return UINT32_MAX;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return UINT32_MAX;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const uint32_t baseIdx = fd->UploadCrowdBones(matrices, matrixCount);
    fd->Release();
    return baseIdx;
}

void ResetBridgeCrowdBones(IDirect3DDevice9* device) {
    if (!device) return;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->ResetCrowdBones();
    fd->Release();
}

bool SubmitBridgeCrowdBatch(IDirect3DDevice9* device,
                            const BridgeCrowdMeshPacket& packet,
                            const BridgeCrowdInstance* instances,
                            uint32_t instanceCount) {
    if (!device) return false;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return false;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    const bool ok = fd->SubmitCrowdBatch(packet, instances, instanceCount);
    fd->Release();
    return ok;
}

void* ResolveBridgeDirectCrowdHandle(IDirect3DDevice9* device) {
    if (!device) return nullptr;
    void* iface = nullptr;
    if (FAILED(device->QueryInterface(IID_SynaptixFrontendDevice9, &iface)) || !iface) {
        return nullptr;
    }
    auto* fd = static_cast<FrontendDevice9*>(iface);
    fd->Release();
    return fd;
}

float* AcquireBridgeDirectCrowdBonePtr(void* handle, uint32_t vec4Count, uint32_t* outBoneOffset) {
    if (!handle) return nullptr;
    return static_cast<FrontendDevice9*>(handle)->AcquireDirectCrowdBonePtr(vec4Count, outBoneOffset);
}

void CommitBridgeDirectCrowdBoneForD3D9(void* handle, uint32_t boneOffset, uint32_t vec4Count) {
    if (!handle) return;
    static_cast<FrontendDevice9*>(handle)->CommitDirectCrowdBoneForD3D9(boneOffset, vec4Count);
}

void SetBridgeCrowdCaptureSink(void* handle, BridgeCrowdDirectDrawInfo* outDraws,
                               uint32_t maxDraws, uint32_t* outCount, bool* outSawFallback) {
    if (!handle) return;
    static_cast<FrontendDevice9*>(handle)->SetCrowdCaptureSink(outDraws, maxDraws, outCount, outSawFallback);
}

bool AppendBridgeCrowdDirectInstance(void* handle, uint32_t bucketIdx,
                                     uint32_t baseOffset, uint32_t boneOffset) {
    if (!handle) return false;
    return static_cast<FrontendDevice9*>(handle)->AppendCrowdDirectInstance(bucketIdx, baseOffset, boneOffset);
}

uint32_t GetBridgeCrowdFlushEpoch(void* handle) {
    if (!handle) return 0u;
    return static_cast<FrontendDevice9*>(handle)->GetCrowdFlushEpoch();
}

} // namespace Synaptix::Client::Renderer
