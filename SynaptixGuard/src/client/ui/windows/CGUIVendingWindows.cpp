#include "ui/windows/CGUIVendingWindows.h"
#include "ui/EtherAtlas.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cmath>

namespace UI { namespace Windows { namespace CGUIVendingWindows {
namespace {
namespace E = UI::Ether;

float ComputeSafeFrameBorderScale(const Params& p) {
    const float minDim = (std::min)(p.chrome.w, p.chrome.h);
    const float targetBorder = (p.kind == Kind::Machine || p.kind == Kind::RegDialog) ? 17.0f : 14.0f;
    const float maxAllowed = minDim * 0.16f;
    const float desired = (std::min)(targetBorder, maxAllowed);
    const float baseBorder = (p.kind == Kind::RegDialog) ? 40.0f : 36.0f;
    return (std::clamp)(desired / baseBorder, 0.22f, 0.55f);
}

void DrawRowBackdrop(ImDrawList* d, const Rect& r, int rowIdx, uint8_t state, bool drawDivider) {
    if (r.w <= 8.0f || r.h <= 6.0f) return;
    const float rx0 = r.x + 1.0f;
    const float ry0 = r.y + 1.0f;
    const float rx1 = r.x + r.w - 1.0f;
    const float ry1 = r.y + r.h - 1.0f;

    if (state == 2) {
        // Selected listing row: subtle burnished gold wash
        const ImU32 left  = E::Mix(E::Ink600(0.92f), E::Gold(0.42f), 0.34f);
        const ImU32 right = E::Mix(E::Ink800(0.88f), E::Gold(0.18f), 0.18f);
        E::Quad(d, {rx0, ry0}, {rx1, ry0}, {rx1, ry1}, {rx0, ry1}, left, right, right, left);
    } else if (state == 1) {
        // Occupied listing row: subtle obsidian luminance step
        const ImU32 fill = (rowIdx % 2 == 0) ? E::Ink800(0.76f) : E::Ink900(0.64f);
        d->AddRectFilled({rx0, ry0}, {rx1, ry1}, fill, 1.0f);
    } else {
        // Empty row: calm recessed strip without visual noise
        const ImU32 fill = (rowIdx % 2 == 0) ? E::Ink900(0.32f) : E::Ink900(0.22f);
        d->AddRectFilled({rx0, ry0}, {rx1, ry1}, fill, 1.0f);
    }

    if (drawDivider) {
        d->AddLine({r.x + 3.0f, r.y + r.h - 0.5f}, {r.x + r.w - 3.0f, r.y + r.h - 0.5f},
                   E::Frost600(0.18f), 1.0f);
    }
}

void DrawCurrencyBadge(ImDrawList* d, ImTextureID atlasTex, const CurrencyBadge& badge) {
    if (badge.kind == CurrencyBadgeKind::None) return;
    const auto& r = badge.rect;
    if (r.w < 8.0f || r.h < 8.0f) return;
    const EtherAtlas::AtlasRegion region =
        (badge.kind == CurrencyBadgeKind::Cash)
            ? EtherAtlas::AtlasRegion::IconCurrencyCash
            : EtherAtlas::AtlasRegion::IconCurrencyGold;
    EtherAtlas::DrawAtlasSprite(d, atlasTex, {r.x, r.y}, {r.x + r.w, r.y + r.h}, region, IM_COL32_WHITE);
}

} // namespace

float ComputeClampedHeaderBottom(const Params& p) {
    const auto& c = p.chrome;
    if (!c.hasTitle || c.title.h < 14.0f) return c.y;

    float hdrBot = (p.headerBottom > c.title.y)
        ? p.headerBottom
        : (c.title.y + c.title.h + ((p.kind == Kind::Machine) ? -1.0f : 1.0f));

    // Never allow the title header band or its gold hairline to paint over controls below it
    // (e.g. CGUIVendingMachineWindow's 4 CGUIComboBoxes at y+28 or ItemListBoard at y+30).
    const float titleTop = c.title.y;
    auto clampAbove = [&](const Rect& r) {
        if (r.w <= 4.0f || r.h <= 4.0f) return;
        if (r.y >= titleTop + 14.0f && r.y < hdrBot + 1.0f) {
            hdrBot = (std::min)(hdrBot, r.y - 1.0f);
        }
    };
    for (int i = 0; i < c.inputCount && i < 12; ++i) clampAbove(c.inputs[i]);
    for (int i = 0; i < c.boardCount && i < 16; ++i) clampAbove(c.boards[i]);
    for (int i = 0; i < c.tabCount && i < 10; ++i)   clampAbove(c.tabs[i].rect);

    const float minHdr = c.title.y + 14.0f;
    const float maxHdr = c.y + c.h - 10.0f;
    return (std::clamp)(hdrBot, minHdr, (std::max)(minHdr, maxHdr));
}

int DeduplicateBoards(Rect* boards, int count, float tolerance) {
    if (!boards || count <= 1) return (count > 0 && boards) ? count : 0;
    int outCount = 0;
    for (int i = 0; i < count; ++i) {
        const Rect& cur = boards[i];
        bool dup = false;
        for (int j = 0; j < outCount; ++j) {
            const Rect& prev = boards[j];
            if (std::abs(cur.x - prev.x) <= tolerance &&
                std::abs(cur.y - prev.y) <= tolerance &&
                std::abs(cur.w - prev.w) <= tolerance &&
                std::abs(cur.h - prev.h) <= tolerance) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            boards[outCount++] = cur;
        }
    }
    return outCount;
}

bool ComputeCurrencyBadgeRect(const Rect& anchorRect, const Rect& boundsRect,
                              bool placeLeft, float badgeSize, float gapPx,
                              Rect& outRect) {
    outRect = {};
    if (badgeSize < 8.0f || anchorRect.h <= 0.0f || boundsRect.w <= badgeSize + 4.0f) {
        return false;
    }

    const float bx = placeLeft
        ? (anchorRect.x - gapPx - badgeSize)
        : (anchorRect.x + anchorRect.w + gapPx);
    const float by = std::floor(anchorRect.y + (anchorRect.h - badgeSize) * 0.5f);

    if (bx < boundsRect.x + 2.0f || (bx + badgeSize) > (boundsRect.x + boundsRect.w - 2.0f)) {
        return false;
    }
    if (by < boundsRect.y + 2.0f || (by + badgeSize) > (boundsRect.y + boundsRect.h - 2.0f)) {
        return false;
    }

    outRect = {std::floor(bx), by, badgeSize, badgeSize};
    return true;
}

void DrawBackdrop(ImDrawList* d, const Params& p) {
    const auto& c = p.chrome;
    if (!d || !c.shown || c.w <= 8.0f || c.h <= 8.0f) return;
    E::white = ImGui::GetFontTexUvWhitePixel();

    const float x0 = c.x, y0 = c.y, x1 = c.x + c.w, y1 = c.y + c.h;

    if (c.drawWindowShell) {
        // Soft drop shadow + Episode I Ether of Heaven obsidian vertical gradient
        d->AddRectFilled({x0 - 2.0f, y0 - 1.0f}, {x1 + 4.0f, y1 + 5.0f}, E::Ink900(0.46f), 4.0f);
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1},
                E::Ink800(0.96f), E::Ink800(0.96f), E::Ink900(0.99f), E::Ink900(0.99f));

        // Subtle cathedral violet top haze and cool arctic foot
        const float topHaze = (std::min)(56.0f, c.h * 0.35f);
        E::Quad(d, {x0 + 1.0f, y0 + 1.0f}, {x1 - 1.0f, y0 + 1.0f},
                {x1 - 1.0f, y0 + topHaze}, {x0 + 1.0f, y0 + topHaze},
                E::Violet(0.055f), E::Violet(0.055f), E::Violet(0.0f), E::Violet(0.0f));
        const float botHaze = (std::min)(36.0f, c.h * 0.25f);
        E::Quad(d, {x0 + 1.0f, y1 - botHaze}, {x1 - 1.0f, y1 - botHaze},
                {x1 - 1.0f, y1 - 1.0f}, {x0 + 1.0f, y1 - 1.0f},
                E::Grade(0.0f), E::Grade(0.0f), E::Grade(0.10f), E::Grade(0.10f));

        if (!c.compact && c.hasTitle && c.title.h >= 14.0f) {
            const float hdrBot = ComputeClampedHeaderBottom(p);
            E::Quad(d, {x0 + 1.0f, y0 + 1.0f}, {x1 - 1.0f, y0 + 1.0f},
                    {x1 - 1.0f, hdrBot}, {x0 + 1.0f, hdrBot},
                    E::Ink600(0.64f), E::Ink600(0.64f), E::Ink800(0.38f), E::Ink800(0.38f));

            // Restrained 9s ceremonial frost sheen across title bar
            const float cycle = E::Wrap(c.time, 9.0f) / 1.6f;
            if (cycle < 1.0f && c.w > 48.0f) {
                const float cx = (x0 - 36.0f) + (c.w + 72.0f) * E::Smooth(cycle);
                const float band = 24.0f;
                const float a0 = (std::max)(x0 + 2.0f, cx - band);
                const float a1 = (std::min)(x1 - 2.0f, cx + band);
                if (a1 > a0) {
                    E::Quad(d, {a0, y0 + 2.0f}, {a1, y0 + 2.0f}, {a1, hdrBot - 1.0f}, {a0, hdrBot - 1.0f},
                            E::Frost100(0.0f), E::Frost100(0.08f), E::Frost100(0.08f), E::Frost100(0.0f));
                }
            }

            E::Hairline(d, x0 + 6.0f, x1 - 6.0f, hdrBot, 1.0f, E::Gold(0.58f), E::Frost400(0.28f));
        } else if (p.kind == Kind::RegDialog && c.h > 64.0f) {
            // RegDialog modal header sheen (no native title sprite strip)
            E::Quad(d, {x0 + 1.0f, y0 + 1.0f}, {x1 - 1.0f, y0 + 1.0f},
                    {x1 - 1.0f, y0 + 38.0f}, {x0 + 1.0f, y0 + 38.0f},
                    E::Ink600(0.42f), E::Ink600(0.42f), E::Ink800(0.0f), E::Ink800(0.0f));
        }
    }

    for (int i = 0; i < c.boardCount && i < 16; ++i) {
        DrawBoardBox(d, c.boards[i].x, c.boards[i].y, c.boards[i].w, c.boards[i].h, false);
    }

    if (p.hasColumnHeaderBand && p.columnHeaderBand.w > 12.0f && p.columnHeaderBand.h >= 12.0f) {
        const auto& ch = p.columnHeaderBand;
        E::Quad(d, {ch.x, ch.y}, {ch.x + ch.w, ch.y}, {ch.x + ch.w, ch.y + ch.h}, {ch.x, ch.y + ch.h},
                E::Ink600(0.48f), E::Ink600(0.48f), E::Ink800(0.32f), E::Ink800(0.32f));
        E::Hairline(d, ch.x + 2.0f, ch.x + ch.w - 2.0f, ch.y + ch.h - 0.5f, 1.0f,
                    E::Gold(0.42f), E::Frost400(0.24f));
    }

    for (int i = 0; i < p.rowCount && i < 10; ++i) {
        DrawRowBackdrop(d, p.rowRects[i], i, p.rowActiveMask[i], (i + 1) < p.rowCount);
    }

    if (p.hasFooterSeparator && p.footerSeparatorY > y0 + 24.0f && p.footerSeparatorY < y1 - 8.0f) {
        E::Hairline(d, x0 + 8.0f, x1 - 8.0f, p.footerSeparatorY, 1.0f,
                    E::Gold(0.32f), E::Frost400(0.18f));
    }

    for (int i = 0; i < c.tabCount && i < 10; ++i)    DrawButtonPlate(d, c.tabs[i], false, true);
    for (int i = 0; i < c.buttonCount && i < 24; ++i) DrawButtonPlate(d, c.buttons[i], false, false);
    for (int i = 0; i < c.slotCount && i < 48; ++i)   DrawSlotWell(d, c.slots[i], false);
    for (int i = 0; i < c.inputCount && i < 12; ++i)  DrawInputWell(d, c.inputs[i], false);
    for (int i = 0; i < c.checkCount && i < 20; ++i)  DrawCheckbox(d, c.checks[i], false);
    for (int i = 0; i < c.scrollCount && i < 4; ++i)  DrawScrollbar(d, c.scrolls[i], false);
    for (int i = 0; i < c.gaugeCount && i < 8; ++i) {
        DrawGaugeBar(d, c.gauges[i], c.gaugeColors[i] ? c.gaugeColors[i] : IM_COL32(72, 196, 138, 255), false);
    }
}

void DrawFrameWithAtlas(ImDrawList* d, const Params& p, ImTextureID atlasTex, ImFont* font) {
    const auto& c = p.chrome;
    if (!d || !c.shown || c.w <= 8.0f || c.h <= 8.0f) return;
    E::white = ImGui::GetFontTexUvWhitePixel();

    const float x0 = c.x, y0 = c.y, x1 = c.x + c.w, y1 = c.y + c.h;
    d->PushClipRect({x0 - 4.0f, y0 - 4.0f}, {x1 + 4.0f, y1 + 4.0f}, true);

    if (c.drawWindowShell) {
        // Crisp 1px architectural border + top burnished gold hairline (matches ItemCollection & NpcBuffer)
        d->AddRect({x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f},
                   (p.kind == Kind::RegDialog) ? E::Gold(0.72f) : E::Frost600(0.62f), 1.5f, 0, 1.0f);
        E::Hairline(d, x0 + 6.0f, x1 - 6.0f, y0 + 0.5f, 1.0f, E::Gold(0.72f), E::Frost400(0.30f));

        // Hybrid EtherAtlas 9-slice hollow corner filigree (fillCenter=false; 0 UserCallbacks)
        const float borderScale = ComputeSafeFrameBorderScale(p);
        if (p.kind == Kind::RegDialog) {
            EtherAtlas::DrawAtlasModalFrame(d, atlasTex, {x0, y0}, {x1, y1}, IM_COL32_WHITE, borderScale);
        } else {
            EtherAtlas::DrawAtlasWindowFrame(d, atlasTex, {x0, y0}, {x1, y1}, IM_COL32_WHITE, borderScale);
        }
    }

    for (int i = 0; i < c.boardCount && i < 16; ++i) {
        DrawBoardBox(d, c.boards[i].x, c.boards[i].y, c.boards[i].w, c.boards[i].h, true);
    }

    // Selected row foreground edge accent (hollow outline + 2px left gold indicator; never covers center)
    for (int i = 0; i < p.rowCount && i < 10; ++i) {
        if (p.rowActiveMask[i] != 2) continue;
        const auto& r = p.rowRects[i];
        if (r.w <= 8.0f || r.h <= 6.0f) continue;
        d->AddRect({r.x + 0.5f, r.y + 0.5f}, {r.x + r.w - 0.5f, r.y + r.h - 0.5f}, E::Gold(0.78f), 1.0f, 0, 1.0f);
        d->AddRectFilled({r.x + 0.5f, r.y + 1.0f}, {r.x + 2.5f, r.y + r.h - 1.0f}, E::GoldHigh(0.95f));
    }

    for (int i = 0; i < c.tabCount && i < 10; ++i)    DrawButtonPlate(d, c.tabs[i], true, true);
    for (int i = 0; i < c.buttonCount && i < 24; ++i) DrawButtonPlate(d, c.buttons[i], true, false);
    for (int i = 0; i < c.slotCount && i < 48; ++i)   DrawSlotWell(d, c.slots[i], true);
    for (int i = 0; i < c.inputCount && i < 12; ++i)  DrawInputWell(d, c.inputs[i], true);
    for (int i = 0; i < c.checkCount && i < 20; ++i)  DrawCheckbox(d, c.checks[i], true);
    for (int i = 0; i < c.scrollCount && i < 4; ++i)  DrawScrollbar(d, c.scrolls[i], true);
    for (int i = 0; i < c.gaugeCount && i < 8; ++i) {
        DrawGaugeBar(d, c.gauges[i], c.gaugeColors[i] ? c.gaugeColors[i] : IM_COL32(72, 196, 138, 255), true);
    }

    // Crisp Gold / Cash currency badges aligned outside native text digits
    for (int i = 0; i < p.currencyBadgeCount && i < 4; ++i) {
        DrawCurrencyBadge(d, atlasTex, p.currencyBadges[i]);
    }

    if (c.hasHelp) {
        DrawHelpChip(d, font, c.help.x, c.help.y, c.help.w, c.help.h, c.helpHover, c.helpPressed);
    }
    if (c.hasClose) {
        DrawCloseChip(d, c.close.x, c.close.y, c.close.w, c.close.h, c.closeHover, c.closePressed, c.closeDisabled);
    }

    d->PopClipRect();
}

void DrawFrame(ImDrawList* d, const Params& p, ImFont* font) {
    DrawFrameWithAtlas(d, p, EtherAtlas::GetTexture(), font);
}

} } }
