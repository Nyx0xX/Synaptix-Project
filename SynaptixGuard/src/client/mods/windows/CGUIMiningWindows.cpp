#include "mods/windows/CGUIMiningWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIMiningWindows.h"

namespace Mods { namespace Windows { namespace CGUIMiningWindows {
namespace A = Addresses::Windows::CGUIMiningWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIMiningWindows::Params& out) {
    out = {};
    const bool isManual = (ctx.vtableRva == A::MiningVtableRva);
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = !isManual;
    opts.preserveObjectSprites = isManual;
    opts.hideButtonArt = !isManual;
    opts.hideIconButtonArt = false;
    opts.maxDepth = isManual ? 3 : 5;
    if (!ReadStandardChrome(window, ctx, out.chrome, opts)) return false;

    if (isManual) {
        out.chrome.compact = true;
        out.chrome.hasTitle = false;
        return true;
    }

    const uintptr_t invPage = window + 5188;
    if (!Mods::Windows::Readable(invPage, 960) ||
        !Mods::Windows::Read<int>(invPage + Addresses::RecreateWindowChrome::Visible)) {
        return true;
    }

    auto hasSlotNear = [&](const UI::Windows::Rect& sr) {
        for (int i = 0; i < out.chrome.slotCount; ++i) {
            const auto& r = out.chrome.slots[i].rect;
            if (std::abs(r.x - sr.x) <= 2.0f && std::abs(r.y - sr.y) <= 2.0f) return true;
        }
        for (int i = 0; i < out.extraSlotCount; ++i) {
            const auto& r = out.extraSlots[i].rect;
            if (std::abs(r.x - sr.x) <= 2.0f && std::abs(r.y - sr.y) <= 2.0f) return true;
        }
        return false;
    };

    for (int j = 0; j < 2; ++j) {
        const uintptr_t subCont = invPage + 704 + 128 * j;
        if (!Mods::Windows::Readable(subCont, 64) ||
            !Mods::Windows::Read<int>(subCont + Addresses::RecreateWindowChrome::Visible)) {
            continue;
        }
        for (int k = 0; k < 40; ++k) {
            const uintptr_t item = invPage + 960 + static_cast<uintptr_t>(40 * j + k) * 1092;
            if (!Mods::Windows::Readable(item, 96) ||
                !Mods::Windows::Read<int>(item + Addresses::RecreateWindowChrome::Visible)) {
                continue;
            }
            UI::Windows::Rect sr{};
            if (!ReadRect(item, sr) || hasSlotNear(sr)) continue;

            UI::Windows::Slot sl{};
            sl.rect = sr;
            sl.occupied = Mods::Windows::Read<int>(item + 92) != -1;
            sl.hover = ctx.cursorValid && ctx.cursorX >= sr.x && ctx.cursorX < sr.x + sr.w &&
                       ctx.cursorY >= sr.y && ctx.cursorY < sr.y + sr.h;
            if (out.chrome.slotCount < 48) {
                out.chrome.slots[out.chrome.slotCount++] = sl;
            } else if (out.extraSlotCount < 36) {
                out.extraSlots[out.extraSlotCount++] = sl;
            }
        }
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIMiningWindows::Params, &Read,
                            &UI::Windows::CGUIMiningWindows::DrawBackdrop,
                            &UI::Windows::CGUIMiningWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIMiningWindows",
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
