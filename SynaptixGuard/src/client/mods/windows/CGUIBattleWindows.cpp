#include "mods/windows/CGUIBattleWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIBattleWindows.h"

namespace Mods { namespace Windows { namespace CGUIBattleWindows {
namespace A = Addresses::Windows::CGUIBattleWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIBattleWindows::Params& out) {
    out = {};
    const bool isScrambleReq = (ctx.vtableRva == A::ScrambleRequestVtableRva);
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = true;
    opts.hideButtonArt = !isScrambleReq;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    if (isScrambleReq) {
        out.chrome.drawWindowShell = false;
        out.chrome.compact = true;
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIBattleWindows::Params, &Read,
                            &UI::Windows::CGUIBattleWindows::DrawBackdrop,
                            &UI::Windows::CGUIBattleWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIBattleWindows",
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
