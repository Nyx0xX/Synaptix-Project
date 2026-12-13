#include "ui/windows/CGUITradeWindow.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUITradeWindow {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown) return;
    const auto& c = p.chrome;
    if (c.w < 120.0f || c.h < 480.0f) { DrawStandardBackdrop(d, c); return; }
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    auto shell = c;
    shell.boardCount = shell.buttonCount = shell.tabCount = shell.slotCount = shell.inputCount = 0;
    shell.checkCount = shell.scrollCount = shell.gaugeCount = 0;
    DrawStandardBackdrop(d, shell);

    const float x = c.x + 12.0f, right = c.x + c.w - 12.0f;
    const float midY = c.y + c.h * 0.50f;
    const float tops[2] = {c.y + 33.0f, midY + 20.0f};
    const float bottoms[2] = {midY - 8.0f, c.y + c.h - 9.0f};
    for (int i = 0; i < 2; ++i) {
        const float top = tops[i], bottom = bottoms[i];
        if (bottom <= top + 24) continue;
        d->AddRectFilled({x,top},{right,bottom},Ether::Ink900(0.52f),3);
        d->AddRectFilled({x+1,top+1},{right-1,top+22},Ether::Ink600(0.32f),2);
        d->AddRect({x+0.5f,top+0.5f},{right-0.5f,bottom-0.5f},Ether::Frost600(0.32f),3);
        Ether::Hairline(d,x+8,right-8,top+22,1,Ether::Gold(0.30f),Ether::Frost600(0.10f));
    }
    Ether::Hairline(d,x+4,right-4,midY,1,Ether::Gold(0.60f),Ether::Frost600(0.25f));
    auto controls = c;
    controls.drawWindowShell = false;
    DrawStandardBackdrop(d, controls);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
}

} } }
