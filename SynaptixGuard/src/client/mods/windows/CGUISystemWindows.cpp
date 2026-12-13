#include "mods/windows/CGUISystemWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUISystemWindows.h"

namespace Mods { namespace Windows { namespace CGUISystemWindows {
namespace A = Addresses::Windows::CGUISystemWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUISystemWindows::Params& out) {
    out = {};
    const bool isDock = (ctx.vtableRva == A::ItemToolIndexVtableRva || ctx.vtableRva == A::DailyToolIndexVtableRva);
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = !isDock;
    opts.preserveObjectSprites = true;
    opts.hideButtonArt = !isDock;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    if (isDock) {
        out.chrome.drawWindowShell = false;
        out.chrome.compact = true;
        out.chrome.boardCount = 0;
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUISystemWindows::Params, &Read,
                            &UI::Windows::CGUISystemWindows::DrawBackdrop,
                            &UI::Windows::CGUISystemWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUISystemWindows",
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
