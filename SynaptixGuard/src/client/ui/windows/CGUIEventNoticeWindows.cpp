#include "ui/windows/CGUIEventNoticeWindows.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cstdio>

namespace UI { namespace Windows { namespace CGUIEventNoticeWindows {

Rect EventPanelBounds(const Params& p) {
    if (p.itemCount <= 0) return {};
    float top = p.itemHitboxes[0].y, bottom = top + p.itemHitboxes[0].h;
    float right = p.itemHitboxes[0].x + p.itemHitboxes[0].w;
    for (int i = 1; i < p.itemCount; ++i) {
        const auto& r = p.itemHitboxes[i];
        top = (std::min)(top, r.y); bottom = (std::max)(bottom, r.y + r.h);
        right = (std::max)(right, r.x + r.w);
    }
    for (int i = 0; i < p.pageButtonCount; ++i) {
        const auto& r = p.pageButtons[i].rect;
        top = (std::min)(top, r.y); bottom = (std::max)(bottom, r.y + r.h);
        right = (std::max)(right, r.x + r.w);
    }
    right += 4.0f;
    const float width = (std::max)(260.0f, p.hasInfo ? p.info.w + 52.0f : 260.0f);
    const float left = (std::max)(2.0f, right - width);
    if (p.hasInfo) bottom = (std::max)(bottom, p.info.y + p.info.h);
    return {left, (std::max)(2.0f, top - 27.0f), right - left, bottom - (std::max)(2.0f, top - 27.0f) + 5.0f};
}

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (p.notice) {
        if (!d || !p.chrome.shown) return;
        const auto& c = p.chrome;
        d->AddRectFilled({c.x,c.y},{c.x+c.w,c.y+c.h},Ether::Ink900(0.86f),3);
        return;
    }
    if (p.event) {
        if (!d || !p.chrome.shown) return;
        const Rect panel = EventPanelBounds(p);
        if (panel.w > 0 && panel.h > 0) {
            const float right = panel.x + panel.w, bottom = panel.y + panel.h;
            d->AddRectFilled({panel.x+2,panel.y+3},{right+2,bottom+3},Ether::Ink900(0.45f),3);
            d->AddRectFilled({panel.x,panel.y},{right,bottom},Ether::Ink900(0.94f),3);
            d->AddRectFilled({panel.x+1,panel.y+1},{right-1,panel.y+24},Ether::Ink600(0.62f),2);
            d->AddRect({panel.x+0.5f,panel.y+0.5f},{right-0.5f,bottom-0.5f},Ether::Frost600(0.8f),3);
            d->AddLine({panel.x+6,panel.y+1},{right-6,panel.y+1},Ether::Gold(0.8f));
            d->AddLine({panel.x+8,panel.y+25},{right-8,panel.y+25},Ether::Frost600(0.45f));
            ImFont* font = ImGui::GetFont();
            d->AddText(font,11,{panel.x+10,panel.y+7},Ether::Frost100(0.98f),"NOTIFICATIONS");
            char count[24] = {};
            snprintf(count, sizeof(count), "%d pending", p.totalCount);
            const ImVec2 size = font->CalcTextSizeA(10.0f, 200.0f, 0.0f, count);
            d->AddText(font,10,{right-size.x-9,panel.y+8},Ether::Gold(0.9f),count);
            for (int i = 0; i < p.itemCount; ++i) {
                const auto& hit = p.itemHitboxes[i];
                const float y = hit.y;
                d->AddRectFilled({panel.x+6,y+2},{right-5,y+hit.h-2},Ether::Ink800(0.7f),2);
                char label[32] = {};
                snprintf(label, sizeof(label), "Notification %d", p.firstIndex + static_cast<int>(p.itemOrdinals[i]) + 1);
                d->AddText(font,11,{panel.x+12,y+7},Ether::Frost100(0.95f),label);
                d->AddText(font,10,{panel.x+12,y+22},Ether::Frost400(0.85f),"Select icon to view details");
            }
        }
        for (int i = 0; i < p.itemCount; ++i) {
            const auto& r = p.items[i];
            d->AddRectFilled({r.x-2, r.y-2}, {r.x+r.w+2, r.y+r.h+2}, Ether::Ink900(0.9f), 3);
        }
        for (int i = 0; i < p.buttonCount; ++i) DrawButtonPlate(d, p.buttons[i], false);
        return;
    }
    DrawStandardBackdrop(d, p.chrome);
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (p.notice) {
        if (!d || !p.chrome.shown) return;
        const auto& c = p.chrome;
        d->AddRect({c.x+0.5f,c.y+0.5f},{c.x+c.w-0.5f,c.y+c.h-0.5f},Ether::Frost600(0.8f),3);
        d->AddLine({c.x+4,c.y+1},{c.x+c.w-4,c.y+1},Ether::Gold(0.75f));
        if (p.hasNoticeIcon) {
            const auto& icon = p.noticeIcon;
            d->AddRect({icon.x-1,icon.y-1},{icon.x+icon.w+1,icon.y+icon.h+1},Ether::Gold(0.6f),2);
        }
        if (p.noticeClose.rect.w > 0) DrawButtonPlate(d, p.noticeClose, true);
        return;
    }
    if (p.event) {
        if (!d || !p.chrome.shown) return;
        for (int i = 0; i < p.itemCount; ++i) {
            const auto& r = p.items[i];
            d->AddRect({r.x-1.5f, r.y-1.5f}, {r.x+r.w+1.5f, r.y+r.h+1.5f}, Ether::Frost600(0.8f), 3);
        }
        if (p.hasInfo) {
            const auto& r = p.info;
            d->AddRect({r.x+0.5f, r.y+0.5f}, {r.x+r.w-0.5f, r.y+r.h-0.5f}, Ether::Frost600(0.9f), 3);
            d->AddLine({r.x+5, r.y+1}, {r.x+r.w-5, r.y+1}, Ether::Gold(0.8f));
        }
        for (int i = 0; i < p.pageButtonCount; ++i) DrawButtonPlate(d, p.pageButtons[i], true);
        for (int i = 0; i < p.buttonCount; ++i) DrawButtonPlate(d, p.buttons[i], true);
        return;
    }
    DrawStandardFrame(d, p.chrome, font);
}

} } }
