#include "ui/windows/CGUIPartyWindow.h"
#include "ui/EtherKit.h"

namespace UI { namespace Windows { namespace CGUIPartyWindow {
namespace {
void DrawPartyGauge(ImDrawList* d, const Gauge& gauge, ImU32 color, bool frame) {
    const auto& r = gauge.rect;
    if (!gauge.valid || r.w <= 4 || r.h <= 2) return;
    if (frame) {
        d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},Ether::Frost600(0.65f),1);
        return;
    }
    d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},Ether::Ink900(0.94f),1);
    const float width = (r.w-2) * Ether::Clamp01(gauge.ratio);
    if (width <= 0) return;
    const ImU32 low = Ether::Mix(color, Ether::Ink900(1), 0.30f);
    Ether::Quad(d,{r.x+1,r.y+1},{r.x+1+width,r.y+1},{r.x+1+width,r.y+r.h-1},{r.x+1,r.y+r.h-1},
                color,color,low,low);
    if (width >= 3) d->AddLine({r.x+1,r.y+1},{r.x+width,r.y+1},Ether::Frost100(0.35f));
}

void DrawMemberCardBackdrop(ImDrawList* d, const Rect& r) {
    if (r.w <= 8 || r.h <= 8) return;
    d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},Ether::Ink800(0.78f),2);
    d->AddRectFilled({r.x+1,r.y+1},{r.x+r.w-1,r.y+16},Ether::Ink600(0.40f),2);
    d->AddLine({r.x+1,r.y+2},{r.x+1,r.y+r.h-2},Ether::Gold(0.65f));
}

void DrawMemberCardFrame(ImDrawList* d, const Rect& r) {
    if (r.w > 8 && r.h > 8) {
        d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},Ether::Frost600(0.48f),2);
    }
}
}

void DrawBackdrop(ImDrawList* d, const Params& p) {
    if (!d || !p.chrome.shown) return;
    const auto& c = p.chrome;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    if (c.drawWindowShell && c.w > 8 && c.h > 8) {
        d->AddRectFilled({c.x+2,c.y+3},{c.x+c.w+3,c.y+c.h+4},Ether::Ink900(0.40f),3);
        d->AddRectFilled({c.x,c.y},{c.x+c.w,c.y+c.h},Ether::Ink900(0.88f),3);
        d->AddRectFilled({c.x+1,c.y+1},{c.x+c.w-1,c.y+20},Ether::Ink600(0.58f),2);
        d->AddLine({c.x+6,c.y+20},{c.x+c.w-6,c.y+20},Ether::Gold(0.36f));
    }
    auto standard = c;
    standard.drawWindowShell = false;
    if (p.memberBoardCount <= 0) {
        standard.boardCount = p.memberStart;
    }
    DrawStandardBackdrop(d, standard);
    if (p.memberBoardCount > 0) {
        const int count = p.memberBoardCount < kMaxMembers ? p.memberBoardCount : kMaxMembers;
        for (int i = 0; i < count; ++i) {
            DrawMemberCardBackdrop(d, p.memberBoards[i]);
        }
    } else {
        for (int i = 0; i < p.memberCount && (p.memberStart + i) < 16; ++i) {
            DrawMemberCardBackdrop(d, p.chrome.boards[p.memberStart + i]);
        }
    }
    const int gaugeCount = p.extraGaugeCount < kMaxExtraGauges ? p.extraGaugeCount : kMaxExtraGauges;
    for (int i = 0; i < gaugeCount; ++i) {
        DrawPartyGauge(d, p.extraGauges[i], p.extraGaugeColors[i], false);
    }
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    if (!d || !p.chrome.shown) return;
    const auto& c = p.chrome;
    if (c.drawWindowShell && c.w > 8 && c.h > 8) {
        d->AddRect({c.x+0.5f,c.y+0.5f},{c.x+c.w-0.5f,c.y+c.h-0.5f},Ether::Frost600(0.82f),2);
        d->AddLine({c.x+6,c.y+1},{c.x+c.w-6,c.y+1},Ether::Gold(0.70f));
    }
    auto standard = c;
    standard.drawWindowShell = false;
    if (p.memberBoardCount <= 0) {
        standard.boardCount = p.memberStart;
    }
    DrawStandardFrame(d, standard, font);
    if (p.memberBoardCount > 0) {
        const int count = p.memberBoardCount < kMaxMembers ? p.memberBoardCount : kMaxMembers;
        for (int i = 0; i < count; ++i) {
            DrawMemberCardFrame(d, p.memberBoards[i]);
        }
    } else {
        for (int i = 0; i < p.memberCount && (p.memberStart + i) < 16; ++i) {
            DrawMemberCardFrame(d, p.chrome.boards[p.memberStart + i]);
        }
    }
    const int gaugeCount = p.extraGaugeCount < kMaxExtraGauges ? p.extraGaugeCount : kMaxExtraGauges;
    for (int i = 0; i < gaugeCount; ++i) {
        DrawPartyGauge(d, p.extraGauges[i], p.extraGaugeColors[i], true);
    }
}

} } }
