#include "ui/windows/CGUISelectedWindows.h"
#include "ui/EtherKit.h"
#include <algorithm>

namespace UI { namespace Windows { namespace CGUISelectedWindows {
namespace {
namespace E = UI::Ether;

void DrawSteppedBevelBar(ImDrawList* d, const Gauge& g, ImU32 topCol, ImU32 botCol, ImU32 sheenCol, bool frameOnly, bool overhead = false) {
    if (!g.valid || g.rect.w <= 6.0f || g.rect.h <= 2.0f) return;
    const float x0 = g.rect.x, y0 = g.rect.y, x1 = g.rect.x + g.rect.w, y1 = g.rect.y + g.rect.h;
    const float cut = (std::min)(3.5f, g.rect.h * 0.35f);
    const ImVec2 outer[6] = {
        {x0 + cut, y0}, {x1 - cut, y0}, {x1, y0 + g.rect.h * 0.5f},
        {x1 - cut, y1}, {x0 + cut, y1}, {x0, y0 + g.rect.h * 0.5f}
    };
    if (!frameOnly) {
        const ImVec2 shadow[6] = {
            {outer[0].x, outer[0].y + 1.5f}, {outer[1].x, outer[1].y + 1.5f},
            {outer[2].x + 1.5f, outer[2].y + 1.5f}, {outer[3].x, outer[3].y + 1.5f},
            {outer[4].x, outer[4].y + 1.5f}, {outer[5].x - 1.5f, outer[5].y + 1.5f}
        };
        d->AddConvexPolyFilled(shadow, 6, E::Ink900(0.55f));
        d->AddConvexPolyFilled(outer, 6, E::Ink900(0.95f));
        const float ratio = E::Clamp01(g.ratio);
        if (ratio > 0.005f) {
            const float padX = (std::min)(cut + 1.0f, g.rect.w * 0.08f);
            const float fillSpan = (std::max)(0.0f, g.rect.w - padX * 2.0f);
            const float fx0 = x0 + padX, fx1 = fx0 + fillSpan * ratio;
            const float padY = g.rect.h <= 5.0f ? 1.0f : 1.5f;
            const float fy0 = y0 + padY, fy1 = y1 - padY;
            if (fx1 > fx0 && fy1 > fy0) {
                const float midY = (fy0 + fy1) * 0.5f;
                E::Quad(d, {fx0, fy0}, {fx1, fy0}, {fx1, midY}, {fx0, midY}, topCol, topCol, topCol, topCol);
                E::Quad(d, {fx0, midY}, {fx1, midY}, {fx1, fy1}, {fx0, fy1}, topCol, topCol, botCol, botCol);
                if (fy1 - fy0 >= 4.0f) {
                    d->AddLine({fx0 + 1.0f, fy0 + 0.5f}, {fx1 - 1.0f, fy0 + 0.5f}, sheenCol, 1.0f);
                }
            }
        }
        return;
    }
    d->AddPolyline(outer, 6, overhead ? E::Frost600(0.8f) : E::Gold(0.72f), ImDrawFlags_Closed, 1.0f);
}

// Keep the header clear for native names, labels and target icons.
void DrawMobTargetBackdrop(ImDrawList* d, const Params& p) {
    const auto& c = p.chrome;
    const float left = c.x + 16.0f;
    const float right = c.x + c.w - 16.0f;
    const float bottom = c.y + ((p.hasSubtitle || p.hasBadges) ? 54.0f : 36.0f);
    if (right > left && bottom > c.y + 2.0f) {
        d->AddRectFilled({left + 2.0f, c.y + 4.0f}, {right + 2.0f, bottom + 3.0f},
                         E::Ink900(0.42f), 3.0f);
        E::Quad(d, {left, c.y + 1.0f}, {right, c.y + 1.0f}, {right, bottom}, {left, bottom},
                E::Ink800(0.91f), E::Ink800(0.91f), E::Ink900(0.89f), E::Ink900(0.89f));
    }
    if (p.dropCount > 0) {
        float x0 = p.drops[0].x, y0 = p.drops[0].y;
        float x1 = x0 + p.drops[0].w, y1 = y0 + p.drops[0].h;
        for (int i = 1; i < p.dropCount; ++i) {
            const auto& slot = p.drops[i];
            x0 = (std::min)(x0, slot.x); y0 = (std::min)(y0, slot.y);
            x1 = (std::max)(x1, slot.x + slot.w); y1 = (std::max)(y1, slot.y + slot.h);
        }
        d->AddRectFilled({x0 - 3.0f, y0 - 3.0f}, {x1 + 3.0f, y1 + 3.0f},
                         E::Ink900(0.76f), 2.0f);
    }
    if (c.gaugeCount > 0) {
        DrawSteppedBevelBar(d, c.gauges[0], IM_COL32(236, 76, 98, 255),
                            IM_COL32(142, 22, 42, 255), IM_COL32(255, 206, 214, 155), false);
    }
}

void DrawMobTargetFrame(ImDrawList* d, const Params& p) {
    const auto& c = p.chrome;
    const float left = c.x + 16.0f;
    const float right = c.x + c.w - 16.0f;
    const float bottom = c.y + ((p.hasSubtitle || p.hasBadges) ? 54.0f : 36.0f);
    if (right > left && bottom > c.y + 2.0f) {
        d->AddRect({left + 0.5f, c.y + 1.5f}, {right - 0.5f, bottom - 0.5f},
                   E::Frost600(0.72f), 2.0f);
        E::Hairline(d, left + 6.0f, right - 6.0f, c.y + 1.0f, 1.0f,
                    E::Gold(0.75f), E::Frost400(0.35f));
    }
    if (c.gaugeCount > 0) {
        DrawSteppedBevelBar(d, c.gauges[0], 0, 0, 0, true, true);
    }
    for (int i = 0; i < p.dropCount; ++i) {
        const auto& slot = p.drops[i];
        d->AddRect({slot.x - 0.5f, slot.y - 0.5f},
                   {slot.x + slot.w + 0.5f, slot.y + slot.h + 0.5f}, E::Frost600(0.8f), 2.0f);
    }
}

void DrawOverheadBars(ImDrawList* d, const StandardChrome& c, bool frameOnly) {
    for (int i = 0; i < c.gaugeCount; ++i) {
        const ImU32 base = c.gaugeColors[i] ? c.gaugeColors[i] : IM_COL32(216, 56, 74, 245);
        const ImU32 r = (base >> 0) & 0xFF, g = (base >> 8) & 0xFF, b = (base >> 16) & 0xFF;
        const ImU32 topC = IM_COL32((std::min)(255u, r + 28u), (std::min)(255u, g + 28u), (std::min)(255u, b + 28u), 255);
        const ImU32 botC = IM_COL32((r * 2) / 3, (g * 2) / 3, (b * 2) / 3, 255);
        DrawSteppedBevelBar(d, c.gauges[i], topC, botC, IM_COL32(255, 255, 255, 130), frameOnly, true);
    }
}
}

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    if (p.kind == Kind::MobTarget) {
        DrawMobTargetBackdrop(d, p);
        return;
    }
    if (p.kind == Kind::OverheadChar || p.kind == Kind::OverheadPlayer) {
        DrawOverheadBars(d, p.chrome, false);
        return;
    }
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (!d || !p.chrome.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    if (p.kind == Kind::MobTarget) {
        DrawMobTargetFrame(d, p);
        return;
    }
    if (p.kind == Kind::OverheadChar || p.kind == Kind::OverheadPlayer) {
        DrawOverheadBars(d, p.chrome, true);
        return;
    }
    DrawStandardFrame(d, p.chrome, font);
    if (p.kind == Kind::Menu && p.chrome.w > 32.0f) {
        const auto& c = p.chrome;
        E::Hairline(d, c.x + 6.0f, c.x + c.w - 6.0f, c.y + 1.0f, 1.0f,
                    E::Gold(0.7f), E::Frost400(0.35f));
    }
}

} } }
