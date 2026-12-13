#include "mods/windows/CGUIMiniMapWindow.h"
#include "mods/windows/WindowReaderHelpers.h"
#include "addresses/windows/CGUIMiniMapWindow.h"

namespace Mods { namespace Windows { namespace CGUIMiniMapWindow {
namespace A = Addresses::Windows::CGUIMiniMapWindow;

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIMiniMapWindow::Params& out) {
    out = {};
    UI::Windows::Rect wrect{};
    if (!ReadRect(window, wrect) || wrect.w < 64.0f || wrect.h < 64.0f) return false;

    bool hasWorldMap = false;
    bool hasHeader = false;
    bool hasMapCanvas = false;
    bool hasScrollbar = false;
    WalkList(window + Addresses::RecreateWindowChrome::KidsList, [&](unsigned, uintptr_t kid) {
        if (!kid) return;
        if (kid == window + A::WorldMapOffset) hasWorldMap = true;
        else if (kid == window + A::HeaderOffset) hasHeader = true;
        else if (kid == window + A::MapCanvasOffset) hasMapCanvas = true;
        else if (kid == window + A::ScrollbarOffset) hasScrollbar = true;
    });
    if (hasWorldMap) return false;

    out.chrome.x = wrect.x;
    out.chrome.y = wrect.y;
    out.chrome.w = wrect.w;
    out.chrome.h = wrect.h;
    out.chrome.time = ctx.time;
    out.chrome.shown = true;
    out.chrome.drawWindowShell = false;
    out.chrome.compact = false;

    const uintptr_t hdr = window + A::HeaderOffset;
    UI::Windows::Rect hr{};
    if ((hasHeader || (Mods::Windows::Readable(hdr, 64) && Mods::Windows::Read<int>(hdr + Addresses::RecreateWindowChrome::Visible))) &&
        Mods::Windows::Readable(hdr, 64) && Mods::Windows::Read<int>(hdr + Addresses::RecreateWindowChrome::Visible) &&
        ReadRect(hdr, hr) && hr.w > 24.0f && hr.h >= 14.0f) {
        out.chrome.hasTitle = true;
        out.chrome.title = hr;
        HideAlpha(ctx, hdr);
    }

    const uintptr_t cbPtr = window + A::CloseButtonOffset;
    if (Mods::Windows::Readable(cbPtr, 64)) {
        UI::Windows::Button cb{};
        ReadButton(ctx, cbPtr, cb, true);
        if (cb.rect.w > 4.0f && cb.rect.h > 4.0f) {
            out.chrome.hasClose = true;
            out.chrome.close = cb.rect;
            out.chrome.closeHover = cb.hover;
            out.chrome.closePressed = cb.pressed;
            out.chrome.closeDisabled = cb.disabled;
        }
    }

    const uintptr_t wbPtr = window + A::WorldMapButtonOffset;
    if (Mods::Windows::Readable(wbPtr, 64) && out.chrome.buttonCount < 24) {
        UI::Windows::Button wb{};
        ReadButton(ctx, wbPtr, wb, false);
        if (wb.rect.w > 4.0f && wb.rect.h > 4.0f) {
            out.chrome.buttons[out.chrome.buttonCount++] = wb;
        }
    }

    const uintptr_t gridObj = window + A::GridObjectOffset;
    UI::Windows::Rect gr{};
    if (Mods::Windows::Readable(gridObj, 64) &&
        Mods::Windows::Read<int>(gridObj + Addresses::RecreateWindowChrome::Visible) &&
        ReadRect(gridObj, gr) && gr.w > 0.0f && gr.w <= 22.0f && gr.h > 0.0f && gr.h <= 22.0f &&
        out.chrome.checkCount < 20) {
        HideAlpha(ctx, gridObj);
        UI::Windows::Check ck{};
        ck.rect = gr;
        ck.checked = Mods::Windows::Readable(window + A::GridStateOffset, 4) &&
                     Mods::Windows::Read<int>(window + A::GridStateOffset) != 0;
        ck.radio = false;
        ck.hover = ctx.cursorValid && ctx.cursorX >= gr.x && ctx.cursorX < gr.x + gr.w &&
                   ctx.cursorY >= gr.y && ctx.cursorY < gr.y + gr.h;
        out.chrome.checks[out.chrome.checkCount++] = ck;
    }

    if (hasMapCanvas) {
        for (int i = 0; i < A::ZoomButtonCount && out.chrome.buttonCount < 24; ++i) {
            const uintptr_t zbPtr = window + A::ZoomButtonOffset + A::ZoomButtonStride * i;
            if (!Mods::Windows::Readable(zbPtr, 64)) continue;
            UI::Windows::Button zb{};
            ReadButton(ctx, zbPtr, zb, false);
            if (zb.rect.w > 4.0f && zb.rect.h > 4.0f) {
                out.chrome.buttons[out.chrome.buttonCount++] = zb;
            }
        }
    }

    if (hasScrollbar && out.chrome.scrollCount < 4) {
        UI::Windows::Scrollbar sb{};
        if (ReadScrollbar(ctx, window + A::ScrollbarOffset, sb)) {
            out.chrome.scrolls[out.chrome.scrollCount++] = sb;
        }
    }

    const float hdrBot = out.chrome.hasTitle ? (out.chrome.title.y + out.chrome.title.h) : (out.chrome.y + 25.0f);
    const float vpW = out.chrome.w - 2.0f;
    const float vpH = (out.chrome.y + out.chrome.h) - hdrBot - 1.0f;
    if (vpW > 16.0f && vpH > 16.0f) {
        out.hasViewport = true;
        out.viewport = {out.chrome.x + 1.0f, hdrBot, vpW, vpH};
    }
    return true;
}

namespace {
using Binder = ModuleBinder<UI::Windows::CGUIMiniMapWindow::Params, &Read,
                            &UI::Windows::CGUIMiniMapWindow::DrawBackdrop,
                            &UI::Windows::CGUIMiniMapWindow::DrawFrame>;
const ModuleDescriptor kDescriptor{
    "CGUIMiniMapWindow",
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
