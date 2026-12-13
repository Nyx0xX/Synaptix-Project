#include "mods/windows/CGUITradeWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUITradeWindow.h"

namespace Mods { namespace Windows { namespace CGUITradeWindow {
namespace A = Addresses::Windows::CGUITradeWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUITradeWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUITradeWindow::Params, &Read,
                            &UI::Windows::CGUITradeWindow::DrawBackdrop,
                            &UI::Windows::CGUITradeWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUITradeWindow",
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
