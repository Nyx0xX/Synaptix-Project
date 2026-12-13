#include "mods/windows/CGUIRankingVoteWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIRankingVoteWindows.h"

namespace Mods { namespace Windows { namespace CGUIRankingVoteWindows {
namespace A = Addresses::Windows::CGUIRankingVoteWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIRankingVoteWindows::Params& out) {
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
using Binder = ModuleBinder<UI::Windows::CGUIRankingVoteWindows::Params, &Read,
                            &UI::Windows::CGUIRankingVoteWindows::DrawBackdrop,
                            &UI::Windows::CGUIRankingVoteWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIRankingVoteWindows",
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
