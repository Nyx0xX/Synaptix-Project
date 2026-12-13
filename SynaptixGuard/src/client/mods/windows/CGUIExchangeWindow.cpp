#include "mods/windows/CGUIExchangeWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIExchangeWindow.h"

namespace Mods { namespace Windows { namespace CGUIExchangeWindow {
namespace A = Addresses::Windows::CGUIExchangeWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIExchangeWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIExchangeWindow::Params, &Read,
                            &UI::Windows::CGUIExchangeWindow::DrawBackdrop,
                            &UI::Windows::CGUIExchangeWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIExchangeWindow",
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
