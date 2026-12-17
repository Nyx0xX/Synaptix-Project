#include "mods/windows/CGUIPartyWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "mods/PartySizeExpansion.h"
#include "addresses/windows/CGUIPartyWindow.h"
#include "addresses/RecreateWindowChrome.h"
#include <algorithm>
#include <type_traits>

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
    const int maxSlots = (std::min)(A::MaxMembers, Mods::ModPartySizeExpansion::GetActiveMaxOtherSlots());
    for (int m = 0; m < maxSlots; ++m) {
        const uintptr_t member = Mods::ModPartySizeExpansion::GetMemberSlotPtr(window, m);
        if (!member || !Readable(member, C::Visible + 4) || !Mods::Windows::Read<int>(member + C::Visible)) continue;
        bool attached = false;
        WalkList(window + C::KidsList, [&](unsigned, uintptr_t child) { if (child == member) attached = true; });
        if (!attached) continue;
        UI::Windows::Rect mb{};
        if (ReadRect(member, mb) && out.memberBoardCount < UI::Windows::CGUIPartyWindow::kMaxMembers) {
            HideAlpha(ctx, member);
            out.memberBoards[out.memberBoardCount++] = mb;
            out.memberCount = out.memberBoardCount;
        }
        for (int g = 0; g < A::GaugesPerMember && out.extraGaugeCount < UI::Windows::CGUIPartyWindow::kMaxExtraGauges; ++g) {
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
// Params with 11 member boards + 33 gauges exceeds the shared 4096-byte ModuleBinder scratch buffer.
// Store Params in a trivially-destructible static render-thread instance and pass a 4-byte handle
// through the scratch slot (zero per-frame heap allocation, DLL-unload safe).
static_assert(std::is_trivially_destructible_v<UI::Windows::CGUIPartyWindow::Params>,
              "CGUIPartyWindow::Params must stay trivially destructible");
UI::Windows::CGUIPartyWindow::Params g_partyParams{};

struct ScratchHandle {
    UI::Windows::CGUIPartyWindow::Params* params;
};
static_assert(sizeof(ScratchHandle) <= 4096, "ScratchHandle must fit in module scratch buffer");

bool BinderRead(uintptr_t window, const ReadContext& ctx, void* scratch, size_t scratchSize) {
    if (!scratch || scratchSize < sizeof(ScratchHandle)) return false;
    if (!Read(window, ctx, g_partyParams)) return false;
    reinterpret_cast<ScratchHandle*>(scratch)->params = &g_partyParams;
    return true;
}

void BinderBackdrop(ImDrawList* draw, const void* scratch, ImFont*) {
    if (!scratch) return;
    const auto* handle = reinterpret_cast<const ScratchHandle*>(scratch);
    if (handle->params) {
        UI::Windows::CGUIPartyWindow::DrawBackdrop(draw, *handle->params);
    }
}

void BinderFrame(ImDrawList* draw, const void* scratch, ImFont* textFont) {
    if (!scratch) return;
    const auto* handle = reinterpret_cast<const ScratchHandle*>(scratch);
    if (handle->params) {
        UI::Windows::CGUIPartyWindow::DrawFrame(draw, *handle->params, textFont);
    }
}

const ModuleDescriptor kDescriptor{
    "CGUIPartyWindow",
    A::kVtables,
    sizeof(A::kVtables) / sizeof(A::kVtables[0]),
    &BinderRead,
    &BinderBackdrop,
    &BinderFrame,
};
}

const ModuleDescriptor& Descriptor() {
    return kDescriptor;
}

} } }
