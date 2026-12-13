#include "mods/windows/CGUILockWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUILockWindow.h"

namespace Mods { namespace Windows { namespace CGUILockWindow {
namespace A = Addresses::Windows::CGUILockWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUILockWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUILockWindow::Params, &Read,
                            &UI::Windows::CGUILockWindow::DrawBackdrop,
                            &UI::Windows::CGUILockWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUILockWindow",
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
