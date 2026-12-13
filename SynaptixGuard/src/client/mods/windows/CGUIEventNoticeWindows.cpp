#include "mods/windows/CGUIEventNoticeWindows.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIEventNoticeWindows.h"
#include "addresses/RecreateWindowChrome.h"
#include <algorithm>

namespace Mods { namespace Windows { namespace CGUIEventNoticeWindows {
namespace A = Addresses::Windows::CGUIEventNoticeWindows;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIEventNoticeWindows::Params& out) {
    out = {};
    if (ctx.vtableRva == A::EventVtableRva) {
        namespace C = Addresses::RecreateWindowChrome;
        if (!Readable(window, A::EventQueueSize + sizeof(int))) return false;
        UI::Windows::Rect root{};
        if (!ReadRect(window, root) || root.w < 20 || root.w > 96 || root.h > 200) return false;
        out.chrome.x = root.x; out.chrome.y = root.y; out.chrome.w = root.w; out.chrome.h = root.h;
        out.chrome.shown = true; out.event = true;
        out.totalCount = Mods::Windows::Read<int>(window + A::EventQueueSize);
        out.firstIndex = Mods::Windows::Read<int>(window + A::EventQueueSize + 4);
        if (out.totalCount < 0 || out.totalCount > 1000 || out.firstIndex < 0 ||
            out.firstIndex > out.totalCount) return false;
        for (unsigned i = 0; i < A::EventItemCount; ++i) {
            const uintptr_t item = window + A::EventItems + i * A::EventItemStride;
            if (i >= static_cast<unsigned>(out.totalCount - out.firstIndex)) continue;
            bool attached = false;
            WalkList(window + C::KidsList, [&](unsigned, uintptr_t child) { if (child == item) attached = true; });
            if (!attached) continue;
            UI::Windows::Rect rect{};
            if (Mods::Windows::Read<uintptr_t>(item) == ctx.base + C::ObjectVtableRva &&
                Mods::Windows::Read<int>(item + C::Visible) && ReadRect(item, rect) &&
                rect.w >= 8 && rect.w <= 80 && rect.h >= 8 && rect.h <= 80) {
                const float size = (std::min)(22.0f, (std::min)(rect.w, rect.h));
                const int px = static_cast<int>(rect.x + (rect.w - size) * 0.5f);
                const int py = static_cast<int>(rect.y + (rect.h - size) * 0.5f);
                out.itemOrdinals[out.itemCount] = i;
                out.itemHitboxes[out.itemCount] = rect;
                out.items[out.itemCount++] = {static_cast<float>(px), static_cast<float>(py), size, size};
                // Change the painted rectangle only during the native draw.
                // The original 45px hit area and event animations are restored immediately.
                if (ctx.addIntOverride) {
                    ctx.addIntOverride(item + C::X, px);
                    ctx.addIntOverride(item + C::Y, py);
                    ctx.addIntOverride(item + C::W, static_cast<int>(size));
                    ctx.addIntOverride(item + C::H, static_cast<int>(size));
                }
            }
        }
        for (const uintptr_t offset : {A::EventPageUp, A::EventPageDown}) {
            const uintptr_t button = window + offset;
            if (Mods::Windows::Read<uintptr_t>(button) != ctx.base + C::ButtonVtableRva ||
                !Mods::Windows::Read<int>(button + C::Visible)) continue;
            bool attached = false;
            WalkList(window + C::KidsList, [&](unsigned, uintptr_t child) { if (child == button) attached = true; });
            if (!attached) continue;
            UI::Windows::Button visual{};
            ReadButton(ctx, button, visual, false);
            if (visual.rect.w > 0 && visual.rect.h > 0)
                out.pageButtons[out.pageButtonCount++] = visual;
        }
        const uintptr_t info = window + A::EventInfo;
        if (Mods::Windows::Read<uintptr_t>(info) == ctx.base + C::ContainerVtableRva &&
            Mods::Windows::Read<int>(info + C::Visible) && ReadRect(info, out.info) &&
            out.info.w >= 60 && out.info.w <= 1000 && out.info.h >= 20 && out.info.h <= 400) {
            out.hasInfo = true;
            if (ctx.addColorOverride) ctx.addColorOverride(info + C::Color, 0xEE101A2B);
            for (const uintptr_t offset : {A::EventAccept, A::EventDecline}) {
                const uintptr_t button = window + offset;
                if (Mods::Windows::Read<uintptr_t>(button) != ctx.base + C::ButtonExVtableRva ||
                    !Mods::Windows::Read<int>(button + C::Visible)) continue;
                bool attached = false;
                WalkList(info + C::KidsList, [&](unsigned, uintptr_t child) { if (child == button) attached = true; });
                if (!attached) continue;
                UI::Windows::Button visual{};
                ReadButton(ctx, button, visual, false);
                if (visual.rect.w > 0 && visual.rect.h > 0) out.buttons[out.buttonCount++] = visual;
            }
        }
        return true;
    }
    if (ctx.vtableRva == A::NoticeVtableRva) {
        namespace C = Addresses::RecreateWindowChrome;
        UI::Windows::Rect root{};
        if (!ReadRect(window, root) || root.w < 80 || root.w > 1024 ||
            root.h < 16 || root.h > 240) return false;
        const uintptr_t background = window + A::NoticeBackground;
        if (Mods::Windows::Read<uintptr_t>(background) != ctx.base + C::BackgroundVtableRva) return false;
        out.chrome.x = root.x; out.chrome.y = root.y; out.chrome.w = root.w; out.chrome.h = root.h;
        out.chrome.shown = true; out.notice = true;
        if (ctx.addColorOverride) {
            ctx.addColorOverride(background + C::Color, 0xD0101A2B);
            ctx.addColorOverride(background + 136, 0xB05A7390);
        }
        const uintptr_t icon = window + A::NoticeIcon;
        if (Mods::Windows::Read<uintptr_t>(icon) == ctx.base + C::ObjectVtableRva &&
            Mods::Windows::Read<int>(icon + C::Visible) && ReadRect(icon, out.noticeIcon))
            out.hasNoticeIcon = true;
        const uintptr_t close = window + A::NoticeClose;
        if (Mods::Windows::Read<uintptr_t>(close) == ctx.base + C::ButtonVtableRva)
            ReadButton(ctx, close, out.noticeClose, false);
        return true;
    }
    ChromeOptions opts{};
    opts.detectButtons = true;
    opts.detectSlots = false;
    opts.preserveObjectSprites = true;
    opts.hideIconButtonArt = false;
    opts.maxDepth = 3;
    return ReadStandardChrome(window, ctx, out.chrome, opts);
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIEventNoticeWindows::Params, &Read,
                            &UI::Windows::CGUIEventNoticeWindows::DrawBackdrop,
                            &UI::Windows::CGUIEventNoticeWindows::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIEventNoticeWindows",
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
