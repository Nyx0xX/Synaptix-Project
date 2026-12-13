#include "ui/windows/ChromePrimitives.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace UI { namespace Windows {
namespace {
namespace E = UI::Ether;
}

void DrawBoardBox(ImDrawList* d, float x, float y, float w, float h, bool foreground) {
    if (w <= 8.0f || h <= 8.0f) return;
    if (!foreground) {
        E::Quad(d, {x, y}, {x + w, y}, {x + w, y + h}, {x, y + h},
            E::Ink800(0.88f), E::Ink800(0.88f), E::Ink900(0.94f), E::Ink900(0.94f));
        E::Hairline(d, x + 3.0f, x + w - 3.0f, y + 1.0f, 1.0f, E::Gold(0.38f), E::Frost400(0.22f));
        return;
    }
    d->AddRect({x + 0.5f, y + 0.5f}, {x + w - 0.5f, y + h - 0.5f}, E::Frost600(0.42f), 1.5f);
}

void DrawOutlinePanel(ImDrawList* d, float x0, float y0, float x1, float y1,
                      float hdrH, float ftrH, bool foreground) {
    if (!foreground) {
        d->AddRectFilled({x0 - 2, y0 - 1}, {x1 + 4, y1 + 5}, E::Ink900(0.42f), 4.0f);
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1},
                E::Ink800(0.96f), E::Ink800(0.96f), E::Ink900(0.99f), E::Ink900(0.99f));
        if (hdrH > 0.0f && (y1 - y0) > hdrH + 10.0f) {
            const float hdrY = y0 + hdrH;
            E::Quad(d, {x0 + 1, y0 + 1}, {x1 - 1, y0 + 1}, {x1 - 1, hdrY}, {x0 + 1, hdrY},
                    E::Ink600(0.55f), E::Ink600(0.55f), E::Ink800(0.35f), E::Ink800(0.35f));
            d->AddLine({x0 + 8, hdrY}, {x1 - 8, hdrY}, E::Gold(0.48f), 1.0f);
        }
        if (ftrH > 0.0f && (y1 - y0) > ftrH + hdrH + 16.0f) {
            const float ftrY = y1 - ftrH;
            d->AddLine({x0 + 8, ftrY}, {x1 - 8, ftrY}, E::Gold(0.28f), 1.0f);
        }
        return;
    }
    d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, E::Frost600(0.62f), 1.5f, 0, 1.0f);
    E::Hairline(d, x0 + 6.0f, x1 - 6.0f, y0 + 0.5f, 1.0f, E::Gold(0.68f), E::Frost400(0.28f));
}

void DrawCloseChip(ImDrawList* d, float x, float y, float w, float h,
                   bool hover, bool pressed, bool disabled) {
    const float cx0 = x - 1, cy0 = y - 1, cx1 = x + w + 1, cy1 = y + h + 1;
    E::Quad(d, {cx0, cy0}, {cx1, cy0}, {cx1, cy1}, {cx0, cy1}, E::Ink600(1.0f), E::Ink600(1.0f), E::Ink900(1.0f), E::Ink900(1.0f));
    constexpr E::Tone danger{220, 92, 108};
    const bool isHover = hover && !disabled, isPressed = pressed && !disabled;
    if (isHover || isPressed) d->AddRectFilled({cx0 + 1, cy0 + 1}, {cx1 - 1, cy1 - 1}, danger(isPressed ? 0.32f : 0.16f));
    d->AddRect({cx0 + 0.5f, cy0 + 0.5f}, {cx1 - 0.5f, cy1 - 0.5f},
               isHover || isPressed ? danger(0.90f) : E::Frost600(disabled ? 0.25f : 0.75f), 1.0f, 0, 1.0f);
    const float offset = isPressed ? 1.0f : 0.0f;
    const float mx = (cx0 + cx1) * 0.5f + offset, my = (cy0 + cy1) * 0.5f + offset, r = 3.0f;
    const ImU32 mark = disabled ? E::Frost400(0.35f) : (isHover ? IM_COL32(255, 210, 216, 255) : E::Frost200(0.95f));
    d->AddLine({mx - r, my - r}, {mx + r, my + r}, mark, 1.5f);
    d->AddLine({mx - r, my + r}, {mx + r, my - r}, mark, 1.5f);
}

void DrawHelpChip(ImDrawList* d, ImFont* font, float x, float y, float w, float h,
                  bool hover, bool pressed) {
    if (w <= 4.0f || h <= 4.0f) return;
    const float x0 = x - 1, y0 = y - 1, x1 = x + w + 1, y1 = y + h + 1;
    E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, E::Ink600(0.95f), E::Ink600(0.95f), E::Ink900(0.98f), E::Ink900(0.98f));
    if (hover || pressed) d->AddRectFilled({x0 + 1, y0 + 1}, {x1 - 1, y1 - 1}, E::Violet(pressed ? 0.30f : 0.16f));
    d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, hover ? E::GoldHigh(0.90f) : E::Frost600(0.70f), 1.0f);
    if (font) {
        const ImVec2 sz = font->CalcTextSizeA(11.0f, FLT_MAX, 0, "?");
        const float shift = pressed ? 1.0f : 0.0f;
        d->AddText(font, 11.0f, {std::floor((x0 + x1 - sz.x) * 0.5f) + shift, std::floor((y0 + y1) * 0.5f - 5.5f) + shift},
                   hover ? E::GoldHigh(1.0f) : E::Frost200(1.0f), "?");
    }
}

void DrawButtonPlate(ImDrawList* d, const Button& b, bool foreground, bool tabStyle) {
    const auto& r = b.rect;
    if (r.w <= 4.0f || r.h <= 4.0f) return;
    const bool h = b.hover && !b.disabled;
    const bool p = b.pressed && !b.disabled;
    if (b.spriteBacked) {
        if (!foreground) return;
        const ImU32 rim = b.disabled ? E::Frost600(0.16f)
            : (b.active ? E::GoldHigh(0.92f) : (p ? E::GoldHigh(0.85f) : (h ? E::Gold(0.78f) : E::Frost600(0.32f))));
        d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, rim, tabStyle ? 1.5f : 2.0f);
        if (b.active && tabStyle && r.w > 12.0f) {
            d->AddLine({r.x + 4.0f, r.y + r.h - 1.0f}, {r.x + r.w - 4.0f, r.y + r.h - 1.0f}, E::GoldHigh(0.95f), 2.0f);
        }
        return;
    }
    if (!foreground) {
        const ImU32 topCol = b.disabled ? E::Ink900(0.85f)
            : (b.active ? E::Ink600(0.98f) : (p ? E::Ink900(0.98f) : (h ? E::Ink600(0.92f) : E::Ink800(0.94f))));
        const ImU32 botCol = b.disabled ? E::Ink900(0.90f)
            : (b.active ? E::Ink800(0.98f) : (p ? E::Ink800(0.98f) : E::Ink900(0.96f)));
        E::Quad(d, {r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, topCol, topCol, botCol, botCol);
        if (b.active || h) {
            E::Hairline(d, r.x + 2, r.x + r.w - 2, r.y + 1.0f, 1.0f,
                        b.active ? E::GoldHigh(0.75f) : E::Gold(0.55f),
                        b.active ? E::Gold(0.75f) : E::Ice(0.45f));
        }
        return;
    }
    const ImU32 rim = b.disabled ? E::Frost600(0.28f)
        : (b.active ? E::GoldHigh(0.92f) : (p ? E::GoldHigh(0.85f) : (h ? E::Gold(0.80f) : E::Frost600(0.58f))));
    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, rim, tabStyle ? 1.5f : 2.0f);
    if (b.active && tabStyle && r.w > 12.0f) {
        d->AddLine({r.x + 4.0f, r.y + r.h - 1.0f}, {r.x + r.w - 4.0f, r.y + r.h - 1.0f}, E::GoldHigh(0.95f), 2.0f);
    }
}

void DrawScrollbar(ImDrawList* d, const Scrollbar& s, bool foreground) {
    if (!s.shown || s.track.w <= 2.0f || s.track.h <= 6.0f) return;
    if (!foreground) {
        d->AddRectFilled({s.track.x, s.track.y}, {s.track.x + s.track.w, s.track.y + s.track.h}, E::Ink900(0.92f), 2.0f);
        DrawButtonPlate(d, s.up, false);
        DrawButtonPlate(d, s.down, false);
        if (s.hasThumb && s.thumb.w > 2.0f && s.thumb.h > 4.0f) {
            E::Quad(d, {s.thumb.x + 1, s.thumb.y}, {s.thumb.x + s.thumb.w - 1, s.thumb.y},
                    {s.thumb.x + s.thumb.w - 1, s.thumb.y + s.thumb.h}, {s.thumb.x + 1, s.thumb.y + s.thumb.h},
                    E::Ink600(0.95f), E::Ink600(0.95f), E::Ink800(0.95f), E::Ink800(0.95f));
        }
        return;
    }
    d->AddRect({s.track.x + 0.5f, s.track.y + 0.5f}, {s.track.x + s.track.w - 0.5f, s.track.y + s.track.h - 0.5f}, E::Frost600(0.32f), 2.0f);
    DrawButtonPlate(d, s.up, true);
    DrawButtonPlate(d, s.down, true);
    if (s.hasThumb && s.thumb.w > 2.0f && s.thumb.h > 4.0f) {
        d->AddRect({s.thumb.x + 1.0f, s.thumb.y + 0.5f}, {s.thumb.x + s.thumb.w - 1.0f, s.thumb.y + s.thumb.h - 0.5f}, E::Gold(0.72f), 2.0f);
    }
}

void DrawSlotWell(ImDrawList* d, const Slot& s, bool foreground) {
    const auto& r = s.rect;
    if (r.w <= 4.0f || r.h <= 4.0f) return;
    if (!foreground) {
        if (s.selected) d->AddRectFilled({r.x - 3, r.y - 3}, {r.x + r.w + 3, r.y + r.h + 3}, E::Gold(0.16f), 2.0f);
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, s.occupied ? E::Ink800(0.96f) : E::Ink900(0.96f), 2.0f);
        d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f},
                   s.selected ? E::GoldHigh(0.90f) : (s.occupied ? E::Gold(0.55f) : E::Frost600(0.40f)), 2.0f);
        return;
    }
    if (s.selected || s.hover) {
        d->AddRect({r.x - 1.0f, r.y - 1.0f}, {r.x + r.w + 1.0f, r.y + r.h + 1.0f},
                   s.selected ? E::GoldHigh(0.95f) : E::Gold(0.70f), 2.0f, 0, s.selected ? 1.5f : 1.0f);
    }
}

void DrawInputWell(ImDrawList* d, const Rect& r, bool foreground) {
    if (r.w <= 6.0f || r.h <= 6.0f) return;
    if (!foreground) {
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.96f), 2.0f);
        return;
    }
    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost600(0.55f), 2.0f);
}

void DrawCheckbox(ImDrawList* d, const Check& c, bool foreground) {
    const auto& r = c.rect;
    if (r.w <= 4.0f || r.h <= 4.0f) return;
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    const float half = (std::min)(r.w, r.h) * 0.5f;
    if (!foreground) {
        if (c.radio) {
            d->AddCircleFilled({cx, cy}, half, E::Ink900(0.98f));
        } else {
            d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.98f), 2.0f);
        }
        return;
    }
    const ImU32 rim = c.hover ? E::GoldHigh(0.92f) : (c.checked ? E::Gold(0.85f) : E::Frost600(0.70f));
    if (c.radio) {
        d->AddCircle({cx, cy}, half - 0.5f, rim, 0, 1.2f);
        if (c.checked) d->AddCircleFilled({cx, cy}, (std::max)(2.0f, half * 0.48f), E::GoldHigh(0.95f));
    } else {
        d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, rim, 2.0f);
        if (c.checked) {
            const float p = half * 0.45f;
            d->AddLine({cx - p, cy}, {cx - p * 0.25f, cy + p * 0.75f}, E::GoldHigh(0.95f), 1.6f);
            d->AddLine({cx - p * 0.25f, cy + p * 0.75f}, {cx + p, cy - p * 0.75f}, E::GoldHigh(0.95f), 1.6f);
        }
    }
}

void DrawGaugeBar(ImDrawList* d, const Gauge& g, ImU32 fillCol, bool foreground) {
    const auto& r = g.rect;
    if (!g.valid || r.w <= 4.0f || r.h <= 2.0f) return;
    if (!foreground) {
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, E::Ink900(0.96f), 1.5f);
        const float ratio = E::Clamp01(g.ratio);
        if (ratio > 0.0f && r.w > 2.0f) {
            const float fillW = (r.w - 2.0f) * ratio;
            d->AddRectFilled({r.x + 1.0f, r.y + 1.0f}, {r.x + 1.0f + fillW, r.y + r.h - 1.0f}, fillCol, 1.0f);
        }
        return;
    }
    d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Frost600(0.45f), 1.5f);
}

void DrawStandardBackdrop(ImDrawList* d, const StandardChrome& c) {
    if (!d || !c.shown || c.w <= 8.0f || c.h <= 8.0f) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = c.x, y0 = c.y, x1 = c.x + c.w, y1 = c.y + c.h;
    if (c.drawWindowShell) {
        if (!c.compact && c.hasTitle && c.title.h >= 14.0f) {
            d->AddRectFilled({x0 - 2, y0 - 1}, {x1 + 4, y1 + 5}, E::Ink900(0.42f), 4.0f);
            E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1},
                    E::Ink800(0.96f), E::Ink800(0.96f), E::Ink900(0.99f), E::Ink900(0.99f));
            const float hdrBot = c.title.y + c.title.h + 2.0f;
            E::Quad(d, {x0 + 1, y0 + 1}, {x1 - 1, y0 + 1}, {x1 - 1, hdrBot}, {x0 + 1, hdrBot},
                    E::Ink600(0.62f), E::Ink600(0.62f), E::Ink800(0.38f), E::Ink800(0.38f));
            E::Hairline(d, x0 + 6, x1 - 6, hdrBot, 1.0f, E::Gold(0.55f), E::Frost400(0.30f));
        } else {
            DrawOutlinePanel(d, x0, y0, x1, y1, 0.0f, 0.0f, false);
        }
    }
    for (int i = 0; i < c.boardCount; ++i) DrawBoardBox(d, c.boards[i].x, c.boards[i].y, c.boards[i].w, c.boards[i].h, false);
    for (int i = 0; i < c.tabCount; ++i) DrawButtonPlate(d, c.tabs[i], false, true);
    for (int i = 0; i < c.buttonCount; ++i) DrawButtonPlate(d, c.buttons[i], false, false);
    for (int i = 0; i < c.slotCount; ++i) DrawSlotWell(d, c.slots[i], false);
    for (int i = 0; i < c.inputCount; ++i) DrawInputWell(d, c.inputs[i], false);
    for (int i = 0; i < c.checkCount; ++i) DrawCheckbox(d, c.checks[i], false);
    for (int i = 0; i < c.scrollCount; ++i) DrawScrollbar(d, c.scrolls[i], false);
    for (int i = 0; i < c.gaugeCount; ++i) DrawGaugeBar(d, c.gauges[i], c.gaugeColors[i] ? c.gaugeColors[i] : IM_COL32(72, 196, 138, 255), false);
}

void DrawStandardFrame(ImDrawList* d, const StandardChrome& c, ImFont* font) {
    if (!d || !c.shown || c.w <= 8.0f || c.h <= 8.0f) return;
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = c.x, y0 = c.y, x1 = c.x + c.w, y1 = c.y + c.h;
    d->PushClipRect({x0 - 4, y0 - 4}, {x1 + 4, y1 + 4}, true);
    if (c.drawWindowShell) {
        DrawOutlinePanel(d, x0, y0, x1, y1, 0.0f, 0.0f, true);
    }
    for (int i = 0; i < c.boardCount; ++i) DrawBoardBox(d, c.boards[i].x, c.boards[i].y, c.boards[i].w, c.boards[i].h, true);
    for (int i = 0; i < c.tabCount; ++i) DrawButtonPlate(d, c.tabs[i], true, true);
    for (int i = 0; i < c.buttonCount; ++i) DrawButtonPlate(d, c.buttons[i], true, false);
    for (int i = 0; i < c.slotCount; ++i) DrawSlotWell(d, c.slots[i], true);
    for (int i = 0; i < c.inputCount; ++i) DrawInputWell(d, c.inputs[i], true);
    for (int i = 0; i < c.checkCount; ++i) DrawCheckbox(d, c.checks[i], true);
    for (int i = 0; i < c.scrollCount; ++i) DrawScrollbar(d, c.scrolls[i], true);
    for (int i = 0; i < c.gaugeCount; ++i) DrawGaugeBar(d, c.gauges[i], c.gaugeColors[i] ? c.gaugeColors[i] : IM_COL32(72, 196, 138, 255), true);
    if (c.hasHelp) DrawHelpChip(d, font, c.help.x, c.help.y, c.help.w, c.help.h, c.helpHover, c.helpPressed);
    if (c.hasClose) DrawCloseChip(d, c.close.x, c.close.y, c.close.w, c.close.h, c.closeHover, c.closePressed, c.closeDisabled);
    d->PopClipRect();
}

} }
