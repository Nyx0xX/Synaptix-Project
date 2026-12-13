#include "mods/windows/CGUISelectedWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUISelectedWindows.h"
#include "addresses/RecreateWindowChrome.h"
#include <algorithm>

namespace Mods { namespace Windows { namespace CGUISelectedWindows {
namespace A = Addresses::Windows::CGUISelectedWindows;
namespace C = Addresses::RecreateWindowChrome;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUISelectedWindows::Params& out) {
    out = {};
    ChromeOptions opts{};

    if (ctx.vtableRva == A::CharWinVtableRva) {
        opts.detectButtons = false;
        opts.preserveObjectSprites = false;
        opts.maxDepth = 2;
        opts.minW = 24.0f;
        opts.minH = 4.0f;
        if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
        out.kind = UI::Windows::CGUISelectedWindows::Kind::OverheadChar;
        out.chrome.drawWindowShell = false;
        HideAlpha(ctx, window + A::CharWinBgOffset);
        const float trackW = FindGaugeTrackWidth(window, ctx, window + A::CharWinHpGaugeOffset,
                                                 (std::max)(24.0f, out.chrome.w));
        AddGauge(out.chrome, ctx, window + A::CharWinHpGaugeOffset, trackW, IM_COL32(220, 48, 68, 255));
        return true;
    }

    if (ctx.vtableRva == A::MobInfoWinVtableRva) {
        opts.detectButtons = false;
        opts.detectSlots = false;
        opts.preserveObjectSprites = true;
        opts.maxDepth = 2;
        if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
        out.kind = UI::Windows::CGUISelectedWindows::Kind::MobTarget;
        out.chrome.drawWindowShell = false;
        HideAlpha(ctx, window + A::MobInfoExtBoardOffset);
        HideAlpha(ctx, window + A::MobInfoDetailPanelOffset);
        // The fixed group-9 sprites are the native ornamental frame. Keep
        // badges and drop controls, which are separate child objects.
        for (unsigned i = 0; i < A::MobInfoOrnamentCount; ++i) {
            const uintptr_t ornament = window + A::MobInfoOrnamentBaseOffset + i * A::MobInfoOrnamentStride;
            const auto frame = Mods::Windows::Read<uint16_t>(ornament + C::TextureB);
            if (Mods::Windows::Read<uintptr_t>(ornament) == ctx.base + C::ObjectVtableRva &&
                Mods::Windows::Read<uint8_t>(ornament + 48) == 4 &&
                Mods::Windows::Read<uint16_t>(ornament + C::TextureA) == 9 &&
                frame >= 2 && frame <= 6)
                HideAlpha(ctx, ornament);
        }

        const float hpW = (std::max)(36.0f, out.chrome.w - 78.0f);
        AddGauge(out.chrome, ctx, window + A::MobInfoHpGaugeOffset, hpW, IM_COL32(220, 48, 68, 255));
        if (out.chrome.gaugeCount > 0 &&
            Mods::Windows::Read<uint8_t>(window + A::MobInfoTargetTypeOffset) == 1 &&
            out.chrome.gauges[0].ratio <= 0.001f) {
            out.chrome.gauges[0].ratio = 1.0f;
        }

        const uintptr_t sub = window + A::MobInfoSubTitleOffset;
        if (Readable(sub, C::Visible + 4) && Mods::Windows::Read<int>(sub + C::Visible) != 0) {
            UI::Windows::Rect sr{};
            if (ReadRect(sub, sr) && sr.w > 4.0f && sr.h > 4.0f) out.hasSubtitle = true;
        }
        const uintptr_t orb = window + A::MobInfoRightOrbOffset;
        out.hasRightOrb = Readable(orb, C::Visible + 4) && Mods::Windows::Read<int>(orb + C::Visible) != 0;

        float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
        WalkList(window + A::MobInfoDetailPanelOffset + C::KidsList, [&](unsigned, uintptr_t kid) {
            if (!kid || !Readable(kid, C::Visible + 4) || !Mods::Windows::Read<int>(kid + C::Visible)) return;
            if (kid < window + A::MobInfoBadgeBaseOffset) return;
            const uintptr_t offset = kid - (window + A::MobInfoBadgeBaseOffset);
            if (offset % A::MobInfoBadgeStride != 0 ||
                offset / A::MobInfoBadgeStride >= A::MobInfoBadgeCount ||
                Mods::Windows::Read<uintptr_t>(kid) != ctx.base + C::ObjectVtableRva) return;
            UI::Windows::Rect r{};
            if (!ReadRect(kid, r) || r.w > 64.0f || r.h > 48.0f) return;
            bx0 = (std::min)(bx0, r.x);
            by0 = (std::min)(by0, r.y);
            bx1 = (std::max)(bx1, r.x + r.w);
            by1 = (std::max)(by1, r.y + r.h);
        });
        if (bx1 > bx0 && by1 > by0) {
            out.hasBadges = true;
            out.badgesRect = {bx0, by0, bx1 - bx0, by1 - by0};
        }

        const uintptr_t detail = window + A::MobInfoDetailPanelOffset;
        if (Mods::Windows::Read<uintptr_t>(detail) == ctx.base + C::ContainerVtableRva &&
            Mods::Windows::Read<int>(detail + C::Visible)) {
            WalkList(detail + C::KidsList, [&](unsigned, uintptr_t kid) {
                if (out.dropCount >= static_cast<int>(A::MobInfoDropCount) || !kid ||
                    kid < window + A::MobInfoDropBaseOffset) return;
                const uintptr_t offset = kid - (window + A::MobInfoDropBaseOffset);
                if (offset % A::MobInfoDropStride != 0 ||
                    offset / A::MobInfoDropStride >= A::MobInfoDropCount ||
                    Mods::Windows::Read<uintptr_t>(kid) != ctx.base + C::ItemVtableRva ||
                    !Mods::Windows::Read<int>(kid + C::Visible)) return;
                UI::Windows::Rect rect{};
                if (ReadRect(kid, rect) && rect.w >= 8 && rect.h >= 8 &&
                    rect.w <= 64 && rect.h <= 64)
                    out.drops[out.dropCount++] = rect;
            });
        }
        return true;
    }

    if (ctx.vtableRva == A::PlayerInfoWinVtableRva) {
        opts.detectButtons = false;
        opts.detectSlots = false;
        opts.preserveObjectSprites = true;
        opts.maxDepth = 2;
        opts.minW = 24.0f;
        opts.minH = 4.0f;
        if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
        out.kind = UI::Windows::CGUISelectedWindows::Kind::OverheadPlayer;
        out.chrome.drawWindowShell = false;
        HideAlpha(ctx, window + A::PlayerInfoBarsContainerOffset);
        HideAlpha(ctx, window + A::PlayerInfoDpContainerOffset);

        // Native MAU mode detaches unused gauges without necessarily clearing
        // their visible flag. Follow the actual child lists, not stale flags.
        const auto attached = [](uintptr_t parent, uintptr_t child) {
            bool found = false;
            WalkList(parent + C::KidsList, [&](unsigned, uintptr_t kid) { if (kid == child) found = true; });
            return found;
        };
        UI::Windows::Rect dpTrack{};
        if (attached(window, window + A::PlayerInfoDpContainerOffset) &&
            attached(window + A::PlayerInfoDpContainerOffset, window + A::PlayerInfoDpGaugeOffset) &&
            ReadRect(window + A::PlayerInfoDpTrackOffset, dpTrack)) {
            HideAlpha(ctx, window + A::PlayerInfoDpTrackOffset);
            AddGauge(out.chrome, ctx, window + A::PlayerInfoDpGaugeOffset, dpTrack.w, IM_COL32(210, 224, 240, 255));
        }

        const ImU32 cols[3] = {
            IM_COL32(220, 48, 68, 255),
            IM_COL32(62, 144, 232, 255),
            IM_COL32(79, 205, 159, 255),
        };
        for (int i = 0; i < A::PlayerInfoGaugeCount; ++i) {
            const uintptr_t trObj = window + A::PlayerInfoTrackBaseOffset + A::PlayerInfoTrackStride * i;
            const uintptr_t gObj = window + A::PlayerInfoGaugeBaseOffset + A::PlayerInfoGaugeStride * i;
            if (!attached(window, window + A::PlayerInfoBarsContainerOffset) ||
                !attached(window + A::PlayerInfoBarsContainerOffset, gObj)) continue;
            UI::Windows::Rect tr{};
            const float trackW = ReadRect(trObj, tr) ? tr.w : (std::max)(36.0f, out.chrome.w - 4.0f);
            HideAlpha(ctx, trObj);
            AddGauge(out.chrome, ctx, gObj, trackW, cols[i]);
        }
        return true;
    }

    opts.detectButtons = true;
    opts.preserveObjectSprites = false;
    opts.maxDepth = 2;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;
    out.kind = UI::Windows::CGUISelectedWindows::Kind::Menu;
    out.chrome.compact = true;
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUISelectedWindows::Params, &Read,
                            &UI::Windows::CGUISelectedWindows::DrawBackdrop,
                            &UI::Windows::CGUISelectedWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUISelectedWindows",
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
