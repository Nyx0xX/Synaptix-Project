#include "mods/windows/CGUITrunkWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUITrunkWindow.h"

namespace Mods { namespace Windows { namespace CGUITrunkWindow {
namespace A = Addresses::Windows::CGUITrunkWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUITrunkWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    const uint8_t selRace = Mods::Windows::Readable(window + 1820, 1)
        ? Mods::Windows::Read<uint8_t>(window + 1820) : 0xFF;
    for (int i = 0; i < 3; ++i) {
        const uintptr_t tabBtn = window + 920 + 300 * i;
        UI::Windows::Rect tr{};
        if (!Mods::Windows::Readable(tabBtn, 64) || !ReadRect(tabBtn, tr)) continue;
        const bool isActive = (selRace == static_cast<uint8_t>(i));
        for (int b = 0; b < out.chrome.buttonCount; ++b) {
            const auto& br = out.chrome.buttons[b].rect;
            if (std::abs(br.x - tr.x) <= 2.0f && std::abs(br.y - tr.y) <= 2.0f) {
                out.chrome.buttons[b].active = isActive;
            }
        }
        for (int t = 0; t < out.chrome.tabCount; ++t) {
            const auto& br = out.chrome.tabs[t].rect;
            if (std::abs(br.x - tr.x) <= 2.0f && std::abs(br.y - tr.y) <= 2.0f) {
                out.chrome.tabs[t].active = isActive;
            }
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUITrunkWindow::Params, &Read,
                            &UI::Windows::CGUITrunkWindow::DrawBackdrop,
                            &UI::Windows::CGUITrunkWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUITrunkWindow",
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
