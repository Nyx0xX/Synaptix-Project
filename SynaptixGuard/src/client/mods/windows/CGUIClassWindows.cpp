#include "mods/windows/CGUIClassWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIClassWindows.h"

namespace Mods { namespace Windows { namespace CGUIClassWindows {
namespace A = Addresses::Windows::CGUIClassWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIClassWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIClassWindows::Params, &Read,
                            &UI::Windows::CGUIClassWindows::DrawBackdrop,
                            &UI::Windows::CGUIClassWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIClassWindows",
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
