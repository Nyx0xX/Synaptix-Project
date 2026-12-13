#include "ui/windows/CGUIMiniMapWindow.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIMiniMapWindow {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown || p.chrome.w <= 8.0f || p.chrome.h <= 8.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.chrome.x, y0 = p.chrome.y, x1 = x0 + p.chrome.w;
    const float hdrBot = p.chrome.hasTitle ? (p.chrome.title.y + p.chrome.title.h) : (y0 + 25.0f);
    if (hdrBot > y0 + 8.0f && hdrBot < p.chrome.y + p.chrome.h) {
        Ether::Quad(d, {x0 + 1.0f, y0 + 1.0f}, {x1 - 1.0f, y0 + 1.0f}, {x1 - 1.0f, hdrBot}, {x0 + 1.0f, hdrBot},
                    Ether::Ink800(0.95f), Ether::Ink800(0.95f), Ether::Ink900(0.92f), Ether::Ink900(0.92f));
        Ether::Hairline(d, x0 + 6.0f, x1 - 6.0f, hdrBot - 0.5f, 1.0f, Ether::Gold(0.55f), Ether::Frost400(0.30f));
    }
    StandardChrome copy = p.chrome;
    copy.drawWindowShell = false;
    copy.boardCount = 0;
    DrawStandardBackdrop(d, copy);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (!d || !p.chrome.shown || p.chrome.w < 32.0f || p.chrome.h < 32.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.chrome.x, y0 = p.chrome.y, x1 = x0 + p.chrome.w, y1 = y0 + p.chrome.h;
    d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, Ether::Frost600(0.65f), 1.5f);
    Ether::Hairline(d, x0 + 6.0f, x1 - 6.0f, y0 + 0.5f, 1.0f, Ether::Gold(0.70f), Ether::Frost400(0.30f));
    if (p.hasViewport && p.viewport.w > 16.0f && p.viewport.h > 16.0f) {
        d->AddRect({p.viewport.x + 0.5f, p.viewport.y + 0.5f},
                   {p.viewport.x + p.viewport.w - 0.5f, p.viewport.y + p.viewport.h - 0.5f},
                   Ether::Gold(0.36f), 1.0f);
    }
    StandardChrome copy = p.chrome;
    copy.drawWindowShell = false;
    copy.boardCount = 0;
    DrawStandardFrame(d, copy, font);
}

} } }
