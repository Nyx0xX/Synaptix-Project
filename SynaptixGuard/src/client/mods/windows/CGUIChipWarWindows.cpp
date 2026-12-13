#include "mods/windows/CGUIChipWarWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIChipWarWindows.h"
#include <algorithm>

namespace Mods { namespace Windows { namespace CGUIChipWarWindows {
namespace A = Addresses::Windows::CGUIChipWarWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIChipWarWindows::Params& out) {
    out = {};
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    out.chrome.drawWindowShell = false;
    out.chrome.compact = true;

    if (ctx.vtableRva == A::CrystalHpVtableRva) {
        const ImU32 raceCols[3] = {
            IM_COL32(216, 154, 62, 245),
            IM_COL32(78, 178, 224, 245),
            IM_COL32(166, 98, 226, 245),
        };
        const float fb = (std::max)(40.0f, out.chrome.w - 42.0f);
        for (int i = 0; i < A::CrystalHpGaugePerGroup; ++i) {
            const uintptr_t track = window + A::CrystalHpGaugeGroupA + A::CrystalHpGaugeStride * i;
            const uintptr_t fill = window + A::CrystalHpGaugeGroupB + A::CrystalHpGaugeStride * i;
            HideAlpha(ctx, track);
            HideAlpha(ctx, fill);

            UI::Windows::Rect tr{}, fr{};
            const bool hasTr = Mods::Windows::Readable(track, 64) && ReadRect(track, tr) && tr.w > 12.0f;
            const float maxFillW = hasTr ? (std::max)(8.0f, tr.w - 8.0f) : FindGaugeTrackWidth(window, ctx, fill, fb);
            const int before = out.chrome.gaugeCount;
            AddGauge(out.chrome, ctx, fill, maxFillW, raceCols[i]);
            if (out.chrome.gaugeCount > before && hasTr) {
                out.chrome.gauges[before].rect = {tr.x + 1.0f, tr.y + 1.0f, tr.w - 2.0f, (std::max)(6.0f, tr.h - 2.0f)};
            } else if (out.chrome.gaugeCount == before && hasTr && out.chrome.gaugeCount < 8) {
                const bool hasFr = Mods::Windows::Readable(fill, 64) && ReadRect(fill, fr);
                const float ratio = (hasFr && maxFillW > 0.0f) ? (std::min)(1.0f, (std::max)(0.0f, fr.w / maxFillW)) : 0.0f;
                out.chrome.gaugeColors[before] = raceCols[i];
                out.chrome.gauges[out.chrome.gaugeCount++] = {{tr.x + 1.0f, tr.y + 1.0f, tr.w - 2.0f, (std::max)(6.0f, tr.h - 2.0f)}, ratio, true};
            }
        }
    } else if (ctx.vtableRva == A::TimeBarVtableRva) {
        const uintptr_t tg = window + A::TimeBarGaugeOffset;
        const float fb = (std::max)(40.0f, out.chrome.w - 16.0f);
        const float trackW = FindGaugeTrackWidth(window, ctx, tg, fb);
        const int before = out.chrome.gaugeCount;
        AddGauge(out.chrome, ctx, tg, trackW, IM_COL32(214, 174, 72, 245));
        if (out.chrome.gaugeCount > before) {
            auto& g = out.chrome.gauges[before];
            g.rect.w = trackW;
            if (Mods::Windows::Readable(window + A::TimeBarElapsedOffset, 4) &&
                Mods::Windows::Readable(window + A::TimeBarDurationOffset, 4)) {
                const float dur = Mods::Windows::Read<float>(window + A::TimeBarDurationOffset);
                const float elp = Mods::Windows::Read<float>(window + A::TimeBarElapsedOffset);
                if (dur > 0.0f) {
                    g.ratio = (std::min)(1.0f, (std::max)(0.0f, elp / dur));
                }
            }
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIChipWarWindows::Params, &Read,
                            &UI::Windows::CGUIChipWarWindows::DrawBackdrop,
                            &UI::Windows::CGUIChipWarWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIChipWarWindows",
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
