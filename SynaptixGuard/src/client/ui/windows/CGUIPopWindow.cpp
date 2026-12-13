#include "ui/windows/CGUIPopWindow.h"

namespace UI { namespace Windows { namespace CGUIPopWindow {

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown) return;
    if (p.hasClip) d->PushClipRect({p.clip.x - 2, p.clip.y - 2}, {p.clip.x + p.clip.w + 2, p.clip.y + p.clip.h + 2}, true);
    DrawStandardBackdrop(d, p.chrome);
    if (p.hasClip) d->PopClipRect();
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (!d || !p.chrome.shown) return;
    if (p.hasClip) d->PushClipRect({p.clip.x - 2, p.clip.y - 2}, {p.clip.x + p.clip.w + 2, p.clip.y + p.clip.h + 2}, true);
    DrawStandardFrame(d, p.chrome, font);
    if (p.hasClip) d->PopClipRect();
}

} } }
