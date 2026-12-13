#include "ui/windows/CGUIItemCraftWindows.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIItemCraftWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
    if (!d || !p.chrome.shown || p.chrome.w < 140.0f || p.chrome.h < 220.0f) return;
    const float divY = p.chrome.y + p.chrome.h - 42.0f;
    for (int i = 0; i < p.chrome.buttonCount; ++i) {
        const auto& r = p.chrome.buttons[i].rect;
        if (divY >= r.y - 2.0f && divY <= r.y + r.h + 2.0f) return;
    }
    for (int i = 0; i < p.chrome.slotCount; ++i) {
        const auto& r = p.chrome.slots[i].rect;
        if (divY >= r.y - 2.0f && divY <= r.y + r.h + 2.0f) return;
    }
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    Ether::Hairline(d, p.chrome.x + 14.0f, p.chrome.x + p.chrome.w - 14.0f, divY, 1.0f,
                    Ether::Gold(0.45f), Ether::Violet(0.25f));
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
}

} } }
