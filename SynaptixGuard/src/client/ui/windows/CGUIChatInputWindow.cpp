#include "ui/windows/CGUIChatInputWindow.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIChatInputWindow {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown || p.chrome.w < 16.0f || p.chrome.h < 12.0f) return;
    const auto& c = p.chrome;
    d->AddRectFilled({c.x, c.y}, {c.x + c.w, c.y + c.h}, Ether::Ink900(0.76f), 2.0f);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    (void)font;
    if (!d || !p.chrome.shown || p.chrome.w < 16.0f || p.chrome.h < 12.0f) return;
    const auto& c = p.chrome;
    d->PushClipRect({c.x, c.y}, {c.x + c.w, c.y + c.h}, true);
    d->AddRect({c.x + 0.5f, c.y + 0.5f}, {c.x + c.w - 0.5f, c.y + c.h - 0.5f},
               Ether::Frost600(0.85f), 2.0f);
    d->AddLine({c.x + 1.0f, c.y + 3.0f}, {c.x + 1.0f, c.y + c.h - 3.0f},
               Ether::Gold(0.85f), 1.0f);
    d->AddLine({c.x + 5.0f, c.y + c.h - 1.0f}, {c.x + c.w - 5.0f, c.y + c.h - 1.0f},
               Ether::Frost400(0.38f), 1.0f);
    d->PopClipRect();
}

} } }
