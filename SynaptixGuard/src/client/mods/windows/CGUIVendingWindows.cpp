#include "mods/windows/CGUIVendingWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIVendingWindows.h"

namespace Mods { namespace Windows { namespace CGUIVendingWindows {
namespace A = Addresses::Windows::CGUIVendingWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIVendingWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    if (ctx.vtableRva == A::MachineVtableRva) {
        auto eraseDupBtn = [&](const UI::Windows::Rect& target) {
            for (int i = 0; i < out.chrome.buttonCount; ) {
                const auto& r = out.chrome.buttons[i].rect;
                if (std::abs(r.x - target.x) <= 2.0f && std::abs(r.y - target.y) <= 2.0f) {
                    for (int j = i + 1; j < out.chrome.buttonCount; ++j) {
                        out.chrome.buttons[j - 1] = out.chrome.buttons[j];
                    }
                    --out.chrome.buttonCount;
                } else {
                    ++i;
                }
            }
        };
        if (!out.chrome.hasClose && Mods::Windows::Readable(window + 668, 64)) {
            UI::Windows::Button cb{};
            ReadButton(ctx, window + 668, cb, true);
            if (cb.rect.w > 4.0f && cb.rect.h > 4.0f) {
                out.chrome.hasClose = true;
                out.chrome.close = cb.rect;
                out.chrome.closeHover = cb.hover;
                out.chrome.closePressed = cb.pressed;
                out.chrome.closeDisabled = cb.disabled;
                eraseDupBtn(cb.rect);
            }
        }
        if (!out.chrome.hasHelp && Mods::Windows::Readable(window + 828, 64)) {
            UI::Windows::Button hb{};
            ReadButton(ctx, window + 828, hb, true);
            if (hb.rect.w > 4.0f && hb.rect.h > 4.0f) {
                out.chrome.hasHelp = true;
                out.chrome.help = hb.rect;
                out.chrome.helpHover = hb.hover;
                out.chrome.helpPressed = hb.pressed;
                eraseDupBtn(hb.rect);
            }
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIVendingWindows::Params, &Read,
                            &UI::Windows::CGUIVendingWindows::DrawBackdrop,
                            &UI::Windows::CGUIVendingWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIVendingWindows",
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
