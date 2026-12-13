#include "ui/windows/CGUIAttackPartWindow.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIAttackPartWindow {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
    if (!d || !p.chrome.shown) return;
    for (int i = 0; i < p.chrome.buttonCount; ++i) {
        const auto& b = p.chrome.buttons[i];
        if (!b.active || b.rect.w <= 8.0f || b.rect.h <= 6.0f) continue;
        d->AddRectFilled({b.rect.x + 1.5f, b.rect.y + 3.0f},
                         {b.rect.x + 4.0f, b.rect.y + b.rect.h - 3.0f},
                         Ether::GoldHigh(0.95f), 1.0f);
    }
}

} } }
