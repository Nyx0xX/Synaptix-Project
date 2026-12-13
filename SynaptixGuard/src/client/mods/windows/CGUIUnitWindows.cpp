#include "mods/windows/CGUIUnitWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIUnitWindows.h"

namespace Mods { namespace Windows { namespace CGUIUnitWindows {
namespace A = Addresses::Windows::CGUIUnitWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIUnitWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = (ctx.vtableRva != A::TuningVtableRva);
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    if (ctx.vtableRva == A::TuningVtableRva) {
        HideAlpha(ctx, window + 324);
    } else if (ctx.vtableRva == A::ControlBoardVtableRva) {
        out.chrome.compact = true;
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIUnitWindows::Params, &Read,
                            &UI::Windows::CGUIUnitWindows::DrawBackdrop,
                            &UI::Windows::CGUIUnitWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIUnitWindows",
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
