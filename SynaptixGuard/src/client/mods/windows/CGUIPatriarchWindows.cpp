#include "mods/windows/CGUIPatriarchWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIPatriarchWindows.h"

namespace Mods { namespace Windows { namespace CGUIPatriarchWindows {
namespace A = Addresses::Windows::CGUIPatriarchWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPatriarchWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIPatriarchWindows::Params, &Read,
                            &UI::Windows::CGUIPatriarchWindows::DrawBackdrop,
                            &UI::Windows::CGUIPatriarchWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIPatriarchWindows",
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
