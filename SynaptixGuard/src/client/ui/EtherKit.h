#pragma once
// Ether of Heaven drawing kit shared by the recreated screens (Lobby, Character Selection): easing, palette, tracked
// text layout and ImGui vertex primitives. Callers set `white` to ImGui::GetFontTexUvWhitePixel() each frame before drawing.
#include "imgui.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
namespace UI { namespace Ether {
inline constexpr float Tau = 6.28318531f;
inline float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline float Phase(float t, float start, float duration) { return Clamp01((t - start) / duration); }
inline float Smooth(float x) { return x * x * (3 - 2 * x); }
inline float EaseOut(float x) { x = 1 - x; return 1 - x * x * x; }
inline float EaseInOut(float x) { return x < .5f ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3.0f) / 2; }
inline float Bell(float x) { return x <= 0 || x >= 1 ? 0 : std::sin(x * Tau / 2); }
inline float Wrap(float v, float m) { return v - m * std::floor(v / m); }
inline float Hash(unsigned n) { n = (n << 13) ^ n; n = n * (n * n * 15731u + 789221u) + 1376312589u; return static_cast<float>(n & 0x7fffffffu) / 2147483648.0f; }
struct Tone { int r, g, b; ImU32 operator()(float a) const { return IM_COL32(r, g, b, static_cast<int>(Clamp01(a) * 255.0f + 0.5f)); } };
// Web identity tokens (ink / frost / cora-gold / ether-ice / decem-violet).
inline constexpr Tone Ink900{4,7,13}, Ink800{7,12,21}, Ink600{16,26,43}, Frost100{238,245,253}, Frost200{207,222,239}, Frost400{142,166,194},
    Frost600{90,115,144}, TitleLow{184,204,226}, Gold{216,176,101}, GoldHigh{240,215,160}, GoldLow{190,148,78}, GoldLight{243,228,196},
    Ice{143,201,234}, Violet{169,143,212}, Grade{30,52,84}, Ray{196,222,244}, Fog{170,192,214}, Flake{236,243,250};
inline ImU32 Mix(ImU32 a, ImU32 b, float t) {
    t = Clamp01(t); ImU32 out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const float x = static_cast<float>((a >> shift) & 255), y = static_cast<float>((b >> shift) & 255);
        out |= static_cast<ImU32>(x + (y - x) * t + 0.5f) << shift;
    }
    return out;
}
inline ImU32 Fade(ImU32 c, float a) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(((c >> IM_COL32_A_SHIFT) & 255) * Clamp01(a) + 0.5f) << IM_COL32_A_SHIFT); }

struct Glyph { uint16_t begin = 0, end = 0, column = 0, line = 0; float x = 0, advance = 0; };
struct Field {
    std::string text; ImFont* font = nullptr; float size = 0, tracking = 0, leading = 0, height = 0; int lines = 0;
    std::array<float, 2> widths{}; std::array<int, 2> columns{}; std::vector<Glyph> glyphs;
    float Width(int line, float extra) const { return widths[line] + extra * static_cast<float>((std::max)(0, columns[line] - 1)); }
};
struct Timeline { bool started = false, full = false, running = false, skipping = false; unsigned generation = 0; int stable = 0; float hold = 0, clock = 0; };
struct ButtonFx { float hover = 0, flash = 0, sweep = -1; unsigned last = 0; };
inline ImVec2 white;
inline int Pixel(float value) { return static_cast<int>(std::floor(value + 0.5f)); }
inline bool Glyphs(ImFont* font, const std::string& value) {
    for (size_t i = 0; i < value.size();) {
        uint32_t cp = static_cast<uint8_t>(value[i++]);
        unsigned extra = 0;
        if (cp >= 0xF0) { cp &= 7; extra = 3; }
        else if (cp >= 0xE0) { cp &= 15; extra = 2; }
        else if (cp >= 0xC0) { cp &= 31; extra = 1; }
        while (extra-- && i < value.size()) cp = (cp << 6) | (static_cast<uint8_t>(value[i++]) & 63);
        if (cp < 0x20 || cp > 0xFFFF || !font->GetFontBaked(font->LegacySize)->FindGlyphNoFallback(static_cast<ImWchar>(cp))) return false;
    }
    return true;
}
// Tracked glyph layout with greedy word wrap; positions are kept per glyph so tracking can animate without new font sizes.
inline bool Build(Field& f, ImFont* font, const std::string& value, float size, float tracking, float width, int lines, float slack) {
    f = Field{}; f.text = value; f.font = font; f.size = size; f.tracking = tracking * size; f.leading = size * 1.14f;
    std::vector<Glyph> spans;
    for (size_t i = 0; i < value.size();) {
        Glyph g; g.begin = static_cast<uint16_t>(i++);
        while (i < value.size() && (static_cast<uint8_t>(value[i]) & 0xC0) == 0x80) ++i;
        g.end = static_cast<uint16_t>(i);
        g.advance = font->CalcTextSizeA(size, FLT_MAX, 0, value.c_str() + g.begin, value.c_str() + g.end).x;
        spans.push_back(g);
    }
    int line = 0; uint16_t column = 0; float x = 0;
    auto trim = [&] { while (!f.glyphs.empty() && f.glyphs.back().line == line && value[f.glyphs.back().begin] == ' ') f.glyphs.pop_back(); };
    for (size_t i = 0; i < spans.size();) {
        const bool space = value[spans[i].begin] == ' ';
        size_t j = i + 1;
        if (!space) while (j < spans.size() && value[spans[j].begin] != ' ') ++j;
        float word = 0; for (size_t k = i; k < j; ++k) word += spans[k].advance + f.tracking;
        if (!space && column && x + word - f.tracking > width) {
            trim();
            if (++line >= lines) return false;
            x = 0; column = 0;
        }
        if (!space || column) for (size_t k = i; k < j; ++k) {
            Glyph g = spans[k]; g.x = x; g.line = static_cast<uint16_t>(line); g.column = column++;
            x += g.advance + f.tracking; f.glyphs.push_back(g);
        }
        i = j;
    }
    trim();
    if (f.glyphs.empty()) return true;
    for (const auto& g : f.glyphs) { f.widths[g.line] = (std::max)(f.widths[g.line], g.x + g.advance); f.columns[g.line] = g.column + 1; }
    f.lines = f.glyphs.back().line + 1;
    for (int l = 0; l < f.lines; ++l) if (f.Width(l, slack * size) > width + 1) return false;
    f.height = static_cast<float>(f.lines - 1) * f.leading + size;
    return true;
}
inline bool Fit(Field& f, ImFont* font, const std::string& value, float size, float minimum, float tracking, float width, int lines, float slack) {
    if (!Glyphs(font, value)) return false;
    for (;;) {
        if (Build(f, font, value, size, tracking, width, lines, slack)) return true;
        if (size <= minimum) return false;
        size = (std::max)(minimum, size - 1.0f);
    }
}

// Primitive helpers: gradients are affine in screen space, so per-vertex colours interpolate exactly.
inline void Index(ImDrawList* d, unsigned base, unsigned a, unsigned b, unsigned c) {
    d->PrimWriteIdx(static_cast<ImDrawIdx>(base + a)); d->PrimWriteIdx(static_cast<ImDrawIdx>(base + b)); d->PrimWriteIdx(static_cast<ImDrawIdx>(base + c));
}
inline void Quad(ImDrawList* d, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 e, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 ce) {
    if (!((ca | cb | cc | ce) & IM_COL32_A_MASK)) return;
    d->PrimReserve(6, 4); const unsigned base = d->_VtxCurrentIdx;
    d->PrimWriteVtx(a, white, ca); d->PrimWriteVtx(b, white, cb); d->PrimWriteVtx(c, white, cc); d->PrimWriteVtx(e, white, ce);
    Index(d, base, 0, 1, 2); Index(d, base, 0, 2, 3);
}
// Horizontal hairline whose alpha runs from `left` to `right`.
inline void Hairline(ImDrawList* d, float x0, float x1, float y, float thickness, ImU32 left, ImU32 right) {
    Quad(d, {x0, y}, {x1, y}, {x1, y + thickness}, {x0, y + thickness}, left, right, right, left);
}
// Radial glow with a mid stop for a softer, gaussian-like falloff.
inline void Glow(ImDrawList* d, ImVec2 c, float rx, float ry, ImU32 inner, int segments = 24) {
    if (!(inner & IM_COL32_A_MASK) || rx < .5f || ry < .5f) return;
    const ImU32 mid = Fade(inner, .36f), outer = inner & ~IM_COL32_A_MASK;
    d->PrimReserve(segments * 9, 1 + segments * 2); const unsigned base = d->_VtxCurrentIdx;
    d->PrimWriteVtx(c, white, inner);
    for (int k = 0; k < segments; ++k) {
        const float a = Tau * static_cast<float>(k) / static_cast<float>(segments), x = std::cos(a), y = std::sin(a);
        d->PrimWriteVtx({c.x + x * rx * .42f, c.y + y * ry * .42f}, white, mid);
        d->PrimWriteVtx({c.x + x * rx, c.y + y * ry}, white, outer);
    }
    for (int k = 0; k < segments; ++k) {
        const unsigned m0 = 1 + k * 2, m1 = 1 + ((k + 1) % segments) * 2;
        Index(d, base, 0, m0, m1); Index(d, base, m0, m0 + 1, m1 + 1); Index(d, base, m0, m1 + 1, m1);
    }
}
inline void Polygon(ImDrawList* d, const ImVec2* p, int n, float y0, float y1, ImU32 top, ImU32 bottom) {
    if (!((top | bottom) & IM_COL32_A_MASK)) return;
    d->PrimReserve((n - 2) * 3, n); const unsigned base = d->_VtxCurrentIdx;
    for (int k = 0; k < n; ++k) d->PrimWriteVtx(p[k], white, Mix(top, bottom, (p[k].y - y0) / (y1 - y0)));
    for (int k = 2; k < n; ++k) Index(d, base, 0, k - 1, k);
}
inline void Fan(ImDrawList* d, ImVec2 c, const ImVec2* p, int n, ImU32 center, ImU32 edge) {
    if (!((center | edge) & IM_COL32_A_MASK)) return;
    d->PrimReserve(n * 3, n + 1); const unsigned base = d->_VtxCurrentIdx;
    d->PrimWriteVtx(c, white, center);
    for (int k = 0; k < n; ++k) d->PrimWriteVtx(p[k], white, edge);
    for (int k = 0; k < n; ++k) Index(d, base, 0, 1 + k, 1 + (k + 1) % n);
}
inline void Star(ImVec2 c, float outer, float inner, float angle, ImVec2* out) {
    for (int k = 0; k < 8; ++k) {
        const float a = angle + Tau * static_cast<float>(k) / 8 - Tau / 4, r = (k & 1) ? inner : outer;
        out[k] = {c.x + std::cos(a) * r, c.y + std::sin(a) * r};
    }
}
// Four-ray glint: a soft core with tapering horizontal/vertical flares.
inline void Glint(ImDrawList* d, ImVec2 c, float length, float thickness, ImU32 color) {
    if (!(color & IM_COL32_A_MASK) || length < .5f) return;
    const ImU32 clear = color & ~IM_COL32_A_MASK; const float h = thickness * .5f, v = length * .7f;
    Quad(d, {c.x - length, c.y}, {c.x, c.y - h}, {c.x, c.y + h}, {c.x - length, c.y}, clear, color, color, clear);
    Quad(d, {c.x, c.y - h}, {c.x + length, c.y}, {c.x + length, c.y}, {c.x, c.y + h}, color, clear, clear, color);
    Quad(d, {c.x, c.y - v}, {c.x + h, c.y}, {c.x - h, c.y}, {c.x, c.y - v}, clear, color, color, clear);
    Quad(d, {c.x - h, c.y}, {c.x + h, c.y}, {c.x, c.y + v}, {c.x, c.y + v}, color, color, clear, clear);
    Glow(d, c, length * .45f, length * .45f, Fade(color, .55f), 12);
}
// One glyph pass. `motion` places/fades each glyph; `shade` may recolour the glyph's freshly emitted vertices.
template<class Motion, class Shade> void Emit(ImDrawList* d, const Field& f, ImVec2 origin, ImVec2 shift, ImU32 color, Motion&& motion, Shade&& shade) {
    const char* text = f.text.c_str();
    for (size_t i = 0; i < f.glyphs.size(); ++i) {
        const auto& g = f.glyphs[i];
        if (text[g.begin] == ' ') continue;
        ImVec2 at{origin.x + g.x + shift.x, origin.y + static_cast<float>(g.line) * f.leading + shift.y}; float alpha = 1;
        if (!motion(i, g, at, alpha) || alpha <= .003f) continue;
        const int first = d->VtxBuffer.Size;
        d->AddText(f.font, f.size, at, Fade(color, alpha), text + g.begin, text + g.end);
        shade(first, d->VtxBuffer.Size, at, alpha);
    }
}
inline const auto Plain = [](int, int, ImVec2, float) {};
inline const auto Still = [](size_t, const Glyph&, ImVec2&, float&) { return true; };
inline auto Gradient(ImDrawList* d, ImU32 top, ImU32 bottom, float size) {
    return [=](int first, int last, ImVec2 at, float alpha) {
        for (int v = first; v < last; ++v) { auto& x = d->VtxBuffer[v]; x.col = Fade(Mix(top, bottom, (x.pos.y - at.y - size * .18f) / (size * .7f)), alpha); }
    };
}
// Slanted highlight band sweeping across already-emitted glyph vertices.
inline auto Sheen(ImDrawList* d, float band, float width, float strength) {
    return [=](int first, int last, ImVec2 at, float) {
        for (int v = first; v < last; ++v) {
            auto& x = d->VtxBuffer[v]; const float z = (x.pos.x + (x.pos.y - at.y) * .45f - band) / width;
            x.col = GoldLight(strength * (std::max)(0.0f, 1 - z * z));
        }
    };
}
// Rasterise every glyph under the curtain so atlas growth and texture uploads happen before anything moves.
inline void Prewarm(ImDrawList* d, const Field& f) { if (f.font) Emit(d, f, {0, 0}, {0, 0}, Frost100(.004f), Still, Plain); }
} }
