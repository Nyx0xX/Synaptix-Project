#include "mods/windows/CGUIPortalWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIPortalWindows.h"

namespace Mods { namespace Windows { namespace CGUIPortalWindows {
namespace A = Addresses::Windows::CGUIPortalWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPortalWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIPortalWindows::Params, &Read,
                            &UI::Windows::CGUIPortalWindows::DrawBackdrop,
                            &UI::Windows::CGUIPortalWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIPortalWindows",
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
