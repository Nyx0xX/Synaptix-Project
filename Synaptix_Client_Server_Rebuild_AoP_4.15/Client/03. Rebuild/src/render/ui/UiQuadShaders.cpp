#include "render/ui/UiQuadInternal.h"

#include "render/ShaderCompile.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

namespace synaptix::render
{
namespace
{
constexpr const char* kUiShaderSource = R"(
cbuffer UiViewportCB : register(b0)
{
    float2 uInvViewport;
    float2 uPad;
};

struct UiQuad
{
    float4 rect;  // x, y, w, h in pixels
    float4 uv;    // u0, v0, u1, v1
    float4 color; // r, g, b, a
    uint textured;
    uint texSlice;
    uint2 pad;
};

StructuredBuffer<UiQuad> gQuads : register(t0);
Texture2D<float4> gFontTex : register(t1);
Texture2D<float4> gIconTex : register(t2);
Texture2D<float4> gRadarTex : register(t3);
Texture2DArray<float4> gUiAtlas : register(t4);
Texture2D<float4> gLoadingTex : register(t5);
Texture2D<float4> gBootLoadingTex : register(t6);
Texture2D<float4> gTitleLogoTex : register(t7);
Texture2D<float4> gIntroLogoTex : register(t8);
Texture2D<float4> gMapLoadingFrameTex : register(t9);
SamplerState gFontSampler : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation uint textured : TEXCOORD1;
    nointerpolation uint texSlice : TEXCOORD2;
};

VSOut vs_main(uint vertId : SV_VertexID, uint instId : SV_InstanceID)
{
    static const float2 kCorners[4] = {
        float2(0.0f, 0.0f),
        float2(1.0f, 0.0f),
        float2(1.0f, 1.0f),
        float2(0.0f, 1.0f)
    };

    UiQuad q = gQuads[instId];
    float2 c = kCorners[vertId];
    float2 px = q.rect.xy + c * q.rect.zw;
    float2 ndc;
    ndc.x = px.x * uInvViewport.x * 2.0f - 1.0f;
    ndc.y = 1.0f - px.y * uInvViewport.y * 2.0f;

    VSOut o;
    o.pos = float4(ndc, 0.0f, 1.0f);
    o.uv = lerp(q.uv.xy, q.uv.zw, c);
    o.color = q.color;
    o.textured = q.textured;
    o.texSlice = q.texSlice;
    return o;
}

float4 ps_main(VSOut input) : SV_TARGET
{
    if (input.textured == 0u)
    {
        return input.color;
    }
    if (input.textured == 2u)
    {
        return gIconTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 3u)
    {
        return gRadarTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 4u)
    {
        return gUiAtlas.Sample(gFontSampler, float3(input.uv, float(input.texSlice))) * input.color;
    }
    if (input.textured == 5u)
    {
        return gLoadingTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 6u)
    {
        return gBootLoadingTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 7u)
    {
        return gTitleLogoTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 8u)
    {
        return gIntroLogoTex.Sample(gFontSampler, input.uv) * input.color;
    }
    if (input.textured == 9u)
    {
        return gMapLoadingFrameTex.Sample(gFontSampler, input.uv) * input.color;
    }
    float2 sdSample = gFontTex.Sample(gFontSampler, input.uv).rg;
    float sd = sdSample.r;
    float fw = max(fwidth(sd), 0.015);
    float fillAlpha = smoothstep(0.50 - fw, 0.50 + fw, sd);
    float outlineAlpha = smoothstep(0.32 - fw, 0.32 + fw, max(sd, sdSample.g));
    float outA = max(fillAlpha, outlineAlpha * 0.90) * input.color.a;
    float3 outRgb = lerp(float3(0.02, 0.03, 0.06), input.color.rgb, fillAlpha);
    return float4(outRgb, outA);
}
)";
} // namespace

// Compact 5x7 font rows (5 bits per row, MSB left) for ASCII 32..95 (upper-case + digits + symbols).
std::array<std::uint8_t, 7> GlyphRows5x7(char ch) noexcept
{
    if (ch >= 'a' && ch <= 'z')
    {
        ch = static_cast<char>(ch - ('a' - 'A'));
    }
    switch (ch)
    {
    case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
    case '3': return {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
    case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'J': return {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04};
    case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    case '%': return {0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    default: return {0x00, 0x0E, 0x0E, 0x0E, 0x0E, 0x00, 0x00};
    }
}

namespace
{
constexpr int kSdfAtlasW = 1024;
constexpr int kSdfAtlasH = 512;
constexpr int kSdfCell = 64;
constexpr float kSdfSpread = 8.0f;

std::array<FontGlyphMetric, 96> gGlyphMetrics{};
bool gGlyphMetricsBuilt = false;

// 1D Felzenszwalb-Huttenlocher exact squared Euclidean distance transform in O(n).
void Edt1d(const float* f, int n, float* d, std::vector<int>& v, std::vector<float>& z)
{
    v[0] = 0;
    z[0] = -(std::numeric_limits<float>::infinity)();
    z[1] = +(std::numeric_limits<float>::infinity)();
    int k = 0;
    for (int q = 1; q < n; ++q)
    {
        float s = 0.0f;
        while (true)
        {
            const int vk = v[k];
            s = ((f[q] + static_cast<float>(q * q)) - (f[vk] + static_cast<float>(vk * vk))) /
                static_cast<float>(2 * q - 2 * vk);
            if (s <= z[k])
            {
                if (--k < 0)
                {
                    k = 0;
                    v[0] = q;
                    break;
                }
            }
            else
            {
                break;
            }
        }
        if (s > z[k])
        {
            ++k;
            v[k] = q;
        }
        z[k + 1] = +(std::numeric_limits<float>::infinity)();
        if (k > 0)
        {
            z[k] = s;
        }
    }
    k = 0;
    for (int q = 0; q < n; ++q)
    {
        while (z[k + 1] < static_cast<float>(q))
        {
            ++k;
        }
        const float dx = static_cast<float>(q - v[k]);
        d[q] = dx * dx + f[v[k]];
    }
}

void ComputeCellEdtSq(const std::vector<float>& maskGrid, std::vector<float>& outDistSq)
{
    constexpr float kInf = 1.0e12f;
    std::array<float, kSdfCell> f{};
    std::array<float, kSdfCell> d{};
    std::vector<int> v(kSdfCell, 0);
    std::vector<float> z(kSdfCell + 1, 0.0f);
    std::vector<float> colTmp(static_cast<std::size_t>(kSdfCell) * kSdfCell, kInf);

    for (int x = 0; x < kSdfCell; ++x)
    {
        for (int y = 0; y < kSdfCell; ++y)
        {
            f[y] = maskGrid[static_cast<std::size_t>(y) * kSdfCell + x];
        }
        Edt1d(f.data(), kSdfCell, d.data(), v, z);
        for (int y = 0; y < kSdfCell; ++y)
        {
            colTmp[static_cast<std::size_t>(y) * kSdfCell + x] = d[y];
        }
    }
    for (int y = 0; y < kSdfCell; ++y)
    {
        Edt1d(&colTmp[static_cast<std::size_t>(y) * kSdfCell], kSdfCell, &outDistSq[static_cast<std::size_t>(y) * kSdfCell], v, z);
    }
}

void ComputeGlyphMetricFromLuma(const std::vector<std::uint8_t>& inkLuma, int ch, FontGlyphMetric& outMetric) noexcept
{
    const int col = ch % 16;
    const int row = ch / 16;
    const int cellX0 = col * kSdfCell;
    const int cellY0 = row * kSdfCell;
    const int cellX1 = cellX0 + kSdfCell - 1;

    int minX = cellX1 + 1;
    int maxX = cellX0 - 1;
    for (int ly = 0; ly < kSdfCell; ++ly)
    {
        for (int lx = 0; lx < kSdfCell; ++lx)
        {
            const int gx = cellX0 + lx;
            const int gy = cellY0 + ly;
            if (inkLuma[static_cast<std::size_t>(gy) * kSdfAtlasW + gx] > 32u)
            {
                minX = (std::min)(minX, gx);
                maxX = (std::max)(maxX, gx);
            }
        }
    }

    if (ch == ' ' || maxX < minX)
    {
        const int cropX0 = cellX0 + 23;
        const int cropX1 = cellX0 + 41;
        outMetric.u0 = static_cast<float>(cropX0) / static_cast<float>(kSdfAtlasW);
        outMetric.v0 = static_cast<float>(cellY0) / static_cast<float>(kSdfAtlasH);
        outMetric.u1 = static_cast<float>(cropX1) / static_cast<float>(kSdfAtlasW);
        outMetric.v1 = static_cast<float>(cellY0 + kSdfCell) / static_cast<float>(kSdfAtlasH);
        outMetric.widthRatio = static_cast<float>(cropX1 - cropX0) / static_cast<float>(kSdfCell);
        outMetric.advanceRatio = 0.28f;
    }
    else
    {
        const int inkW = maxX - minX + 1;
        const int cropX0 = (std::max)(cellX0, minX - 5);
        const int cropX1 = (std::min)(cellX1 + 1, maxX + 6);
        outMetric.u0 = static_cast<float>(cropX0) / static_cast<float>(kSdfAtlasW);
        outMetric.v0 = static_cast<float>(cellY0) / static_cast<float>(kSdfAtlasH);
        outMetric.u1 = static_cast<float>(cropX1) / static_cast<float>(kSdfAtlasW);
        outMetric.v1 = static_cast<float>(cellY0 + kSdfCell) / static_cast<float>(kSdfAtlasH);
        outMetric.widthRatio = static_cast<float>(cropX1 - cropX0) / static_cast<float>(kSdfCell);
        outMetric.advanceRatio = std::clamp(static_cast<float>(inkW + 4) / static_cast<float>(kSdfCell), 0.22f, 0.90f);
    }
}

void BakeSdfCell(const std::vector<std::uint8_t>& inkLuma, int ch, std::vector<std::uint8_t>& outRgba,
                 FontGlyphMetric& outMetric)
{
    constexpr float kInf = 1.0e12f;
    const int col = ch % 16;
    const int row = ch / 16;
    const int cellX0 = col * kSdfCell;
    const int cellY0 = row * kSdfCell;
    const int cellX1 = cellX0 + kSdfCell - 1;

    int minX = cellX1 + 1;
    int maxX = cellX0 - 1;
    std::vector<float> outsideSeed(static_cast<std::size_t>(kSdfCell) * kSdfCell, kInf);
    std::vector<float> insideSeed(static_cast<std::size_t>(kSdfCell) * kSdfCell, kInf);

    for (int ly = 0; ly < kSdfCell; ++ly)
    {
        for (int lx = 0; lx < kSdfCell; ++lx)
        {
            const int gx = cellX0 + lx;
            const int gy = cellY0 + ly;
            const std::uint8_t cov = inkLuma[static_cast<std::size_t>(gy) * kSdfAtlasW + gx];
            if (cov > 32u)
            {
                minX = (std::min)(minX, gx);
                maxX = (std::max)(maxX, gx);
            }
            const std::size_t idx = static_cast<std::size_t>(ly) * kSdfCell + lx;
            if (cov >= 128u)
            {
                outsideSeed[idx] = 0.0f;
            }
            else
            {
                insideSeed[idx] = 0.0f;
            }
        }
    }

    std::vector<float> distOutSq(static_cast<std::size_t>(kSdfCell) * kSdfCell, kInf);
    std::vector<float> distInSq(static_cast<std::size_t>(kSdfCell) * kSdfCell, kInf);
    ComputeCellEdtSq(outsideSeed, distOutSq);
    ComputeCellEdtSq(insideSeed, distInSq);

    std::array<std::uint8_t, kSdfCell * kSdfCell> sdBytes{};
    for (int ly = 0; ly < kSdfCell; ++ly)
    {
        for (int lx = 0; lx < kSdfCell; ++lx)
        {
            const std::size_t idx = static_cast<std::size_t>(ly) * kSdfCell + lx;
            const float dOut = std::sqrt((std::max)(0.0f, distOutSq[idx]));
            const float dIn = std::sqrt((std::max)(0.0f, distInSq[idx]));
            float signedDist = (dIn > 0.0f) ? (dIn - 0.5f) : (-dOut + 0.5f);
            const std::uint8_t cov = inkLuma[static_cast<std::size_t>(cellY0 + ly) * kSdfAtlasW + (cellX0 + lx)];
            if (dOut <= 1.1f && dIn <= 1.1f)
            {
                signedDist = (static_cast<float>(cov) - 127.5f) / 255.0f;
            }
            const float normSd = std::clamp(0.5f + signedDist / (2.0f * kSdfSpread), 0.0f, 1.0f);
            sdBytes[idx] = static_cast<std::uint8_t>(std::clamp(static_cast<int>(normSd * 255.0f + 0.5f), 0, 255));
        }
    }

    for (int ly = 0; ly < kSdfCell; ++ly)
    {
        const int shadowLy = std::clamp(ly - 2, 0, kSdfCell - 1);
        for (int lx = 0; lx < kSdfCell; ++lx)
        {
            const int shadowLx = std::clamp(lx - 2, 0, kSdfCell - 1);
            const std::size_t dstIdx =
                (static_cast<std::size_t>(cellY0 + ly) * kSdfAtlasW + (cellX0 + lx)) * 4u;
            outRgba[dstIdx + 0u] = sdBytes[static_cast<std::size_t>(ly) * kSdfCell + lx];
            outRgba[dstIdx + 1u] = sdBytes[static_cast<std::size_t>(shadowLy) * kSdfCell + shadowLx];
            outRgba[dstIdx + 2u] = 255u;
            outRgba[dstIdx + 3u] = 255u;
        }
    }

    if (ch == ' ' || maxX < minX)
    {
        const int cropX0 = cellX0 + 23;
        const int cropX1 = cellX0 + 41;
        outMetric.u0 = static_cast<float>(cropX0) / static_cast<float>(kSdfAtlasW);
        outMetric.v0 = static_cast<float>(cellY0) / static_cast<float>(kSdfAtlasH);
        outMetric.u1 = static_cast<float>(cropX1) / static_cast<float>(kSdfAtlasW);
        outMetric.v1 = static_cast<float>(cellY0 + kSdfCell) / static_cast<float>(kSdfAtlasH);
        outMetric.widthRatio = static_cast<float>(cropX1 - cropX0) / static_cast<float>(kSdfCell);
        outMetric.advanceRatio = 0.28f;
    }
    else
    {
        const int inkW = maxX - minX + 1;
        const int cropX0 = (std::max)(cellX0, minX - 5);
        const int cropX1 = (std::min)(cellX1 + 1, maxX + 6);
        outMetric.u0 = static_cast<float>(cropX0) / static_cast<float>(kSdfAtlasW);
        outMetric.v0 = static_cast<float>(cellY0) / static_cast<float>(kSdfAtlasH);
        outMetric.u1 = static_cast<float>(cropX1) / static_cast<float>(kSdfAtlasW);
        outMetric.v1 = static_cast<float>(cellY0 + kSdfCell) / static_cast<float>(kSdfAtlasH);
        outMetric.widthRatio = static_cast<float>(cropX1 - cropX0) / static_cast<float>(kSdfCell);
        outMetric.advanceRatio = std::clamp(static_cast<float>(inkW + 4) / static_cast<float>(kSdfCell), 0.22f, 0.90f);
    }
}
} // namespace

std::vector<std::uint8_t> RasterizeFontInkLuma()
{
    std::vector<std::uint8_t> glyphCov(static_cast<std::size_t>(kSdfAtlasW) * kSdfAtlasH, 0u);

    HDC hdc = CreateCompatibleDC(nullptr);
    bool renderedGdi = false;
    if (hdc != nullptr)
    {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = kSdfAtlasW;
        bmi.bmiHeader.biHeight = -kSdfAtlasH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* dibBits = nullptr;
        HBITMAP bmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
        HFONT font = CreateFontW(-44, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (bmp != nullptr && dibBits != nullptr && font != nullptr)
        {
            HGDIOBJ oldBmp = SelectObject(hdc, bmp);
            HGDIOBJ oldFont = SelectObject(hdc, font);
            std::memset(dibBits, 0, static_cast<std::size_t>(kSdfAtlasW) * kSdfAtlasH * 4u);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));
            for (int ch = 32; ch < 128; ++ch)
            {
                const int col = ch % 16;
                const int row = ch / 16;
                RECT rc{col * kSdfCell, row * kSdfCell, (col + 1) * kSdfCell, (row + 1) * kSdfCell};
                wchar_t wch = static_cast<wchar_t>(ch);
                DrawTextW(hdc, &wch, 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            GdiFlush();
            const auto* src = static_cast<const std::uint8_t*>(dibBits);
            for (std::size_t i = 0; i < static_cast<std::size_t>(kSdfAtlasW) * kSdfAtlasH; ++i)
            {
                const int luma = (static_cast<int>(src[i * 4u + 0u]) + static_cast<int>(src[i * 4u + 1u]) * 2 +
                                  static_cast<int>(src[i * 4u + 2u])) /
                                 4;
                glyphCov[i] = static_cast<std::uint8_t>(std::clamp(luma, 0, 255));
            }
            renderedGdi = true;
            SelectObject(hdc, oldFont);
            SelectObject(hdc, oldBmp);
        }
        if (font != nullptr) DeleteObject(font);
        if (bmp != nullptr) DeleteObject(bmp);
        DeleteDC(hdc);
    }

    if (!renderedGdi)
    {
        for (int ch = 32; ch < 128; ++ch)
        {
            const int col = ch % 16;
            const int row = ch / 16;
            const auto rows = GlyphRows5x7(static_cast<char>(ch));
            for (int gy = 0; gy < 7; ++gy)
            {
                for (int gx = 0; gx < 5; ++gx)
                {
                    if ((rows[gy] & (1u << (4 - gx))) != 0)
                    {
                        for (int sy = 0; sy < 7; ++sy)
                        {
                            for (int sx = 0; sx < 7; ++sx)
                            {
                                const int px = col * kSdfCell + gx * 7 + 14 + sx;
                                const int py = row * kSdfCell + gy * 7 + 8 + sy;
                                glyphCov[static_cast<std::size_t>(py) * kSdfAtlasW + px] = 255u;
                            }
                        }
                    }
                }
            }
        }
    }

    return glyphCov;
}

std::vector<std::uint8_t> BuildFontAtlasRgba8()
{
    // 1024x512 RGBA8: 16x8 cells of 64x64 Euclidean SDF (R=edge SDF, G=drop-shadow SDF, B=255, A=255).
    const std::vector<std::uint8_t> glyphCov = RasterizeFontInkLuma();
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kSdfAtlasW) * kSdfAtlasH * 4u, 0u);
    for (int ch = 32; ch < 128; ++ch)
    {
        BakeSdfCell(glyphCov, ch, pixels, gGlyphMetrics[static_cast<std::size_t>(ch - 32)]);
    }
    gGlyphMetricsBuilt = true;
    return pixels;
}

const std::array<FontGlyphMetric, 96>& GetFontGlyphMetrics() noexcept
{
    if (!gGlyphMetricsBuilt)
    {
        const std::vector<std::uint8_t> glyphCov = RasterizeFontInkLuma();
        for (int ch = 32; ch < 128; ++ch)
        {
            ComputeGlyphMetricFromLuma(glyphCov, ch, gGlyphMetrics[static_cast<std::size_t>(ch - 32)]);
        }
        gGlyphMetricsBuilt = true;
    }
    return gGlyphMetrics;
}
namespace { const bool kPrewarmFontMetrics = (static_cast<void>(GetFontGlyphMetrics()), true); }

core::Result<void> UiQuadRenderer::Impl::CreateResources(RenderDevice& dev)
{
    ownerDev = &dev;
    ID3D11Device* d3d = NativeDevice(dev);
    if (d3d == nullptr)
    {
        return core::MakeError("UiQuadRenderer: null D3D11 device");
    }

    const auto vsBlob = CompileShader(kUiShaderSource, "vs_main", "vs_5_0");
    if (!vsBlob)
    {
        return vsBlob.GetError();
    }
    const auto psBlob = CompileShader(kUiShaderSource, "ps_main", "ps_5_0");
    if (!psBlob)
    {
        return psBlob.GetError();
    }

    if (FAILED(d3d->CreateVertexShader(vsBlob.Value()->GetBufferPointer(), vsBlob.Value()->GetBufferSize(), nullptr,
                                       &vs)) ||
        FAILED(d3d->CreatePixelShader(psBlob.Value()->GetBufferPointer(), psBlob.Value()->GetBufferSize(), nullptr,
                                      &ps)))
    {
        return core::MakeError("UiQuadRenderer: CreateShader failed");
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(UiViewportCB);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(d3d->CreateBuffer(&cbDesc, nullptr, &viewportCb)))
    {
        return core::MakeError("UiQuadRenderer: CreateBuffer(viewportCb) failed");
    }

    const std::array<std::uint16_t, 6> indices{0, 1, 2, 0, 2, 3};
    D3D11_BUFFER_DESC ibDesc{};
    ibDesc.ByteWidth = static_cast<UINT>(sizeof(indices));
    ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
    ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA ibData{};
    ibData.pSysMem = indices.data();
    if (FAILED(d3d->CreateBuffer(&ibDesc, &ibData, &indexBuffer)))
    {
        return core::MakeError("UiQuadRenderer: CreateBuffer(indexBuffer) failed");
    }

    D3D11_BUFFER_DESC instDesc{};
    instDesc.ByteWidth = static_cast<UINT>(kMaxUiQuadInstances * sizeof(UiQuadInstance));
    instDesc.Usage = D3D11_USAGE_DYNAMIC;
    instDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    instDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    instDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    instDesc.StructureByteStride = sizeof(UiQuadInstance);
    if (FAILED(d3d->CreateBuffer(&instDesc, nullptr, &instanceBuffer)))
    {
        return core::MakeError("UiQuadRenderer: CreateBuffer(instanceBuffer) failed");
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = kMaxUiQuadInstances;
    if (FAILED(d3d->CreateShaderResourceView(instanceBuffer.Get(), &srvDesc, &instanceSrv)))
    {
        return core::MakeError("UiQuadRenderer: CreateSRV(instanceSrv) failed");
    }

    const std::vector<std::uint8_t> atlas = BuildFontAtlasRgba8();
    D3D11_TEXTURE2D_DESC texDesc{};
    texDesc.Width = 1024;
    texDesc.Height = 512;
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_IMMUTABLE;
    texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA texData{};
    texData.pSysMem = atlas.data();
    texData.SysMemPitch = 1024u * 4u;
    if (FAILED(d3d->CreateTexture2D(&texDesc, &texData, &fontTex)) ||
        FAILED(d3d->CreateShaderResourceView(fontTex.Get(), nullptr, &fontSrv)))
    {
        return core::MakeError("UiQuadRenderer: CreateTexture2D(fontTex) failed");
    }

    const std::array<std::uint8_t, 4> whitePx{255u, 255u, 255u, 255u};
    D3D11_TEXTURE2D_DESC iconDesc{};
    iconDesc.Width = 1;
    iconDesc.Height = 1;
    iconDesc.MipLevels = 1;
    iconDesc.ArraySize = 1;
    iconDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    iconDesc.SampleDesc.Count = 1;
    iconDesc.Usage = D3D11_USAGE_IMMUTABLE;
    iconDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA iconData{};
    iconData.pSysMem = whitePx.data();
    iconData.SysMemPitch = 4u;
    struct FallbackSlot
    {
        Microsoft::WRL::ComPtr<ID3D11Texture2D>* tex;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>* srv;
        const char* name;
    };
    const std::array<FallbackSlot, 7> fallbackSlots{{
        {&iconTex, &iconSrv, "iconTex"},
        {&radarTex, &radarSrv, "radarTex"},
        {&loadingTex, &loadingSrv, "loadingTex"},
        {&bootLoadingTex, &bootLoadingSrv, "bootLoadingTex"},
        {&titleLogoTex, &titleLogoSrv, "titleLogoTex"},
        {&introLogoTex, &introLogoSrv, "introLogoTex"},
        {&mapLoadingFrameTex, &mapLoadingFrameSrv, "mapLoadingFrameTex"},
    }};
    for (const FallbackSlot& slot : fallbackSlots)
    {
        if (FAILED(d3d->CreateTexture2D(&iconDesc, &iconData, slot.tex->GetAddressOf())) ||
            FAILED(d3d->CreateShaderResourceView(slot.tex->Get(), nullptr, slot.srv->GetAddressOf())))
        {
            return core::MakeError(std::string("UiQuadRenderer: CreateTexture2D(") + slot.name + ") failed");
        }
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC arraySrvDesc{};
    arraySrvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    arraySrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    arraySrvDesc.Texture2DArray.MostDetailedMip = 0;
    arraySrvDesc.Texture2DArray.MipLevels = 1;
    arraySrvDesc.Texture2DArray.FirstArraySlice = 0;
    arraySrvDesc.Texture2DArray.ArraySize = 1;
    if (FAILED(d3d->CreateTexture2D(&iconDesc, &iconData, &skinTex)) ||
        FAILED(d3d->CreateShaderResourceView(skinTex.Get(), &arraySrvDesc, &skinSrv)))
    {
        return core::MakeError("UiQuadRenderer: CreateTexture2D(skinTex) failed");
    }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(d3d->CreateSamplerState(&sampDesc, &pointSampler)))
    {
        return core::MakeError("UiQuadRenderer: CreateSamplerState failed");
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(d3d->CreateBlendState(&blendDesc, &alphaBlend)))
    {
        return core::MakeError("UiQuadRenderer: CreateBlendState failed");
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = FALSE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(d3d->CreateDepthStencilState(&dsDesc, &depthDisabled)))
    {
        return core::MakeError("UiQuadRenderer: CreateDepthStencilState failed");
    }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    if (FAILED(d3d->CreateRasterizerState(&rsDesc, &noCullRs)))
    {
        return core::MakeError("UiQuadRenderer: CreateRasterizerState failed");
    }

    return {};
}

void UiQuadRenderer::Impl::ReleaseResources() noexcept
{
    noCullRs.Reset();
    depthDisabled.Reset();
    alphaBlend.Reset();
    pointSampler.Reset();
    mapLoadingFrameSrv.Reset();
    mapLoadingFrameTex.Reset();
    introLogoSrv.Reset();
    introLogoTex.Reset();
    titleLogoSrv.Reset();
    titleLogoTex.Reset();
    bootLoadingSrv.Reset();
    bootLoadingTex.Reset();
    loadingSrv.Reset();
    loadingTex.Reset();
    skinSrv.Reset();
    skinTex.Reset();
    radarSrv.Reset();
    radarTex.Reset();
    iconSrv.Reset();
    iconTex.Reset();
    fontSrv.Reset();
    fontTex.Reset();
    instanceSrv.Reset();
    instanceBuffer.Reset();
    indexBuffer.Reset();
    viewportCb.Reset();
    ps.Reset();
    vs.Reset();
}
} // namespace synaptix::render
