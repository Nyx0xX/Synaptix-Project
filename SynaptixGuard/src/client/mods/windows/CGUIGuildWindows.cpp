#include "mods/windows/CGUIGuildWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIGuildWindows.h"

namespace Mods { namespace Windows { namespace CGUIGuildWindows {
namespace A = Addresses::Windows::CGUIGuildWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIGuildWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = true;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 4;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    if (ctx.vtableRva == A::MasterElectionVtableRva) {
        out.chrome.drawWindowShell = false;
        const uintptr_t banner = window + 6236;
        UI::Windows::Rect br{};
        if (Mods::Windows::Readable(banner, 64) &&
            Mods::Windows::Read<int>(banner + Addresses::RecreateWindowChrome::Visible) &&
            ReadRect(banner, br) && br.w > 24.0f && br.h > 20.0f &&
            out.chrome.boardCount < 16) {
            out.chrome.boards[out.chrome.boardCount++] = {br.x - 4.0f, br.y - 4.0f, br.w + 8.0f, br.h + 8.0f};
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIGuildWindows::Params, &Read,
                            &UI::Windows::CGUIGuildWindows::DrawBackdrop,
                            &UI::Windows::CGUIGuildWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIGuildWindows",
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
