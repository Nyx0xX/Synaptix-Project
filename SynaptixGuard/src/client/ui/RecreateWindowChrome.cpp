#include "ui/RecreateWindowChrome.h"
#include "ui/EtherKit.h"
#include "ui/windows/ChromePrimitives.h"
#include <cfloat>
#include <cstdio>
#include <cmath>
#include <algorithm>

namespace UI { namespace RecreateWindowChrome {
namespace {
namespace E = UI::Ether;
ImFont* textFont = nullptr;
constexpr float IndexSize = 10.0f;
constexpr ImU32 Palette[] = {
    IM_COL32(255, 96, 96, 235), IM_COL32(255, 176, 64, 235), IM_COL32(236, 228, 72, 235), IM_COL32(96, 220, 112, 235),
    IM_COL32(72, 208, 232, 235), IM_COL32(120, 140, 255, 235), IM_COL32(200, 112, 255, 235), IM_COL32(255, 120, 200, 235)};
void DrawOre(ImDrawList* d,const ChromeParams& p,bool foreground) {
    if(!p.ore.shown)return;
    const float x=p.x,y=p.y,w=p.w,h=p.h;
    if(!foreground) {
        E::Quad(d,{x,y},{x+w,y},{x+w,y+h},{x,y+h},E::Ink800(.97f),E::Ink800(.97f),E::Ink900(.98f),E::Ink900(.98f));
        return;
    }
    d->AddRect({x+.5f,y+.5f},{x+w-.5f,y+h-.5f},E::Frost600(.8f),2);
    d->AddLine({x+8,y+19},{x+w-8,y+19},E::GoldHigh(.45f),1);
    if(!textFont)return;
    d->PushClipRect({x+3,y+2},{x+w-3,y+h-2},true);
    d->AddText(textFont,10,{x+8,y+5},E::GoldHigh(1),"ORE REMAINING");
    const float rowY[2]={y+24,y+48};const char* labels[2]={"Ore remaining","Next monthly ore"};
    const unsigned values[2]={p.ore.percent,p.ore.monsters};const float maximum[2]={100.f,10.f};
    for(int i=0;i<2;++i){char value[16];if(i==0)snprintf(value,sizeof(value),"%u%%",values[i]);else snprintf(value,sizeof(value),"%u / 10",values[i]);
        const ImVec2 size=textFont->CalcTextSizeA(10,FLT_MAX,0,value);
        d->AddText(textFont,10,{x+8,rowY[i]},E::Frost200(1),labels[i]);
        d->AddText(textFont,10,{x+w-8-size.x,rowY[i]},E::Frost200(1),value);
        const float tx=x+8,tw=w-16,ty=rowY[i]+12;
        d->AddRectFilled({tx,ty},{tx+tw,ty+5},E::Ink900(1),1);
        const float ratio=(std::min)(1.0f,values[i]/maximum[i]);
        if(ratio>0)d->AddRectFilled({tx+1,ty+1},{tx+1+(tw-2)*ratio,ty+4},i==0?IM_COL32(81,206,142,255):IM_COL32(220,165,72,255),1);
    }
    d->PopClipRect();
}

void DrawEtherBoardBox(ImDrawList* d, const ChromeParams::Well& b, bool foreground) {
    UI::Windows::DrawBoardBox(d, b.x, b.y, b.w, b.h, foreground);
}

void DrawEtherOutlinePanel(ImDrawList* d, float x0, float y0, float x1, float y1,
                           float hdrH, float ftrH, bool foreground) {
    UI::Windows::DrawOutlinePanel(d, x0, y0, x1, y1, hdrH, ftrH, foreground);
}

void DrawEtherCloseChip(ImDrawList* d, const ChromeParams& p) {
    if (!p.hasClose) return;
    UI::Windows::DrawCloseChip(d, p.closeX, p.closeY, p.closeW, p.closeH,
                               p.closeHover, p.closePressed, p.closeDisabled);
}
}

void BindFonts(ImFont* text) { textFont = text; }
ImFont* TextFont() { return textFont; }
void Prewarm() {
    if (textFont) for (float size : {9.0f, 10.0f, 11.0f})
        textFont->CalcTextSizeA(size, FLT_MAX, 0, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz .%/-?");
}

void DrawSurvey(ImDrawList* d, const SurveyParams& p) {
    // Window rectangle: one white outline, so the live rectangle is visible even where the native art is transparent.
    d->AddRect(ImVec2(p.x, p.y), ImVec2(p.x + p.w, p.y + p.h), IM_COL32(255, 255, 255, 220), 0.0f, 0, 1.0f);
    for (int i = 0; i < p.count; ++i) {
        const SurveyBox& b = p.boxes[i];
        const ImU32 color = Palette[b.index % (sizeof(Palette) / sizeof(Palette[0]))];
        d->AddRect(ImVec2(b.x + 0.5f, b.y + 0.5f), ImVec2(b.x + b.w - 0.5f, b.y + b.h - 0.5f), color, 0.0f, 0, b.container ? 2.0f : 1.0f);
        if (!textFont) continue;
        char number[8]; snprintf(number, sizeof(number), "%d", b.index);
        const ImVec2 at(b.x + 2.0f, b.y + 1.0f);
        d->AddText(textFont, IndexSize, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 230), number);
        d->AddText(textFont, IndexSize, at, color, number);
    }
}

void DrawBackdrop(ImDrawList* d, const ChromeParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    if(p.radar.shown){DrawRadar(d,p,false);return;}
    if(p.ore.shown){DrawOre(d,p,false);return;}
    if(p.mobControl.shown){DrawMobControl(d,p,false);return;}
    if(p.progress.shown){DrawQuestProgress(d,p,false);return;}
    if(p.chat.shown){DrawChat(d,p,false);return;}
    if(p.dialog.shown){DrawDialog(d,p,false);return;}
    if(p.combineResult.shown){DrawCombineResult(d,p,false);return;}
    if(p.briefing.shown){DrawBriefing(d,p,false);return;}
    if(p.questReward.shown){DrawQuestReward(d,p,false);return;}
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    if(p.contentOnly) {
        // Equipment is a child of Inventory: a nearly opaque second layer
        // would erase the transparency of the parent panel.
        E::Quad(d,{x0,y0},{x1,y0},{x1,y1},{x0,y1},E::Ink800(0.06f),E::Ink800(0.06f),E::Ink900(0.08f),E::Ink900(0.08f));
        DrawInventorySlots(d,p,false);return;
    }
    // Soft drop shadow outside the rectangle (the window is drawn above what lies under it, so this stays in its own z-order).
    const float sh = 7.0f; const ImU32 s0 = E::Ink900(0.0f), s1 = E::Ink900(0.38f);
    E::Quad(d, {x0 - sh, y0}, {x0, y0}, {x0, y1}, {x0 - sh, y1}, s0, s1, s1, s0);
    E::Quad(d, {x1, y0}, {x1 + sh, y0}, {x1 + sh, y1}, {x1, y1}, s1, s0, s0, s1);
    E::Quad(d, {x0, y1}, {x1, y1}, {x1, y1 + sh}, {x0, y1 + sh}, s1, s1, s0, s0);
    E::Quad(d, {x0, y0 - sh}, {x1, y0 - sh}, {x1, y0}, {x0, y0}, s0, s0, s1, s1);
    if (p.combine.shown || p.upgrade.shown) {
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, E::Ink800(0.95f), E::Ink800(0.95f), E::Ink900(0.98f), E::Ink900(0.98f));
    } else {
        // Panel: deep ink with a violet haze under the title and a faint cool foot.
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, E::Ink800(0.84f), E::Ink800(0.84f), E::Ink900(0.87f), E::Ink900(0.87f));
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y0 + 70}, {x0, y0 + 70}, E::Violet(0.06f), E::Violet(0.06f), E::Violet(0.0f), E::Violet(0.0f));
        E::Quad(d, {x0, y1 - 40}, {x1, y1 - 40}, {x1, y1}, {x0, y1}, E::Grade(0.0f), E::Grade(0.0f), E::Grade(0.12f), E::Grade(0.12f));
    }
    // Title bar over the native strip rectangle.
    const float tx0 = p.titleX, ty0 = p.titleY, tx1 = p.titleX + p.titleW, ty1 = p.titleY + p.titleH;
    E::Quad(d, {tx0, ty0}, {tx1, ty0}, {tx1, ty1}, {tx0, ty1}, E::Ink600(0.98f), E::Ink600(0.98f), E::Ink800(0.98f), E::Ink800(0.98f));
    E::Hairline(d, tx0, tx1, ty0, 1, E::Frost100(0.20f), E::Frost100(0.06f));
    E::Hairline(d, tx0, tx1, ty1 - 1, 1, E::Gold(0.70f), E::Gold(0.08f));
    // Light sweep across the bar, one pass every ~9 s.
    const float cycle = E::Wrap(p.time, 9.0f) / 1.6f;
    if (cycle < 1.0f) {
        const float cx = tx0 - 40 + (p.titleW + 80) * E::Smooth(cycle), band = 28;
        const float a0 = (std::max)(tx0, cx - band), a1 = (std::min)(tx1, cx + band);
        if (a1 > a0) E::Quad(d, {a0, ty0 + 1}, {a1, ty0 + 1}, {a1, ty1 - 1}, {a0, ty1 - 1}, E::Frost100(0.0f), E::Frost100(0.10f), E::Frost100(0.10f), E::Frost100(0.0f));
    }
    if(p.inventoryCurrency.shown) {
        const auto& r=p.inventoryCurrency.panel;
        E::Quad(d,{r.x,r.y},{r.x+r.w,r.y},{r.x+r.w,r.y+r.h},{r.x,r.y+r.h},
                E::Ink900(.22f),E::Ink900(.52f),E::Ink900(.22f),E::Ink900(.52f));
        // A slim accent identifies the money area without enclosing or
        // intersecting native labels, values, or the adjacent money button.
        d->AddLine({r.x+2,r.y+4},{r.x+2,r.y+r.h-4},E::Gold(.65f),1);
    }
    DrawMacroGroups(d,p,false);
    DrawPotionControls(d,p,false);
    DrawMacroPages(d,p,false);
    DrawSkillForce(d,p,false);
    DrawInventorySlots(d,p,false);
    DrawJournal(d,p,false);
    DrawBuddy(d,p,false);
    DrawOption(d,p,false);
    DrawMailbox(d,p,false);
    DrawSummoner(d,p,false);
    DrawShop(d,p,false);
    DrawCombine(d,p,false);
    DrawUpgrade(d,p,false);
    DrawCharInfo(d,p,false);
    DrawHelp(d,p,false);
    DrawNpcSelect(d,p,false);
    DrawNpcQuest(d,p,false);
}

namespace {

void DrawEtherButtonPlate(ImDrawList* d, const ChromeParams::ButtonArt& btn, bool foreground) {
    const auto& r = btn.rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    if (!foreground) {
        const ImU32 top = btn.disabled ? E::Ink900(0.62f)
            : (btn.pressed ? E::Ink800(0.96f)
            : (btn.hover ? E::Mix(E::Ink600(0.96f), E::Gold(0.32f), 0.32f) : E::Ink600(0.88f)));
        const ImU32 bot = btn.disabled ? E::Ink900(0.68f)
            : (btn.pressed ? E::Ink600(0.86f) : E::Ink800(0.95f));
        E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, top, top, bot, bot);
        if (!btn.disabled && !btn.pressed) {
            d->AddLine({r.x + 1.0f, r.y + 0.5f}, {r.x + r.w - 1.0f, r.y + 0.5f},
                btn.hover ? E::GoldHigh(0.42f) : E::Frost200(0.22f), 1.0f);
        }
        return;
    }
    const ImU32 edge = btn.disabled ? E::Frost600(0.30f)
        : (btn.pressed ? E::Gold(0.90f)
        : (btn.hover ? E::GoldHigh(0.95f) : E::Frost400(0.62f)));
    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, edge, 0.0f, 0, 1.0f);
}

void DrawBuddyCheck(ImDrawList* d, const ChromeParams::Well& r, bool checked, bool hover, bool occupied, bool foreground) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    const float alpha = occupied ? 1.0f : 0.45f;
    if (!foreground) {
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.92f * alpha), 1.0f);
        return;
    }
    d->PushClipRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, true);
    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f},
        hover ? E::GoldHigh(alpha) : (occupied ? E::Frost400(0.85f) : E::Frost600(0.45f)), 1.0f, 0, 1.0f);
    if (checked) {
        const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        const ImU32 tick = E::GoldHigh(alpha);
        d->AddLine({cx - 3.0f, cy}, {cx - 1.0f, cy + 2.0f}, tick, 1.5f);
        d->AddLine({cx - 1.0f, cy + 2.0f}, {cx + 3.0f, cy - 3.0f}, tick, 1.5f);
    }
    d->PopClipRect();
}

void DrawBuddyPagerButton(ImDrawList* d, const ChromeParams::BuddyButton& b, bool foreground) {
    const auto& r = b.button.rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    DrawEtherButtonPlate(d, b.button, foreground);
    if (!foreground || !b.hasChevron) return;
    const float g0 = b.chevronLeft ? (r.x + 4.0f) : b.chevronRightLimit;
    const float g1 = b.chevronLeft ? b.chevronLeftLimit : (r.x + r.w - 4.0f);
    if (g1 - g0 < 6.0f) return;
    const float cx = (g0 + g1) * 0.5f, cy = r.y + r.h * 0.5f;
    const float half = 3.0f;
    const ImU32 color = b.button.disabled ? E::Frost600(0.35f)
        : (b.button.hover ? E::GoldHigh(0.95f) : E::Frost200(0.85f));
    if (b.chevronLeft) {
        d->AddTriangleFilled({cx - half * 0.7f, cy}, {cx + half * 0.7f, cy - half}, {cx + half * 0.7f, cy + half}, color);
    } else {
        d->AddTriangleFilled({cx + half * 0.7f, cy}, {cx - half * 0.7f, cy - half}, {cx - half * 0.7f, cy + half}, color);
    }
}

} // namespace

void DrawBuddy(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& b = p.buddy;
    if (!b.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x + 2.0f, p.y + 28.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    for (int i = 0; i < b.tabCount && i < 3; ++i) {
        const auto& t = b.tabs[i];
        const auto& r = t.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        if (!foreground) {
            const ImU32 top = t.selected ? E::Mix(E::Ink600(0.98f), E::Gold(0.30f), 0.28f)
                : (t.hover ? E::Ink600(0.86f) : E::Ink800(0.84f));
            const ImU32 bot = t.selected ? E::Ink800(0.96f) : E::Ink900(0.92f);
            E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, top, top, bot, bot);
        } else {
            if (t.selected) {
                d->AddLine({r.x + 0.5f, r.y + 0.75f}, {r.x + r.w - 0.5f, r.y + 0.75f}, E::GoldHigh(0.95f), 1.5f);
                d->AddLine({r.x + 0.5f, r.y + 1.0f}, {r.x + 0.5f, r.y + r.h}, E::Gold(0.75f), 1.0f);
                d->AddLine({r.x + r.w - 0.5f, r.y + 1.0f}, {r.x + r.w - 0.5f, r.y + r.h}, E::Gold(0.75f), 1.0f);
            } else {
                const ImU32 edge = t.hover ? E::Frost200(0.65f) : E::Frost600(0.45f);
                d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, edge, 0.0f, 0, 1.0f);
                d->AddLine({r.x, r.y + r.h - 0.5f}, {r.x + r.w, r.y + r.h - 0.5f}, E::Gold(0.40f), 1.0f);
            }
        }
    }

    for (int i = 0; i < b.headerCount && i < 3; ++i) {
        const auto& h = b.headers[i];
        const auto& r = h.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        const bool sorted = (i == b.sortColumn);
        if (!foreground) {
            const ImU32 top = h.hover ? E::Mix(E::Ink600(0.95f), E::Frost200(0.25f), 0.25f)
                : (sorted ? E::Mix(E::Ink600(0.92f), E::Gold(0.25f), 0.24f) : E::Ink600(0.88f));
            const ImU32 bot = E::Ink800(0.95f);
            E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, top, top, bot, bot);
        } else {
            const ImU32 edge = h.hover ? E::GoldHigh(0.78f) : (sorted ? E::Gold(0.65f) : E::Frost600(0.55f));
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, edge, 0.0f, 0, 1.0f);
            if (sorted) {
                d->AddLine({r.x + 1.0f, r.y + r.h - 1.0f}, {r.x + r.w - 1.0f, r.y + r.h - 1.0f}, E::GoldHigh(0.85f), 1.5f);
            }
        }
    }

    if (b.rowCount > 0) {
        if (!foreground) {
            float tx0 = 1e6f, ty0 = 1e6f, tx1 = -1e6f, ty1 = -1e6f;
            for (int j = 0; j < b.rowCount && j < 10; ++j) {
                const auto& r = b.rows[j].rect;
                if (r.w <= 0.0f || r.h <= 0.0f) continue;
                if (r.x < tx0) tx0 = r.x;
                if (r.y < ty0) ty0 = r.y;
                if (r.x + r.w > tx1) tx1 = r.x + r.w;
                if (r.y + r.h > ty1) ty1 = r.y + r.h;
            }
            if (tx1 > tx0 && ty1 > ty0) {
                d->AddRectFilled({tx0 - 2.0f, ty0 - 2.0f}, {tx1 + 2.0f, ty1 + 2.0f}, E::Ink900(0.82f), 2.0f);
                d->AddRect({tx0 - 1.5f, ty0 - 1.5f}, {tx1 + 1.5f, ty1 + 1.5f}, E::Frost600(0.35f), 2.0f, 0, 1.0f);
            }
        }
        for (int j = 0; j < b.rowCount && j < 10; ++j) {
            const auto& row = b.rows[j];
            const auto& r = row.rect;
            if (r.w <= 0.0f || r.h <= 0.0f) continue;
            if (!foreground) {
                const float rx0 = r.x + 1.0f, ry0 = r.y + 1.0f, rx1 = r.x + r.w - 1.0f, ry1 = r.y + r.h - 1.0f;
                if (row.selected) {
                    const ImU32 left = E::Mix(E::Ink600(0.92f), E::Gold(0.45f), 0.42f);
                    const ImU32 right = E::Mix(E::Ink800(0.86f), E::Gold(0.24f), 0.22f);
                    E::Quad(d, {rx0, ry0}, {rx1, ry0}, {rx1, ry1}, {rx0, ry1}, left, right, right, left);
                } else if (row.hover) {
                    const ImU32 wash = E::Mix(E::Ink600(0.82f), E::Frost400(0.28f), 0.32f);
                    d->AddRectFilled({rx0, ry0}, {rx1, ry1}, wash);
                } else {
                    const ImU32 fill = (j % 2 == 0)
                        ? E::Ink800(row.occupied ? 0.68f : 0.44f)
                        : E::Ink900(row.occupied ? 0.62f : 0.36f);
                    d->AddRectFilled({rx0, ry0}, {rx1, ry1}, fill);
                }
                if (j + 1 < b.rowCount) {
                    d->AddLine({r.x + 3.0f, r.y + r.h - 0.5f}, {r.x + r.w - 3.0f, r.y + r.h - 0.5f}, E::Frost600(0.18f), 1.0f);
                }
                if (!b.blockTab && row.online && row.onlineIcon.w > 0.0f && row.onlineIcon.h > 0.0f) {
                    const float cx = row.onlineIcon.x + row.onlineIcon.w * 0.5f;
                    const float cy = row.onlineIcon.y + row.onlineIcon.h * 0.5f;
                    E::Glow(d, {cx, cy}, row.onlineIcon.w * 0.85f, row.onlineIcon.h * 0.85f, IM_COL32(118, 224, 198, 95), 16);
                }
            } else {
                if (row.selected) {
                    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::GoldHigh(0.85f), 0.0f, 0, 1.0f);
                    d->AddRectFilled({r.x + 0.5f, r.y + 1.0f}, {r.x + 2.5f, r.y + r.h - 1.0f}, E::GoldHigh(0.95f));
                } else if (row.hover) {
                    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost200(0.55f), 0.0f, 0, 1.0f);
                }
            }
            if (b.blockTab) {
                DrawBuddyCheck(d, row.whisperCheck, row.whisperBlocked, row.hover || row.whisperHover, row.occupied, foreground);
                DrawBuddyCheck(d, row.chatCheck, row.chatBlocked, row.hover || row.chatHover, row.occupied, foreground);
            }
        }
    }

    if (b.hasPageBg && b.pageBg.w > 0.0f && b.pageBg.h > 0.0f) {
        const auto& r = b.pageBg;
        if (!foreground) {
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.90f), 2.0f);
        } else {
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost600(0.50f), 2.0f, 0, 1.0f);
        }
    }
    if (b.hasBack) DrawBuddyPagerButton(d, b.back, foreground);
    if (b.hasNext) DrawBuddyPagerButton(d, b.next, foreground);
    for (int i = 0; i < b.buttonCount && i < 3; ++i) {
        DrawEtherButtonPlate(d, b.buttons[i], foreground);
    }

    d->PopClipRect();
}

void DrawDialog(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& dlg = p.dialog;
    if (!dlg.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    if (!foreground) {
        const float sh = 8.0f;
        const ImU32 s0 = E::Ink900(0.0f), s1 = E::Ink900(0.46f);
        E::Quad(d, {x0 - sh, y0}, {x0, y0}, {x0, y1}, {x0 - sh, y1}, s0, s1, s1, s0);
        E::Quad(d, {x1, y0}, {x1 + sh, y0}, {x1 + sh, y1}, {x1, y1}, s1, s0, s0, s1);
        E::Quad(d, {x0, y1}, {x1, y1}, {x1, y1 + sh}, {x0, y1 + sh}, s1, s1, s0, s0);
        E::Quad(d, {x0, y0 - sh}, {x1, y0 - sh}, {x1, y0}, {x0, y0}, s0, s0, s1, s1);

        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, E::Ink800(1.0f), E::Ink800(1.0f), E::Ink900(1.0f), E::Ink900(1.0f));
        const float haze = (std::min)(44.0f, p.h * 0.45f);
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y0 + haze}, {x0, y0 + haze}, E::Violet(0.07f), E::Violet(0.07f), E::Violet(0.0f), E::Violet(0.0f));
        E::Quad(d, {x0, y1 - haze * 0.6f}, {x1, y1 - haze * 0.6f}, {x1, y1}, {x0, y1}, E::Grade(0.0f), E::Grade(0.0f), E::Grade(0.10f), E::Grade(0.10f));
    }

    d->PushClipRect({x0 + 1.0f, y0 + 1.0f}, {x1 - 1.0f, y1 - 1.0f}, true);
    for (int i = 0; i < dlg.inputCount && i < 8; ++i) {
        const auto& f = dlg.inputs[i];
        const auto& r = f.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        if (!foreground) {
            d->AddRectFilled({r.x - 2.0f, r.y - 2.0f}, {r.x + r.w + 2.0f, r.y + r.h + 2.0f}, E::Ink900(1.0f), 2.0f);
        } else {
            const float a = f.disabled ? 0.35f : 1.0f;
            const ImU32 rim = f.focused ? E::GoldHigh(0.95f * a) : (f.hover ? E::Frost200(0.75f * a) : E::Frost600(0.65f * a));
            d->AddRect({r.x - 1.5f, r.y - 1.5f}, {r.x + r.w + 1.5f, r.y + r.h + 1.5f}, rim, 2.0f, 0, 1.0f);
        }
    }
    for (int i = 0; i < dlg.buttonCount && i < 2; ++i) {
        DrawEtherButtonPlate(d, dlg.buttons[i], foreground);
    }
    for (int i = 0; i < dlg.spinCount && i < 2; ++i) {
        const auto& b = dlg.spinButtons[i];
        const auto& r = b.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        DrawEtherButtonPlate(d, b, foreground);
        if (foreground) {
            const float cx = std::floor(r.x + r.w * 0.5f), cy = std::floor(r.y + r.h * 0.5f) + (b.pressed ? 1.0f : 0.0f);
            const float dir = i == 0 ? -1.0f : 1.0f;
            const float a = b.disabled ? 0.35f : 1.0f;
            d->AddTriangleFilled({cx, cy + dir * 2.5f}, {cx - 3.0f, cy - dir * 1.5f}, {cx + 3.0f, cy - dir * 1.5f},
                b.hover ? E::GoldHigh(a) : E::Frost200(a));
        }
    }
    if (dlg.hasScroll && dlg.scroll.w > 0.0f && dlg.scroll.h > 0.0f) {
        const auto& r = dlg.scroll;
        d->PushClipRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, true);
        if (!foreground) {
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.90f), 1.0f);
            d->AddLine({r.x + r.w * 0.5f, r.y + 1.0f}, {r.x + r.w * 0.5f, r.y + r.h - 1.0f}, E::Frost600(0.35f), 1.0f);
        } else {
            for (int i = 0; i < 2; ++i) {
                const auto& b = dlg.scrollButtons[i];
                const auto& sr = b.rect;
                if (sr.w <= 0.0f || sr.h <= 0.0f) continue;
                const float a = b.disabled ? 0.30f : 1.0f;
                d->AddRectFilled({sr.x, sr.y}, {sr.x + sr.w, sr.y + sr.h}, E::Ink800(1.0f), 1.0f);
                d->AddRect({sr.x + 0.5f, sr.y + 0.5f}, {sr.x + sr.w - 0.5f, sr.y + sr.h - 0.5f},
                    b.hover ? E::GoldHigh(a) : E::Frost600(0.65f * a), 1.0f);
                const float cx = sr.x + sr.w * 0.5f, cy = sr.y + sr.h * 0.5f + (b.pressed ? 1.0f : 0.0f), dir = i ? 1.0f : -1.0f;
                d->AddTriangleFilled({cx, cy + dir * 2.0f}, {cx - 2.5f, cy - dir * 2.0f}, {cx + 2.5f, cy - dir * 2.0f},
                    b.hover ? E::GoldHigh(a) : E::Frost200(a));
            }
            if (dlg.hasThumb && dlg.thumb.rect.w > 0.0f && dlg.thumb.rect.h > 0.0f) {
                const auto& tb = dlg.thumb.rect;
                d->AddRectFilled({tb.x, tb.y}, {tb.x + tb.w, tb.y + tb.h}, dlg.thumb.pressed ? E::Ink600(1.0f) : E::Ink800(1.0f), 1.0f);
                d->AddRect({tb.x + 0.5f, tb.y + 0.5f}, {tb.x + tb.w - 0.5f, tb.y + tb.h - 0.5f},
                    dlg.thumb.hover ? E::GoldHigh(0.95f) : E::Gold(0.65f), 1.0f);
            }
        }
        d->PopClipRect();
    }
    d->PopClipRect();

    if (foreground) {
        d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, E::Gold(0.75f), 0.0f, 0, 1.0f);
        d->AddRect({x0 + 1.5f, y0 + 1.5f}, {x1 - 1.5f, y1 - 1.5f}, E::Frost400(0.12f), 0.0f, 0, 1.0f);
        const float minDim = p.w < p.h ? p.w : p.h;
        const float arm = minDim * 0.25f < 7.0f ? minDim * 0.25f : 7.0f;
        const ImU32 bracket = E::GoldHigh(0.95f);
        const ImVec2 c[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        const float sx[4] = {1.0f, -1.0f, -1.0f, 1.0f}, sy[4] = {1.0f, 1.0f, -1.0f, -1.0f};
        for (int i = 0; i < 4; ++i) {
            d->AddLine({c[i].x, c[i].y + sy[i] * 0.5f}, {c[i].x + sx[i] * arm, c[i].y + sy[i] * 0.5f}, bracket, 1.0f);
            d->AddLine({c[i].x + sx[i] * 0.5f, c[i].y}, {c[i].x + sx[i] * 0.5f, c[i].y + sy[i] * arm}, bracket, 1.0f);
        }
    }
}

void DrawOption(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& opt = p.option;
    if (!opt.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x + 2.0f, p.y + 2.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    for (int i = 0; i < opt.sectionCount && i < 4; ++i) {
        const auto& s = opt.sections[i];
        if (s.w <= 4.0f || s.h <= 18.0f) continue;
        if (!foreground) {
            d->AddRectFilled({s.x, s.y}, {s.x + s.w, s.y + s.h}, E::Ink900(0.42f), 2.0f);
            E::Quad(d, {s.x + 1.0f, s.y + 1.0f}, {s.x + s.w - 1.0f, s.y + 1.0f},
                {s.x + s.w - 1.0f, s.y + 18.0f}, {s.x + 1.0f, s.y + 18.0f},
                E::Ink600(0.32f), E::Ink600(0.24f), E::Ink800(0.08f), E::Ink800(0.14f));
        } else {
            d->AddRect({s.x + 0.5f, s.y + 0.5f}, {s.x + s.w - 0.5f, s.y + s.h - 0.5f}, E::Frost600(0.34f), 2.0f, 0, 1.0f);
            d->AddRectFilled({s.x + 1.0f, s.y + 3.0f}, {s.x + 3.0f, s.y + 15.0f}, E::Gold(0.80f));
            E::Hairline(d, s.x + 6.0f, s.x + s.w - 8.0f, s.y + 17.5f, 1.0f, E::Gold(0.45f), E::Frost600(0.08f));
        }
    }

    for (int i = 0; i < opt.buttonCount && i < 3; ++i) {
        DrawEtherButtonPlate(d, opt.buttons[i], foreground);
    }

    for (int i = 0; i < opt.sliderCount && i < 9; ++i) {
        const auto& s = opt.sliders[i];
        if (s.rect.w <= 0.0f || s.rect.h <= 0.0f) continue;
        const float trackLeft = s.minus.rect.w > 0.0f ? s.minus.rect.x + s.minus.rect.w + 2.0f : s.rect.x + 2.0f;
        const float trackRight = s.plus.rect.w > 0.0f ? s.plus.rect.x - 2.0f : s.rect.x + s.rect.w - 2.0f;
        const float cy = std::floor(s.rect.y + s.rect.h * 0.5f) + 0.5f;
        const float thumbCenter = s.thumb.w > 0.0f ? (std::clamp)(s.thumb.x + s.thumb.w * 0.5f, trackLeft + 1.0f, trackRight - 1.0f) : trackLeft + 1.0f;
        if (!foreground) {
            if (trackRight > trackLeft + 4.0f) {
                d->AddRectFilled({trackLeft, cy - 2.5f}, {trackRight, cy + 2.5f}, E::Ink900(0.95f), 1.0f);
                if (thumbCenter > trackLeft + 2.0f) {
                    E::Quad(d, {trackLeft + 1.0f, cy - 1.5f}, {thumbCenter, cy - 1.5f},
                        {thumbCenter, cy + 1.5f}, {trackLeft + 1.0f, cy + 1.5f},
                        E::Gold(0.55f), E::GoldHigh(0.90f), E::GoldHigh(0.90f), E::Gold(0.55f));
                }
            }
            DrawEtherButtonPlate(d, s.minus, false);
            DrawEtherButtonPlate(d, s.plus, false);
        } else {
            if (trackRight > trackLeft + 4.0f) {
                d->AddRect({trackLeft + 0.5f, cy - 2.0f}, {trackRight - 0.5f, cy + 2.0f}, E::Frost600(0.45f), 1.0f);
            }
            DrawEtherButtonPlate(d, s.minus, true);
            DrawEtherButtonPlate(d, s.plus, true);
            const auto drawStepMark = [&](const ChromeParams::ButtonArt& b, bool plus) {
                if (b.rect.w <= 4.0f || b.rect.h <= 4.0f) return;
                const float shift = b.pressed ? 0.5f : 0.0f;
                const float mx = std::floor(b.rect.x + b.rect.w * 0.5f) + 0.5f + shift;
                const float my = std::floor(b.rect.y + b.rect.h * 0.5f) + 0.5f + shift;
                const float arm = (std::min)(2.5f, (std::min)(b.rect.w, b.rect.h) * 0.28f);
                const ImU32 ink = b.hover || b.pressed ? E::GoldHigh(1.0f) : E::Frost200(0.90f);
                d->AddLine({mx - arm, my}, {mx + arm, my}, ink, 1.2f);
                if (plus) d->AddLine({mx, my - arm}, {mx, my + arm}, ink, 1.2f);
            };
            drawStepMark(s.minus, false);
            drawStepMark(s.plus, true);
            if (s.thumb.w > 0.0f && s.thumb.h > 0.0f) {
                const float hw = (std::max)(3.5f, (std::min)(4.5f, s.thumb.w * 0.5f));
                const float hh = (std::max)(6.0f, s.thumb.h * 0.45f);
                const float tx = std::floor(s.thumb.x + s.thumb.w * 0.5f) + 0.5f;
                const float ty = std::floor(s.thumb.y + s.thumb.h * 0.5f) + 0.5f;
                const float x0 = tx - hw, y0 = ty - hh, x1 = tx + hw, y1 = ty + hh;
                E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1},
                    s.thumbPressed ? E::Ink800(1.0f) : E::Ink600(1.0f),
                    s.thumbPressed ? E::Ink800(1.0f) : E::Ink600(1.0f),
                    E::Ink900(1.0f), E::Ink900(1.0f));
                d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f},
                    (s.thumbHover || s.thumbPressed) ? E::GoldHigh(0.95f) : E::Gold(0.78f), 1.0f);
                d->AddLine({tx, y0 + 2.5f}, {tx, y1 - 2.5f}, E::Frost200(0.65f), 1.0f);
            }
        }
    }

    for (int i = 0; i < opt.radioCount && i < 11; ++i) {
        const auto& r = opt.radios[i];
        const auto& b = r.rect;
        if (b.w <= 0.0f || b.h <= 0.0f) continue;
        const float cx = b.x + b.w * 0.5f;
        const float cy = b.h > b.w + 4.0f ? b.y + b.h - b.w * 0.5f : b.y + b.h * 0.5f;
        const float radius = (std::max)(3.5f, (std::min)(5.0f, (std::min)(b.w, b.h) * 0.40f));
        if (!foreground) {
            if (r.selected) E::Glow(d, {cx, cy}, radius * 2.1f, radius * 2.1f, E::Gold(0.24f), 14);
            d->AddCircleFilled({cx, cy}, radius, E::Ink900(0.95f), 16);
        } else {
            const ImU32 ring = r.selected ? E::GoldHigh(0.98f) : (r.hover ? E::Gold(0.88f) : E::Frost400(0.75f));
            d->AddCircle({cx, cy}, radius, ring, 16, 1.2f);
            if (r.selected) d->AddCircleFilled({cx, cy}, radius * 0.52f, E::GoldHigh(1.0f), 12);
            if (r.label[0] && textFont) {
                const ImVec2 sz = textFont->CalcTextSizeA(10.0f, FLT_MAX, 0, r.label);
                const float lx = std::floor(cx - sz.x * 0.5f);
                const float ly = std::floor(b.h > b.w + 4.0f ? b.y + 1.0f : b.y - sz.y - 1.5f);
                const ImU32 ink = r.selected ? E::GoldHigh(1.0f) : (r.hover ? E::Gold(0.92f) : E::Frost200(0.90f));
                d->AddText(textFont, 10.0f, {lx + 1.0f, ly + 1.0f}, E::Ink900(0.92f), r.label);
                d->AddText(textFont, 10.0f, {lx, ly}, ink, r.label);
            }
        }
    }

    for (int i = 0; i < opt.checkCount && i < 12; ++i) {
        DrawBuddyCheck(d, opt.checks[i].rect, opt.checks[i].checked, opt.checks[i].hover, true, foreground);
    }

    if (opt.hasDotsCheck && opt.dotsCheck.w > 0.0f && opt.dotsCheck.h > 0.0f) {
        DrawBuddyCheck(d, opt.dotsCheck, opt.dotsChecked, opt.dotsHover, true, foreground);
        if (foreground && textFont) {
            const char* label = opt.dotsHit.w >= 72.0f ? "Range Dots" : "Dots";
            const ImVec2 sz = textFont->CalcTextSizeA(10.0f, FLT_MAX, 0, label);
            const float lx = std::floor(opt.dotsCheck.x + opt.dotsCheck.w + 4.0f);
            const float ly = std::floor(opt.dotsCheck.y + (opt.dotsCheck.h - sz.y) * 0.5f);
            const ImU32 ink = opt.dotsHover ? E::GoldHigh(1.0f) : (opt.dotsChecked ? E::Frost100(0.95f) : E::Frost400(0.85f));
            d->AddText(textFont, 10.0f, {lx + 1.0f, ly + 1.0f}, E::Ink900(0.92f), label);
            d->AddText(textFont, 10.0f, {lx, ly}, ink, label);
        }
    }

    d->PopClipRect();
}

void DrawMailbox(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& m = p.mailbox;
    if (!m.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x + 2.0f, p.y + 2.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    if (m.listBoard.w > 4.0f && m.listBoard.h > 4.0f) {
        const auto& lb = m.listBoard;
        if (!foreground) d->AddRectFilled({lb.x, lb.y}, {lb.x + lb.w, lb.y + lb.h}, E::Ink900(0.45f), 2.0f);
        else d->AddRect({lb.x + 0.5f, lb.y + 0.5f}, {lb.x + lb.w - 0.5f, lb.y + lb.h - 0.5f}, E::Frost600(0.32f), 2.0f);
    }

    for (int i = 0; i < m.headerCount && i < 4; ++i) {
        DrawEtherButtonPlate(d, m.headers[i], foreground);
    }
    if (m.hasCheckAll) {
        DrawBuddyCheck(d, m.checkAllRect, m.checkAllChecked, m.checkAllHover, true, foreground);
    }

    for (int i = 0; i < m.rowCount && i < 10; ++i) {
        const auto& row = m.rows[i];
        const auto& r = row.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        if (!foreground) {
            const ImU32 fill = (row.visible && row.selected)
                ? E::Mix(E::Ink600(0.88f), E::Gold(0.30f), 0.30f)
                : ((row.visible && row.hover) ? E::Ink800(0.92f) : E::Ink900(0.68f));
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, fill, 1.5f);
        } else {
            const ImU32 edge = (row.visible && row.selected)
                ? E::Gold(0.78f)
                : ((row.visible && row.hover) ? E::Frost400(0.55f) : E::Frost600(0.20f));
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, edge, 1.5f);
            if (row.visible && row.selected) {
                d->AddRectFilled({r.x + 1.0f, r.y + 3.0f}, {r.x + 3.0f, r.y + r.h - 3.0f}, E::GoldHigh(0.92f));
            }
        }
        if (row.visible && row.check.w > 0.0f && row.check.h > 0.0f) {
            DrawBuddyCheck(d, row.check, row.checked, row.checkHover, true, foreground);
        }
    }

    const auto drawPagerChevron = [&](const ChromeParams::ButtonArt& btn, bool next) {
        if (btn.rect.w <= 4.0f || btn.rect.h <= 4.0f) return;
        DrawEtherButtonPlate(d, btn, foreground);
        if (!foreground) return;
        const float shift = btn.pressed ? 0.5f : 0.0f;
        const float cx = btn.rect.x + btn.rect.w * 0.5f + shift;
        const float cy = btn.rect.y + btn.rect.h * 0.5f + shift;
        const float dir = next ? 1.0f : -1.0f;
        const ImU32 ink = btn.disabled ? E::Frost400(0.35f) : (btn.hover ? E::GoldHigh(1.0f) : E::Frost200(0.92f));
        d->AddLine({cx - dir * 2.0f, cy - 3.0f}, {cx + dir * 2.0f, cy}, ink, 1.2f);
        d->AddLine({cx + dir * 2.0f, cy}, {cx - dir * 2.0f, cy + 3.0f}, ink, 1.2f);
    };
    drawPagerChevron(m.pagePrev, false);
    drawPagerChevron(m.pageNext, true);
    for (int i = 0; i < m.pageNumCount && i < 8; ++i) {
        const auto& pg = m.pageNums[i];
        DrawEtherButtonPlate(d, pg.btn, foreground);
        if (foreground && pg.active && pg.btn.rect.w > 0.0f && pg.btn.rect.h > 0.0f) {
            d->AddRect({pg.btn.rect.x + 0.5f, pg.btn.rect.y + 0.5f},
                {pg.btn.rect.x + pg.btn.rect.w - 0.5f, pg.btn.rect.y + pg.btn.rect.h - 0.5f},
                E::Gold(0.90f), 1.5f);
        }
    }

    for (int i = 0; i < m.buttonCount && i < 4; ++i) {
        DrawEtherButtonPlate(d, m.buttons[i], foreground);
    }

    for (int i = 0; i < m.fieldCount && i < 4; ++i) {
        const auto& f = m.fields[i];
        const auto& r = f.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        if (!foreground) {
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(f.multiline ? 0.84f : 0.90f), 2.0f);
        } else {
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f},
                f.focused ? E::Gold(0.88f) : E::Frost600(0.45f), 2.0f);
            if (f.multiline) {
                E::Hairline(d, r.x + 6.0f, r.x + r.w - 6.0f, r.y + 1.5f, 1.0f, E::Gold(0.30f), E::Frost600(0.05f));
            }
        }
    }

    if (m.hasItemSlot && m.itemSlot.w > 0.0f && m.itemSlot.h > 0.0f) {
        const auto& r = m.itemSlot;
        if (!foreground) {
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.92f), 2.0f);
        } else {
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Gold(0.55f), 2.0f);
            d->AddRect({r.x + 1.5f, r.y + 1.5f}, {r.x + r.w - 1.5f, r.y + r.h - 1.5f}, E::Frost600(0.22f), 1.5f);
        }
    }

    d->PopClipRect();
}

void DrawRadar(ImDrawList* d,const ChromeParams& p,bool foreground) {
    const auto& r=p.radar;if(!r.shown)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    if(r.collapsed) {
        const auto& b=r.button;
        if(!foreground) {
            d->AddRectFilled({b.x,b.y},{b.x+b.w,b.y+b.h},E::Ink900(.97f),2);
        } else {
            d->AddRect({b.x+.5f,b.y+.5f},{b.x+b.w-.5f,b.y+b.h-.5f},E::Frost600(.9f),2);
            // A tiny clipped-corner map mirrors the expanded radar. Keep the
            // native button and hit area; this is only its visible artwork.
            const float cx=b.x+b.w*.5f,cy=b.y+b.h*.5f,s=(std::min)(b.w,b.h)*.27f,c=s*.32f;
            const ImVec2 map[6]={{cx-s+c,cy-s},{cx+s,cy-s},{cx+s,cy+s-c},
                                 {cx+s-c,cy+s},{cx-s,cy+s},{cx-s,cy-s+c}};
            d->AddConvexPolyFilled(map,6,IM_COL32(12,39,51,255));
            d->AddPolyline(map,6,E::Frost200(.85f),ImDrawFlags_Closed,1.0f);
            d->AddLine({cx-s+c,cy},{cx+s-c,cy},E::Frost600(.55f),1.0f);
            d->AddLine({cx,cy-s+c},{cx,cy+s-c},E::Frost600(.55f),1.0f);
            d->AddTriangleFilled({cx,cy-s*.56f},{cx+s*.40f,cy+s*.34f},
                                 {cx,cy+s*.17f},E::GoldHigh(.96f));
            d->AddTriangleFilled({cx,cy-s*.56f},{cx,cy+s*.17f},
                                 {cx-s*.40f,cy+s*.34f},E::Frost100(.96f));
        }
        return;
    }
    const auto& b=r.board;
    if(!foreground) {
        E::Quad(d,{p.x,p.y},{p.x+p.w,p.y},{p.x+p.w,p.y+p.h},{p.x,p.y+p.h},E::Ink800(.95f),E::Ink800(.95f),E::Ink900(.98f),E::Ink900(.98f));
        d->AddRectFilled({b.x,b.y},{b.x+b.w,b.y+b.h},IM_COL32(8,22,30,245));
        if(r.terrain) {
            const auto drawLayer=[&](ImTextureID texture,const ImVec2 (&uv)[4],ImVec2 limit) {
            struct V{ImVec2 p,uv;};V polygon[16],next[16];int count=4;
            const ImVec2 corners[4]={{b.x,b.y},{b.x+b.w,b.y},{b.x+b.w,b.y+b.h},{b.x,b.y+b.h}};
            for(int i=0;i<4;++i)polygon[i]={corners[i],uv[i]};
            for(int edge=0;edge<4 && count;++edge){int n=0;const bool horizontal=edge<2;const float bound=edge==0||edge==2?0:horizontal?limit.x:limit.y;
                const auto dist=[&](const V& v){const float f=horizontal?v.uv.x:v.uv.y;return edge%2==0?f-bound:bound-f;};
                for(int i=0;i<count;++i){const V a=polygon[i],z=polygon[(i+1)%count];const float da=dist(a),dz=dist(z);
                    if(da>=0 && n<16)next[n++]=a;
                    if((da>=0)!=(dz>=0) && n<16){const float t=da/(da-dz);next[n++]={{a.p.x+(z.p.x-a.p.x)*t,a.p.y+(z.p.y-a.p.y)*t},{a.uv.x+(z.uv.x-a.uv.x)*t,a.uv.y+(z.uv.y-a.uv.y)*t}};}
                }count=n;for(int i=0;i<count;++i)polygon[i]=next[i];
            }
            d->PushClipRect({b.x,b.y},{b.x+b.w,b.y+b.h},true);
            for(int i=1;i+1<count;++i)d->AddImageQuad(ImTextureRef(texture),polygon[0].p,polygon[i].p,polygon[i+1].p,polygon[i+1].p,polygon[0].uv,polygon[i].uv,polygon[i+1].uv,polygon[i+1].uv,IM_COL32(210,225,230,255));
            d->PopClipRect();
            };
            drawLayer(r.terrain,r.terrainUv,r.terrainMax);
            for(int i=0;i<2;++i)if(r.terrainDetail[i])drawLayer(r.terrainDetail[i],r.terrainDetailUv[i],r.terrainDetailMax[i]);
            if(r.terrainHigh)drawLayer(r.terrainHigh,r.terrainHighUv,r.terrainHighMax);
        } else if(textFont) d->AddText(textFont,10,{b.x+8,b.y+b.h*.5f},E::Frost200(.8f),"Map unavailable");
    } else {
        const float x=b.x,y=b.y,w=b.w,h=b.h,c=3;
        const ImVec2 points[8]={{x+c,y},{x+w-c,y},{x+w,y+c},{x+w,y+h-c},{x+w-c,y+h},{x+c,y+h},{x,y+h-c},{x,y+c}};
        d->AddPolyline(points,8,E::Frost600(.95f),ImDrawFlags_Closed,1.2f);
        d->AddLine({x+c+3,y+1},{x+w-c-3,y+1},E::Gold(.68f),1);
        {
            const float a=r.heading*.01745329252f,cx=x+w*.5f,cy=y+h*.5f;
            const auto point=[&](float dx,float dy){return ImVec2{cx+std::cos(a)*dx-std::sin(a)*dy,cy+std::sin(a)*dx+std::cos(a)*dy};};
            d->AddCircle({cx,cy},7,E::Ink900(1),16,2);
            d->AddTriangleFilled(point(0,-6),point(4,4),point(-4,4),E::GoldHigh(1));
        }
        if(textFont && !r.terrain) {
            constexpr float pi=3.14159265358979323846f;const char* dirs[]={"N","E","S","W"};
            const float cx=x+w*.5f,cy=y+h*.5f,rad=(std::min)(w,h)*.42f;
            d->PushClipRect({x+2,y+2},{x+w-2,y+h-2},true);
            for(int i=0;i<4;++i){const float angle=(r.angle+i*90.f)*pi/180.f;
                const float px=cx+std::sin(angle)*rad,py=cy-std::cos(angle)*rad;
                d->AddText(textFont,9,{px-3,py-4},i==0?E::GoldHigh(1):E::Frost200(.75f),dirs[i]);}
            d->PopClipRect();
        }
        for(int i=0;i<r.buttonCount && i<5;++i) {
            const auto& c=r.controls[i];const auto& v=c.rect;const float cx=v.x+v.w*.5f+(c.pressed?1.f:0.f),cy=v.y+v.h*.5f+(c.pressed?1.f:0.f);
            d->PushClipRect({v.x,v.y},{v.x+v.w,v.y+v.h},true);
            d->AddRectFilled({v.x,v.y},{v.x+v.w,v.y+v.h},E::Ink900(.98f),2);
            if(c.hover)d->AddRectFilled({v.x+1,v.y+1},{v.x+v.w-1,v.y+v.h-1},E::Violet(.25f),2);
            d->AddRect({v.x+.5f,v.y+.5f},{v.x+v.w-.5f,v.y+v.h-.5f},c.hover?E::GoldHigh(1):E::Frost600(.85f),2);
            const ImU32 col=E::Frost200(1);const int kind=r.kinds[i];
            if(kind==0){d->AddLine({cx-3,cy-3},{cx+3,cy+3},col,1.2f);d->AddLine({cx-3,cy+3},{cx+3,cy-3},col,1.2f);}
            else if(kind==1){d->AddRect({cx-4,cy-4},{cx+4,cy+4},col);d->AddLine({cx-2,cy+2},{cx+2,cy-2},E::GoldHigh(1));}
            else if(kind==4) {
                d->AddRect({cx-5,cy-3.5f},{cx+5,cy+3.5f},col,1);
                d->AddLine({cx-5,cy-3},{cx,cy+1},col,1);d->AddLine({cx,cy+1},{cx+5,cy-3},col,1);
                if(r.mailUnread)d->AddCircleFilled({v.x+v.w-3,v.y+3},2,E::GoldHigh(1),8);
            } else {d->AddLine({cx-4,cy},{cx+4,cy},col,1.2f);if(kind==2)d->AddLine({cx,cy-4},{cx,cy+4},col,1.2f);}
            d->PopClipRect();
        }
    }
}

void DrawChat(ImDrawList* d,const ChromeParams& p,bool foreground) {
    const auto& chat=p.chat;if(!chat.shown)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x,p.y},{p.x+p.w,p.y+p.h},true);
    if(!foreground) {
        // The native text and input stay above this translucent backdrop.
        E::Quad(d,{p.x,p.y},{p.x+p.w,p.y},{p.x+p.w,p.y+p.h},{p.x,p.y+p.h},
                E::Ink900(.72f),E::Ink900(.72f),E::Ink900(.86f),E::Ink900(.86f));
        if(chat.hasInput) {
            const auto& r=chat.input;
            d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(.92f),2);
        }
        for(int i=0;i<chat.tabCount && i<4;++i) {
            const auto& t=chat.tabs[i];const auto& r=t.rect;
            E::Quad(d,{r.x,r.y},{r.x+r.w,r.y},{r.x+r.w,r.y+r.h},{r.x,r.y+r.h},
                    t.selected?E::Ink600(.97f):E::Ink800(.95f),t.selected?E::Ink600(.97f):E::Ink800(.95f),
                    E::Ink900(.97f),E::Ink900(.97f));
        }
    } else {
        d->AddRect({p.x+.5f,p.y+.5f},{p.x+p.w-.5f,p.y+p.h-.5f},E::Frost600(.55f),2);
        d->AddLine({p.x+4,p.y+1},{p.x+p.w-4,p.y+1},E::Gold(.65f),1);
        const auto& track=chat.scroll;
        if(track.w>0) {
            const float center=track.x+track.w*.5f;
            d->AddRectFilled({center-3,track.y},{center+3,track.y+track.h},E::Ink900(.97f),2);
            d->AddLine({center,track.y+2},{center,track.y+track.h-2},E::Frost600(.5f));
        }
        const auto& thumb=chat.thumb;
        if(thumb.w>0) {
            const float center=thumb.x+thumb.w*.5f;
            d->AddRectFilled({center-4,thumb.y},{center+4,thumb.y+thumb.h},E::Ink600(1),2);
            d->AddRect({center-3.5f,thumb.y+.5f},{center+3.5f,thumb.y+thumb.h-.5f},E::Gold(.85f),2);
        }
        for(int i=0;i<6;++i) {
            const auto& button=chat.rail[i];
            const auto& r=button.rect;
            if(r.w<7 || r.h<7)continue;
            const float x=r.x+r.w*.5f,y=r.y+r.h*.5f+(button.pressed?1.f:0.f);
            const float opacity=button.disabled?.4f:1.f;
            const auto ink=button.hover?E::GoldHigh(opacity):E::Frost200(opacity);
            d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(.96f),2);
            d->AddRect({r.x+.5f,r.y+.5f},{r.x+r.w-.5f,r.y+r.h-.5f},button.hover?E::Gold(.9f):E::Frost600(.75f),2);
            if(i==0) {
                d->AddLine({x-3,y-3},{x+3,y+3},ink);
                d->AddLine({x-3,y+3},{x+3,y-3},ink);
            } else if(i==1) {
                d->AddRect({x-3,y-3},{x+3,y+3},ink,1);
                d->AddLine({x-2,y},{x+2,y},ink);
            } else if(i==2) {
                d->AddLine({x-3,y+3},{x+3,y-3},ink);
                d->AddLine({x,y+3},{x+3,y},ink);
            } else if(i==3) {
                d->AddCircle({x,y},3.5f,ink,8,1.3f);
                d->AddCircleFilled({x,y},1.1f,ink);
            } else {
                const float dir=i==4?-1.f:1.f;
                d->AddTriangleFilled({x,y+dir*2},{x-3,y-dir*2},{x+3,y-dir*2},ink);
            }
        }
        if(chat.hide.w>0 && chat.hide.h>0) {
            const auto& r=chat.hide;
            d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(.95f),2);
            d->AddRect({r.x+.5f,r.y+.5f},{r.x+r.w-.5f,r.y+r.h-.5f},E::Frost600(.8f),2);
            d->AddLine({r.x+4,r.y+r.h*.55f},{r.x+r.w-4,r.y+r.h*.55f},E::GoldHigh(.95f),1.4f);
        }
        if(chat.hasInput) {
            const auto& r=chat.input;
            d->AddRect({r.x+.5f,r.y+.5f},{r.x+r.w-.5f,r.y+r.h-.5f},E::Frost600(.75f),2);
        }
        for(int i=0;i<chat.tabCount && i<4;++i) {
            const auto& t=chat.tabs[i];const auto& r=t.rect;
            d->AddRect({r.x+.5f,r.y+.5f},{r.x+r.w-.5f,r.y+r.h-.5f},
                       t.selected?E::GoldHigh(.95f):t.hover?E::Violet(.9f):E::Frost600(.6f),1);
            if(t.selected)d->AddLine({r.x+3,r.y+r.h-1},{r.x+r.w-3,r.y+r.h-1},E::GoldHigh(.95f),1);
        }
        if(chat.hasFilter) {
            const auto& r=chat.filter;
            d->AddRect({r.x+.5f,r.y+.5f},{r.x+r.w-.5f,r.y+r.h-.5f},E::Frost600(.8f),2);
            d->AddLine({r.x+5,r.y+1},{r.x+r.w-5,r.y+1},E::Gold(.7f),1);
            for(int i=0;i<chat.checkCount && i<14;++i) {
                const auto& c=chat.checks[i];const auto& b=c.rect;
                d->AddRectFilled({b.x,b.y},{b.x+b.w,b.y+b.h},E::Ink900(.98f),1);
                d->AddRect({b.x+.5f,b.y+.5f},{b.x+b.w-.5f,b.y+b.h-.5f},
                           c.hover?E::GoldHigh(.95f):E::Frost600(.8f),1);
                if(c.checked) {
                    d->AddLine({b.x+b.w*.22f,b.y+b.h*.52f},{b.x+b.w*.43f,b.y+b.h*.72f},E::GoldHigh(1),1.4f);
                    d->AddLine({b.x+b.w*.43f,b.y+b.h*.72f},{b.x+b.w*.80f,b.y+b.h*.27f},E::GoldHigh(1),1.4f);
                }
            }
        }
    }
    d->PopClipRect();
}

void DrawQuestProgress(ImDrawList* d,const ChromeParams& p,bool foreground) {
    const auto& q=p.progress;if(!q.shown)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    // The native close control is separated from the shortcut group. Size
    // the plate from the attached shortcut rectangles, leaving its gap clear.
    ChromeParams::Well group{};bool haveGroup=false;
    const auto include=[&](const ChromeParams::Well& b){
        if(b.w<=0 || b.h<=0)return;
        if(!haveGroup){group=b;haveGroup=true;return;}
        const float left=(std::min)(group.x,b.x),top=(std::min)(group.y,b.y);
        const float right=(std::max)(group.x+group.w,b.x+b.w),bottom=(std::max)(group.y+group.h,b.y+b.h);
        group={left,top,right-left,bottom-top};
    };
    for(int i=0;i<q.count && i<8;++i)include(q.icons[i].rect);
    if(q.hasOre)include(q.ore);
    if(!foreground) {
        const auto& r=group;
        if(haveGroup)E::Quad(d,{r.x-1,r.y-1},{r.x+r.w+1,r.y-1},{r.x+r.w+1,r.y+r.h+1},{r.x-1,r.y+r.h+1},E::Ink600(0.98f),E::Ink600(0.98f),E::Ink900(0.98f),E::Ink900(0.98f));
    } else {
        const auto& r=group;
        if(haveGroup)d->AddRect({r.x-.5f,r.y-.5f},{r.x+r.w+.5f,r.y+r.h+.5f},E::Frost600(0.65f),1);
        const auto drawState=[&](const ChromeParams::Well& b,bool active,bool hover){
            d->AddRect({b.x-0.5f,b.y-0.5f},{b.x+b.w+0.5f,b.y+b.h+0.5f},active?E::GoldHigh(1):hover?E::Violet(0.9f):E::Frost600(0.65f),1);
        };
        for(int i=0;i<q.count && i<8;++i) {
            const auto& icon=q.icons[i];const auto& b=icon.rect;
            drawState(b,icon.selected,icon.hover);
        }
        if(q.hasOre) {
            // The separate native child paints journal.spr group 2 frame 7.
            // Only draw the same state border as the other shortcuts.
            drawState(q.ore,q.oreVisible,q.oreHover);
        }
        if(q.hasClose) {
            const auto& c=q.close;const float x=c.x+c.w/2+(q.closePressed?1.0f:0.0f),y=c.y+c.h/2+(q.closePressed?1.0f:0.0f);
            d->PushClipRect({c.x,c.y},{c.x+c.w,c.y+c.h},true);
            d->AddRectFilled({c.x,c.y},{c.x+c.w,c.y+c.h},E::Ink900(1),1);
            if(q.closeHover)d->AddRectFilled({c.x+1,c.y+1},{c.x+c.w-1,c.y+c.h-1},IM_COL32(220,92,108,48),1);
            d->AddRect({c.x+0.5f,c.y+0.5f},{c.x+c.w-0.5f,c.y+c.h-0.5f},q.closeHover?IM_COL32(220,92,108,220):E::Frost600(0.8f),1);
            d->AddLine({x-3,y-3},{x+3,y+3},E::Frost200(1),1.3f);d->AddLine({x-3,y+3},{x+3,y-3},E::Frost200(1),1.3f);
            d->PopClipRect();
        }
    }
}

void DrawShortcutTooltip(ImDrawList* d,const char* label,float x,float y,float displayW,float displayH) {
    if(!textFont || !label || !*label || displayW<40 || displayH<30)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    const ImVec2 size=textFont->CalcTextSizeA(11,FLT_MAX,0,label);
    const float w=(std::min)(displayW-8,size.x+20),h=24;
    x=(std::max)(2.0f,(std::min)(x+12,displayW-w-4));
    y=(std::max)(2.0f,(std::min)(y+16,displayH-h-4));
    d->AddRectFilled({x+2,y+2},{x+w+2,y+h+2},IM_COL32(0,0,0,110),2);
    E::Quad(d,{x,y},{x+w,y},{x+w,y+h},{x,y+h},E::Ink600(.98f),E::Ink600(.98f),E::Ink900(.98f),E::Ink900(.98f));
    d->AddRect({x+.5f,y+.5f},{x+w-.5f,y+h-.5f},E::Frost600(.9f),2);
    d->AddLine({x+3,y+h-1},{x+w-3,y+h-1},E::Gold(.7f),1);
    d->PushClipRect({x+6,y+2},{x+w-6,y+h-2},true);
    d->AddText(textFont,11,{x+10,y+(h-11)*.5f},E::Frost200(1),label);
    d->PopClipRect();
}

void DrawJournal(ImDrawList* d,const ChromeParams& p,bool foreground) {
    const auto& j=p.journal;if(!j.shown)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x+2,p.y+28},{p.x+p.w-2,p.y+p.h-2},true);
    if(!foreground && j.hasFooter) {
        const auto& r=j.footer;
        d->AddRectFilled({r.x-2,r.y-2},{r.x+r.w+2,r.y+r.h+2},E::Ink900(0.88f),2);
        d->AddLine({r.x,r.y-2},{r.x+r.w,r.y-2},E::Frost600(0.40f),1);
    }
    for(int i=0;i<j.tabCount && i<5;++i) {
        const auto& t=j.tabs[i];const auto& r=t.rect;
        if(!foreground) {
            d->AddRectFilled({r.x-2,r.y-2},{r.x+r.w+2,r.y+r.h+2},E::Ink900(1),2);
            if(t.selected || t.hover)d->AddRectFilled({r.x-1,r.y-1},{r.x+r.w+1,r.y+r.h+1},E::Violet(t.selected?0.18f:0.08f),1);
        } else {
            d->AddRect({r.x-1.5f,r.y-1.5f},{r.x+r.w+1.5f,r.y+r.h+1.5f},t.selected?E::GoldHigh(0.95f):t.hover?E::Violet(0.85f):E::Frost600(0.6f),2);
            if(t.selected)d->AddLine({r.x+3,r.y+r.h+3},{r.x+r.w-3,r.y+r.h+3},E::GoldHigh(0.95f),1);
        }
    }
    for(int i=0;i<j.rowCount && i<24;++i) {
        const auto& row=j.rows[i];const auto& r=row.rect;
        d->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
        if(!foreground) {
            E::Quad(d,{r.x,r.y},{r.x+r.w,r.y},{r.x+r.w,r.y+r.h},{r.x,r.y+r.h},E::Ink600(1),E::Ink600(1),E::Ink900(1),E::Ink900(1));
            if(row.hover)d->AddRectFilled({r.x+1,r.y+1},{r.x+r.w-1,r.y+r.h-1},E::Violet(0.12f));
        } else {
            d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},row.hover?E::Gold(0.8f):E::Frost600(0.6f),1);
            d->AddLine({r.x+1,r.y+3},{r.x+1,r.y+r.h-3},E::Gold(0.72f),1);
        }
        d->PopClipRect();
    }
    for(int i=0;i<j.pageCount && i<12;++i) {
        const auto& page=j.pages[i];const auto& r=page.rect;
        d->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
        if(!foreground) {
            if(page.selected || page.hover)d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},page.selected?E::Ink600(0.92f):E::Violet(0.18f),2);
        } else if(page.selected) d->AddLine({r.x+2,r.y+r.h-1},{r.x+r.w-2,r.y+r.h-1},E::GoldHigh(0.95f),1);
        d->PopClipRect();
    }
    if(foreground && j.hasActive) {
        const auto& r=j.active;
        d->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
        d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(1),1);
        d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},j.activeHover?E::GoldHigh(1):E::Frost600(0.85f),1);
        if(j.activeChecked) {
            const float x=r.x+r.w*0.5f,y=r.y+r.h*0.5f;
            d->AddLine({x-3,y},{x-1,y+2},E::GoldHigh(1),1.5f);
            d->AddLine({x-1,y+2},{x+3,y-3},E::GoldHigh(1),1.5f);
        }
        d->PopClipRect();
    }
    d->PopClipRect();
}

void DrawInventorySlots(ImDrawList* d,const ChromeParams& p,bool foreground) {
    for(int i=0;i<p.inventorySlotCount && i<20;++i) {
        const auto& r=p.inventorySlots[i];
        d->PushClipRect({p.x,p.y},{p.x+p.w,p.y+p.h},true);
        if(!foreground) {
            d->AddRectFilled({r.x-1,r.y-1},{r.x+r.w+1,r.y+r.h+1},E::Ink900(1),1);
            d->AddRect({r.x-0.5f,r.y-0.5f},{r.x+r.w+0.5f,r.y+r.h+0.5f},E::Frost600(0.65f),1);
        } else if(p.inventoryActive[i]) {
            // This is outside the native bag icon, leaving the icon itself clear.
            d->AddRect({r.x-1.5f,r.y-1.5f},{r.x+r.w+1.5f,r.y+r.h+1.5f},E::Gold(0.95f),2);
            d->AddLine({r.x+3,r.y+r.h+2},{r.x+r.w-3,r.y+r.h+2},E::GoldHigh(0.95f),1);
        }
        d->PopClipRect();
    }
}

void DrawEtherFooter(ImDrawList* d, bool hasFooter, const ChromeParams::Well& r, E::Tone accent, bool foreground) {
    if (!hasFooter || r.w <= 0.0f || r.h <= 0.0f) return;
    if (!foreground) {
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(1));
        return;
    }
    d->AddLine({r.x + 3, r.y + 0.5f}, {r.x + r.w - 3, r.y + 0.5f}, E::Frost600(0.55f), 1);
    const float cx = std::floor(r.x + r.w / 2), cy = std::floor(r.y + r.h / 2);
    for (float offset : {-2.0f, 2.0f}) {
        d->AddLine({cx - 3, cy + offset - 1}, {cx, cy + offset + 1}, accent(0.65f), 1);
        d->AddLine({cx, cy + offset + 1}, {cx + 3, cy + offset - 1}, accent(0.65f), 1);
    }
}

void DrawEtherScrollbar(ImDrawList* d, bool hasScroll, const ChromeParams::Well& r,
                        const ChromeParams::ButtonArt (&scrollButtons)[2], bool hasThumb,
                        const ChromeParams::ButtonArt& thumb, E::Tone accent, bool foreground) {
    if (!hasScroll || r.w <= 0.0f || r.h <= 0.0f) return;
    d->PushClipRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, true);
    if (!foreground) {
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(1), 1);
        d->AddLine({r.x + r.w / 2, r.y + 1}, {r.x + r.w / 2, r.y + r.h - 1}, E::Frost600(0.4f), 1);
    } else {
        for (int i = 0; i < 2; ++i) {
            const auto& button = scrollButtons[i];
            const auto& b = button.rect;
            const float a = button.disabled ? 0.3f : 1.0f;
            d->AddRectFilled({b.x, b.y}, {b.x + b.w, b.y + b.h}, E::Ink800(1), 1);
            d->AddRect({b.x + 0.5f, b.y + 0.5f}, {b.x + b.w - 0.5f, b.y + b.h - 0.5f},
                button.hover ? accent(a) : E::Frost600(0.65f * a), 1);
            const float cx = b.x + b.w / 2, cy = b.y + b.h / 2 + (button.pressed ? 1.0f : 0.0f), dir = i ? 1.0f : -1.0f;
            d->AddTriangleFilled({cx, cy + dir * 2}, {cx - 2.5f, cy - dir * 2}, {cx + 2.5f, cy - dir * 2},
                button.hover ? accent(a) : E::Frost200(a));
        }
        if (hasThumb) {
            const auto& b = thumb.rect;
            d->AddRectFilled({b.x, b.y}, {b.x + b.w, b.y + b.h}, thumb.pressed ? E::Ink600(1) : E::Ink800(1), 1);
            d->AddRect({b.x + 0.5f, b.y + 0.5f}, {b.x + b.w - 0.5f, b.y + b.h - 0.5f},
                thumb.hover ? accent(0.95f) : accent(0.65f), 1);
            if (b.h >= 9) {
                for (float offset : {-2.0f, 1.0f}) {
                    d->AddLine({b.x + 2, b.y + b.h / 2 + offset}, {b.x + b.w - 2, b.y + b.h / 2 + offset}, E::Frost200(0.7f), 1);
                }
            }
        }
    }
    d->PopClipRect();
}

void DrawSkillForce(ImDrawList* d,const ChromeParams& p,bool foreground) {
    const auto& sf=p.skillForce;if(!sf.shown)return;
    E::white=ImGui::GetFontTexUvWhitePixel();
    const E::Tone accent=sf.force?E::Tone{108,170,246}:E::Gold;
    d->PushClipRect({p.x+2,p.y+28},{p.x+p.w-2,p.y+p.h-2},true);
    for(int i=0;i<sf.tabCount && i<8;++i) {
        const auto& tab=sf.tabs[i];const auto& r=tab.rect;
        if(!foreground) {
            d->AddRectFilled({r.x-2,r.y-2},{r.x+r.w+2,r.y+r.h+2},E::Ink900(1),2);
            if(tab.selected || tab.hover)d->AddRectFilled({r.x-1,r.y-1},{r.x+r.w+1,r.y+r.h+1},accent(tab.selected?0.18f:0.08f),1);
        } else {
            d->AddRect({r.x-1.5f,r.y-1.5f},{r.x+r.w+1.5f,r.y+r.h+1.5f},tab.selected?accent(0.95f):tab.hover?accent(0.65f):E::Frost600(0.6f),2);
            if(tab.selected) d->AddLine({r.x+3,r.y+r.h+3},{r.x+r.w-3,r.y+r.h+3},accent(0.95f),1);
        }
    }
    DrawEtherFooter(d, sf.hasFooter, sf.footer, accent, foreground);
    d->PushClipRect({sf.viewport.x,sf.viewport.y},{sf.viewport.x+sf.viewport.w,sf.viewport.y+sf.viewport.h},true);
    for(int i=0;i<sf.rowCount && i<48;++i) {
        const auto& row=sf.rows[i];const auto& r=row.rect;const auto& icon=row.icon;
        d->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
        if(!foreground) {
            E::Quad(d,{r.x,r.y},{r.x+r.w,r.y},{r.x+r.w,r.y+r.h},{r.x,r.y+r.h},E::Ink800(0.97f),E::Ink800(0.97f),E::Ink900(0.99f),E::Ink900(0.99f));
            if(row.hover)d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},accent(0.06f));
            d->AddRectFilled({icon.x,icon.y},{icon.x+icon.w,icon.y+icon.h},E::Ink900(1),1);
            if(row.hasExp) {
                const auto& bar=row.track;
                d->AddRectFilled({bar.x,bar.y},{bar.x+bar.w,bar.y+bar.h},E::Ink900(1),1);
                d->AddRect({bar.x+0.5f,bar.y+0.5f},{bar.x+bar.w-0.5f,bar.y+bar.h-0.5f},E::Frost600(0.6f),1);
                const float end=bar.x+2+(bar.w-4)*(std::clamp)(row.progress,0.0f,1.0f);
                if(end>bar.x+2)E::Quad(d,{bar.x+2,bar.y+2},{end,bar.y+2},{end,bar.y+bar.h-2},{bar.x+2,bar.y+bar.h-2},accent(0.95f),accent(0.95f),accent(0.5f),accent(0.5f));
            }
        } else {
            d->AddLine({r.x+3,r.y+r.h-0.5f},{r.x+r.w-3,r.y+r.h-0.5f},E::Frost600(0.32f),1);
            d->AddRect({icon.x+0.5f,icon.y+0.5f},{icon.x+icon.w-0.5f,icon.y+icon.h-0.5f},row.hover?accent(0.9f):E::Frost600(0.7f),1);
            if(row.hasExp && textFont && row.percent[0]) {
                const auto& value=row.expText;
                d->PushClipRect({value.x,value.y-1},{value.x+value.w,value.y+value.h+1},true);
                const auto size=textFont->CalcTextSizeA(9,FLT_MAX,0,row.percent);
                const ImVec2 at{std::floor(value.x+value.w-size.x),std::floor(value.y+(value.h-9)/2)};
                d->AddText(textFont,9,{at.x+1,at.y+1},E::Ink900(1),row.percent);
                d->AddText(textFont,9,at,E::Frost200(1),row.percent);d->PopClipRect();
            }
        }
        d->PopClipRect();
    }
    for(int i=0;i<sf.sectionCount && i<8;++i) {
        const auto& section=sf.sections[i];const auto& r=section.rect;
        if(!foreground) {
            E::Quad(d,{r.x,r.y},{r.x+r.w,r.y},{r.x+r.w,r.y+r.h},{r.x,r.y+r.h},E::Ink600(1),E::Ink600(1),E::Ink800(1),E::Ink800(1));
            if(section.hover)d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},accent(0.10f));
        } else {
            d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},E::Frost600(0.65f),1);
            d->AddLine({r.x+1,r.y+3},{r.x+1,r.y+r.h-3},accent(0.8f),1);
            const float cx=r.x+8,cy=r.y+r.h/2;
            d->AddLine({cx-3,cy},{cx+3,cy},accent(0.95f),1);
            if(!section.expanded)d->AddLine({cx,cy-3},{cx,cy+3},accent(0.95f),1);
        }
    }
    d->PopClipRect();
    DrawEtherScrollbar(d, sf.hasScroll, sf.scroll, sf.scrollButtons, sf.hasThumb, sf.thumb, accent, foreground);
    d->PopClipRect();
}

namespace {
void DrawEtherBarGauge(ImDrawList* d, const ChromeParams::Well& bar, float ratio, ImU32 topCol, ImU32 botCol, bool ticks) {
    if (bar.w <= 2.0f || bar.h <= 2.0f) return;
    E::Quad(d, {bar.x, bar.y}, {bar.x + bar.w, bar.y}, {bar.x + bar.w, bar.y + bar.h}, {bar.x, bar.y + bar.h},
        E::Ink900(0.96f), E::Ink900(0.96f), E::Ink800(0.94f), E::Ink800(0.94f));
    const float fillW = (bar.w - 2.0f) * (std::clamp)(ratio, 0.0f, 1.0f);
    if (fillW > 0.5f) {
        const float fx0 = bar.x + 1.0f, fx1 = fx0 + fillW, fy0 = bar.y + 1.0f, fy1 = bar.y + bar.h - 1.0f;
        E::Quad(d, {fx0, fy0}, {fx1, fy0}, {fx1, fy1}, {fx0, fy1}, topCol, topCol, botCol, botCol);
        E::Hairline(d, fx0, fx1, fy0, 1, E::Frost100(0.28f), E::Frost100(0.08f));
    }
    if (ticks && bar.w >= 40.0f) {
        for (int k = 1; k < 4; ++k) {
            const float tx = std::floor(bar.x + bar.w * 0.25f * static_cast<float>(k));
            d->AddLine({tx, bar.y + bar.h - 3.0f}, {tx, bar.y + bar.h - 0.5f}, E::Frost100(0.24f), 1.0f);
        }
    }
    d->AddRect({bar.x + 0.5f, bar.y + 0.5f}, {bar.x + bar.w - 0.5f, bar.y + bar.h - 0.5f}, E::Frost600(0.62f), 1.0f);
}

void DrawEtherTextShadow(ImDrawList* d, float size, ImVec2 at, ImU32 col, const char* txt) {
    if (!textFont || !txt || !txt[0]) return;
    at = {std::floor(at.x), std::floor(at.y)};
    d->AddText(textFont, size, {at.x + 1.0f, at.y + 1.0f}, E::Ink900(0.95f), txt);
    d->AddText(textFont, size, at, col, txt);
}
} // namespace

void DrawSummoner(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& s = p.summoner;
    if (!s.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const E::Tone accent = E::Violet;

    if (s.hasDock) {
        if (!foreground) {
            DrawEtherButtonPlate(d, s.dock, false);
        } else {
            const auto& b = s.dock.rect;
            DrawEtherButtonPlate(d, s.dock, true);
            const float shift = s.dock.pressed ? 0.5f : 0.0f;
            const float cx = b.x + b.w * 0.5f + shift, cy = b.y + b.h * 0.5f + shift;
            const ImU32 ink = s.dock.hover ? E::GoldHigh(1.0f) : E::Frost200(0.92f);
            d->AddLine({cx - 4.0f, cy - 2.5f}, {cx - 1.5f, cy}, ink, 1.2f);
            d->AddLine({cx - 1.5f, cy}, {cx - 4.0f, cy + 2.5f}, ink, 1.2f);
            d->AddLine({cx + 4.0f, cy - 2.5f}, {cx + 1.5f, cy}, ink, 1.2f);
            d->AddLine({cx + 1.5f, cy}, {cx + 4.0f, cy + 2.5f}, ink, 1.2f);
        }
    }

    d->PushClipRect({p.x + 2, p.y + 28}, {p.x + p.w - 2, p.y + p.h - 2}, true);
    DrawEtherFooter(d, s.hasFooter, s.footer, accent, foreground);

    constexpr E::Tone hpHigh{236, 84, 96}, hpLow{142, 26, 44}, fpHigh{108, 170, 246}, fpLow{38, 76, 168};

    d->PushClipRect({s.viewport.x, s.viewport.y}, {s.viewport.x + s.viewport.w, s.viewport.y + s.viewport.h}, true);
    for (int i = 0; i < s.unitCount && i < 16; ++i) {
        const auto& u = s.units[i];
        const auto& r = u.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        const bool sealed = u.state == 3;
        const bool unusable = u.state == 1;
        d->PushClipRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, true);
        if (!foreground) {
            const ImU32 cardTop = sealed ? E::Ink900(0.88f)
                : (unusable ? IM_COL32(34, 22, 30, 242) : E::Ink800(0.97f));
            const ImU32 cardBot = sealed ? E::Ink900(0.94f)
                : (unusable ? IM_COL32(20, 14, 22, 248) : E::Ink900(0.99f));
            E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, cardTop, cardTop, cardBot, cardBot);
            if (u.hover && !sealed && !unusable) {
                d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, accent(0.08f));
            }
            if (u.icon.w > 0.0f && u.icon.h > 0.0f) {
                d->AddRectFilled({u.icon.x, u.icon.y}, {u.icon.x + u.icon.w, u.icon.y + u.icon.h}, E::Ink900(1.0f), 1.5f);
            }
            if (u.hasBars) {
                DrawEtherBarGauge(d, u.hpBar, u.hpProgress, hpHigh(1.0f), hpLow(1.0f), true);
                DrawEtherBarGauge(d, u.fpBar, u.fpProgress, fpHigh(1.0f), fpLow(1.0f), true);
                // EXP matches the Force/Skill gold gauge style cleanly inside each card.
                DrawEtherBarGauge(d, u.expBar, u.expProgress, E::Gold(0.95f), E::Gold(0.50f), false);
            }
        } else {
            if (u.hasBars && textFont) {
                const float capX = u.hpBar.x - 22.0f;
                DrawEtherTextShadow(d, 9.0f, {capX, u.hpBar.y + (u.hpBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(0.82f), "HP");
                DrawEtherTextShadow(d, 9.0f, {capX, u.fpBar.y + (u.fpBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(0.82f), "FP");
                DrawEtherTextShadow(d, 9.0f, {capX, u.expBar.y + (u.expBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost400(0.82f), "EXP");
                const auto drawRightIn = [&](const ChromeParams::Well& bar, const char* txt, ImU32 col) {
                    if (!txt || !txt[0] || bar.w <= 8.0f) return;
                    const auto sz = textFont->CalcTextSizeA(9.0f, FLT_MAX, 0, txt);
                    DrawEtherTextShadow(d, 9.0f, {bar.x + bar.w - 4.0f - sz.x, bar.y + (bar.h - 9.0f) * 0.5f - 0.5f}, col, txt);
                };
                drawRightIn(u.hpBar, u.hpText, E::Frost100(1.0f));
                drawRightIn(u.fpBar, u.fpText, E::Frost100(1.0f));
                if (u.expText[0]) {
                    const auto sz = textFont->CalcTextSizeA(9.0f, FLT_MAX, 0, u.expText);
                    const float rx = u.hpBar.x + u.hpBar.w;
                    DrawEtherTextShadow(d, 9.0f, {rx - sz.x, u.expBar.y + (u.expBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(1.0f), u.expText);
                }
            }
            // Native RecallUnitTint (+2436) is hidden so we paint distinct foreground
            // dimming / unusable tints across sealed (state == 3) and blocked (state == 1) units.
            if (sealed) {
                d->AddRectFilled({r.x + 1, r.y + 1}, {r.x + r.w - 1, r.y + r.h - 1}, E::Ink900(0.62f));
            } else if (unusable) {
                d->AddRectFilled({r.x + 1, r.y + 1}, {r.x + r.w - 1, r.y + r.h - 1}, IM_COL32(138, 30, 44, 108));
                d->AddRectFilled({r.x + 1, r.y + 4}, {r.x + 2.5f, r.y + r.h - 4}, IM_COL32(224, 80, 98, 220));
            } else if (u.hover || u.state == 2) {
                d->AddRectFilled({r.x + 1, r.y + 4}, {r.x + 2.5f, r.y + r.h - 4},
                    u.hover ? accent(0.90f) : E::Frost400(0.35f));
            }
            d->AddLine({r.x + 3, r.y + r.h - 0.5f}, {r.x + r.w - 3, r.y + r.h - 0.5f},
                E::Frost600(sealed ? 0.16f : 0.34f), 1.0f);
            if (u.icon.w > 0.0f && u.icon.h > 0.0f) {
                const ImU32 iconEdge = sealed ? E::Frost600(0.28f)
                    : (unusable ? IM_COL32(214, 76, 94, 195)
                    : (u.hover ? accent(0.92f) : (u.state == 2 ? E::Gold(0.65f) : E::Frost600(0.68f))));
                d->AddRect({u.icon.x + 0.5f, u.icon.y + 0.5f}, {u.icon.x + u.icon.w - 0.5f, u.icon.y + u.icon.h - 0.5f}, iconEdge, 1.5f);
            }
        }
        d->PopClipRect();
    }
    d->PopClipRect();
    DrawEtherScrollbar(d, s.hasScroll, s.scroll, s.scrollButtons, s.hasThumb, s.thumb, accent, foreground);
    d->PopClipRect();
}

void DrawMobControl(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& mc = p.mobControl;
    if (!mc.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const E::Tone accent = E::Violet;
    constexpr E::Tone hpHigh{236, 84, 96}, hpLow{142, 26, 44}, fpHigh{108, 170, 246}, fpLow{38, 76, 168};

    // Draw the slide-out command tray strictly to the right of the main HUD panel so closing hides it completely.
    if (mc.hasTray && mc.tray.w > 2.0f && mc.tray.h > 2.0f && mc.tray.x + mc.tray.w > p.x + p.w + 1.0f) {
        const auto& tr = mc.tray;
        d->PushClipRect({p.x + p.w - 1.0f, tr.y - 1.0f}, {tr.x + tr.w + 1.0f, tr.y + tr.h + 1.0f}, true);
        if (!foreground) {
            E::Quad(d, {tr.x, tr.y}, {tr.x + tr.w, tr.y}, {tr.x + tr.w, tr.y + tr.h}, {tr.x, tr.y + tr.h},
                E::Ink800(0.95f), E::Ink800(0.95f), E::Ink900(0.98f), E::Ink900(0.98f));
            E::Quad(d, {tr.x, tr.y}, {tr.x + tr.w, tr.y}, {tr.x + tr.w, tr.y + (std::min)(10.0f, tr.h)}, {tr.x, tr.y + (std::min)(10.0f, tr.h)},
                accent(0.10f), accent(0.10f), accent(0.0f), accent(0.0f));
            for (int i = 0; i < mc.cmdCount && i < 3; ++i) {
                const auto& c = mc.cmds[i];
                const auto& r = c.rect;
                if (r.w <= 2.0f || r.h <= 2.0f) continue;
                d->AddRectFilled({r.x + 1.0f, r.y + 1.0f}, {r.x + r.w - 1.0f, r.y + r.h - 1.0f}, E::Ink900(0.92f), 1.5f);
                if (c.hover || c.pressed) {
                    d->AddRectFilled({r.x + 1.0f, r.y + 1.0f}, {r.x + r.w - 1.0f, r.y + r.h - 1.0f},
                        accent(c.pressed ? 0.24f : 0.12f), 1.5f);
                }
            }
        } else {
            d->AddRect({tr.x + 0.5f, tr.y + 0.5f}, {tr.x + tr.w - 0.5f, tr.y + tr.h - 0.5f}, E::Frost600(0.75f), 1.5f);
            E::Hairline(d, tr.x + 2.0f, tr.x + tr.w - 2.0f, tr.y + 1.0f, 1, E::Gold(0.55f), E::Gold(0.18f));
            for (int i = 0; i < mc.cmdCount && i < 3; ++i) {
                const auto& c = mc.cmds[i];
                const auto& r = c.rect;
                if (r.w <= 2.0f || r.h <= 2.0f) continue;
                const ImU32 edge = c.pressed ? E::GoldHigh(1.0f) : (c.hover ? accent(0.95f) : E::Frost600(0.45f));
                d->AddRect({r.x + 1.5f, r.y + 1.5f}, {r.x + r.w - 1.5f, r.y + r.h - 1.5f}, edge, 1.5f);
            }
        }
        d->PopClipRect();
    }

    d->PushClipRect({p.x, p.y}, {p.x + p.w, p.y + p.h}, true);
    if (!foreground) {
        E::Quad(d, {p.x, p.y}, {p.x + p.w, p.y}, {p.x + p.w, p.y + p.h}, {p.x, p.y + p.h},
            E::Ink800(0.92f), E::Ink800(0.92f), E::Ink900(0.97f), E::Ink900(0.97f));
        E::Quad(d, {p.x, p.y}, {p.x + p.w, p.y}, {p.x + p.w, p.y + 14.0f}, {p.x, p.y + 14.0f},
            accent(0.14f), accent(0.14f), accent(0.0f), accent(0.0f));
        d->AddRectFilled({p.x + 1.0f, p.y + 1.0f}, {p.x + p.w - 1.0f, p.y + 14.0f}, E::Ink900(0.42f));

        if (mc.hasLevel && mc.levelBox.w > 2.0f && mc.levelBox.h > 2.0f) {
            d->AddRectFilled({mc.levelBox.x, mc.levelBox.y}, {mc.levelBox.x + mc.levelBox.w, mc.levelBox.y + mc.levelBox.h},
                E::Ink900(0.96f), 1.5f);
        }
        if (mc.hasActionIcon && mc.actionIcon.w > 2.0f && mc.actionIcon.h > 2.0f) {
            d->AddRectFilled({mc.actionIcon.x - 1.0f, mc.actionIcon.y - 1.0f},
                {mc.actionIcon.x + mc.actionIcon.w + 1.0f, mc.actionIcon.y + mc.actionIcon.h + 1.0f}, E::Ink900(1.0f), 1.5f);
        }
        DrawEtherBarGauge(d, mc.hpBar, mc.hpProgress, hpHigh(1.0f), hpLow(1.0f), true);
        DrawEtherBarGauge(d, mc.fpBar, mc.fpProgress, fpHigh(1.0f), fpLow(1.0f), true);
        DrawEtherBarGauge(d, mc.expBar, mc.expProgress, E::Gold(0.95f), E::Gold(0.50f), false);

        if (mc.hasTab && mc.tab.w > 2.0f && mc.tab.h > 2.0f) {
            const auto& tb = mc.tab;
            d->AddRectFilled({tb.x, tb.y}, {tb.x + tb.w, tb.y + tb.h}, mc.tabHover ? E::Ink600(0.96f) : E::Ink800(0.92f), 1.5f);
            if (mc.tabHover) d->AddRectFilled({tb.x, tb.y}, {tb.x + tb.w, tb.y + tb.h}, accent(0.14f), 1.5f);
        }
    } else {
        d->AddRect({p.x + 0.5f, p.y + 0.5f}, {p.x + p.w - 0.5f, p.y + p.h - 0.5f}, E::Frost600(0.84f), 2.0f);
        E::Hairline(d, p.x + 3.0f, p.x + p.w - 3.0f, p.y + 1.0f, 1, E::GoldHigh(0.76f), E::Gold(0.24f));
        d->AddLine({p.x + 1.0f, p.y + 14.0f}, {p.x + p.w - 1.0f, p.y + 14.0f}, E::Frost600(0.32f), 1.0f);

        if (mc.hasLevel && mc.levelBox.w > 2.0f && mc.levelBox.h > 2.0f) {
            d->AddRect({mc.levelBox.x + 0.5f, mc.levelBox.y + 0.5f},
                {mc.levelBox.x + mc.levelBox.w - 0.5f, mc.levelBox.y + mc.levelBox.h - 0.5f}, E::Gold(0.45f), 1.5f);
        }
        if (mc.hasActionIcon && mc.actionIcon.w > 2.0f && mc.actionIcon.h > 2.0f) {
            d->AddRect({mc.actionIcon.x - 0.5f, mc.actionIcon.y - 0.5f},
                {mc.actionIcon.x + mc.actionIcon.w + 0.5f, mc.actionIcon.y + mc.actionIcon.h + 0.5f}, E::Frost600(0.75f), 1.5f);
        }
        if (textFont) {
            if (mc.hpBar.w > 2.0f) {
                DrawEtherTextShadow(d, 9.0f, {p.x + 4.0f, mc.hpBar.y + (mc.hpBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(0.86f), "HP");
            }
            if (mc.fpBar.w > 2.0f) {
                DrawEtherTextShadow(d, 9.0f, {p.x + 4.0f, mc.fpBar.y + (mc.fpBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(0.86f), "FP");
            }
            const auto drawRightIn = [&](const ChromeParams::Well& bar, const char* txt, ImU32 col) {
                if (!txt || !txt[0] || bar.w <= 8.0f) return;
                const auto sz = textFont->CalcTextSizeA(9.0f, FLT_MAX, 0, txt);
                DrawEtherTextShadow(d, 9.0f, {bar.x + bar.w - 4.0f - sz.x, bar.y + (bar.h - 9.0f) * 0.5f - 0.5f}, col, txt);
            };
            drawRightIn(mc.hpBar, mc.hpText, E::Frost100(1.0f));
            drawRightIn(mc.fpBar, mc.fpText, E::Frost100(1.0f));
            if (mc.expText[0] && mc.hpBar.w > 8.0f) {
                const auto sz = textFont->CalcTextSizeA(9.0f, FLT_MAX, 0, mc.expText);
                const float rx = mc.hpBar.x + mc.hpBar.w;
                DrawEtherTextShadow(d, 9.0f, {rx - sz.x, mc.expBar.y + (mc.expBar.h - 9.0f) * 0.5f - 0.5f}, E::Frost200(1.0f), mc.expText);
            }
        }
        if (mc.hasTab && mc.tab.w > 2.0f && mc.tab.h > 2.0f) {
            const auto& tb = mc.tab;
            d->AddRect({tb.x + 0.5f, tb.y + 0.5f}, {tb.x + tb.w - 0.5f, tb.y + tb.h - 0.5f},
                mc.tabHover ? accent(0.95f) : E::Frost600(0.75f), 1.5f);
            const float cx = tb.x + tb.w * 0.5f, cy = tb.y + tb.h * 0.5f;
            const float dir = mc.trayOpen ? -1.0f : 1.0f;
            const ImU32 ink = mc.tabHover ? E::GoldHigh(1.0f) : E::Frost200(0.92f);
            d->AddLine({cx - dir * 1.5f, cy - 3.0f}, {cx + dir * 2.0f, cy}, ink, 1.3f);
            d->AddLine({cx + dir * 2.0f, cy}, {cx - dir * 1.5f, cy + 3.0f}, ink, 1.3f);
        }
    }
    d->PopClipRect();
}

float PotionFillEnd(const ChromeParams::PotionControls& c) {
    if(c.track.w<=4) return c.track.x;
    return (std::clamp)(c.thumb.x+c.thumb.w*0.5f,c.track.x+2,c.track.x+c.track.w-2);
}

void DrawPotionControls(ImDrawList* d, const ChromeParams& p, bool foreground) {
    E::white=ImGui::GetFontTexUvWhitePixel();
    const E::Tone accents[]={{236,84,96},{108,170,246},{120,214,158}};
    for(int i=0;i<p.macroGroupCount && i<3;++i) {
        const auto& g=p.macroGroups[i];const auto& c=g.potion;
        if(!g.expanded || !c.shown) continue;
        const auto accent=accents[g.accent>=0 && g.accent<3?g.accent:0];
        d->PushClipRect({g.x,g.y+18},{g.x+g.w,g.y+g.h},true);
        if(!foreground) {
            // The separate native backing is hidden, while the item itself is
            // drawn later with its original icon, count and drag/drop behavior.
            const auto& s=c.slot;
            E::Quad(d,{s.x,s.y},{s.x+s.w,s.y},{s.x+s.w,s.y+s.h},{s.x,s.y+s.h},E::Ink800(1),E::Ink800(1),E::Ink900(1),E::Ink900(1));
            d->AddRect({s.x+2,s.y+2},{s.x+s.w-2,s.y+s.h-2},E::Frost600(0.16f),1);
            const auto& t=c.track;
            d->AddRectFilled({t.x,t.y},{t.x+t.w,t.y+t.h},E::Ink900(1),2);
            d->AddRect({t.x+0.5f,t.y+0.5f},{t.x+t.w-0.5f,t.y+t.h-0.5f},E::Frost600(0.65f),2);
            const float fill=PotionFillEnd(c)-(t.x+2),alpha=c.disabled?0.35f:0.9f;
            if(fill>0) E::Quad(d,{t.x+2,t.y+2},{t.x+2+fill,t.y+2},{t.x+2+fill,t.y+t.h-2},{t.x+2,t.y+t.h-2},accent(alpha),accent(alpha),accent(alpha*0.45f),accent(alpha*0.45f));
            const auto& n=c.spin;
            d->AddRectFilled({n.x,n.y},{n.x+n.w,n.y+n.h},E::Ink900(1),2);
        } else {
            const auto& t=c.thumb;
            d->AddRectFilled({t.x,t.y},{t.x+t.w,t.y+t.h},c.pressed?E::Ink900(1):E::Ink600(1),1);
            d->AddRect({t.x+0.5f,t.y+0.5f},{t.x+t.w-0.5f,t.y+t.h-0.5f},accent(c.disabled?0.3f:c.hover||c.pressed?1.0f:0.75f),1);
            const float cx=std::floor(t.x+t.w*0.5f)+0.5f;
            if(t.w>=5) d->AddLine({cx,t.y+3},{cx,t.y+t.h-3},E::Frost200(c.disabled?0.25f:0.85f),1);
            for(int j=0;j<2;++j) {
                const auto& b=c.arrows[j];const auto& r=b.rect;
                const float a=b.disabled?0.30f:1.0f;
                d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},b.pressed?E::Ink900(1):E::Ink600(1),1);
                if(b.hover && !b.disabled) d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Gold(b.pressed?0.22f:0.12f),1);
                d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},b.hover?E::Gold(0.85f*a):E::Frost600(0.65f*a),1);
                const float mx=std::floor(r.x+r.w*0.5f)+(b.pressed?1.0f:0.0f),my=std::floor(r.y+r.h*0.5f)+(b.pressed?1.0f:0.0f),dir=j?1.0f:-1.0f;
                d->AddTriangleFilled({mx+dir*1.5f,my},{mx-dir*1.5f,my-2.5f},{mx-dir*1.5f,my+2.5f},b.hover?E::GoldHigh(a):E::Frost200(a));
            }
            // Thin outlines stay outside the text/icon interior.
            const auto& n=c.input;
            d->AddRect({n.x+0.5f,n.y+0.5f},{n.x+n.w-0.5f,n.y+n.h-0.5f},E::Frost600(0.65f),1);
            const auto& s=c.slot;
            d->AddRect({s.x+0.5f,s.y+0.5f},{s.x+s.w-0.5f,s.y+s.h-0.5f},E::Frost600(0.85f),1);
            const float arm=5;
            d->AddLine({s.x+1,s.y+arm},{s.x+1,s.y+1},E::Gold(0.65f),1);
            d->AddLine({s.x+1,s.y+1},{s.x+arm,s.y+1},E::Gold(0.65f),1);
        }
        d->PopClipRect();
    }
}

void DrawMacroPages(ImDrawList* d,const ChromeParams& p,bool foreground) {
    E::white=ImGui::GetFontTexUvWhitePixel();
    for(int i=0;i<p.macroGroupCount && i<3;++i) {
        const auto& g=p.macroGroups[i];if(!g.expanded)continue;
        const E::Tone accent=g.accent==4?E::Violet:E::Gold;
        d->PushClipRect({g.x,g.y+18},{g.x+g.w,g.y+g.h},true);
        for(int j=0;j<g.actionCount && j<10;++j) {
            const auto& cell=g.actions[j];const auto& r=cell.rect;
            if(!foreground) {
                E::Quad(d,{r.x-1,r.y-1},{r.x+r.w+1,r.y-1},{r.x+r.w+1,r.y+r.h+1},{r.x-1,r.y+r.h+1},E::Ink800(1),E::Ink800(1),E::Ink900(1),E::Ink900(1));
            } else {
                d->AddRect({r.x-0.5f,r.y-0.5f},{r.x+r.w+0.5f,r.y+r.h+0.5f},cell.hover?E::Gold(0.95f):cell.occupied?E::Gold(0.55f):E::Frost600(0.65f),1);
                if(textFont) {
                    char number[4];snprintf(number,sizeof(number),"%d",j+1);
                    const float size=cell.occupied?9.0f:11.0f;
                    const ImVec2 measure=textFont->CalcTextSizeA(size,FLT_MAX,0,number);
                    const ImVec2 at=cell.occupied?ImVec2{r.x+2,r.y+1}:ImVec2{std::floor(r.x+(r.w-measure.x)/2),std::floor(r.y+(r.h-size)/2)};
                    // Small occupied-slot keycaps leave native cooldown centres
                    // and bottom quantities visible; empty slots use ghost digits.
                    if(cell.occupied) d->AddRectFilled({r.x+1,r.y+1},{r.x+measure.x+4,r.y+11},E::Ink900(0.96f),1);
                    d->AddText(textFont,size,at,cell.occupied?E::GoldHigh(0.95f):E::Frost400(0.65f),number);
                }
            }
        }
        for(int j=0;j<g.chatCount && j<5;++j) {
            const auto& field=g.chat[j];const auto& r=field.rect;
            if(!foreground) {
                d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(1),1);
                const float x=r.x-16;
                d->AddRectFilled({x,r.y},{x+12,r.y+r.h},E::Ink800(1),1);
                d->AddRect({x+0.5f,r.y+0.5f},{x+11.5f,r.y+r.h-0.5f},E::Frost600(0.55f),1);
                if(textFont) {
                    char number[4];snprintf(number,sizeof(number),"%d",j+1);
                    const ImVec2 measure=textFont->CalcTextSizeA(10,FLT_MAX,0,number);
                    d->AddText(textFont,10,{std::floor(x+(12-measure.x)/2),std::floor(r.y+(r.h-10)/2)},accent(0.85f),number);
                }
            } else {
                const float a=field.disabled?0.30f:1.0f;
                d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},field.focused?accent(0.95f*a):field.hover?accent(0.65f*a):E::Frost600(0.65f*a),1);
            }
        }
        if(foreground && g.hasAuto) {
            const auto& b=g.autoButton;const auto& r=b.rect;const float a=b.disabled?0.35f:1.0f;
            d->PushClipRect({r.x,r.y},{r.x+r.w,r.y+r.h},true);
            d->AddRectFilled({r.x,r.y},{r.x+r.w,r.y+r.h},E::Ink900(1),1);
            if(b.hover && !b.disabled)d->AddRectFilled({r.x+1,r.y+1},{r.x+r.w-1,r.y+r.h-1},accent(b.pressed?0.22f:0.10f),1);
            d->AddRect({r.x+0.5f,r.y+0.5f},{r.x+r.w-0.5f,r.y+r.h-0.5f},accent((b.hover?0.95f:0.60f)*a),1);
            if(textFont) {
                const char* roman=g.autoOrdinal==3?"III":g.autoOrdinal==2?"II":"I";
                const ImVec2 measure=textFont->CalcTextSizeA(11,FLT_MAX,0,roman),label=textFont->CalcTextSizeA(9,FLT_MAX,0,"AUTO");
                const float shift=b.pressed?1.0f:0.0f;
                d->AddText(textFont,11,{std::floor(r.x+(r.w-measure.x)/2)+shift,r.y+4+shift},accent(a),roman);
                d->AddText(textFont,9,{std::floor(r.x+(r.w-label.x)/2)+shift,r.y+r.h-12+shift},E::Frost200(a),"AUTO");
            }
            d->PopClipRect();
        }
        d->PopClipRect();
    }
}

void DrawMacroGroups(ImDrawList* d, const ChromeParams& p, bool foreground) {
    E::white=ImGui::GetFontTexUvWhitePixel();
    for(int i=0;i<p.macroGroupCount && i<3;++i) {
        const auto& g=p.macroGroups[i];
        if(!(g.w>=60 && g.h>=16)) continue;
        d->PushClipRect({g.x,g.y},{g.x+g.w,g.y+g.h},true);
        const E::Tone accents[]={{236,84,96},{108,170,246},{120,214,158},E::Gold,E::Violet};
        const E::Tone accent=accents[g.accent>=0 && g.accent<5?g.accent:3];
        const float right=g.x+g.w,bottom=g.y+g.h,header=(std::min)(18.0f,g.h);
        if(!foreground) {
            E::Quad(d,{g.x,g.y},{right,g.y},{right,bottom},{g.x,bottom},E::Ink800(0.98f),E::Ink800(0.98f),E::Ink900(0.99f),E::Ink900(0.99f));
            E::Quad(d,{g.x,g.y},{right,g.y},{right,g.y+header},{g.x,g.y+header},E::Ink600(1),E::Ink600(1),E::Ink800(1),E::Ink800(1));
            if(g.hover) d->AddRectFilled({g.x,g.y},{right,g.y+header},accent(0.09f));
            E::Hairline(d,g.x+14,right-14,g.y+header-1,1,accent(0.70f),accent(0.10f));
            if(g.expanded) for(int j=0;j<g.wellCount && j<12;++j) {
                const auto& w=g.wells[j];
                d->AddRectFilled({w.x-1,w.y-1},{w.x+w.w+1,w.y+w.h+1},E::Ink900(1),2);
                d->AddRect({w.x-1,w.y-1},{w.x+w.w+1,w.y+w.h+1},E::Frost600(0.50f),2);
            }
        } else {
            // Frame and fold mark only: no overlay over native values, icons or text inputs.
            d->AddRect({g.x+0.5f,g.y+0.5f},{right-0.5f,bottom-0.5f},E::Frost600(0.60f),2);
            d->AddLine({g.x+1,g.y+3},{g.x+1,g.y+header-3},accent(0.85f),2);
            const float cx=g.x+8,cy=g.y+header*0.5f;
            d->AddLine({cx-3,cy},{cx+3,cy},accent(0.95f),1);
            if(!g.expanded) d->AddLine({cx,cy-3},{cx,cy+3},accent(0.95f),1);
            d->AddLine({right-10,g.y+3},{right-4,g.y+3},E::Gold(0.50f),1);
        }
        d->PopClipRect();
    }
}

void DrawMacroTabs(ImDrawList* d, const ChromeParams& p) {
    if (!textFont) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    for (const auto& t : p.macroTabs) {
        if (!t.shown || t.w < 40 || t.h < 16 || !t.label[0]) continue;
        d->PushClipRect({t.x, t.y}, {t.x + t.w, t.y + t.h}, true);
        d->AddRectFilled({t.x, t.y}, {t.x + t.w, t.y + t.h}, E::Ink900(1));
        E::Quad(d, {t.x+1,t.y+1}, {t.x+t.w-1,t.y+1}, {t.x+t.w-1,t.y+t.h-1}, {t.x+1,t.y+t.h-1},
            t.active ? E::Ink600(1) : E::Ink800(1), t.active ? E::Ink600(1) : E::Ink800(1), E::Ink900(1), E::Ink900(1));
        if (t.hover) d->AddRectFilled({t.x+1,t.y+1}, {t.x+t.w-1,t.y+t.h-1}, E::Violet(0.15f));
        const float alpha = t.disabled ? 0.4f : 1.0f;
        d->AddRect({t.x+0.5f,t.y+0.5f}, {t.x+t.w-0.5f,t.y+t.h-0.5f}, t.active ? E::Gold(0.85f*alpha) : E::Frost600(0.5f*alpha), 2.0f);
        if (t.active) E::Hairline(d,t.x+4,t.x+t.w-4,t.y+t.h-2,1,E::Gold(0.2f),E::GoldHigh(alpha));
        float size = 11.0f;
        ImVec2 text = textFont->CalcTextSizeA(size, FLT_MAX, 0, t.label);
        if (text.x > t.w - 8) { size = 9.0f; text = textFont->CalcTextSizeA(size, FLT_MAX, 0, t.label); }
        const ImVec2 at{std::floor(t.x+(t.w-text.x)*0.5f),std::floor(t.y+(t.h-size)*0.5f)};
        d->AddText(textFont,size,{at.x+1,at.y+1},E::Ink900(alpha),t.label);
        d->AddText(textFont,size,at,t.active ? E::GoldHigh(alpha) : E::Frost200(alpha),t.label);
        d->PopClipRect();
    }
}

void DrawFrame(ImDrawList* d, const ChromeParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    if(p.radar.shown){DrawRadar(d,p,true);return;}
    if(p.ore.shown){DrawOre(d,p,true);return;}
    if(p.mobControl.shown){DrawMobControl(d,p,true);return;}
    if(p.progress.shown){DrawQuestProgress(d,p,true);return;}
    if(p.chat.shown){DrawChat(d,p,true);return;}
    if(p.dialog.shown){DrawDialog(d,p,true);return;}
    if(p.combineResult.shown){DrawCombineResult(d,p,true);return;}
    if(p.briefing.shown){DrawBriefing(d,p,true);return;}
    if(p.questReward.shown){DrawQuestReward(d,p,true);return;}
    if(p.contentOnly) return;
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    DrawMacroTabs(d,p);
    DrawMacroGroups(d,p,true);
    DrawPotionControls(d,p,true);
    DrawMacroPages(d,p,true);
    DrawSkillForce(d,p,true);
    DrawInventorySlots(d,p,true);
    DrawJournal(d,p,true);
    DrawBuddy(d,p,true);
    DrawOption(d,p,true);
    DrawMailbox(d,p,true);
    DrawSummoner(d,p,true);
    DrawShop(d,p,true);
    DrawCombine(d,p,true);
    DrawUpgrade(d,p,true);
    DrawCharInfo(d,p,true);
    DrawHelp(d,p,true);
    DrawNpcSelect(d,p,true);
    DrawNpcQuest(d,p,true);
    if (p.combine.shown || p.upgrade.shown) {
        d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, E::Frost600(0.62f), 1.5f, 0, 1.0f);
        E::Hairline(d, x0 + 6.0f, x1 - 6.0f, y0 + 0.5f, 1.0f, E::Gold(0.68f), E::Frost400(0.28f));
    } else {
        // Border: gold hairline outside, a cool inset line inside, brackets at the corners.
        d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, E::Gold(0.70f), 0.0f, 0, 1.0f);
        d->AddRect({x0 + 1.5f, y0 + 1.5f}, {x1 - 1.5f, y1 - 1.5f}, E::Frost400(0.10f), 0.0f, 0, 1.0f);
        const float arm = 7.0f; const ImU32 bracket = E::Gold(0.95f);
        const ImVec2 c[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        const float sx[4] = {1, -1, -1, 1}, sy[4] = {1, 1, -1, -1};
        for (int i = 0; i < 4; ++i) {
            d->AddLine({c[i].x, c[i].y + sy[i] * 0.5f}, {c[i].x + sx[i] * arm, c[i].y + sy[i] * 0.5f}, bracket, 1.0f);
            d->AddLine({c[i].x + sx[i] * 0.5f, c[i].y}, {c[i].x + sx[i] * 0.5f, c[i].y + sy[i] * arm}, bracket, 1.0f);
        }
    }
    // Left ornament: the native gem is covered by an Ether jewel chip (a diamond), the same size as the close chip.
    if (p.hasOrnament) {
        const float ox0 = p.ornamentX - 1, oy0 = p.ornamentY - 1, ox1 = p.ornamentX + p.ornamentW + 1, oy1 = p.ornamentY + p.ornamentH + 1;
        E::Quad(d, {ox0, oy0}, {ox1, oy0}, {ox1, oy1}, {ox0, oy1}, E::Ink600(1.0f), E::Ink600(1.0f), E::Ink900(1.0f), E::Ink900(1.0f));
        d->AddRect({ox0 + 0.5f, oy0 + 0.5f}, {ox1 - 0.5f, oy1 - 0.5f}, E::Gold(0.60f), 0.0f, 0, 1.0f);
        const float mx = (ox0 + ox1) * 0.5f, my = (oy0 + oy1) * 0.5f;
        if(p.ornamentIsHelp && textFont) {
            if(p.ornamentHover)d->AddRectFilled({ox0+1,oy0+1},{ox1-1,oy1-1},E::Violet(p.ornamentPressed?0.3f:0.16f));
            const auto size=textFont->CalcTextSizeA(11,FLT_MAX,0,"?");
            const float shift=p.ornamentPressed?1.0f:0.0f;
            d->AddText(textFont,11,{std::floor(mx-size.x/2)+shift,std::floor(my-5.5f)+shift},p.ornamentHover?E::GoldHigh(1):E::Frost200(1),"?");
        } else {
            d->AddQuadFilled({mx, my - 4.0f}, {mx + 4.0f, my}, {mx, my + 4.0f}, {mx - 4.0f, my}, E::Violet(0.85f));
            d->AddQuad({mx, my - 4.0f}, {mx + 4.0f, my}, {mx, my + 4.0f}, {mx - 4.0f, my}, E::GoldHigh(0.90f), 1.0f);
        }
    }
    // Close mark: an opaque chip over the native button, which stays the click target.
    DrawEtherCloseChip(d, p);
}

void DrawShop(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& s = p.shop;
    if (!s.shown) return;
    d->PushClipRect({p.x + 2.0f, p.y + 28.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    for (int i = 0; i < s.tabCount; ++i) {
        const auto& t = s.tabs[i];
        const auto& r = t.rect;
        if (r.w <= 0.0f || r.h <= 0.0f) continue;
        if (!foreground) {
            const ImU32 top = t.selected ? E::Ink600(0.95f)
                : (t.hover ? E::Mix(E::Ink600(0.90f), E::Violet(0.24f), 0.24f) : E::Ink900(0.86f));
            const ImU32 bot = t.selected ? E::Ink800(0.98f) : E::Ink900(0.94f);
            E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, top, top, bot, bot);
        } else {
            const ImU32 rim = t.selected ? E::GoldHigh(0.92f)
                : (t.hover ? E::Gold(0.60f) : E::Frost600(0.48f));
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, rim, 0.0f, 0, 1.0f);
            if (t.selected) {
                d->AddLine({r.x + 2.0f, r.y + r.h - 1.5f}, {r.x + r.w - 2.0f, r.y + r.h - 1.5f}, E::GoldHigh(0.95f), 2.0f);
            }
        }
    }

    if (s.slotCount > 0) {
        float bx0 = s.slots[0].x, by0 = s.slots[0].y;
        float bx1 = s.slots[0].x + s.slots[0].w, by1 = s.slots[0].y + s.slots[0].h;
        for (int i = 1; i < s.slotCount; ++i) {
            bx0 = (std::min)(bx0, s.slots[i].x);
            by0 = (std::min)(by0, s.slots[i].y);
            bx1 = (std::max)(bx1, s.slots[i].x + s.slots[i].w);
            by1 = (std::max)(by1, s.slots[i].y + s.slots[i].h);
        }
        const float boardBot = s.hasPageBg ? (s.pageBg.y + s.pageBg.h + 6.0f) : (by1 + 6.0f);
        if (!foreground) {
            d->AddRectFilled({bx0 - 6.0f, by0 - 6.0f}, {bx1 + 6.0f, boardBot}, E::Ink900(0.76f), 2.0f);
            d->AddRect({bx0 - 5.5f, by0 - 5.5f}, {bx1 + 5.5f, boardBot - 0.5f}, E::Frost600(0.28f), 2.0f);
        }
        for (int i = 0; i < s.slotCount; ++i) {
            const auto& r = s.slots[i];
            if (!foreground) {
                d->AddRectFilled({r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f}, E::Ink900(0.96f), 1.0f);
                d->AddRect({r.x - 0.5f, r.y - 0.5f}, {r.x + r.w + 0.5f, r.y + r.h + 0.5f},
                    s.slotOccupied[i] ? E::Frost400(0.45f) : E::Frost600(0.26f), 1.0f);
            }
        }
    }

    if (s.hasPageBg) {
        const auto& pg = s.pageBg;
        if (!foreground) {
            d->AddRectFilled({pg.x, pg.y}, {pg.x + pg.w, pg.y + pg.h}, E::Ink900(0.92f), 2.0f);
        } else {
            d->AddRect({pg.x + 0.5f, pg.y + 0.5f}, {pg.x + pg.w - 0.5f, pg.y + pg.h - 0.5f}, E::Frost600(0.42f), 2.0f);
        }
    }
    if (s.hasBack) DrawBuddyPagerButton(d, s.back, foreground);
    if (s.hasNext) DrawBuddyPagerButton(d, s.next, foreground);

    if (s.hasTotalHeader || s.currencyCount > 0) {
        float cardTop = s.hasTotalHeader ? (s.totalHeader.y - 4.0f) : (p.y + 260.0f);
        float cardBot = cardTop + 26.0f;
        for (int i = 0; i < s.currencyCount; ++i) {
            cardTop = (std::min)(cardTop, s.currencyValues[i].y - 6.0f);
            cardBot = (std::max)(cardBot, (std::max)(s.currencyValues[i].y + s.currencyValues[i].h, s.currencyLabels[i].y + s.currencyLabels[i].h) + 7.0f);
        }
        const float cx0 = p.x + 12.0f, cx1 = p.x + p.w - 12.0f;
        if (!foreground) {
            d->AddRectFilled({cx0, cardTop}, {cx1, cardBot}, E::Ink800(0.68f), 2.0f);
            if (s.hasTotalHeader) {
                const float hdrBot = s.totalHeader.y + s.totalHeader.h + 3.0f;
                d->AddRectFilled({cx0 + 1.0f, cardTop + 1.0f}, {cx1 - 1.0f, hdrBot}, E::Ink600(0.55f), 1.0f);
                d->AddLine({cx0 + 4.0f, hdrBot}, {cx1 - 4.0f, hdrBot}, E::Gold(0.45f), 1.0f);
            }
            for (int i = 0; i < s.currencyCount; ++i) {
                const auto& v = s.currencyValues[i];
                const auto& l = s.currencyLabels[i];
                if (v.w > 0.0f && v.h > 0.0f) {
                    d->AddRectFilled({v.x - 4.0f, v.y - 2.0f}, {v.x + v.w + 4.0f, v.y + v.h + 2.0f}, E::Ink900(0.92f), 1.0f);
                }
                if (l.w > 0.0f && l.h > 0.0f) {
                    d->AddRectFilled({l.x - 2.0f, l.y - 1.0f}, {l.x + l.w + 2.0f, l.y + l.h + 1.0f}, E::Ink600(0.75f), 1.0f);
                }
            }
        } else {
            d->AddRect({cx0 + 0.5f, cardTop + 0.5f}, {cx1 - 0.5f, cardBot - 0.5f}, E::Frost600(0.35f), 2.0f);
            d->AddLine({cx0 + 2.0f, cardTop + 0.5f}, {cx1 - 2.0f, cardTop + 0.5f}, E::Gold(0.55f), 1.0f);
            for (int i = 0; i < s.currencyCount; ++i) {
                const auto& v = s.currencyValues[i];
                const auto& l = s.currencyLabels[i];
                if (v.w > 0.0f && v.h > 0.0f) {
                    d->AddRect({v.x - 3.5f, v.y - 1.5f}, {v.x + v.w + 3.5f, v.y + v.h + 1.5f}, E::Frost600(0.36f), 1.0f);
                }
                if (l.w > 0.0f && l.h > 0.0f) {
                    d->AddRect({l.x - 1.5f, l.y - 0.5f}, {l.x + l.w + 1.5f, l.y + l.h + 0.5f}, E::Gold(0.42f), 1.0f);
                }
            }
        }
    }

    if (s.hasOk) DrawEtherButtonPlate(d, s.ok, foreground);
    d->PopClipRect();
}

namespace {

ImU32 BlackbodyColor(float temp, float alpha) {
    const float t = (std::max)(0.0f, (std::min)(1.0f, temp));
    const int a = static_cast<int>((std::max)(0.0f, (std::min)(1.0f, alpha)) * 255.0f);
    if (t < 0.35f) {
        const float u = t / 0.35f;
        return IM_COL32(124 + static_cast<int>(68 * u), 34 + static_cast<int>(28 * u), 14 + static_cast<int>(4 * u), a);
    }
    if (t < 0.72f) {
        const float u = (t - 0.35f) / 0.37f;
        return IM_COL32(192 + static_cast<int>(46 * u), 62 + static_cast<int>(82 * u), 18 + static_cast<int>(24 * u), a);
    }
    const float u = (t - 0.72f) / 0.28f;
    return IM_COL32(238 + static_cast<int>(17 * u), 144 + static_cast<int>(94 * u), 42 + static_cast<int>(150 * u), a);
}

void DrawSoftThermalGlow(ImDrawList* d, ImVec2 center, float radius, float temp, float intensity) {
    if (intensity <= 0.005f || radius <= 4.0f) return;
    for (int i = 0; i < 8; ++i) {
        const float frac = 1.0f - static_cast<float>(i) * 0.11f;
        const float r = radius * frac;
        const float layerTemp = temp * (0.42f + 0.58f * (1.0f - frac));
        const float layerAlpha = intensity * 0.16f * (0.35f + 0.65f * (1.0f - frac));
        d->AddCircleFilled(center, r, BlackbodyColor(layerTemp, layerAlpha), 32);
    }
}

void DrawMachinedConduit(ImDrawList* d, ImVec2 fromC, float fromPad, ImVec2 toC, float toPad,
                         float heat, float time, int seed, bool activeFlow) {
    const float dx = toC.x - fromC.x, dy = toC.y - fromC.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= fromPad + toPad + 4.0f) return;
    const float ux = dx / len, uy = dy / len;
    const float nx = -uy, ny = ux;
    const ImVec2 A{fromC.x + ux * fromPad, fromC.y + uy * fromPad};
    const ImVec2 B{toC.x - ux * toPad, toC.y - uy * toPad};
    const float spanX = B.x - A.x, spanY = B.y - A.y;

    const float hw = 2.8f;
    E::Quad(d, {A.x + nx * hw, A.y + ny * hw}, {B.x + nx * hw, B.y + ny * hw},
               {B.x - nx * hw, B.y - ny * hw}, {A.x - nx * hw, A.y - ny * hw},
               E::Ink900(0.92f), E::Ink900(0.92f), E::Ink900(0.92f), E::Ink900(0.92f));

    const bool topLitPos = (-0.6f * nx - 0.8f * ny) > 0.0f;
    const ImU32 railPos = topLitPos ? E::Frost200(0.18f) : E::Frost600(0.24f);
    const ImU32 railNeg = topLitPos ? E::Frost600(0.24f) : E::Frost200(0.18f);
    const float rw = 3.1f;
    d->AddLine({A.x + nx * rw, A.y + ny * rw}, {B.x + nx * rw, B.y + ny * rw}, railPos, 1.0f);
    d->AddLine({A.x - nx * rw, A.y - ny * rw}, {B.x - nx * rw, B.y - ny * rw}, railNeg, 1.0f);

    if (heat > 0.02f) {
        const float gh = 1.8f;
        const ImU32 baseCol = BlackbodyColor(heat * 0.55f, 0.28f * heat);
        E::Quad(d, {A.x + nx * gh, A.y + ny * gh}, {B.x + nx * gh, B.y + ny * gh},
                   {B.x - nx * gh, B.y - ny * gh}, {A.x - nx * gh, A.y - ny * gh},
                   baseCol, baseCol, baseCol, baseCol);
        d->AddLine(A, B, BlackbodyColor(0.45f + 0.50f * heat, 0.62f * heat), 1.4f);
    }

    if (activeFlow) {
        const float phase = std::fmod(time * 1.35f + static_cast<float>(seed) * 0.21f, 1.0f);
        const float segU[6] = {phase - 0.22f, phase - 0.16f, phase - 0.10f, phase - 0.05f, phase, phase + 0.06f};
        const float widths[6] = {0.4f, 0.9f, 1.5f, 2.0f, 1.5f, 0.5f};
        const float temps[6]  = {0.25f, 0.45f, 0.68f, 0.88f, 0.98f, 0.65f};
        const float alphas[6] = {0.0f,  0.35f, 0.72f, 0.92f, 0.85f, 0.0f};
        for (int s = 0; s < 5; ++s) {
            const float u0 = (std::max)(0.0f, (std::min)(1.0f, segU[s]));
            const float u1 = (std::max)(0.0f, (std::min)(1.0f, segU[s + 1]));
            if (u1 <= u0 + 0.002f) continue;
            const ImVec2 P0{A.x + spanX * u0, A.y + spanY * u0};
            const ImVec2 P1{A.x + spanX * u1, A.y + spanY * u1};
            const float w0 = widths[s], w1 = widths[s + 1];
            const ImU32 c0 = BlackbodyColor(temps[s], alphas[s] * 0.9f);
            const ImU32 c1 = BlackbodyColor(temps[s + 1], alphas[s + 1] * 0.9f);
            E::Quad(d, {P0.x + nx * w0, P0.y + ny * w0}, {P1.x + nx * w1, P1.y + ny * w1},
                       {P1.x - nx * w1, P1.y - ny * w1}, {P0.x - nx * w0, P0.y - ny * w0},
                       c0, c1, c1, c0);
        }
    }
}

void DrawRecessedSocketHousing(ImDrawList* d, const ChromeParams::Well& r, bool occupied, float heat,
                               bool primaryAnvil, bool foreground) {
    if (r.w <= 2.0f || r.h <= 2.0f) return;
    if (!foreground) {
        const float pad = primaryAnvil ? 6.0f : 3.0f;
        E::Quad(d, {r.x - pad, r.y - pad}, {r.x + r.w + pad, r.y - pad},
                   {r.x + r.w + pad, r.y + r.h + pad}, {r.x - pad, r.y + r.h + pad},
                   E::Ink800(0.92f), E::Ink800(0.92f), E::Ink900(0.97f), E::Ink900(0.97f));
        if (primaryAnvil) {
            d->AddRect({r.x - pad, r.y - pad}, {r.x + r.w + pad, r.y + r.h + pad}, E::Frost600(0.30f), 2.0f);
            const float bx[2] = {r.x - pad + 3.0f, r.x + r.w + pad - 3.0f};
            const float by[2] = {r.y - pad + 3.0f, r.y + r.h + pad - 3.0f};
            for (int ix = 0; ix < 2; ++ix) {
                for (int iy = 0; iy < 2; ++iy) {
                    d->AddCircleFilled({bx[ix], by[iy]}, 1.2f, E::Frost400(0.28f), 8);
                }
            }
        }
        if (occupied || heat > 0.08f) {
            const float t = (std::max)(0.0f, (std::min)(1.0f, heat));
            d->AddRectFilled({r.x - 3.5f, r.y - 3.5f}, {r.x + r.w + 3.5f, r.y + r.h + 3.5f},
                             BlackbodyColor(0.35f + 0.50f * t, 0.10f + 0.12f * t), 3.0f);
            d->AddRectFilled({r.x - 2.0f, r.y - 2.0f}, {r.x + r.w + 2.0f, r.y + r.h + 2.0f},
                             BlackbodyColor(0.45f + 0.50f * t, 0.16f + 0.18f * t), 2.5f);
        }
        E::Quad(d, {r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y - 1.0f},
                   {r.x + r.w + 1.0f, r.y + r.h + 1.0f}, {r.x - 1.0f, r.y + r.h + 1.0f},
                   E::Ink900(0.98f), E::Ink900(0.98f), E::Ink800(0.93f), E::Ink800(0.93f));
        const float sh = (std::min)(3.5f, (std::min)(r.w, r.h) * 0.25f);
        E::Quad(d, {r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y - 1.0f},
                   {r.x + r.w + 1.0f, r.y - 1.0f + sh}, {r.x - 1.0f, r.y - 1.0f + sh},
                   E::Ink900(0.72f), E::Ink900(0.72f), E::Ink900(0.0f), E::Ink900(0.0f));
        E::Quad(d, {r.x - 1.0f, r.y - 1.0f}, {r.x - 1.0f + sh, r.y - 1.0f},
                   {r.x - 1.0f + sh, r.y + r.h + 1.0f}, {r.x - 1.0f, r.y + r.h + 1.0f},
                   E::Ink900(0.72f), E::Ink900(0.0f), E::Ink900(0.0f), E::Ink900(0.72f));
        return;
    }

    const ImU32 lip = occupied
        ? BlackbodyColor(0.55f + 0.40f * heat, 0.78f + 0.18f * heat)
        : E::Frost600(0.46f);
    d->AddRect({r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f},
               lip, 1.5f, 0, primaryAnvil ? 1.2f : 1.0f);
    const ImU32 catchlight = E::Frost200(occupied ? 0.28f : 0.18f);
    d->AddLine({r.x, r.y + r.h + 1.0f}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f}, catchlight, 1.0f);
    d->AddLine({r.x + r.w + 1.0f, r.y}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f}, catchlight, 1.0f);
}

void DrawForgeEmbers(ImDrawList* d, ImVec2 origin, float spreadX, float spreadY,
                     float t, int count, float intensity, float riseDist) {
    if (intensity <= 0.01f || count <= 0) return;
    auto h = [](int n) {
        const float x = std::sin(static_cast<float>(n) * 127.1f + 311.7f) * 43758.5453f;
        return x - std::floor(x);
    };
    const float tailScale = 0.055f;
    for (int i = 0; i < count; ++i) {
        const float rate = 0.55f + 0.75f * h(i * 3 + 1);
        const float life = std::fmod(t * rate + h(i * 5 + 2), 1.0f);
        const float lifePrev = (std::max)(0.0f, life - tailScale);
        const float sx = origin.x + (h(i * 7 + 3) - 0.5f) * 2.0f * spreadX;
        const float sy = origin.y + (h(i * 11 + 4) - 0.5f) * 2.0f * spreadY;
        const float driftSlope = (h(i * 13 + 5) - 0.5f) * 26.0f;
        const float swayFreq = 2.2f + 1.8f * h(i * 17);

        const float curY = sy - riseDist * life * (0.65f + 0.55f * life);
        const float curX = sx + driftSlope * life + std::sin(t * swayFreq + static_cast<float>(i)) * 4.5f * life;
        const float prevY = sy - riseDist * lifePrev * (0.65f + 0.55f * lifePrev);
        const float prevX = sx + driftSlope * lifePrev + std::sin(t * swayFreq + static_cast<float>(i)) * 4.5f * lifePrev;

        const float fade = (1.0f - life) * (1.0f - life) * intensity;
        const float sparkTemp = (std::max)(0.15f, 1.0f - life * 0.85f);
        d->AddLine({prevX, prevY}, {curX, curY},
                   BlackbodyColor(sparkTemp, (std::min)(1.0f, fade * 1.15f)),
                   1.0f + (1.0f - life) * 0.6f);
    }
}

} // namespace

void DrawCombine(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& c = p.combine;
    if (!c.shown) return;
    d->PushClipRect({p.x + 2.0f, p.y + 28.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    const float cx = c.hasButton ? (c.button.rect.x + c.button.rect.w * 0.5f) : (p.x + p.w * 0.5f);
    const float cy = c.hasButton ? (c.button.rect.y + c.button.rect.h * 0.5f) : (p.y + p.h * 0.5f + 6.0f);
    int occCount = 0;
    for (int i = 0; i < c.slotCount; ++i) if (c.slotOccupied[i]) ++occCount;

    const float t = p.time;
    const bool anim = c.animating;
    const bool pend = c.pending && !anim;
    const float breath = 0.5f + 0.5f * std::sin(t * 2.4f);
    const float heat = anim ? (0.85f + 0.15f * std::sin(t * 7.0f))
        : (pend ? 0.62f : (occCount > 0 ? (0.18f + 0.10f * static_cast<float>(occCount) + 0.05f * breath) : 0.0f));

    if (!foreground) {
        const float bayX0 = p.x + 8.0f, bayY0 = p.y + 36.0f, bayX1 = p.x + p.w - 8.0f, bayY1 = p.y + p.h - 8.0f;
        if (bayX1 > bayX0 + 16.0f && bayY1 > bayY0 + 16.0f) {
            E::Quad(d, {bayX0, bayY0}, {bayX1, bayY0}, {bayX1, bayY1}, {bayX0, bayY1},
                    E::Ink900(0.65f), E::Ink900(0.65f), E::Ink900(0.85f), E::Ink900(0.85f));
            d->AddRect({bayX0 + 0.5f, bayY0 + 0.5f}, {bayX1 - 0.5f, bayY1 - 0.5f}, E::Frost600(0.22f), 2.0f);
        }

        d->AddCircle({cx, cy}, 86.0f, E::Ink900(0.85f), 36, 4.5f);
        d->AddCircle({cx, cy}, 88.2f, E::Frost600(0.20f), 36, 1.0f);
        d->AddCircle({cx, cy}, 83.8f, E::Frost200(0.10f), 36, 1.0f);

        DrawSoftThermalGlow(d, {cx, cy}, anim ? 92.0f : 68.0f, heat,
                            anim ? 0.90f : (occCount > 0 ? 0.42f : 0.0f));

        for (int i = 0; i < c.slotCount; ++i) {
            const auto& r = c.slots[i];
            const ImVec2 sc{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
            const float slotHeat = c.slotOccupied[i] ? (anim ? 0.95f : (0.45f + 0.10f * breath))
                                                     : (anim ? 0.30f : 0.0f);
            DrawMachinedConduit(d, sc, 20.0f, {cx, cy}, 29.0f, slotHeat, t, i,
                                (anim || pend) && (c.slotOccupied[i] || anim));
        }

        for (int i = 0; i < c.slotCount; ++i) {
            DrawRecessedSocketHousing(d, c.slots[i], c.slotOccupied[i], c.slotOccupied[i] ? heat : 0.0f, false, false);
        }

        if (c.hasButton || anim || pend) {
            const float pressShift = c.button.pressed ? 1.0f : 0.0f;
            const ImVec2 pc{cx, cy + pressShift};
            d->AddCircleFilled(pc, 27.5f, E::Ink800(0.96f), 28);
            d->AddCircleFilled(pc, 21.5f, E::Ink900(0.98f), 28);
            const float coreTemp = anim ? 0.95f : (c.button.hover && !c.button.disabled ? (std::max)(heat, 0.58f) : heat);
            const float coreInt = (occCount > 0 || anim || c.button.hover)
                ? (anim ? 0.95f : (0.38f + 0.12f * static_cast<float>(occCount))) : 0.12f;
            DrawSoftThermalGlow(d, pc, 20.0f, coreTemp, coreInt);
        }

        if (anim) {
            DrawForgeEmbers(d, {cx, cy}, 26.0f, 18.0f, t, 24, 0.92f, 64.0f);
        } else if (occCount >= 2 || pend) {
            DrawForgeEmbers(d, {cx, cy}, 18.0f, 12.0f, t, 5, 0.38f, 34.0f);
        }
    } else {
        for (int i = 0; i < c.slotCount; ++i) {
            DrawRecessedSocketHousing(d, c.slots[i], c.slotOccupied[i], c.slotOccupied[i] ? heat : 0.0f, false, true);
        }

        if (c.hasButton || anim || pend) {
            const float pressShift = c.button.pressed ? 1.0f : 0.0f;
            const ImVec2 pc{cx, cy + pressShift};
            d->AddCircle(pc, 27.5f, E::Frost600(0.50f), 28, 1.1f);
            const ImU32 bezel = (c.button.disabled && !anim) ? E::Frost600(0.32f)
                : ((c.button.hover || anim) ? BlackbodyColor(0.82f, 0.92f)
                : (occCount > 0 ? E::Gold(0.72f) : E::Frost400(0.55f)));
            d->AddCircle(pc, 21.5f, bezel, 28, 1.3f);
            d->AddCircle(pc, 10.5f, bezel, 20, 1.0f);
            const float ca[4] = {0.0f, 1.5707963f, 3.1415926f, 4.7123889f};
            for (int k = 0; k < 4; ++k) {
                const float dx = std::cos(ca[k]), dy = std::sin(ca[k]);
                d->AddLine({pc.x + dx * 17.5f, pc.y + dy * 17.5f},
                           {pc.x + dx * 21.0f, pc.y + dy * 21.0f}, bezel, 1.2f);
            }
        }
    }

    d->PopClipRect();
}
void DrawCombineResult(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& cr = p.combineResult;
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    ChromeParams::ButtonArt btns[2] = {cr.buttons[0], cr.buttons[1]};
    if (cr.buttonCount == 2 && btns[0].rect.x < btns[1].rect.x &&
        btns[0].rect.x + btns[0].rect.w > btns[1].rect.x - 4.0f) {
        btns[0].rect.x -= 7.0f;
        btns[0].rect.w += 11.0f;
        btns[1].rect.x += 10.0f;
        btns[1].rect.w -= 10.0f;
    }
    if (!foreground) {
        DrawEtherOutlinePanel(d, x0, y0, x1, y1, p.h > 44.0f ? 33.0f : 0.0f, p.h > 80.0f ? 36.0f : 0.0f, false);
        for (int i = 0; i < cr.slotCount; ++i) {
            const auto& r = cr.slots[i];
            if (r.w <= 0 || r.h <= 0) continue;
            const bool sel = cr.slotSelected[i];
            const bool occ = cr.slotOccupied[i];
            if (sel) {
                DrawSoftThermalGlow(d, {r.x + r.w * 0.5f, r.y + r.h * 0.5f}, 44.0f, 0.65f, 0.35f);
            }
            DrawRecessedSocketHousing(d, r, occ, sel ? 0.68f : (occ ? 0.25f : 0.0f), false, false);
        }
        if (cr.hasPageBg) {
            const auto& pg = cr.pageBg;
            d->AddRectFilled({pg.x, pg.y}, {pg.x + pg.w, pg.y + pg.h}, E::Ink900(0.95f), 2.0f);
            d->AddRect({pg.x, pg.y}, {pg.x + pg.w, pg.y + pg.h}, E::Frost400(0.28f), 2.0f);
        }
        if (cr.hasBack) DrawBuddyPagerButton(d, cr.back, false);
        if (cr.hasNext) DrawBuddyPagerButton(d, cr.next, false);
        for (int i = 0; i < cr.buttonCount; ++i) DrawEtherButtonPlate(d, btns[i], false);
        return;
    }
    d->PushClipRect({x0 - 4, y0 - 4}, {x1 + 4, y1 + 4}, true);
    DrawEtherOutlinePanel(d, x0, y0, x1, y1, 0.0f, 0.0f, true);
    for (int i = 0; i < cr.slotCount; ++i) {
        const auto& r = cr.slots[i];
        if (r.w <= 0 || r.h <= 0) continue;
        const bool sel = cr.slotSelected[i];
        const bool occ = cr.slotOccupied[i];
        DrawRecessedSocketHousing(d, r, occ, sel ? 0.68f : (occ ? 0.25f : 0.0f), false, true);
        if (sel) {
            d->AddRect({r.x - 3.0f, r.y - 3.0f}, {r.x + r.w + 3.0f, r.y + r.h + 3.0f},
                       E::GoldHigh(0.92f), 2.0f, 0, 1.2f);
        }
    }
    if (cr.hasBack) DrawBuddyPagerButton(d, cr.back, true);
    if (cr.hasNext) DrawBuddyPagerButton(d, cr.next, true);
    for (int i = 0; i < cr.buttonCount; ++i) DrawEtherButtonPlate(d, btns[i], true);
    d->PopClipRect();
}
void DrawUpgrade(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& u = p.upgrade;
    if (!u.shown) return;
    d->PushClipRect({p.x + 2.0f, p.y + 28.0f}, {p.x + p.w - 2.0f, p.y + p.h - 2.0f}, true);

    const float cx = u.slotCount > 0 ? (u.slots[0].x + u.slots[0].w * 0.5f) : (p.x + p.w * 0.5f);
    const float cy = u.slotCount > 0 ? (u.slots[0].y + u.slots[0].h * 0.5f) : (p.y + 166.0f);
    const bool hasTarget = u.slotCount > 0 && u.slotOccupied[0];
    int catCount = 0;
    for (int i = 1; i < u.slotCount; ++i) if (u.slotOccupied[i]) ++catCount;

    const float t = p.time;
    const bool charging = u.charging;
    const float charge = (std::max)(0.0f, (std::min)(1.0f, u.charge));
    const bool surge = u.surge || charging;
    const float surgeAmt = (u.surgeProgress > 0.001f) ? u.surgeProgress : (u.surge ? 0.70f : 0.0f);
    const float breath = 0.5f + 0.5f * std::sin(t * 2.2f);
    const float heat = charging ? (0.40f + 0.60f * charge * charge)
        : (surge ? (0.35f + 0.65f * surgeAmt)
        : (hasTarget && catCount > 0 ? (0.30f + 0.08f * static_cast<float>(catCount) + 0.05f * breath)
        : (hasTarget ? 0.16f : 0.0f)));

    if (!foreground) {
        const float bayX0 = p.x + 8.0f, bayY0 = p.y + 36.0f, bayX1 = p.x + p.w - 8.0f, bayY1 = p.y + 276.0f;
        if (bayX1 > bayX0 + 16.0f && bayY1 > bayY0 + 16.0f) {
            E::Quad(d, {bayX0, bayY0}, {bayX1, bayY0}, {bayX1, bayY1}, {bayX0, bayY1},
                    E::Ink900(0.68f), E::Ink900(0.68f), E::Ink900(0.86f), E::Ink900(0.86f));
            d->AddRect({bayX0 + 0.5f, bayY0 + 0.5f}, {bayX1 - 0.5f, bayY1 - 0.5f}, E::Frost600(0.24f), 2.0f);
            if (cy > bayY0 + 8.0f && cy < bayY1 - 8.0f) {
                d->AddLine({p.x + 16.0f, cy}, {p.x + p.w - 16.0f, cy}, E::Frost600(0.10f), 1.0f);
            }
        }

        DrawSoftThermalGlow(d, {cx, cy}, surge ? (76.0f + 22.0f * surgeAmt) : 68.0f, heat,
                            surge ? (0.55f + 0.40f * surgeAmt) : (hasTarget ? (0.28f + 0.09f * static_cast<float>(catCount)) : 0.0f));

        for (int i = 1; i < u.slotCount; ++i) {
            const auto& r = u.slots[i];
            const ImVec2 sc{r.x + r.w * 0.5f, r.y + r.h * 0.5f};
            const float cHeat = u.slotOccupied[i]
                ? (charging ? (0.50f + 0.50f * charge) : (surge ? (0.45f + 0.50f * surgeAmt) : (i == 1 ? 0.58f : 0.42f)))
                : 0.0f;
            DrawMachinedConduit(d, sc, 19.0f, {cx, cy}, 40.0f, cHeat, t, i, surge && u.slotOccupied[i]);
        }

        for (int i = 0; i < u.slotCount; ++i) {
            const float sh = (i == 0) ? heat : (u.slotOccupied[i] ? heat * 0.85f : 0.0f);
            DrawRecessedSocketHousing(d, u.slots[i], u.slotOccupied[i], sh, i == 0, false);
        }

        if (u.slotCount > 0) {
            const float lvl = charging ? charge : (surge ? surgeAmt : (hasTarget ? (std::min)(1.0f, 0.15f + 0.17f * static_cast<float>(catCount)) : 0.0f));
            const float gy0 = u.slots[0].y, gh = u.slots[0].h;
            const float gx[2] = {u.slots[0].x - 11.0f, u.slots[0].x + u.slots[0].w + 8.0f};
            for (int side = 0; side < 2; ++side) {
                d->AddRectFilled({gx[side], gy0}, {gx[side] + 3.0f, gy0 + gh}, E::Ink900(0.95f), 1.0f);
                if (lvl > 0.02f && gh > 4.0f) {
                    const float fillH = (gh - 2.0f) * lvl;
                    const float fyTop = gy0 + gh - 1.0f - fillH;
                    const ImU32 cTop = BlackbodyColor(0.45f + 0.55f * lvl, 0.96f);
                    const ImU32 cBot = BlackbodyColor(0.30f, 0.90f);
                    E::Quad(d, {gx[side] + 0.5f, fyTop}, {gx[side] + 2.5f, fyTop},
                               {gx[side] + 2.5f, gy0 + gh - 1.0f}, {gx[side] + 0.5f, gy0 + gh - 1.0f},
                               cTop, cTop, cBot, cBot);
                }
                d->AddRect({gx[side], gy0}, {gx[side] + 3.0f, gy0 + gh}, E::Frost600(0.28f), 1.0f);
            }
        }

        if (surge) {
            DrawForgeEmbers(d, {cx, cy}, 34.0f, 26.0f, t, 24, 0.65f + 0.35f * surgeAmt, 74.0f);
        } else if (hasTarget && catCount > 0) {
            DrawForgeEmbers(d, {cx, cy}, 24.0f, 18.0f, t, 5, 0.35f, 36.0f);
        }

        const float cardX0 = p.x + 12.0f, cardX1 = p.x + p.w - 12.0f;
        const float cardY0 = p.y + 286.0f, cardY1 = p.y + 340.0f;
        if (cardY1 < p.y + p.h - 24.0f) {
            E::Quad(d, {cardX0, cardY0}, {cardX1, cardY0}, {cardX1, cardY1}, {cardX0, cardY1},
                    E::Ink900(0.90f), E::Ink900(0.90f), E::Ink900(0.96f), E::Ink900(0.96f));
            d->AddRect({cardX0, cardY0}, {cardX1, cardY1},
                       charging ? BlackbodyColor(0.75f, 0.65f) : E::Frost600(0.32f), 2.0f);
            const ImU32 topAcc = (u.rateTier >= 5) ? BlackbodyColor(0.45f, 0.70f)
                : ((u.rateTier > 0 || hasTarget) ? E::Gold(0.50f) : E::Frost400(0.24f));
            d->AddLine({cardX0 + 8.0f, cardY0 + 1.0f}, {cardX1 - 8.0f, cardY0 + 1.0f}, topAcc, 1.0f);
            d->AddLine({cardX0 + 10.0f, p.y + 312.5f}, {cardX1 - 10.0f, p.y + 312.5f}, E::Frost600(0.14f), 1.0f);
            if (charging && charge > 0.0f) {
                const float fillX1 = cardX0 + 2.0f + (cardX1 - cardX0 - 4.0f) * charge;
                const ImU32 cL = BlackbodyColor(0.35f, 0.92f), cR = BlackbodyColor(0.45f + 0.55f * charge, 0.96f);
                E::Quad(d, {cardX0 + 2.0f, cardY1 - 3.0f}, {fillX1, cardY1 - 3.0f},
                           {fillX1, cardY1 - 1.0f}, {cardX0 + 2.0f, cardY1 - 1.0f},
                           cL, cR, cR, cL);
            }
        }

        if (u.hasButton) {
            const auto& br = u.button.rect;
            if (hasTarget && catCount > 0 && !u.button.disabled) {
                d->AddRectFilled({br.x - 2.5f, br.y - 2.5f}, {br.x + br.w + 2.5f, br.y + br.h + 2.5f},
                                 BlackbodyColor(0.45f, 0.14f + 0.08f * breath), 2.5f);
            }
            DrawEtherButtonPlate(d, u.button, false);
        }
    } else {
        for (int i = 0; i < u.slotCount; ++i) {
            const float sh = (i == 0) ? heat : (u.slotOccupied[i] ? heat * 0.85f : 0.0f);
            DrawRecessedSocketHousing(d, u.slots[i], u.slotOccupied[i], sh, i == 0, true);
        }
        if (u.hasButton) DrawEtherButtonPlate(d, u.button, true);
    }

    if (u.hasSkipCheck && u.skipCheck.w > 0.0f && u.skipCheck.h > 0.0f) {
        DrawBuddyCheck(d, u.skipCheck, u.skipAnim, u.skipHover, true, foreground);
        if (foreground && textFont) {
            const char* label = "Skip animation";
            const ImVec2 sz = textFont->CalcTextSizeA(10.0f, FLT_MAX, 0, label);
            const float lx = std::floor(u.skipCheck.x + u.skipCheck.w + 5.0f);
            const float ly = std::floor(u.skipCheck.y + (u.skipCheck.h - sz.y) * 0.5f);
            const ImU32 ink = u.skipHover ? E::GoldHigh(1.0f) : (u.skipAnim ? E::Frost100(0.95f) : E::Frost400(0.85f));
            d->AddText(textFont, 10.0f, {lx + 1.0f, ly + 1.0f}, E::Ink900(0.92f), label);
            d->AddText(textFont, 10.0f, {lx, ly}, ink, label);
        }
    }

    d->PopClipRect();
}

void DrawCharInfo(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& c = p.charInfo;
    if (!c.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    d->PushClipRect({p.x + 2, p.y + 28}, {p.x + p.w - 2, p.y + p.h - 2}, true);

    for (int i = 0; i < c.tabCount && i < 3; ++i) {
        const auto& tab = c.tabs[i];
        const auto& r = tab.rect;
        if (!foreground) {
            d->AddRectFilled({r.x - 2, r.y - 2}, {r.x + r.w + 2, r.y + r.h + 2}, E::Ink900(1), 2);
            if (tab.selected || tab.hover) {
                d->AddRectFilled({r.x - 1, r.y - 1}, {r.x + r.w + 1, r.y + r.h + 1}, E::Gold(tab.selected ? 0.18f : 0.08f), 1);
            }
        } else {
            d->AddRect({r.x - 1.5f, r.y - 1.5f}, {r.x + r.w + 1.5f, r.y + r.h + 1.5f},
                tab.selected ? E::Gold(0.95f) : (tab.hover ? E::Gold(0.65f) : E::Frost600(0.6f)), 2);
            if (tab.selected) d->AddLine({r.x + 3, r.y + r.h + 3}, {r.x + r.w - 3, r.y + r.h + 3}, E::Gold(0.95f), 1);
        }
    }

    if (c.hasResize && c.resizeBar.w > 8.0f && c.resizeBar.h > 2.0f) {
        const auto& b = c.resizeBar;
        if (!foreground) {
            d->AddRectFilled({b.x, b.y}, {b.x + b.w, b.y + b.h}, c.resizeHover ? E::Ink600(0.95f) : E::Ink800(0.92f), 2);
        } else {
            d->AddRect({b.x + 0.5f, b.y + 0.5f}, {b.x + b.w - 0.5f, b.y + b.h - 0.5f},
                c.resizeHover ? E::Gold(0.90f) : E::Frost600(0.62f), 2);
            const float mx = b.x + b.w * 0.5f, my = b.y + b.h * 0.5f;
            const ImU32 grip = c.resizeHover ? E::GoldHigh(0.95f) : E::Frost400(0.75f);
            for (float dx : {-6.0f, 0.0f, 6.0f}) {
                d->AddRectFilled({mx + dx - 1.5f, my - 1.0f}, {mx + dx + 1.5f, my + 1.0f}, grip);
            }
        }
    }

    d->PushClipRect({c.viewport.x, c.viewport.y}, {c.viewport.x + c.viewport.w, c.viewport.y + c.viewport.h}, true);

    if (c.activeTab == 0) {
        for (int i = 0; i < c.statRowCount && i < 32; ++i) {
            const auto& r = c.statRows[i];
            const float x0 = c.viewport.x + 4.0f, x1 = c.viewport.x + c.viewport.w - 4.0f;
            if (!foreground) {
                d->AddRectFilled({x0, r.y - 1.0f}, {x1, r.y + r.h + 1.0f}, (i & 1) ? E::Ink900(0.32f) : E::Ink800(0.55f), 1.0f);
                d->AddLine({x0 + 2.0f, r.y + r.h + 1.0f}, {x1 - 2.0f, r.y + r.h + 1.0f}, E::Frost600(0.14f), 1.0f);
            }
        }
        for (int i = 0; i < c.subHeaderCount && i < 2; ++i) {
            const auto& sh = c.subHeaders[i];
            if (!foreground) {
                E::Quad(d, {sh.x, sh.y}, {sh.x + sh.w, sh.y}, {sh.x + sh.w, sh.y + sh.h}, {sh.x, sh.y + sh.h},
                    E::Ink800(0.92f), E::Ink800(0.92f), E::Ink900(0.96f), E::Ink900(0.96f));
            } else {
                d->AddLine({sh.x + 2.0f, sh.y + sh.h - 0.5f}, {sh.x + sh.w - 2.0f, sh.y + sh.h - 0.5f}, E::Gold(0.42f), 1.0f);
            }
        }
        for (int i = 0; i < c.ptCount && i < 9; ++i) {
            const auto& row = c.ptRows[i];
            const auto& pl = row.plate;
            const float trackW = (std::max)(36.0f, (std::min)(72.0f, pl.w - 110.0f));
            const ChromeParams::Well track{pl.x + 67.0f, pl.y + 3.0f, trackW, (std::max)(9.0f, pl.h - 6.0f)};
            if (!foreground) {
                E::Quad(d, {pl.x, pl.y}, {pl.x + pl.w, pl.y}, {pl.x + pl.w, pl.y + pl.h}, {pl.x, pl.y + pl.h},
                    E::Ink800(0.88f), E::Ink800(0.88f), E::Ink900(0.94f), E::Ink900(0.94f));
                const float ratio = row.gm ? 1.0f : row.progress;
                const ImU32 topC = (row.gm || ratio >= 0.85f) ? E::GoldHigh(0.95f) : ImGui::ColorConvertFloat4ToU32({0.36f, 0.66f, 0.96f, 0.94f});
                const ImU32 botC = (row.gm || ratio >= 0.85f) ? E::Gold(0.62f) : ImGui::ColorConvertFloat4ToU32({0.18f, 0.38f, 0.66f, 0.86f});
                DrawEtherBarGauge(d, track, ratio, topC, botC, true);
            } else {
                d->AddRect({pl.x + 0.5f, pl.y + 0.5f}, {pl.x + pl.w - 0.5f, pl.y + pl.h - 0.5f}, E::Frost600(0.24f), 1.0f);
                if (row.hasExp && textFont && row.percent[0]) {
                    d->PushClipRect({track.x + 1.0f, track.y - 1.0f}, {track.x + track.w - 1.0f, track.y + track.h + 1.0f}, true);
                    const ImVec2 sz = textFont->CalcTextSizeA(9.0f, FLT_MAX, 0, row.percent);
                    const ImVec2 at{std::floor(track.x + (track.w - sz.x) * 0.5f), std::floor(track.y + (track.h - sz.y) * 0.5f)};
                    DrawEtherTextShadow(d, 9.0f, at, E::Frost100(0.98f), row.percent);
                    d->PopClipRect();
                }
            }
        }
        static constexpr ImVec4 kElemTop[4] = {
            {0.93f, 0.38f, 0.28f, 0.95f}, {0.34f, 0.70f, 0.95f, 0.95f},
            {0.86f, 0.67f, 0.33f, 0.95f}, {0.44f, 0.84f, 0.60f, 0.95f},
        };
        static constexpr ImVec4 kElemBot[4] = {
            {0.62f, 0.16f, 0.12f, 0.88f}, {0.16f, 0.42f, 0.68f, 0.88f},
            {0.56f, 0.38f, 0.14f, 0.88f}, {0.18f, 0.54f, 0.36f, 0.88f},
        };
        for (int i = 0; i < c.elemCount && i < 4; ++i) {
            const auto& row = c.elemRows[i];
            const auto& r = row.row;
            const auto& b = row.bar;
            const size_t idx = row.elem < 4 ? row.elem : 0;
            const float center = r.x + 100.0f;
            const float tx0 = (std::min)(center - 40.0f, b.w > 0.0f ? b.x - 1.0f : center - 40.0f);
            const float tx1 = (std::max)(center + 40.0f, b.w > 0.0f ? b.x + b.w + 1.0f : center + 40.0f);
            const float ty = (std::max)(r.y + 3.0f, b.h > 2.0f ? b.y : r.y + 4.0f);
            const float th = (std::max)(8.0f, b.h > 2.0f ? b.h : r.h - 8.0f);
            if (!foreground) {
                E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h},
                    E::Ink800(0.88f), E::Ink800(0.88f), E::Ink900(0.94f), E::Ink900(0.94f));
                E::Quad(d, {tx0, ty}, {tx1, ty}, {tx1, ty + th}, {tx0, ty + th},
                    E::Ink900(0.96f), E::Ink900(0.96f), E::Ink800(0.94f), E::Ink800(0.94f));
                if (b.w > 0.5f) {
                    const float fy0 = ty + 1.0f, fy1 = ty + th - 1.0f;
                    const ImU32 tc = ImGui::ColorConvertFloat4ToU32(kElemTop[idx]);
                    const ImU32 bc = ImGui::ColorConvertFloat4ToU32(kElemBot[idx]);
                    E::Quad(d, {b.x, fy0}, {b.x + b.w, fy0}, {b.x + b.w, fy1}, {b.x, fy1}, tc, tc, bc, bc);
                    E::Hairline(d, b.x, b.x + b.w, fy0, 1.0f, E::Frost100(0.28f), E::Frost100(0.08f));
                }
            } else {
                d->AddRect({tx0 + 0.5f, ty + 0.5f}, {tx1 - 0.5f, ty + th - 0.5f}, E::Frost600(0.62f), 1.0f);
                d->AddLine({center, ty + 0.5f}, {center, ty + th - 0.5f}, E::Gold(0.75f), 1.0f);
                d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost600(0.24f), 1.0f);
            }
        }
    } else if (c.activeTab == 1) {
        for (int i = 0; i < c.actionCount && i < 48; ++i) {
            const auto& slot = c.actionSlots[i];
            const auto& r = slot.rect;
            if (!foreground) {
                d->AddRectFilled({r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f}, E::Ink900(0.98f), 2.0f);
                if (slot.hover) d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Gold(0.12f), 1.0f);
            } else {
                d->AddRect({r.x - 0.5f, r.y - 0.5f}, {r.x + r.w + 0.5f, r.y + r.h + 0.5f},
                    slot.hover ? E::Gold(0.95f) : E::Frost600(0.68f), 2.0f);
            }
        }
    } else if (c.activeTab == 2) {
        for (int i = 0; i < c.auxCount && i < 24; ++i) {
            const auto& row = c.auxRows[i];
            const auto& r = row.rect;
            const auto& icon = row.icon;
            d->PushClipRect({r.x, r.y}, {r.x + r.w, r.y + r.h}, true);
            if (!foreground) {
                E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h},
                    E::Ink800(0.97f), E::Ink800(0.97f), E::Ink900(0.99f), E::Ink900(0.99f));
                if (row.hover) d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Gold(0.06f));
                d->AddRectFilled({icon.x, icon.y}, {icon.x + icon.w, icon.y + icon.h}, E::Ink900(1.0f), 1.0f);
            } else {
                d->AddLine({r.x + 3, r.y + r.h - 0.5f}, {r.x + r.w - 3, r.y + r.h - 0.5f}, E::Frost600(0.32f), 1.0f);
                d->AddRect({icon.x + 0.5f, icon.y + 0.5f}, {icon.x + icon.w - 0.5f, icon.y + icon.h - 0.5f},
                    row.hover ? E::Gold(0.9f) : E::Frost600(0.7f), 1.0f);
            }
            d->PopClipRect();
        }
    }

    for (int i = 0; i < c.sectionCount && i < 8; ++i) {
        const auto& section = c.sections[i];
        const auto& r = section.rect;
        if (!foreground) {
            E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h},
                E::Ink600(1), E::Ink600(1), E::Ink800(1), E::Ink800(1));
            if (section.hover) d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Gold(0.10f));
        } else {
            d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost600(0.65f), 1);
            d->AddLine({r.x + 1, r.y + 3}, {r.x + 1, r.y + r.h - 3}, E::Gold(0.8f), 1);
            const float cx = r.x + 8, cy = r.y + r.h / 2;
            d->AddLine({cx - 3, cy}, {cx + 3, cy}, E::Gold(0.95f), 1);
            if (!section.expanded) d->AddLine({cx, cy - 3}, {cx, cy + 3}, E::Gold(0.95f), 1);
        }
    }

    d->PopClipRect();
    DrawEtherScrollbar(d, c.hasScroll, c.scroll, c.scrollButtons, c.hasThumb, c.thumb, E::Gold, foreground);
    d->PopClipRect();
}

void DrawHelp(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& h = p.help;
    if (!h.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    DrawEtherBoardBox(d, h.board, foreground);
}

void DrawNpcSelect(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& n = p.npcSelect;
    if (!n.shown) return;
    const auto& b = n.board;
    if (!foreground) {
        DrawEtherBoardBox(d, b, false);
        if (n.optionCount > 0) {
            const float divY = n.options[0].rect.y - 6.0f;
            if (divY > b.y + b.h - 2.0f && divY < p.y + p.h - 8.0f) {
                E::Hairline(d, p.x + 12.0f, p.x + p.w - 12.0f, divY, 1.0f, E::Gold(0.32f), E::Frost600(0.28f));
            }
        }
        DrawEtherScrollbar(d, n.hasScroll, n.scroll, n.scrollButtons, n.hasThumb, n.thumb, E::Gold, false);
        for (int i = 0; i < n.optionCount && i < 10; ++i) {
            DrawEtherButtonPlate(d, n.options[i], false);
        }
        return;
    }
    DrawEtherBoardBox(d, b, true);
    DrawEtherScrollbar(d, n.hasScroll, n.scroll, n.scrollButtons, n.hasThumb, n.thumb, E::Gold, true);
    for (int i = 0; i < n.optionCount && i < 10; ++i) {
        const auto& opt = n.options[i];
        DrawEtherButtonPlate(d, opt, true);
        const auto& r = opt.rect;
        if (r.w > 16.0f && r.h > 10.0f) {
            const ImU32 accent = (opt.hover || opt.pressed) ? E::GoldHigh(0.95f) : E::Gold(0.48f);
            d->AddLine({r.x + 2.5f, r.y + 4.0f}, {r.x + 2.5f, r.y + r.h - 4.0f}, accent, 1.5f);
            d->AddLine({r.x + r.w - 2.5f, r.y + 4.0f}, {r.x + r.w - 2.5f, r.y + r.h - 4.0f}, accent, 1.5f);
        }
    }
}

void DrawNpcQuest(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& q = p.npcQuest;
    if (!q.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    DrawEtherBoardBox(d, q.introBoard, foreground);
    DrawEtherScrollbar(d, q.hasIntroScroll, q.introScroll, q.introScrollButtons, q.introThumbShown, q.introThumb, E::Gold, foreground);
    if (!foreground && q.introBoard.h > 8.0f && p.h > q.introBoard.h + 44.0f) {
        const float divY = q.introBoard.y + q.introBoard.h + 6.0f;
        if (divY < p.y + p.h - 14.0f)
            E::Hairline(d, p.x + 12.0f, p.x + p.w - 12.0f, divY, 1.0f, E::Gold(0.32f), E::Frost600(0.28f));
    }
    DrawEtherBoardBox(d, q.detailBoard, foreground);
    DrawEtherScrollbar(d, q.hasDetailScroll, q.detailScroll, q.detailScrollButtons, q.detailThumbShown, q.detailThumb, E::Gold, foreground);
    if (q.hasAccept) DrawEtherButtonPlate(d, q.accept, foreground);
}

void DrawBriefing(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& b = p.briefing;
    if (!b.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    if (!foreground) {
        DrawEtherOutlinePanel(d, x0, y0, x1, y1, b.compact ? 0.0f : 30.0f, b.compact ? 0.0f : 34.0f, false);
        if (b.hasExt && b.ext.x > x0 + 20.0f && b.ext.x < x1 - 12.0f) {
            d->AddLine({b.ext.x, y0 + 8.0f}, {b.ext.x, y1 - 8.0f}, E::Gold(0.36f), 1.0f);
        }
        if (b.hasPortrait && b.portrait.w > 8.0f && b.portrait.h > 8.0f) {
            const auto& pr = b.portrait;
            E::Quad(d, {pr.x, pr.y}, {pr.x + pr.w, pr.y}, {pr.x + pr.w, pr.y + pr.h}, {pr.x, pr.y + pr.h},
                E::Ink900(0.98f), E::Ink900(0.98f), E::Ink800(0.96f), E::Ink800(0.96f));
        }
        if (b.hasNext) DrawEtherButtonPlate(d, b.next, false);
        return;
    }
    d->PushClipRect({x0 - 4, y0 - 4}, {x1 + 4, y1 + 4}, true);
    DrawEtherOutlinePanel(d, x0, y0, x1, y1, 0.0f, 0.0f, true);
    if (b.hasPortrait && b.portrait.w > 8.0f && b.portrait.h > 8.0f) {
        const auto& pr = b.portrait;
        d->AddRect({pr.x - 0.5f, pr.y - 0.5f}, {pr.x + pr.w + 0.5f, pr.y + pr.h + 0.5f}, E::Gold(0.75f), 2.0f, 0, 1.0f);
        d->AddRect({pr.x + 1.5f, pr.y + 1.5f}, {pr.x + pr.w - 1.5f, pr.y + pr.h - 1.5f}, E::Frost400(0.22f), 1.0f, 0, 1.0f);
    }
    if (b.hasNext) DrawEtherButtonPlate(d, b.next, true);
    DrawEtherCloseChip(d, p);
    d->PopClipRect();
}

void DrawQuestReward(ImDrawList* d, const ChromeParams& p, bool foreground) {
    const auto& r = p.questReward;
    if (!r.shown) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
    if (!foreground) {
        DrawEtherOutlinePanel(d, x0, y0, x1, y1, p.h > 44.0f ? 32.0f : 0.0f, p.h > 80.0f ? 34.0f : 0.0f, false);
        for (int i = 0; i < r.slotCount && i < 6; ++i) {
            const auto& s = r.slots[i];
            if (s.w <= 0 || s.h <= 0) continue;
            if (r.slotSelected[i]) {
                d->AddRectFilled({s.x - 4, s.y - 4}, {s.x + s.w + 4, s.y + s.h + 4}, E::Gold(0.18f), 3.0f);
            }
            d->AddRectFilled({s.x, s.y}, {s.x + s.w, s.y + s.h},
                r.slotOccupied[i] ? E::Ink800(0.98f) : E::Ink900(0.98f), 2.0f);
            const ImU32 rim = r.slotSelected[i] ? E::GoldHigh(0.95f) : (r.slotOccupied[i] ? E::Gold(0.68f) : E::Frost400(0.32f));
            d->AddRect({s.x - 1.5f, s.y - 1.5f}, {s.x + s.w + 1.5f, s.y + s.h + 1.5f}, rim, 2.0f, 0, r.slotSelected[i] ? 1.5f : 1.0f);
        }
        if (r.hasOk) DrawEtherButtonPlate(d, r.ok, false);
        return;
    }
    d->PushClipRect({x0 - 4, y0 - 4}, {x1 + 4, y1 + 4}, true);
    DrawEtherOutlinePanel(d, x0, y0, x1, y1, 0.0f, 0.0f, true);
    for (int i = 0; i < r.slotCount && i < 6; ++i) {
        if (!r.slotSelected[i]) continue;
        const auto& s = r.slots[i];
        if (s.w <= 0 || s.h <= 0) continue;
        d->AddRect({s.x - 2.5f, s.y - 2.5f}, {s.x + s.w + 2.5f, s.y + s.h + 2.5f}, E::GoldHigh(0.95f), 2.5f, 0, 1.5f);
    }
    if (r.hasOk) DrawEtherButtonPlate(d, r.ok, true);
    d->PopClipRect();
}
} }
