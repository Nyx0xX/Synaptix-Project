#include "ui/windows/CGUIMiningWindows.h"

namespace UI { namespace Windows { namespace CGUIMiningWindows {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    DrawStandardBackdrop(d, p.chrome);
    if (!d || !p.chrome.shown) return;
    for (int i = 0; i < p.extraSlotCount; ++i) {
        DrawSlotWell(d, p.extraSlots[i], false);
    }
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawStandardFrame(d, p.chrome, font);
    if (!d || !p.chrome.shown || p.extraSlotCount <= 0) return;
    d->PushClipRect({p.chrome.x - 4.0f, p.chrome.y - 4.0f},
                    {p.chrome.x + p.chrome.w + 4.0f, p.chrome.y + p.chrome.h + 4.0f}, true);
    for (int i = 0; i < p.extraSlotCount; ++i) {
        DrawSlotWell(d, p.extraSlots[i], true);
    }
    d->PopClipRect();
}

} } }
