#include "mods/windows/CGUIAutoTakeItemWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIAutoTakeItemWindow.h"

namespace Mods { namespace Windows { namespace CGUIAutoTakeItemWindow {
namespace A = Addresses::Windows::CGUIAutoTakeItemWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIAutoTakeItemWindow::Params& out) {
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
using Binder = ModuleBinder<UI::Windows::CGUIAutoTakeItemWindow::Params, &Read,
                            &UI::Windows::CGUIAutoTakeItemWindow::DrawBackdrop,
                            &UI::Windows::CGUIAutoTakeItemWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIAutoTakeItemWindow",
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
