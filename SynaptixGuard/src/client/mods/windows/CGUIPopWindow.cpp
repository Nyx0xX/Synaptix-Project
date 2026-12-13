#include "mods/windows/CGUIPopWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIPopWindow.h"

namespace Mods { namespace Windows { namespace CGUIPopWindow {
namespace A = Addresses::Windows::CGUIPopWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPopWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    const uintptr_t slide = window + A::SlideContainerOffset;
    UI::Windows::Rect sr{};
    if (Mods::Windows::Readable(slide, 64) &&
        Mods::Windows::Read<int>(slide + Addresses::RecreateWindowChrome::Visible) &&
        ReadRect(slide, sr) && sr.w > 16.0f && sr.h > 16.0f) {
        out.chrome.x = sr.x;
        out.chrome.y = sr.y;
        out.chrome.w = sr.w;
        out.chrome.h = sr.h;
        HideAlpha(ctx, slide);
    }

    HideAlpha(ctx, window + A::HeaderSpriteOffset);
    HideAlpha(ctx, window + A::AdverPopBgOffset);
    HideAlpha(ctx, window + A::EventPopBgOffset);

    if (!out.chrome.hasTitle) {
        UI::Windows::Rect hr{};
        const uintptr_t hdr = window + A::HeaderSpriteOffset;
        if (Mods::Windows::Readable(hdr, 64) &&
            Mods::Windows::Read<int>(hdr + Addresses::RecreateWindowChrome::Visible) &&
            ReadRect(hdr, hr) && hr.w > 24.0f && hr.h >= 12.0f) {
            out.chrome.hasTitle = true;
            out.chrome.title = hr;
        }
    }

    if (!out.chrome.hasClose) {
        const uintptr_t cbPtr = window + A::CloseButtonOffset;
        UI::Windows::Button cb{};
        if (Mods::Windows::Readable(cbPtr, 64)) {
            ReadButton(ctx, cbPtr, cb, true);
            if (cb.rect.w > 4.0f && cb.rect.h > 4.0f) {
                out.chrome.hasClose = true;
                out.chrome.close = cb.rect;
                out.chrome.closeHover = cb.hover;
                out.chrome.closePressed = cb.pressed;
                out.chrome.closeDisabled = cb.disabled;
            }
        }
    }

    const uintptr_t adver = window + A::AdverPopOffset;
    const uintptr_t item = window + A::AdverPopItemOffset;
    if (Mods::Windows::Readable(adver, 64) &&
        Mods::Windows::Read<int>(adver + Addresses::RecreateWindowChrome::Visible) &&
        Mods::Windows::Readable(item, 96) &&
        Mods::Windows::Read<int>(item + Addresses::RecreateWindowChrome::Visible)) {
        UI::Windows::Rect ir{};
        if (ReadRect(item, ir) && ir.w >= 16.0f && ir.h >= 16.0f && out.chrome.slotCount < 48) {
            bool dup = false;
            for (int i = 0; i < out.chrome.slotCount; ++i) {
                if (std::abs(out.chrome.slots[i].rect.x - ir.x) <= 2.0f &&
                    std::abs(out.chrome.slots[i].rect.y - ir.y) <= 2.0f) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                UI::Windows::Slot sl{};
                sl.rect = ir;
                sl.occupied = Mods::Windows::Read<int>(item + 92) != -1;
                sl.hover = ctx.cursorValid && ctx.cursorX >= ir.x && ctx.cursorX < ir.x + ir.w &&
                           ctx.cursorY >= ir.y && ctx.cursorY < ir.y + ir.h;
                out.chrome.slots[out.chrome.slotCount++] = sl;
            }
        }
    }

    if (Readable(window + A::ClipRectOffset, 16)) {
        const int left = Mods::Windows::Read<int>(window + A::ClipRectOffset);
        const int top = Mods::Windows::Read<int>(window + A::ClipRectOffset + 4);
        const int right = Mods::Windows::Read<int>(window + A::ClipRectOffset + 8);
        const int bottom = Mods::Windows::Read<int>(window + A::ClipRectOffset + 12);
        const int cw = right - left, ch = bottom - top;
        if (cw > 8 && ch > 8 && cw <= 2048 && ch <= 2048) {
            out.hasClip = true;
            out.clip = {static_cast<float>(left), static_cast<float>(top), static_cast<float>(cw), static_cast<float>(ch)};
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIPopWindow::Params, &Read,
                            &UI::Windows::CGUIPopWindow::DrawBackdrop,
                            &UI::Windows::CGUIPopWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIPopWindow",
    A::kVtables,
    sizeof(A::kVtables) / sizeof(A::kVtables[0]),
    &Binder::Read,
    &Binder::Backdrop,
    &Binder::Frame,
};
}

const ModuleDescriptor& Descriptor() {
    return kDescriptor;
}

} } }
