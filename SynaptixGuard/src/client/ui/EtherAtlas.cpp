#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/EtherAtlas.h"
#include "ui/EtherKit.h"

#include <windows.h>
#include <d3d9.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace UI {
namespace EtherAtlas {
namespace {

constexpr wchar_t kDefaultAtlasRelativePath[] = L"Synaptix\\Assets\\UI\\ether_atlas.png";
constexpr ULONGLONG kLoadRetryCooldownMs      = 5000ULL;
constexpr float kUvEdgeInsetTexels            = 0.25f; // Guards outer sprite boundaries without clipping AA rim

struct RegionSpec {
    int   x;
    int   y;
    int   w;
    int   h;
    int   sliceInsetTexels;
    float defaultLogicalBorder;
};

// Synchronized 1:1 with pack_ether_atlas.py (1024x1024 RGBA8, >=16px transparent gutters).
constexpr RegionSpec kRegions[static_cast<size_t>(AtlasRegion::Count)] = {
    /* FrameWindow      */ {  16,  16, 256, 256, 64, 36.0f },
    /* FrameModal       */ { 288,  16, 256, 256, 80, 40.0f },
    /* FrameTooltip     */ { 560,  16, 192, 192, 52, 22.0f },
    /* SocketIdle       */ {  16, 288, 128, 128, 32, 12.0f },
    /* SocketReady      */ { 160, 288, 128, 128, 32, 12.0f },
    /* SocketFilled     */ { 304, 288, 128, 128, 32, 12.0f },
    /* SocketDrop       */ { 448, 288, 128, 128, 32, 12.0f },
    /* CrestHeader      */ {  16, 432, 384, 124,  0,  0.0f },
    /* DividerTrimH     */ { 416, 464, 416,  40,  0,  0.0f },
    /* IconCurrencyGold */ { 592, 288,  64,  64,  0,  0.0f },
    /* IconCurrencyCash */ { 672, 288,  64,  64,  0,  0.0f },
};

inline const RegionSpec& SpecFor(AtlasRegion region) {
    const size_t idx = static_cast<size_t>(region);
    return kRegions[idx < static_cast<size_t>(AtlasRegion::Count) ? idx : 0u];
}

inline ImU32 ModulateTint(ImU32 base, ImU32 tint) {
    if (tint == IM_COL32_WHITE) return base;
    const auto mul = [](ImU32 a, ImU32 b, int shift) -> ImU32 {
        const unsigned ca = (a >> shift) & 0xFFu;
        const unsigned cb = (b >> shift) & 0xFFu;
        return static_cast<ImU32>((ca * cb + 127u) / 255u) << shift;
    };
    return mul(base, tint, IM_COL32_R_SHIFT) |
           mul(base, tint, IM_COL32_G_SHIFT) |
           mul(base, tint, IM_COL32_B_SHIFT) |
           mul(base, tint, IM_COL32_A_SHIFT);
}

inline float ClampPositive(float v) {
    return (std::isfinite(v) && v > 0.0f) ? v : 0.0f;
}

// Zero-initialize padding bytes in ImTextureRef on Win32 x86 so ImGui's
// memcmp-based ImDrawCmd_HeaderCompare merges consecutive atlas draws into 1 call.
inline ImTextureRef MakeTextureRef(ImTextureID texId) {
    ImTextureRef ref{};
    std::memset(&ref, 0, sizeof(ref));
    ref._TexID = texId;
    return ref;
}

void DrawFallbackChamferFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                              float chamfer, ImU32 outerCol, ImU32 innerCol,
                              ImU32 cornerAccent, bool fillCenter, ImU32 fillCol) {
    if (!dl) return;
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    if (w <= 1.0f || h <= 1.0f) return;

    const float c = (std::min)(chamfer, (std::min)(w, h) * 0.35f);
    const ImVec2 pts[8] = {
        { p0.x + c, p0.y     },
        { p1.x - c, p0.y     },
        { p1.x,     p0.y + c },
        { p1.x,     p1.y - c },
        { p1.x - c, p1.y     },
        { p0.x + c, p1.y     },
        { p0.x,     p1.y - c },
        { p0.x,     p0.y + c },
    };

    if (fillCenter && (fillCol & IM_COL32_A_MASK) != 0) {
        dl->AddConvexPolyFilled(pts, 8, fillCol);
    }

    dl->AddPolyline(pts, 8, outerCol, ImDrawFlags_Closed, 1.5f);

    if (w > 8.0f && h > 8.0f) {
        const float ic = (std::max)(2.0f, c - 2.0f);
        const ImVec2 inner[8] = {
            { p0.x + 2.0f + ic, p0.y + 2.0f      },
            { p1.x - 2.0f - ic, p0.y + 2.0f      },
            { p1.x - 2.0f,      p0.y + 2.0f + ic },
            { p1.x - 2.0f,      p1.y - 2.0f - ic },
            { p1.x - 2.0f - ic, p1.y - 2.0f      },
            { p0.x + 2.0f + ic, p1.y - 2.0f      },
            { p0.x + 2.0f,      p1.y - 2.0f - ic },
            { p0.x + 2.0f,      p0.y + 2.0f + ic },
        };
        dl->AddPolyline(inner, 8, innerCol, ImDrawFlags_Closed, 1.0f);
    }

    if ((cornerAccent & IM_COL32_A_MASK) != 0 && w >= 20.0f && h >= 20.0f) {
        const float arm = (std::min)(14.0f, (std::min)(w, h) * 0.22f);
        // Top-left & top-right corner ticks
        dl->AddLine({ p0.x + c, p0.y }, { p0.x + c + arm, p0.y }, cornerAccent, 1.5f);
        dl->AddLine({ p1.x - c - arm, p0.y }, { p1.x - c, p0.y }, cornerAccent, 1.5f);
        // Bottom-left & bottom-right corner ticks
        dl->AddLine({ p0.x + c, p1.y }, { p0.x + c + arm, p1.y }, cornerAccent, 1.5f);
        dl->AddLine({ p1.x - c - arm, p1.y }, { p1.x - c, p1.y }, cornerAccent, 1.5f);
    }
}

void DrawFallbackSocket(ImDrawList* dl, ImVec2 p0, ImVec2 p1, SocketState state, ImU32 tint) {
    if (!dl) return;
    ImU32 border = Ether::Frost600(0.75f);
    ImU32 accent = Ether::Frost200(0.32f);
    ImU32 fill   = Ether::Ink900(0.92f);
    switch (state) {
    case SocketState::Ready:
        border = Ether::Gold(0.92f);
        accent = Ether::GoldHigh(0.95f);
        fill   = Ether::Ink800(0.92f);
        break;
    case SocketState::Filled:
        border = IM_COL32(127, 214, 164, 220);
        accent = IM_COL32(127, 214, 164, 240);
        fill   = Ether::Ink800(0.90f);
        break;
    case SocketState::Drop:
        border = Ether::GoldHigh(0.98f);
        accent = IM_COL32(127, 214, 164, 255);
        fill   = Ether::Ink600(0.86f);
        break;
    case SocketState::Idle:
    default:
        break;
    }
    const float chamfer = (std::min)(6.0f, (std::min)(p1.x - p0.x, p1.y - p0.y) * 0.16f);
    DrawFallbackChamferFrame(dl, p0, p1, chamfer,
                             ModulateTint(border, tint),
                             ModulateTint(Ether::Frost200(0.18f), tint),
                             ModulateTint(accent, tint),
                             true,
                             ModulateTint(fill, tint));
}

void DrawFallbackCurrencyIcon(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isGold, ImU32 tint) {
    if (!dl) return;
    const ImVec2 center{ (p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f };
    const float r = (std::min)(p1.x - p0.x, p1.y - p0.y) * 0.45f;
    if (r < 2.0f) return;

    const ImU32 fill   = ModulateTint(isGold ? Ether::Gold(0.92f) : Ether::Ice(0.88f), tint);
    const ImU32 stroke = ModulateTint(isGold ? Ether::GoldHigh(1.0f) : Ether::Frost100(0.96f), tint);
    const ImU32 core   = ModulateTint(Ether::Ink800(0.85f), tint);

    if (isGold) {
        ImVec2 oct[8]{};
        for (int i = 0; i < 8; ++i) {
            const float a = Ether::Tau * (static_cast<float>(i) + 0.5f) / 8.0f;
            oct[i] = { center.x + std::cos(a) * r, center.y + std::sin(a) * r };
        }
        dl->AddConvexPolyFilled(oct, 8, fill);
        dl->AddPolyline(oct, 8, stroke, ImDrawFlags_Closed, 1.2f);
    } else {
        dl->AddCircleFilled(center, r, fill, 20);
        dl->AddCircle(center, r, stroke, 20, 1.2f);
    }

    ImVec2 star[8]{};
    Ether::Star(center, r * 0.62f, r * 0.24f, 0.0f, star);
    dl->AddPolyline(star, 8, core, ImDrawFlags_Closed, 1.2f);
}

void DrawFallbackDivider(ImDrawList* dl, float x0, float x1, float centerY, ImU32 tint) {
    if (!dl || x1 <= x0 + 2.0f) return;
    const float midX = (x0 + x1) * 0.5f;
    const ImU32 lineCol = ModulateTint(Ether::Frost200(0.26f), tint);
    const ImU32 nodeCol = ModulateTint(Ether::Gold(0.85f), tint);
    dl->AddLine({ x0, centerY }, { x1, centerY }, lineCol, 1.0f);
    const float d = 4.0f;
    const ImVec2 diamond[4] = {
        { midX,     centerY - d },
        { midX + d, centerY     },
        { midX,     centerY + d },
        { midX - d, centerY     },
    };
    dl->AddConvexPolyFilled(diamond, 4, nodeCol);
}

void DrawFallbackHeaderCrest(ImDrawList* dl, ImVec2 center, float height, ImU32 tint) {
    if (!dl || height <= 4.0f) return;
    const float halfW = height * 1.45f;
    const float gap   = height * 0.42f;
    const ImU32 gold  = ModulateTint(Ether::Gold(0.75f), tint);
    const ImU32 frost = ModulateTint(Ether::Frost200(0.40f), tint);
    dl->AddLine({ center.x - halfW, center.y }, { center.x - gap, center.y }, gold, 1.5f);
    dl->AddLine({ center.x + gap, center.y }, { center.x + halfW, center.y }, gold, 1.5f);
    dl->AddCircle(center, gap * 0.85f, frost, 20, 1.0f);
}

// ----------------------------------------------------------------------------
// D3D9 / WIC Runtime State
// ----------------------------------------------------------------------------
struct RuntimeState {
    IDirect3DTexture9* texture       = nullptr;
    IDirect3DDevice9*  device        = nullptr;
    ULONGLONG          nextRetryTick = 0;
    std::wstring       pathOverride;
};

RuntimeState g_state{};

bool FileExistsW(const wchar_t* path) {
    if (!path || !path[0]) return false;
    const DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool AppendRelativeToModuleDir(HMODULE mod, const wchar_t* rel, std::wstring& outPath) {
    wchar_t buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(mod, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(buf, L'\\');
    if (!slash) return false;
    *(slash + 1) = L'\0';
    outPath.assign(buf);
    outPath.append(rel);
    return true;
}

bool ResolveAtlasPath(std::wstring& outPath) {
    if (!g_state.pathOverride.empty()) {
        if (FileExistsW(g_state.pathOverride.c_str())) {
            outPath = g_state.pathOverride;
            return true;
        }
        return false;
    }

    // 1. Executable directory (<gameDir>\Synaptix\Assets\UI\ether_atlas.png)
    std::wstring candidate;
    if (AppendRelativeToModuleDir(nullptr, kDefaultAtlasRelativePath, candidate) &&
        FileExistsW(candidate.c_str())) {
        outPath = std::move(candidate);
        return true;
    }

    // 2. DLL module directory (<dllDir>\Synaptix\Assets\UI\ether_atlas.png)
    HMODULE selfMod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ResolveAtlasPath),
                           &selfMod) && selfMod) {
        if (AppendRelativeToModuleDir(selfMod, kDefaultAtlasRelativePath, candidate) &&
            FileExistsW(candidate.c_str())) {
            outPath = std::move(candidate);
            return true;
        }
    }

    // 3. Relative working-directory fallback
    if (FileExistsW(kDefaultAtlasRelativePath)) {
        outPath.assign(kDefaultAtlasRelativePath);
        return true;
    }

    return false;
}

void ReleaseTextureInternal() {
    if (g_state.texture) {
        g_state.texture->Release();
        g_state.texture = nullptr;
    }
    g_state.device = nullptr;
}

bool DecodePngBgra32(const wchar_t* path, UINT& outW, UINT& outH, std::vector<uint32_t>& outPixels) {
    outW = 0;
    outH = 0;
    outPixels.clear();
    if (!path || !path[0]) return false;

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(comHr);

    IWICImagingFactory*    factory   = nullptr;
    IWICBitmapDecoder*     decoder   = nullptr;
    IWICBitmapFrameDecode* frame     = nullptr;
    IWICFormatConverter*   converter = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnLoad, &decoder);
    }
    if (SUCCEEDED(hr)) {
        hr = decoder->GetFrame(0, &frame);
    }
    UINT w = 0, h = 0;
    if (SUCCEEDED(hr)) {
        hr = frame->GetSize(&w, &h);
    }
    if (SUCCEEDED(hr) && (w == 0 || h == 0 || w > 4096 || h > 4096)) {
        hr = E_FAIL;
    }
    if (SUCCEEDED(hr)) {
        hr = factory->CreateFormatConverter(&converter);
    }
    if (SUCCEEDED(hr)) {
        hr = converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom);
    }
    if (SUCCEEDED(hr)) {
        outPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
        hr = converter->CopyPixels(nullptr, w * 4u,
                                   static_cast<UINT>(outPixels.size() * sizeof(uint32_t)),
                                   reinterpret_cast<BYTE*>(outPixels.data()));
    }

    if (converter) converter->Release();
    if (frame)     frame->Release();
    if (decoder)   decoder->Release();
    if (factory)   factory->Release();
    if (comOwned)  CoUninitialize();

    if (FAILED(hr)) {
        outPixels.clear();
        return false;
    }
    outW = w;
    outH = h;
    return true;
}

bool LoadTextureOnDevice(IDirect3DDevice9* device) {
    if (!device) return false;

    std::wstring path;
    if (!ResolveAtlasPath(path)) return false;

    UINT w = 0, h = 0;
    std::vector<uint32_t> pixels;
    if (!DecodePngBgra32(path.c_str(), w, h, pixels)) return false;

    IDirect3DTexture9* tex = nullptr;
    if (FAILED(device->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr)) || !tex) {
        return false;
    }

    D3DLOCKED_RECT locked{};
    if (FAILED(tex->LockRect(0, &locked, nullptr, 0)) || !locked.pBits ||
        locked.Pitch < static_cast<INT>(w * 4u)) {
        if (locked.pBits) tex->UnlockRect(0);
        tex->Release();
        return false;
    }

    auto* dst = static_cast<uint8_t*>(locked.pBits);
    const size_t rowBytes = static_cast<size_t>(w) * 4u;
    for (UINT row = 0; row < h; ++row) {
        std::memcpy(dst + static_cast<size_t>(row) * static_cast<size_t>(locked.Pitch),
                    pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(w),
                    rowBytes);
    }
    tex->UnlockRect(0);

    ReleaseTextureInternal();
    g_state.texture = tex;
    g_state.device  = device;
    return true;
}

} // namespace

// ----------------------------------------------------------------------------
// Region Getters
// ----------------------------------------------------------------------------
AtlasRegion SocketRegion(SocketState state) {
    switch (state) {
    case SocketState::Ready:  return AtlasRegion::SocketReady;
    case SocketState::Filled: return AtlasRegion::SocketFilled;
    case SocketState::Drop:   return AtlasRegion::SocketDrop;
    case SocketState::Idle:
    default:                  return AtlasRegion::SocketIdle;
    }
}

NineSliceRect GetNineSlice(AtlasRegion region) {
    const RegionSpec& s = SpecFor(region);
    constexpr float invW = 1.0f / static_cast<float>(kAtlasWidth);
    constexpr float invH = 1.0f / static_cast<float>(kAtlasHeight);

    NineSliceRect out{};
    out.uvMin = { (static_cast<float>(s.x) + kUvEdgeInsetTexels) * invW,
                  (static_cast<float>(s.y) + kUvEdgeInsetTexels) * invH };
    out.uvMax = { (static_cast<float>(s.x + s.w) - kUvEdgeInsetTexels) * invW,
                  (static_cast<float>(s.y + s.h) - kUvEdgeInsetTexels) * invH };

    const float inset = static_cast<float>(s.sliceInsetTexels);
    if (inset > 0.0f && inset * 2.0f < static_cast<float>(s.w) && inset * 2.0f < static_cast<float>(s.h)) {
        out.uvInnerMin = { (static_cast<float>(s.x) + inset) * invW,
                           (static_cast<float>(s.y) + inset) * invH };
        out.uvInnerMax = { (static_cast<float>(s.x + s.w) - inset) * invW,
                           (static_cast<float>(s.y + s.h) - inset) * invH };
    } else {
        out.uvInnerMin = out.uvMin;
        out.uvInnerMax = out.uvMax;
    }

    out.borderLeft   = s.defaultLogicalBorder;
    out.borderTop    = s.defaultLogicalBorder;
    out.borderRight  = s.defaultLogicalBorder;
    out.borderBottom = s.defaultLogicalBorder;
    return out;
}

AtlasSprite GetSprite(AtlasRegion region) {
    const RegionSpec& s = SpecFor(region);
    constexpr float invW = 1.0f / static_cast<float>(kAtlasWidth);
    constexpr float invH = 1.0f / static_cast<float>(kAtlasHeight);

    AtlasSprite out{};
    out.uvMin  = { (static_cast<float>(s.x) + kUvEdgeInsetTexels) * invW,
                   (static_cast<float>(s.y) + kUvEdgeInsetTexels) * invH };
    out.uvMax  = { (static_cast<float>(s.x + s.w) - kUvEdgeInsetTexels) * invW,
                   (static_cast<float>(s.y + s.h) - kUvEdgeInsetTexels) * invH };
    out.width  = static_cast<float>(s.w);
    out.height = static_cast<float>(s.h);
    return out;
}

NineSliceRect FrameWindowSlice()       { return GetNineSlice(AtlasRegion::FrameWindow); }
NineSliceRect FrameModalSlice()        { return GetNineSlice(AtlasRegion::FrameModal); }
NineSliceRect FrameTooltipSlice()      { return GetNineSlice(AtlasRegion::FrameTooltip); }
AtlasSprite   SocketIdleSprite()       { return GetSprite(AtlasRegion::SocketIdle); }
AtlasSprite   SocketReadySprite()      { return GetSprite(AtlasRegion::SocketReady); }
AtlasSprite   SocketFilledSprite()     { return GetSprite(AtlasRegion::SocketFilled); }
AtlasSprite   SocketDropSprite()       { return GetSprite(AtlasRegion::SocketDrop); }
AtlasSprite   CrestHeaderSprite()      { return GetSprite(AtlasRegion::CrestHeader); }
AtlasSprite   DividerTrimHSprite()     { return GetSprite(AtlasRegion::DividerTrimH); }
AtlasSprite   IconCurrencyGoldSprite() { return GetSprite(AtlasRegion::IconCurrencyGold); }
AtlasSprite   IconCurrencyCashSprite() { return GetSprite(AtlasRegion::IconCurrencyCash); }

void ComputeSocketIconRect(ImVec2 p0, ImVec2 p1, ImVec2& outMin, ImVec2& outMax) {
    const float w = (std::max)(0.0f, p1.x - p0.x);
    const float h = (std::max)(0.0f, p1.y - p0.y);
    const float ix = std::floor(w * kSocketIconInsetRatio + 0.5f);
    const float iy = std::floor(h * kSocketIconInsetRatio + 0.5f);
    outMin = { p0.x + ix, p0.y + iy };
    outMax = { (std::max)(outMin.x, p1.x - ix), (std::max)(outMin.y, p1.y - iy) };
}

// ----------------------------------------------------------------------------
// Pure Testable 9-Slice Geometry Math
// ----------------------------------------------------------------------------
NineSliceQuadBatch ComputeNineSliceQuads(ImVec2 p0, ImVec2 p1,
                                         const NineSliceRect& slice,
                                         bool fillCenter,
                                         float borderScale) {
    NineSliceQuadBatch batch{};
    const float rectW = p1.x - p0.x;
    const float rectH = p1.y - p0.y;
    if (!std::isfinite(rectW) || !std::isfinite(rectH) || rectW <= 0.0f || rectH <= 0.0f) {
        return batch;
    }

    const float scale = ClampPositive(borderScale);
    float bl = ClampPositive(slice.borderLeft)   * scale;
    float br = ClampPositive(slice.borderRight)  * scale;
    float bt = ClampPositive(slice.borderTop)    * scale;
    float bb = ClampPositive(slice.borderBottom) * scale;

    // Proportionally clamp opposing borders whenever the rect is tighter than their sum
    // so corners meet cleanly without ever overlapping or inverting.
    const float hSum = bl + br;
    if (hSum > rectW && hSum > 0.0f) {
        const float ratio = rectW / hSum;
        bl *= ratio;
        br *= ratio;
    }
    const float vSum = bt + bb;
    if (vSum > rectH && vSum > 0.0f) {
        const float ratio = rectH / vSum;
        bt *= ratio;
        bb *= ratio;
    }

    const float xs[4] = { p0.x, p0.x + bl, p1.x - br, p1.x };
    const float ys[4] = { p0.y, p0.y + bt, p1.y - bb, p1.y };

    const float u0 = slice.uvMin.x;
    const float u3 = slice.uvMax.x;
    const float u1 = (std::clamp)(slice.uvInnerMin.x, u0, u3);
    const float u2 = (std::clamp)(slice.uvInnerMax.x, u1, u3);

    const float v0 = slice.uvMin.y;
    const float v3 = slice.uvMax.y;
    const float v1 = (std::clamp)(slice.uvInnerMin.y, v0, v3);
    const float v2 = (std::clamp)(slice.uvInnerMax.y, v1, v3);

    const float us[4] = { u0, u1, u2, u3 };
    const float vs[4] = { v0, v1, v2, v3 };

    constexpr float kEps = 1e-4f;
    for (int row = 0; row < 3; ++row) {
        if (ys[row + 1] - ys[row] <= kEps) continue;
        for (int col = 0; col < 3; ++col) {
            if (!fillCenter && row == 1 && col == 1) continue;
            if (xs[col + 1] - xs[col] <= kEps) continue;

            TexturedQuad& q = batch.quads[batch.count++];
            q.pMin  = { xs[col],     ys[row]     };
            q.pMax  = { xs[col + 1], ys[row + 1] };
            q.uvMin = { us[col],     vs[row]     };
            q.uvMax = { us[col + 1], vs[row + 1] };
        }
    }

    return batch;
}

// ----------------------------------------------------------------------------
// Core Draw Primitives
// ----------------------------------------------------------------------------
void DrawNineSlice(ImDrawList* dl, ImTextureID atlasTex,
                   ImVec2 p0, ImVec2 p1, const NineSliceRect& slice,
                   ImU32 tint, bool fillCenter, float borderScale) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;

    if (atlasTex != 0) {
        const NineSliceQuadBatch batch = ComputeNineSliceQuads(p0, p1, slice, fillCenter, borderScale);
        if (batch.count == 0) return;
        const ImTextureRef texRef = MakeTextureRef(atlasTex);
        const bool pushTex = (dl->_CmdHeader.TexRef._TexData != nullptr ||
                              dl->_CmdHeader.TexRef._TexID != atlasTex);
        if (pushTex) dl->PushTexture(texRef);
        dl->PrimReserve(static_cast<int>(batch.count) * 6, static_cast<int>(batch.count) * 4);
        for (size_t i = 0; i < batch.count; ++i) {
            const TexturedQuad& q = batch.quads[i];
            dl->PrimRectUV(q.pMin, q.pMax, q.uvMin, q.uvMax, tint);
        }
        if (pushTex) dl->PopTexture();
        return;
    }

    // Headless / missing-asset fallback: crisp EtherKit chamfered hairline chrome.
    const float avgBorder = 0.25f * (slice.borderLeft + slice.borderTop + slice.borderRight + slice.borderBottom) *
                            ClampPositive(borderScale);
    const float chamfer = (std::clamp)(avgBorder * 0.28f, 4.0f, 12.0f);
    DrawFallbackChamferFrame(dl, p0, p1, chamfer,
                             ModulateTint(Ether::Gold(0.68f), tint),
                             ModulateTint(Ether::Frost200(0.18f), tint),
                             ModulateTint(Ether::GoldHigh(0.88f), tint),
                             fillCenter,
                             ModulateTint(Ether::Ink800(0.88f), tint));
}

void DrawAtlasSprite(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1, const AtlasSprite& sprite, ImU32 tint) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;

    if (atlasTex != 0) {
        dl->AddImage(MakeTextureRef(atlasTex), p0, p1, sprite.uvMin, sprite.uvMax, tint);
        return;
    }

    DrawFallbackChamferFrame(dl, p0, p1, 4.0f,
                             ModulateTint(Ether::Frost200(0.35f), tint),
                             ModulateTint(Ether::Frost200(0.12f), tint),
                             0, true, ModulateTint(Ether::Ink800(0.85f), tint));
}

void DrawAtlasSprite(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1, AtlasRegion region, ImU32 tint) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;

    if (atlasTex != 0) {
        const AtlasSprite sp = GetSprite(region);
        dl->AddImage(MakeTextureRef(atlasTex), p0, p1, sp.uvMin, sp.uvMax, tint);
        return;
    }

    switch (region) {
    case AtlasRegion::FrameWindow:
        DrawAtlasWindowFrame(dl, 0, p0, p1, tint, 1.0f);
        break;
    case AtlasRegion::FrameModal:
        DrawAtlasModalFrame(dl, 0, p0, p1, tint, 1.0f);
        break;
    case AtlasRegion::FrameTooltip:
        DrawAtlasTooltipFrame(dl, 0, p0, p1, tint, 1.0f);
        break;
    case AtlasRegion::SocketIdle:
        DrawFallbackSocket(dl, p0, p1, SocketState::Idle, tint);
        break;
    case AtlasRegion::SocketReady:
        DrawFallbackSocket(dl, p0, p1, SocketState::Ready, tint);
        break;
    case AtlasRegion::SocketFilled:
        DrawFallbackSocket(dl, p0, p1, SocketState::Filled, tint);
        break;
    case AtlasRegion::SocketDrop:
        DrawFallbackSocket(dl, p0, p1, SocketState::Drop, tint);
        break;
    case AtlasRegion::IconCurrencyGold:
        DrawFallbackCurrencyIcon(dl, p0, p1, true, tint);
        break;
    case AtlasRegion::IconCurrencyCash:
        DrawFallbackCurrencyIcon(dl, p0, p1, false, tint);
        break;
    case AtlasRegion::DividerTrimH:
        DrawFallbackDivider(dl, p0.x, p1.x, (p0.y + p1.y) * 0.5f, tint);
        break;
    case AtlasRegion::CrestHeader:
        DrawFallbackHeaderCrest(dl, { (p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f }, p1.y - p0.y, tint);
        break;
    default:
        DrawAtlasSprite(dl, 0, p0, p1, GetSprite(region), tint);
        break;
    }
}

// ----------------------------------------------------------------------------
// High-Level Ether of Heaven Convenience Helpers
// ----------------------------------------------------------------------------
void DrawAtlasWindowFrame(ImDrawList* dl, ImTextureID atlasTex,
                          ImVec2 p0, ImVec2 p1, ImU32 tint, float borderScale) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;
    if (atlasTex != 0) {
        DrawNineSlice(dl, atlasTex, p0, p1, FrameWindowSlice(), tint, false, borderScale);
        return;
    }
    DrawFallbackChamferFrame(dl, p0, p1, 10.0f * (std::max)(0.5f, borderScale),
                             ModulateTint(Ether::Gold(0.55f), tint),
                             ModulateTint(Ether::Frost200(0.16f), tint),
                             ModulateTint(Ether::GoldHigh(0.85f), tint),
                             false, 0);
}

void DrawAtlasModalFrame(ImDrawList* dl, ImTextureID atlasTex,
                         ImVec2 p0, ImVec2 p1, ImU32 tint, float borderScale) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;
    if (atlasTex != 0) {
        DrawNineSlice(dl, atlasTex, p0, p1, FrameModalSlice(), tint, false, borderScale);
        return;
    }
    DrawFallbackChamferFrame(dl, p0, p1, 10.0f * (std::max)(0.5f, borderScale),
                             ModulateTint(Ether::Gold(0.85f), tint),
                             ModulateTint(Ether::GoldHigh(0.32f), tint),
                             ModulateTint(Ether::GoldHigh(1.0f), tint),
                             false, 0);
}

void DrawAtlasTooltipFrame(ImDrawList* dl, ImTextureID atlasTex,
                           ImVec2 p0, ImVec2 p1, ImU32 tint, float borderScale) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;
    if (atlasTex != 0) {
        DrawNineSlice(dl, atlasTex, p0, p1, FrameTooltipSlice(), tint, false, borderScale);
        return;
    }
    DrawFallbackChamferFrame(dl, p0, p1, 6.0f * (std::max)(0.5f, borderScale),
                             ModulateTint(Ether::Ice(0.75f), tint),
                             ModulateTint(Ether::Frost200(0.22f), tint),
                             ModulateTint(Ether::Frost100(0.85f), tint),
                             false, 0);
}

void DrawAtlasSocket(ImDrawList* dl, ImTextureID atlasTex,
                     ImVec2 p0, ImVec2 p1, SocketState state, ImU32 tint) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y || (tint & IM_COL32_A_MASK) == 0) return;
    if (atlasTex != 0) {
        const AtlasSprite sp = GetSprite(SocketRegion(state));
        dl->AddImage(MakeTextureRef(atlasTex), p0, p1, sp.uvMin, sp.uvMax, tint);
        return;
    }
    DrawFallbackSocket(dl, p0, p1, state, tint);
}

void DrawAtlasDivider(ImDrawList* dl, ImTextureID atlasTex,
                      float x0, float x1, float centerY, float height, ImU32 tint) {
    if (!dl || x1 <= x0 + 2.0f || height <= 1.0f || (tint & IM_COL32_A_MASK) == 0) return;

    if (atlasTex != 0) {
        const AtlasSprite sp = DividerTrimHSprite();
        const float aspect = (sp.height > 0.0f) ? (sp.width / sp.height) : 10.4f;
        const float availW = x1 - x0;
        const float drawW  = (std::min)(availW, height * aspect);
        const float drawH  = drawW / aspect;
        const float midX   = (x0 + x1) * 0.5f;
        const float ox0    = midX - drawW * 0.5f;
        const float ox1    = midX + drawW * 0.5f;

        if (ox0 > x0 + 2.0f) {
            const ImU32 lineCol = ModulateTint(Ether::Frost200(0.18f), tint);
            dl->AddLine({ x0, centerY }, { ox0 + 2.0f, centerY }, lineCol, 1.0f);
            dl->AddLine({ ox1 - 2.0f, centerY }, { x1, centerY }, lineCol, 1.0f);
        }

        dl->AddImage(MakeTextureRef(atlasTex),
                     { ox0, centerY - drawH * 0.5f },
                     { ox1, centerY + drawH * 0.5f },
                     sp.uvMin, sp.uvMax, tint);
        return;
    }

    DrawFallbackDivider(dl, x0, x1, centerY, tint);
}

void DrawAtlasHeaderCrest(ImDrawList* dl, ImTextureID atlasTex,
                          ImVec2 center, float height, ImU32 tint) {
    if (!dl || height <= 2.0f || (tint & IM_COL32_A_MASK) == 0) return;

    if (atlasTex != 0) {
        const AtlasSprite sp = CrestHeaderSprite();
        const float aspect = (sp.height > 0.0f) ? (sp.width / sp.height) : 3.0968f;
        const float drawW  = height * aspect;
        dl->AddImage(MakeTextureRef(atlasTex),
                     { center.x - drawW * 0.5f, center.y - height * 0.5f },
                     { center.x + drawW * 0.5f, center.y + height * 0.5f },
                     sp.uvMin, sp.uvMax, tint);
        return;
    }

    DrawFallbackHeaderCrest(dl, center, height, tint);
}

// ----------------------------------------------------------------------------
// D3D9 Resource Lifecycle
// ----------------------------------------------------------------------------
bool Init(IDirect3DDevice9* device) {
    g_state.nextRetryTick = 0;
    return EnsureLoaded(device);
}

bool EnsureLoaded(IDirect3DDevice9* device) {
    if (!device) return false;
    if (g_state.texture && g_state.device == device) return true;
    if (g_state.texture && g_state.device != device) {
        ReleaseTextureInternal();
    }

    const ULONGLONG now = GetTickCount64();
    if (now < g_state.nextRetryTick) return false;
    g_state.nextRetryTick = now + kLoadRetryCooldownMs;

    return LoadTextureOnDevice(device);
}

void OnLostDevice() {
    ReleaseTextureInternal();
    g_state.nextRetryTick = 0;
}

bool OnResetDevice(IDirect3DDevice9* device) {
    ReleaseTextureInternal();
    g_state.nextRetryTick = 0;
    return LoadTextureOnDevice(device);
}

void Shutdown() {
    ReleaseTextureInternal();
    g_state.nextRetryTick = 0;
}

ImTextureID GetTexture() {
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(g_state.texture));
}

bool IsLoaded() {
    return g_state.texture != nullptr;
}

void SetSearchPathOverride(const wchar_t* fullPath) {
    if (fullPath && fullPath[0]) {
        g_state.pathOverride.assign(fullPath);
    } else {
        g_state.pathOverride.clear();
    }
    g_state.nextRetryTick = 0;
}

} // namespace EtherAtlas
} // namespace UI
