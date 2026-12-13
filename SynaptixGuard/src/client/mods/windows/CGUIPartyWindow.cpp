#include "mods/windows/CGUIPartyWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIPartyWindow.h"
#include "addresses/RecreateWindowChrome.h"
#include <algorithm>

namespace Mods { namespace Windows { namespace CGUIPartyWindow {
namespace A = Addresses::Windows::CGUIPartyWindow;
namespace C = Addresses::RecreateWindowChrome;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPartyWindow::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    out.memberStart = out.chrome.boardCount;

    const ImU32 cols[3] = {
        IM_COL32(214, 58, 72, 245),
        IM_COL32(84, 152, 232, 245),
        IM_COL32(79, 205, 159, 245),
    };
    for (int m = 0; m < A::MaxMembers; ++m) {
        const uintptr_t member = window + A::MemberArrayOffset + A::MemberStride * m;
        if (!Readable(member, C::Visible + 4) || !Mods::Windows::Read<int>(member + C::Visible)) continue;
        bool attached = false;
        WalkList(window + C::KidsList, [&](unsigned, uintptr_t child) { if (child == member) attached = true; });
        if (!attached) continue;
        UI::Windows::Rect mb{};
        if (ReadRect(member, mb) && out.memberCount < A::MaxMembers && out.chrome.boardCount < 16) {
            HideAlpha(ctx, member);
            out.chrome.boards[out.chrome.boardCount++] = mb;
            ++out.memberCount;
        }
        for (int g = 0; g < A::GaugesPerMember && out.extraGaugeCount < 21; ++g) {
            const uintptr_t gObj = member + A::MemberGaugeBaseOffset + A::MemberGaugeStride * g;
            if (!Readable(gObj, C::Visible + 4) || !Mods::Windows::Read<int>(gObj + C::Visible)) continue;
            bool gaugeAttached = false;
            WalkList(member + C::KidsList, [&](unsigned, uintptr_t child) { if (child == gObj) gaugeAttached = true; });
            if (!gaugeAttached) continue;
            const int gx = Mods::Windows::Read<int>(gObj + C::X), gy = Mods::Windows::Read<int>(gObj + C::Y);
            const int curW = Mods::Windows::Read<int>(gObj + C::W), gh = Mods::Windows::Read<int>(gObj + C::H);
            if (gh <= 1 || gh > 24) continue;
            HideAlpha(ctx, gObj);
            const int idx = out.extraGaugeCount++;
            out.extraGauges[idx].rect = {static_cast<float>(gx), static_cast<float>(gy), A::GaugeTrackWidth, static_cast<float>(gh)};
            const float ratio = curW <= 0 ? 0.0f : static_cast<float>(curW) / A::GaugeTrackWidth;
            out.extraGauges[idx].ratio = (std::min)(1.0f, (std::max)(0.0f, ratio));
            out.extraGauges[idx].valid = true;
            out.extraGaugeColors[idx] = cols[g];
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIPartyWindow::Params, &Read,
                            &UI::Windows::CGUIPartyWindow::DrawBackdrop,
                            &UI::Windows::CGUIPartyWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIPartyWindow",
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
