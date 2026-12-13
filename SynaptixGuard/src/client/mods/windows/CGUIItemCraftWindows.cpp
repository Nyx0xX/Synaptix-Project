#include "mods/windows/CGUIItemCraftWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIItemCraftWindows.h"

namespace Mods { namespace Windows { namespace CGUIItemCraftWindows {
namespace A = Addresses::Windows::CGUIItemCraftWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIItemCraftWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = false;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    if (ctx.vtableRva == A::EnchantVtableRva) {
        HideAlpha(ctx, window + A::EnchantOrnamentOffset);
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIItemCraftWindows::Params, &Read,
                            &UI::Windows::CGUIItemCraftWindows::DrawBackdrop,
                            &UI::Windows::CGUIItemCraftWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIItemCraftWindows",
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
