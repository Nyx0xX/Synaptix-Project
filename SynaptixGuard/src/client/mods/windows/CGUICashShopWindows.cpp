#include "mods/windows/CGUICashShopWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUICashShopWindows.h"

namespace Mods { namespace Windows { namespace CGUICashShopWindows {
namespace A = Addresses::Windows::CGUICashShopWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUICashShopWindows::Params& out) {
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
using Binder = ModuleBinder<UI::Windows::CGUICashShopWindows::Params, &Read,
                            &UI::Windows::CGUICashShopWindows::DrawBackdrop,
                            &UI::Windows::CGUICashShopWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUICashShopWindows",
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
