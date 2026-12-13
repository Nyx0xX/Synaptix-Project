#include "ui/windows/CGUIChipWarWindows.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIChipWarWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown || p.chrome.w <= 8.0f || p.chrome.h <= 8.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.chrome.x - 4.0f, y0 = p.chrome.y - 3.0f;
    const float x1 = p.chrome.x + p.chrome.w + 4.0f, y1 = p.chrome.y + p.chrome.h + 3.0f;
    d->AddRectFilled({x0 + 1.0f, y0 + 2.0f}, {x1 + 2.0f, y1 + 3.0f}, Ether::Ink900(0.35f), 4.0f);
    Ether::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1},
                Ether::Ink800(0.68f), Ether::Ink800(0.68f), Ether::Ink900(0.82f), Ether::Ink900(0.82f));
    const ImU32 raceCols[3][2] = {
        {IM_COL32(234, 174, 72, 245), IM_COL32(182, 114, 34, 245)},
        {IM_COL32(94, 198, 244, 245), IM_COL32(44, 128, 192, 245)},
        {IM_COL32(186, 118, 246, 245), IM_COL32(124, 62, 188, 245)},
    };
    for (int i = 0; i < p.chrome.gaugeCount; ++i) {
        const auto& g = p.chrome.gauges[i];
        if (!g.valid || g.rect.w <= 8.0f || g.rect.h <= 3.0f) continue;
        Ether::Quad(d, {g.rect.x, g.rect.y}, {g.rect.x + g.rect.w, g.rect.y},
                    {g.rect.x + g.rect.w, g.rect.y + g.rect.h}, {g.rect.x, g.rect.y + g.rect.h},
                    Ether::Ink900(0.88f), Ether::Ink900(0.88f), Ether::Ink900(0.95f), Ether::Ink900(0.95f));
        const float fillW = (g.rect.w - 2.0f) * Ether::Clamp01(g.ratio);
        const ImU32 cL = (p.chrome.gaugeCount == 1) ? Ether::GoldHigh(0.95f) : raceCols[i % 3][0];
        const ImU32 cR = (p.chrome.gaugeCount == 1) ? Ether::Gold(0.90f) : raceCols[i % 3][1];
        if (fillW > 1.0f) {
            Ether::Quad(d, {g.rect.x + 1.0f, g.rect.y + 1.0f}, {g.rect.x + 1.0f + fillW, g.rect.y + 1.0f},
                        {g.rect.x + 1.0f + fillW, g.rect.y + g.rect.h - 1.0f}, {g.rect.x + 1.0f, g.rect.y + g.rect.h - 1.0f},
                        cL, cR, cR, cL);
        }
    }
    StandardChrome copy = p.chrome;
    copy.drawWindowShell = false;
    copy.gaugeCount = 0;
    DrawStandardBackdrop(d, copy);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (!d || !p.chrome.shown || p.chrome.w <= 8.0f || p.chrome.h <= 8.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.chrome.x - 4.0f, y0 = p.chrome.y - 3.0f;
    const float x1 = p.chrome.x + p.chrome.w + 4.0f, y1 = p.chrome.y + p.chrome.h + 3.0f;
    d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, Ether::Frost600(0.45f), 2.0f);
    Ether::Hairline(d, x0 + 6.0f, x1 - 6.0f, y0 + 0.5f, 1.0f, Ether::Gold(0.52f), Ether::Frost400(0.24f));

    for (int i = 0; i < p.chrome.gaugeCount; ++i) {
        const auto& g = p.chrome.gauges[i];
        if (!g.valid || g.rect.w <= 8.0f || g.rect.h <= 3.0f) continue;
        d->AddRect({g.rect.x + 0.5f, g.rect.y + 0.5f}, {g.rect.x + g.rect.w - 0.5f, g.rect.y + g.rect.h - 0.5f},
                   Ether::Frost600(0.55f), 1.5f);
    }

    StandardChrome copy = p.chrome;
    copy.drawWindowShell = false;
    copy.gaugeCount = 0;
    DrawStandardFrame(d, copy, font);
}

} } }
