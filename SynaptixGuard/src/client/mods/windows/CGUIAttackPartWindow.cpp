#include "mods/windows/CGUIAttackPartWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIAttackPartWindow.h"

namespace Mods { namespace Windows { namespace CGUIAttackPartWindow {
namespace A = Addresses::Windows::CGUIAttackPartWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIAttackPartWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = false;
    opts.detectSlots = false;
    opts.preserveObjectSprites = false;
    opts.hideButtonArt = true;
    opts.hideIconButtonArt = true;
    opts.maxDepth = 2;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    out.chrome.compact = false;
    HideAlpha(ctx, window + A::BgOffset);

    if (!out.chrome.hasTitle) {
        const uintptr_t titlePtr = window + A::TitleOffset;
        UI::Windows::Rect tr{};
        if (Mods::Windows::Readable(titlePtr, 64) &&
            Mods::Windows::Read<int>(titlePtr + Addresses::RecreateWindowChrome::Visible) &&
            ReadRect(titlePtr, tr) && tr.w > 8.0f && tr.h > 6.0f) {
            out.chrome.hasTitle = true;
            out.chrome.title = {out.chrome.x + 5.0f, out.chrome.y + 3.0f,
                                (std::max)(24.0f, out.chrome.w - 10.0f), 15.0f};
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

    for (int i = 0; i < A::LimbOptionCount && out.chrome.buttonCount < 24; ++i) {
        const uintptr_t row = window + A::LimbOptionOffset + A::LimbOptionStride * i;
        if (!Mods::Windows::Readable(row, 432) ||
            !Mods::Windows::Read<int>(row + Addresses::RecreateWindowChrome::Visible)) {
            continue;
        }
        UI::Windows::Rect rr{};
        if (!ReadRect(row, rr) || rr.w < 16.0f || rr.h < 10.0f) continue;

        HideAlpha(ctx, row);
        HideAlpha(ctx, row + 128);
        if (ctx.addHidden) {
            ctx.addHidden(row + 424, false);
            ctx.addHidden(row + 420, false);
        }

        UI::Windows::Button b{};
        b.rect = rr;
        b.active = Mods::Windows::Read<int>(row + 424) != 0;
        const unsigned flags = Mods::Windows::Read<uint16_t>(row + Addresses::RecreateWindowChrome::ButtonState);
        b.hover = (flags & 1u) != 0 ||
                  (ctx.cursorValid && ctx.cursorX >= rr.x && ctx.cursorX < rr.x + rr.w &&
                   ctx.cursorY >= rr.y && ctx.cursorY < rr.y + rr.h);
        b.pressed = (flags & 2u) != 0;
        b.disabled = (flags & 4u) != 0;
        b.spriteBacked = false;
        out.chrome.buttons[out.chrome.buttonCount++] = b;
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIAttackPartWindow::Params, &Read,
                            &UI::Windows::CGUIAttackPartWindow::DrawBackdrop,
                            &UI::Windows::CGUIAttackPartWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIAttackPartWindow",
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
