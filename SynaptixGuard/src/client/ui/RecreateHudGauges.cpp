#include "ui/RecreateHudGauges.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace UI { namespace RecreateHudGauges {
namespace {
namespace E = UI::Ether;
ImFont* titleFont = nullptr;
ImFont* textFont = nullptr;
constexpr float LevelSize = 21.0f, CaptionSize = 9.0f, ValueSize = 12.0f, SmallValueSize = 11.0f, LabelSize = 10.0f, BadgeSize = 14.0f;
constexpr char Digits[] = "0123456789 /LVHPFSD#%EX.";

// Bar colours (top, bottom of the fill) per resource; DP uses the ice tone on the medallion arc.
constexpr E::Tone HpHigh{236, 84, 96}, HpLow{142, 26, 44}, FpHigh{108, 170, 246}, FpLow{38, 76, 168}, SpHigh{120, 214, 158}, SpLow{30, 116, 80};

float Fraction(const Resource& r) { return r.maximum > 0 ? E::Clamp01(static_cast<float>(r.current) / static_cast<float>(r.maximum)) : 0.0f; }

void Text(ImDrawList* d, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text) {
    if (!font) return;
    at = {std::floor(at.x + 0.5f), std::floor(at.y + 0.5f)};
    d->AddText(font, size, {at.x + 1, at.y + 1}, E::Ink900(0.85f), text);
    d->AddText(font, size, at, color, text);
}
float TextWidth(ImFont* font, float size, const char* text) { return font ? font->CalcTextSizeA(size, FLT_MAX, 0, text).x : 0.0f; }

// One bar: dark track, pale loss trail, gradient fill with a gloss line and a bright leading edge, hairline frame, label and value.
void Bar(ImDrawList* d, float x0, float x1, float y, float h, float shown, float trail, E::Tone high, E::Tone low, const char* label,
         const Resource& r, float valueSize, float pulse, bool percent) {
    const float w = x1 - x0, fill = x0 + w * shown;
    E::Quad(d, {x0, y}, {x1, y}, {x1, y + h}, {x0, y + h}, E::Ink900(0.92f), E::Ink900(0.92f), E::Ink800(0.92f), E::Ink800(0.92f));
    if (trail > shown + 0.002f) d->AddRectFilled({fill, y}, {x0 + w * trail, y + h}, E::GoldLight(0.42f));
    if (fill > x0 + 0.5f) {
        const ImU32 top = E::Mix(high(1), E::Frost100(1), pulse * 0.35f), bottom = low(1);
        E::Quad(d, {x0, y}, {fill, y}, {fill, y + h}, {x0, y + h}, top, top, bottom, bottom);
        E::Hairline(d, x0, fill, y + 1, 1, E::Frost100(0.30f), E::Frost100(0.10f));
        if (shown < 0.999f) d->AddRectFilled({fill - 1.5f, y}, {fill, y + h}, E::Frost100(0.55f));
    }
    for (int tick = 1; tick < 4; ++tick) { const float tx = std::floor(x0 + w * 0.25f * static_cast<float>(tick)); d->AddLine({tx, y + h - 3}, {tx, y + h}, E::Frost100(0.28f)); }
    d->AddRect({x0 - 1, y - 1}, {x1 + 1, y + h + 1}, E::Frost600(0.60f));
    char value[32];
    if (percent) {
        // Whole percent, but a living resource never reads 0% and a missing one never reads 100%.
        int whole = static_cast<int>(Fraction(r) * 100.0f + 0.5f);
        if (r.current > 0 && whole < 1) whole = 1;
        if (r.current < r.maximum && whole > 99) whole = 99;
        snprintf(value, sizeof(value), "%d%%", whole);
    } else snprintf(value, sizeof(value), "%d / %d", r.current, r.maximum);
    Text(d, textFont, LabelSize, {x0 + 5, y + (h - LabelSize) * 0.5f}, E::Frost200(0.80f), label);
    Text(d, textFont, valueSize, {x1 - 5 - TextWidth(textFont, valueSize, value), y + (h - valueSize) * 0.5f}, E::Frost100(1), value);
}

// Level medallion: soft halo, radial disc, DP arc (open at the bottom), gold rings, caption and level number.
void Medallion(ImDrawList* d, ImVec2 c, int level, float dpShown, float dpTrail) {
    constexpr float R = 24.0f, ArcRadius = R + 4.5f, Start = E::Tau * 0.375f, Sweep = E::Tau * 0.75f;
    E::Glow(d, c, R + 16, R + 16, E::Ice(0.16f), 32);
    ImVec2 rim[48];
    for (int k = 0; k < 48; ++k) { const float a = E::Tau * static_cast<float>(k) / 48; rim[k] = {c.x + std::cos(a) * R, c.y + std::sin(a) * R}; }
    E::Fan(d, {c.x, c.y - R * 0.35f}, rim, 48, E::Ink600(0.97f), E::Ink900(0.97f));
    // DP arc: dark bed, visible frost track, loss trail, ice fill with a bright cap (the track stays when DP is empty).
    d->PathArcTo(c, ArcRadius, Start, Start + Sweep, 48); d->PathStroke(E::Ink900(0.95f), 0, 5.5f);
    d->PathArcTo(c, ArcRadius, Start, Start + Sweep, 48); d->PathStroke(E::Frost600(0.55f), 0, 2.5f);
    if (dpTrail > dpShown + 0.002f) { d->PathArcTo(c, ArcRadius, Start + Sweep * dpShown, Start + Sweep * dpTrail, 32); d->PathStroke(E::GoldLight(0.55f), 0, 3.0f); }
    if (dpShown > 0.002f) {
        d->PathArcTo(c, ArcRadius, Start, Start + Sweep * dpShown, 48); d->PathStroke(E::Ice(1), 0, 3.0f);
        const float end = Start + Sweep * dpShown;
        const ImVec2 tip{c.x + std::cos(end) * ArcRadius, c.y + std::sin(end) * ArcRadius};
        E::Glow(d, tip, 7, 7, E::Frost100(0.55f), 12);
    }
    // Inner top highlight on the disc.
    d->PathArcTo(c, R - 1.5f, E::Tau * 0.58f, E::Tau * 0.92f, 16); d->PathStroke(E::Frost100(0.22f), 0, 1.2f);
    d->AddCircle(c, R, E::Gold(0.90f), 48, 1.3f);
    d->AddCircle(c, R - 3.5f, E::GoldLow(0.35f), 48, 1.0f);
    if (!textFont) return;
    Text(d, textFont, CaptionSize, {c.x - TextWidth(textFont, CaptionSize, "LV") * 0.5f, c.y - 15}, E::Frost400(0.90f), "LV");
    char number[8];
    snprintf(number, sizeof(number), "%d", level);
    ImFont* font = titleFont ? titleFont : textFont;
    const ImVec2 at{std::floor(c.x - TextWidth(font, LevelSize, number) * 0.5f + 0.5f), std::floor(c.y - LevelSize * 0.42f + 0.5f)};
    d->AddText(font, LevelSize, {at.x + 1, at.y + 1}, E::Ink900(0.90f), number);
    const int first = d->VtxBuffer.Size;
    d->AddText(font, LevelSize, at, E::GoldHigh(1), number);
    E::Gradient(d, E::GoldLight(1), E::GoldLow(1), LevelSize)(first, d->VtxBuffer.Size, at, 1.0f);
}

// Value-mode chip: two segments, the active one is lit gold; the whole chip brightens under the cursor.
void Chip(ImDrawList* d, float x, float y, bool percent, bool hover) {
    const float w = ChipWidth, h = ChipHeight, half = w * 0.5f;
    d->AddRectFilled({x, y}, {x + w, y + h}, E::Ink900(hover ? 0.96f : 0.82f), 2.0f);
    const float lit = percent ? x + half : x;
    d->AddRectFilled({lit + 1, y + 1}, {lit + half - 1, y + h - 1}, E::Gold(hover ? 0.50f : 0.34f), 1.5f);
    d->AddRect({x, y}, {x + w, y + h}, hover ? E::Gold(0.95f) : E::Frost600(0.70f), 2.0f);
    const char* labels[2] = {"#", "%"};
    for (int i = 0; i < 2; ++i) {
        const bool active = (i == 1) == percent;
        const float cx = x + half * (static_cast<float>(i) + 0.5f);
        Text(d, textFont, CaptionSize, {cx - TextWidth(textFont, CaptionSize, labels[i]) * 0.5f, y + 0.5f}, active ? E::GoldHigh(1) : E::Frost400(0.75f), labels[i]);
    }
}
}

void BindFonts(ImFont* title, ImFont* text) { titleFont = title; textFont = text; }

void Prewarm() {
    for (const float size : {CaptionSize, ValueSize, SmallValueSize, LabelSize}) { TextWidth(textFont, size, Digits); TextWidth(textFont, size, "KILLDEATHTemporary PointCertain PointGold Point-:"); }
    TextWidth(titleFont ? titleFont : textFont, LevelSize, "0123456789");
    TextWidth(titleFont ? titleFont : textFont, BadgeSize, "PREMIUM SERVICE");
    TextWidth(textFont, SmallValueSize, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 :.,-/()%");
}

void Step(Motion& m, const Params& p, float dt) {
    const Resource* r[4] = {&p.hp, &p.fp, &p.sp, &p.dp};
    dt = dt < 0 ? 0 : (dt > 0.1f ? 0.1f : dt);
    const float follow = 1 - std::exp(-dt * 14.0f), settle = 1 - std::exp(-dt * 2.6f);
    for (int i = 0; i < 4; ++i) {
        const float target = Fraction(*r[i]);
        if (!m.primed) { m.shown[i] = m.trail[i] = target; continue; }
        m.shown[i] += (target - m.shown[i]) * follow;
        // A loss leaves a pale trail that drains after the fill; a gain moves the trail with the fill.
        if (target >= m.trail[i]) m.trail[i] = m.shown[i];
        else m.trail[i] += (target - m.trail[i]) * settle;
        if (m.trail[i] < m.shown[i]) m.trail[i] = m.shown[i];
    }
    m.primed = true;
}

void Draw(ImDrawList* d, const Params& p, const Motion& m) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x = p.x, y = p.y;
    // Glass plate behind the bars, its right end slanted; gold hairline on top, frost hairline at the bottom.
    const ImVec2 plate[4] = {{x + 36, y + 10}, {x + 221, y + 10}, {x + 209, y + 60}, {x + 36, y + 60}};
    E::Polygon(d, plate, 4, y + 10, y + 60, E::Ink800(0.80f), E::Ink900(0.88f));
    E::Hairline(d, x + 40, x + 221, y + 10, 1, E::Gold(0.65f), E::Gold(0.05f));
    E::Hairline(d, x + 40, x + 209, y + 59, 1, E::Frost400(0.28f), E::Frost400(0.0f));
    // Low HP: the HP fill breathes below 30%.
    const float hp = Fraction(p.hp), pulse = hp > 0 && hp < 0.3f ? 0.5f + 0.5f * std::sin(p.time * E::Tau * 1.2f) : 0.0f;
    Bar(d, x + 70, x + 214, y + 15, 13, m.shown[0], m.trail[0], HpHigh, HpLow, "HP", p.hp, ValueSize, pulse, p.percent);
    Bar(d, x + 70, x + 210, y + 32, 11, m.shown[1], m.trail[1], FpHigh, FpLow, "FP", p.fp, SmallValueSize, 0, p.percent);
    Bar(d, x + 70, x + 206, y + 47, 11, m.shown[2], m.trail[2], SpHigh, SpLow, "SP", p.sp, SmallValueSize, 0, p.percent);
    Medallion(d, {x + 34, y + 34}, p.level, m.shown[3], m.trail[3]);
    Chip(d, x + ChipX, y + ChipY, p.percent, p.hover);
}

namespace {
// Crossed blades inside a violet ring: the PVP emblem (the native one is part of the hidden window).
void Emblem(ImDrawList* d, ImVec2 c, float pulse) {
    constexpr float R = 21.0f;
    E::Glow(d, c, R + 12, R + 12, E::Violet(0.16f + 0.05f * pulse), 28);
    ImVec2 rim[40];
    for (int k = 0; k < 40; ++k) { const float a = E::Tau * static_cast<float>(k) / 40; rim[k] = {c.x + std::cos(a) * R, c.y + std::sin(a) * R}; }
    E::Fan(d, {c.x, c.y - R * 0.3f}, rim, 40, E::Ink600(0.97f), E::Ink900(0.97f));
    d->AddCircle(c, R, E::Mix(E::Violet(1), E::Gold(1), 0.35f), 40, 1.4f);
    d->AddCircle(c, R - 3.5f, E::Violet(0.30f), 40, 1.0f);
    const float s = 11.0f;
    for (const float dir : {1.0f, -1.0f}) {
        const ImVec2 a{c.x - s, c.y - s * dir}, b{c.x + s, c.y + s * dir};
        d->AddLine(a, b, E::Ink900(0.9f), 4.0f);
        d->AddLine(a, b, E::Frost200(0.95f), 2.0f);
    }
    // Hilts: short gold bars across each blade near the lower ends.
    d->AddLine({c.x - 11, c.y + 4}, {c.x - 4, c.y + 11}, E::Gold(0.95f), 2.2f);
    d->AddLine({c.x + 11, c.y + 4}, {c.x + 4, c.y + 11}, E::Gold(0.95f), 2.2f);
    d->AddCircleFilled(c, 2.2f, E::GoldHigh(1), 10);
}
void Row(ImDrawList* d, float x0, float x1, float y, const char* label, int value, ImU32 labelColor, ImU32 valueColor, bool bullet) {
    if (bullet) { const ImVec2 t[3] = {{x0, y + 8}, {x0 + 6, y + 8}, {x0 + 3, y + 2.5f}}; d->AddTriangleFilled(t[0], t[1], t[2], E::Mix(HpHigh(1), E::Ink900(1), 0.15f)); }
    Text(d, textFont, LabelSize, {x0 + (bullet ? 11.0f : 0.0f), y}, labelColor, label);
    char v[16]; snprintf(v, sizeof(v), "%d", value);
    Text(d, textFont, SmallValueSize, {x1 - TextWidth(textFont, SmallValueSize, v), y - 0.5f}, value < 0 ? E::Mix(HpHigh(1), E::Frost100(1), 0.2f) : valueColor, v);
}
}

void DrawPvp(ImDrawList* d, const PvpParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x = p.x, y = p.y;
    const ImVec2 plate[4] = {{x + 4, y + 4}, {x + 215, y + 4}, {x + 203, y + 75}, {x + 4, y + 75}};
    E::Polygon(d, plate, 4, y + 4, y + 75, E::Ink800(0.78f), E::Ink900(0.86f));
    E::Hairline(d, x + 8, x + 215, y + 4, 1, E::Violet(0.60f), E::Violet(0.04f));
    E::Hairline(d, x + 8, x + 203, y + 74, 1, E::Frost400(0.25f), E::Frost400(0.0f));
    Emblem(d, {x + 31, y + 40}, 0.5f + 0.5f * std::sin(p.time * E::Tau * 0.35f));
    // Kill and Death share the first row; the three point counters follow.
    const float left = x + 62, right = x + 200, mid = x + 128;
    Row(d, left, mid - 6, y + 11, "KILL", p.kill, E::Mix(HpHigh(1), E::Frost100(1), 0.25f), E::Frost100(1), false);
    Row(d, mid + 6, right, y + 11, "DEATH", p.death, E::Frost200(0.90f), E::Frost100(1), false);
    E::Hairline(d, left, right, y + 27, 1, E::Frost400(0.40f), E::Frost400(0.05f));
    Row(d, left, right, y + 33, "Temporary Point", p.temporary, E::Frost200(0.85f), E::Frost100(1), true);
    Row(d, left, right, y + 46, "Certain Point", p.certain, E::Frost200(0.85f), E::Frost100(1), true);
    if (p.flash > 0.0f) {
        // Gold gain: a warm wash over the row and a bright sweep that runs left to right while it fades.
        const float f = E::Clamp01(p.flash), travel = 1.0f - f, rx0 = left - 4, rx1 = right + 4, ry0 = y + 57, ry1 = y + 72;
        d->AddRectFilled({rx0, ry0}, {rx1, ry1}, E::Gold(0.22f * f), 2.0f);
        const float sx = rx0 + (rx1 - rx0) * travel, band = 18.0f;
        E::Quad(d, {sx - band, ry0}, {sx, ry0}, {sx, ry1}, {sx - band, ry1}, E::Gold(0.0f), E::Frost100(0.55f * f), E::Frost100(0.55f * f), E::Gold(0.0f));
        d->AddRect({rx0, ry0}, {rx1, ry1}, E::Gold(0.70f * f), 2.0f);
    }
    Row(d, left, right, y + 59, "Gold Point", p.gold, E::GoldLight(0.95f), E::GoldHigh(1), true);
}

namespace {
// Gem for the premium board: a faceted diamond with a soft gold halo.
void Gem(ImDrawList* d, ImVec2 c, float pulse) {
    E::Glow(d, c, 15, 15, E::Gold(0.20f + 0.08f * pulse), 24);
    const ImVec2 top{c.x, c.y - 8}, right{c.x + 7, c.y}, bottom{c.x, c.y + 8}, left{c.x - 7, c.y};
    d->AddTriangleFilled(top, right, c, E::GoldHigh(1));
    d->AddTriangleFilled(top, c, left, E::GoldLight(1));
    d->AddTriangleFilled(left, c, bottom, E::GoldLow(1));
    d->AddTriangleFilled(c, right, bottom, E::Mix(E::GoldLow(1), E::Ink900(1), 0.35f));
    d->AddQuad(top, right, bottom, left, E::Ink900(0.9f), 1.0f);
    d->AddLine({c.x - 3, c.y - 3}, {c.x, c.y - 6}, E::Frost100(0.85f), 1.0f);
}
}

void DrawPcBang(ImDrawList* d, const PcBangParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x = p.x, y = p.y, w = p.w, h = p.h;
    // Board: glass plate, its right end slanted, a gold hairline on top and a faint frost line below.
    const ImVec2 plate[4] = {{x + 4, y + 3}, {x + w - 2, y + 3}, {x + w - 12, y + h - 3}, {x + 4, y + h - 3}};
    E::Polygon(d, plate, 4, y + 3, y + h - 3, E::Ink800(0.80f), E::Ink900(0.88f));
    E::Hairline(d, x + 8, x + w - 2, y + 3, 1, E::Gold(0.70f), E::Gold(0.05f));
    E::Hairline(d, x + 8, x + w - 12, y + h - 4, 1, E::Frost400(0.25f), E::Frost400(0.0f));
    Gem(d, {x + 21, y + h * 0.5f}, 0.5f + 0.5f * std::sin(p.time * E::Tau * 0.30f));
    ImFont* font = titleFont ? titleFont : textFont;
    if (font) {
        const char title[] = "PREMIUM SERVICE";
        const ImVec2 at{std::floor(x + 38.0f + 0.5f), std::floor(y + (h - BadgeSize) * 0.5f + 0.5f)};
        d->AddText(font, BadgeSize, {at.x + 1, at.y + 1}, E::Ink900(0.90f), title);
        const int first = d->VtxBuffer.Size;
        d->AddText(font, BadgeSize, at, E::GoldHigh(1), title);
        E::Gradient(d, E::GoldLight(1), E::GoldLow(1), BadgeSize)(first, d->VtxBuffer.Size, at, 1.0f);
    }
    if (!p.expanded || p.detailW <= 0 || p.detailH <= 0) return;
    // Detail card: same plate under the board's native detail rectangle, then the native texts at their own positions.
    const float dx = p.detailX, dy = p.detailY, dw = p.detailW, dh = p.detailH;
    const ImVec2 card[4] = {{dx, dy}, {dx + dw, dy}, {dx + dw - 10, dy + dh}, {dx, dy + dh}};
    E::Polygon(d, card, 4, dy, dy + dh, E::Ink800(0.82f), E::Ink900(0.90f));
    E::Hairline(d, dx + 4, dx + dw, dy, 1, E::Violet(0.55f), E::Violet(0.04f));
    for (const PcBangText& t : p.texts) {
        if (!t.text[0]) continue;
        Text(d, textFont, SmallValueSize, {t.x, t.y + (t.h > SmallValueSize ? (t.h - SmallValueSize) * 0.5f : 0.0f)}, E::Frost100(1), t.text);
    }
}

void DrawBottomBar(ImDrawList* d, const BarParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    constexpr float Shoulder = 14.0f, Lift = 16.0f;
    const float x0 = p.x, x1 = p.x + p.w, y0 = p.y, y1 = p.y + p.h, bx0 = p.bodyX, bx1 = p.bodyX + p.bodyW, sideTop = y0 + Lift, top = y0 + 2.0f;
    const ImU32 tone = E::Ink800(0.95f), low = E::Ink900(0.98f);
    // Soft violet haze above the centre edge (outside the window rectangle, under every later native window).
    E::Quad(d, {bx0 - Shoulder, top - 9}, {bx1 + Shoulder, top - 9}, {bx1, top}, {bx0, top}, E::Violet(0.0f), E::Violet(0.0f), E::Violet(0.16f), E::Violet(0.16f));
    // Side plates are lower than the centre; the centre rises with a slanted shoulder on each side.
    E::Quad(d, {x0, sideTop}, {bx0, sideTop}, {bx0, y1}, {x0, y1}, E::Mix(tone, low, Lift / p.h), E::Mix(tone, low, Lift / p.h), low, low);
    E::Quad(d, {bx1, sideTop}, {x1, sideTop}, {x1, y1}, {bx1, y1}, E::Mix(tone, low, Lift / p.h), E::Mix(tone, low, Lift / p.h), low, low);
    E::Quad(d, {bx0, top}, {bx1, top}, {bx1, y1}, {bx0, y1}, tone, tone, low, low);
    d->AddTriangleFilled({bx0 - Shoulder, sideTop}, {bx0, top}, {bx0, sideTop}, tone);
    d->AddTriangleFilled({bx1 + Shoulder, sideTop}, {bx1, sideTop}, {bx1, top}, tone);
    // Gold edge: along the centre top (brightest at the middle), down both shoulders and fading out along the side plates.
    const float mid = (bx0 + bx1) * 0.5f;
    E::Hairline(d, bx0, mid, top, 1, E::Gold(0.20f), E::Gold(0.85f));
    E::Hairline(d, mid, bx1, top, 1, E::Gold(0.85f), E::Gold(0.20f));
    d->AddLine({bx0 - Shoulder, sideTop}, {bx0, top}, E::Gold(0.60f));
    d->AddLine({bx1, top}, {bx1 + Shoulder, sideTop}, E::Gold(0.60f));
    E::Hairline(d, x0, bx0 - Shoulder, sideTop, 1, E::Gold(0.0f), E::Gold(0.55f));
    E::Hairline(d, bx1 + Shoulder, x1, sideTop, 1, E::Gold(0.55f), E::Gold(0.0f));
    // Light sweep: a pale highlight travels along the centre edge every ~9 s, then rests.
    {
        const float cycle = std::fmod(p.time * 0.11f, 1.0f), reach = (bx1 - bx0) + 240.0f, sx = bx0 - 120.0f + reach * cycle * 1.0f;
        const float a0 = (std::max)(bx0, sx - 110.0f), a1 = (std::min)(bx1, sx + 110.0f);
        if (a1 > a0 + 2.0f && cycle < 0.85f) {
            const float peak = (std::min)(a1, (std::max)(a0, sx));
            E::Hairline(d, a0, peak, top, 1, E::Frost100(0.0f), E::Frost100(0.75f));
            E::Hairline(d, peak, a1, top, 1, E::Frost100(0.75f), E::Frost100(0.0f));
        }
    }
    // Beads on the side plates' gold edge.
    for (float bead = x0 + 40.0f; bead < bx0 - Shoulder - 24.0f; bead += 48.0f) {
        const float a = 0.15f + 0.5f * (bead - x0) / (bx0 - Shoulder - x0);
        d->AddQuadFilled({bead, sideTop - 3}, {bead + 3, sideTop}, {bead, sideTop + 3}, {bead - 3, sideTop}, E::Gold(a));
    }
    for (float bead = x1 - 40.0f; bead > bx1 + Shoulder + 24.0f; bead -= 48.0f) {
        const float a = 0.15f + 0.5f * (x1 - bead) / (x1 - bx1 - Shoulder);
        d->AddQuadFilled({bead, sideTop - 3}, {bead + 3, sideTop}, {bead, sideTop + 3}, {bead - 3, sideTop}, E::Gold(a));
    }
    // Low violet glow along the foot of the centre plate.
    E::Quad(d, {bx0, y1 - 14}, {bx1, y1 - 14}, {bx1, y1}, {bx0, y1}, E::Violet(0.0f), E::Violet(0.0f), E::Violet(0.10f), E::Violet(0.10f));
    // Inner frost line under the gold edge.
    E::Hairline(d, bx0 + 24, mid, top + 3, 1, E::Frost400(0.0f), E::Frost400(0.22f));
    E::Hairline(d, mid, bx1 - 24, top + 3, 1, E::Frost400(0.22f), E::Frost400(0.0f));
    // Glass sheen over the upper half of the centre and a faint diagonal hatch on the side plates.
    E::Quad(d, {bx0, top + 1}, {bx1, top + 1}, {bx1, top + p.h * 0.42f}, {bx0, top + p.h * 0.42f}, E::Frost100(0.07f), E::Frost100(0.07f), E::Frost100(0.0f), E::Frost100(0.0f));
    const ImU32 hatch = E::Frost400(0.07f);
    for (float hx = x0 + 6; hx + 10 < bx0 - Shoulder - 8; hx += 12) d->AddLine({hx, y1 - 3}, {hx + 10, sideTop + 5}, hatch);
    for (float hx = bx1 + Shoulder + 8; hx + 10 < x1 - 6; hx += 12) d->AddLine({hx, y1 - 3}, {hx + 10, sideTop + 5}, hatch);
    // Quick slot tray: a recessed strip behind the native slot row, gold on its upper edge.
    const float trayTop = top + 8, trayBottom = y1 - 12;
    if (p.hasTray && trayBottom - trayTop > 12) {
        const float tx0 = p.trayX - 4, tx1 = p.trayX + p.trayW + 4;
        E::Quad(d, {tx0, trayTop}, {tx1, trayTop}, {tx1, trayBottom}, {tx0, trayBottom}, E::Ink900(0.96f), E::Ink900(0.96f), E::Ink800(0.90f), E::Ink800(0.90f));
        d->AddRect({tx0, trayTop}, {tx1, trayBottom}, E::Frost600(0.50f));
        E::Hairline(d, tx0 + 6, (tx0 + tx1) * 0.5f, trayTop, 1, E::Gold(0.10f), E::Gold(0.65f));
        E::Hairline(d, (tx0 + tx1) * 0.5f, tx1 - 6, trayTop, 1, E::Gold(0.65f), E::Gold(0.10f));
        // Gold end caps and a small jewel on the upper edge.
        d->AddRectFilled({tx0 - 1, trayTop}, {tx0 + 1, trayBottom}, E::Gold(0.55f));
        d->AddRectFilled({tx1 - 1, trayTop}, {tx1 + 1, trayBottom}, E::Gold(0.55f));
        const float jx = (tx0 + tx1) * 0.5f;
        d->AddQuadFilled({jx, trayTop - 4}, {jx + 5, trayTop}, {jx, trayTop + 4}, {jx - 5, trayTop}, E::GoldHigh(1));
        d->AddQuad({jx, trayTop - 4}, {jx + 5, trayTop}, {jx, trayTop + 4}, {jx - 5, trayTop}, E::Ink900(0.9f), 1.0f);
    }
    // Backing for each native control group (tabs, icons, buttons) that stays drawn on top.
    for (int i = 0; i < p.chipCount; ++i) {
        const BarRect& c = p.chips[i];
        const float cx0 = c.x - 4, cy0 = c.y - 4, cx1 = c.x + c.w + 4, cy1 = c.y + c.h + 4;
        E::Quad(d, {cx0, cy0}, {cx1, cy0}, {cx1, cy1}, {cx0, cy1}, E::Ink800(0.92f), E::Ink800(0.92f), E::Ink900(0.96f), E::Ink900(0.96f));
        d->AddRect({cx0, cy0}, {cx1, cy1}, E::Frost600(0.55f), 3.0f);
        E::Hairline(d, cx0 + 3, cx1 - 3, cy0 + 1, 1, E::Frost100(0.18f), E::Frost100(0.04f));
        // Gold corner ticks (top left, bottom right).
        d->AddLine({cx0, cy0 + 6}, {cx0, cy0}, E::Gold(0.70f)); d->AddLine({cx0, cy0}, {cx0 + 6, cy0}, E::Gold(0.70f));
        d->AddLine({cx1, cy1 - 6}, {cx1, cy1}, E::Gold(0.50f)); d->AddLine({cx1, cy1}, {cx1 - 6, cy1}, E::Gold(0.50f));
    }
}

void DrawQuickRows(ImDrawList* d, const RowsParams& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float s = p.scale;
    // Expanded board: the union of the rows gets a soft shadow and a violet haze above it first, brackets and a jewel last.
    float ux0 = 1e9f, uy0 = 1e9f, ux1 = -1e9f, uy1 = -1e9f, rowHeight = 0;
    for (int i = 0; i < p.count; ++i) {
        const RowParams& r = p.rows[i];
        ux0 = (std::min)(ux0, r.x); uy0 = (std::min)(uy0, r.y); ux1 = (std::max)(ux1, r.x + r.w); uy1 = (std::max)(uy1, r.y + r.h); rowHeight = r.h;
    }
    const bool stacked = p.count > 1 && uy1 - uy0 > rowHeight * 1.5f;
    if (stacked) {
        for (int layer = 3; layer >= 1; --layer)
            d->AddRectFilled({ux0 - 2.0f * layer, uy0 - 2.0f * layer}, {ux1 + 2.0f * layer, uy1 + 1.0f * layer}, E::Ink900(0.10f), 4.0f);
        E::Quad(d, {ux0, uy0 - 10}, {ux1, uy0 - 10}, {ux1, uy0}, {ux0, uy0}, E::Violet(0.0f), E::Violet(0.0f), E::Violet(0.14f), E::Violet(0.14f));
    }
    for (int i = 0; i < p.count; ++i) {
        const RowParams& r = p.rows[i];
        const float x0 = r.x, y0 = r.y + 1, x1 = r.x + r.w, y1 = r.y + r.h - 1, mid = (x0 + x1) * 0.5f;
        const ImU32 zebra = (r.index & 1) ? E::Mix(E::Ink800(0.95f), E::Frost400(0.95f), 0.04f) : E::Ink800(0.95f);
        E::Quad(d, {x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, zebra, zebra, E::Ink900(0.98f), E::Ink900(0.98f));
        // Selector tab on the left: a slightly darker block closed by a violet line.
        const float tab = x0 + (CellLeft - 1) * s;
        E::Quad(d, {x0, y0}, {tab, y0}, {tab, y1}, {x0, y1}, E::Ink900(0.96f), E::Ink900(0.96f), E::Ink900(0.99f), E::Ink900(0.99f));
        d->AddLine({tab, y0 + 2}, {tab, y1 - 2}, E::Violet(r.active ? 0.65f : 0.40f));
        // Gold edge along the top, brightest at the middle; the active row burns a little brighter.
        const float peak = r.active ? 0.90f : 0.60f;
        E::Hairline(d, x0 + 3, mid, y0, 1, E::Gold(0.10f), E::Gold(peak));
        E::Hairline(d, mid, x1 - 3, y0, 1, E::Gold(peak), E::Gold(0.10f));
        E::Hairline(d, x0 + 3, x1 - 3, y1 - 1, 1, E::Frost400(0.10f), E::Frost400(0.10f));
        d->AddRect({x0, y0}, {x1, y1}, E::Frost600(0.55f), 2.0f);
        // Group marker between cell 5 and cell 6: a faint gold rule with a small diamond.
        {
            const float gx = std::floor(r.x + static_cast<float>(CellLeft + CellStride * 5 - (CellStride - CellSize) / 2) * s) + 0.5f, gy = (y0 + y1) * 0.5f;
            E::Quad(d, {gx - 0.5f, y0 + 4}, {gx + 0.5f, y0 + 4}, {gx + 0.5f, gy}, {gx - 0.5f, gy}, E::Gold(0.0f), E::Gold(0.0f), E::Gold(0.30f), E::Gold(0.30f));
            E::Quad(d, {gx - 0.5f, gy}, {gx + 0.5f, gy}, {gx + 0.5f, y1 - 4}, {gx - 0.5f, y1 - 4}, E::Gold(0.30f), E::Gold(0.30f), E::Gold(0.0f), E::Gold(0.0f));
        }
        // One well behind each native cell.
        for (int j = 0; j < CellCount; ++j) {
            const float cx = r.x + static_cast<float>(CellLeft + CellStride * j) * s, cy = r.y + static_cast<float>(CellTop) * s, cs = static_cast<float>(CellSize) * s;
            d->AddRectFilled({cx - 2, cy - 2}, {cx + cs + 2, cy + cs + 2}, E::Ink900(0.96f), 2.0f);
            d->AddRect({cx - 2, cy - 2}, {cx + cs + 2, cy + cs + 2}, r.active ? E::Gold(0.45f) : E::Frost600(0.42f), 2.0f);
        }
    }
    if (!stacked) return;
    // Gold brackets on the four corners of the stack and a jewel on its top edge.
    const float bl = 9.0f, gx0 = ux0 - 1, gy0 = uy0, gx1 = ux1 + 1, gy1 = uy1;
    const ImU32 gold = E::Gold(0.85f);
    d->AddLine({gx0, gy0 + bl}, {gx0, gy0}, gold, 1.5f); d->AddLine({gx0, gy0}, {gx0 + bl, gy0}, gold, 1.5f);
    d->AddLine({gx1, gy0 + bl}, {gx1, gy0}, gold, 1.5f); d->AddLine({gx1, gy0}, {gx1 - bl, gy0}, gold, 1.5f);
    d->AddLine({gx0, gy1 - bl}, {gx0, gy1}, E::Gold(0.55f), 1.5f); d->AddLine({gx0, gy1}, {gx0 + bl, gy1}, E::Gold(0.55f), 1.5f);
    d->AddLine({gx1, gy1 - bl}, {gx1, gy1}, E::Gold(0.55f), 1.5f); d->AddLine({gx1, gy1}, {gx1 - bl, gy1}, E::Gold(0.55f), 1.5f);
    const float jx = (ux0 + ux1) * 0.5f, jy = uy0;
    const float pulse = 0.5f + 0.5f * std::sin(p.time * E::Tau * 0.30f);
    E::Glow(d, {jx, jy}, 14, 8, E::Gold(0.10f + 0.10f * pulse), 18);
    d->AddQuadFilled({jx, jy - 5}, {jx + 6, jy}, {jx, jy + 5}, {jx - 6, jy}, E::GoldHigh(1));
    d->AddQuad({jx, jy - 5}, {jx + 6, jy}, {jx, jy + 5}, {jx - 6, jy}, E::Ink900(0.9f), 1.0f);
}

void DrawQuickControls(ImDrawList* d, const QuickControls& p) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    for (int i = 0; i < p.slotCount && i < 50; ++i) {
        const SlotLabel& s = p.slots[i];
        if (!textFont || s.number < 1 || s.number > 10 || !(s.w >= 24 && s.h >= 24)) continue;
        // Small ordinal keycap only; centre cooldown and bottom quantity remain open.
        const float x = s.x + 1, y = s.y + 1, w = s.number == 10 ? 16.0f : 12.0f, h = 12.0f;
        d->PushClipRect({x, y}, {x + w, y + h}, true);
        d->AddRectFilled({x, y}, {x + w, y + h}, E::Ink900(1));
        E::Hairline(d, x, x + w, y, 1, s.active ? E::Gold(0.8f) : E::Frost400(0.55f), E::Frost400(0.10f));
        char number[4]; snprintf(number, sizeof(number), "%d", s.number);
        Text(d, textFont, LabelSize, {x + (w - TextWidth(textFont, LabelSize, number)) * 0.5f, y + 1}, s.active ? E::GoldHigh(1) : E::Frost200(1), number);
        d->PopClipRect();
    }
    for (int i = 0; i < p.count && i < 15; ++i) {
        const QuickControl& c = p.controls[i];
        if (!(c.w >= 6 && c.h >= 6)) continue;
        const ImVec2 a{c.x, c.y}, b{c.x + c.w, c.y + c.h};
        d->PushClipRect(a, b, true);
        const float cx = c.x + c.w * 0.5f, cy = c.y + c.h * 0.5f;
        // Opaque ink replaces only the old artwork; no native visibility or input writes.
        d->AddRectFilled(a, b, E::Ink900(1));
        const float intensity = c.disabled ? 0.25f : c.pressed ? 1.0f : c.hover ? 0.85f : c.active ? 0.7f : 0.4f;
        d->AddRectFilled({c.x + 1, c.y + 1}, {b.x - 1, b.y - 1}, E::Gold(c.pressed ? 0.22f : c.active ? 0.10f : c.hover ? 0.07f : 0.0f));
        d->AddRect({c.x + 0.5f, c.y + 0.5f}, {b.x - 0.5f, b.y - 0.5f}, c.active || c.hover ? E::Gold(intensity) : E::Frost600(intensity), 2.0f);
        const ImU32 ink = c.disabled ? E::Frost400(0.45f) : c.active || c.hover ? E::GoldHigh(1) : E::Frost200(0.95f);
        const float r = (std::min)(c.w, c.h) * 0.22f;
        if (c.glyph == QuickGlyph::Number) {
            char number[8]; snprintf(number, sizeof(number), "%d", c.number);
            const float size = (std::min)(12.0f, c.h - 2.0f);
            Text(d, textFont, size, {cx - TextWidth(textFont, size, number) * 0.5f, cy - size * 0.5f}, ink, number);
        } else if (c.glyph == QuickGlyph::Previous || c.glyph == QuickGlyph::Next) {
            const float sign = c.glyph == QuickGlyph::Previous ? -1.0f : 1.0f;
            d->AddLine({cx - r, cy - sign * r * 0.5f}, {cx, cy + sign * r * 0.5f}, ink, 1.4f);
            d->AddLine({cx, cy + sign * r * 0.5f}, {cx + r, cy - sign * r * 0.5f}, ink, 1.4f);
        } else if (c.glyph == QuickGlyph::AllRows) {
            for (int line = -1; line <= 1; ++line) d->AddLine({cx - r, cy + static_cast<float>(line) * 3}, {cx + r, cy + static_cast<float>(line) * 3}, ink);
        } else {
            d->AddLine({cx - r, cy}, {cx + r, cy}, ink, 1.4f);
            if (c.glyph == QuickGlyph::Expand) d->AddLine({cx, cy - r}, {cx, cy + r}, ink, 1.4f);
        }
        d->PopClipRect();
    }
}

void StepExp(ExpMotion& m, float target, float dt) {
    target = E::Clamp01(target);
    dt = dt < 0 ? 0 : (dt > 0.1f ? 0.1f : dt);
    if (!m.primed) { m.shown = m.trail = target; m.primed = true; return; }
    const float follow = 1 - std::exp(-dt * 6.0f), settle = 1 - std::exp(-dt * 1.8f);
    m.shown += (target - m.shown) * follow;
    // Gaining EXP moves the pale marker with the fill; a loss (death) leaves a marker that drains.
    if (target >= m.trail) m.trail = m.shown; else m.trail += (target - m.trail) * settle;
    if (m.trail < m.shown) m.trail = m.shown;
}

void DrawExp(ImDrawList* d, const ExpParams& p, const ExpMotion& m) {
    E::white = ImGui::GetFontTexUvWhitePixel();
    const float x0 = p.x, x1 = p.x + p.w, y = p.y, h = p.h, fill = x0 + p.w * m.shown;
    // Opaque track: the native strip is fully covered.
    E::Quad(d, {x0, y}, {x1, y}, {x1, y + h}, {x0, y + h}, E::Ink900(1), E::Ink900(1), E::Ink800(1), E::Ink800(1));
    if (m.trail > m.shown + 0.001f) d->AddRectFilled({fill, y + 1}, {x0 + p.w * m.trail, y + h - 1}, E::GoldLight(0.40f));
    if (fill > x0 + 0.5f) {
        const float shimmer = 0.5f + 0.5f * std::sin(p.time * E::Tau * 0.25f);
        const ImU32 top = E::Mix(E::GoldHigh(1), E::Frost100(1), 0.20f + 0.10f * shimmer), bottom = E::GoldLow(1);
        E::Quad(d, {x0, y + 1}, {fill, y + 1}, {fill, y + h - 1}, {x0, y + h - 1}, top, top, bottom, bottom);
        E::Hairline(d, x0, fill, y + 1, 1, E::Frost100(0.40f), E::Frost100(0.12f));
        if (m.shown < 0.999f) {
            d->AddRectFilled({fill - 2.0f, y + 1}, {fill, y + h - 1}, E::Frost100(0.80f));
            E::Glow(d, {fill, y + h * 0.5f}, 9, 5 + h * 0.5f, E::Gold(0.35f), 14);
        }
    }
    // Tenth marks and a hairline frame.
    for (int tick = 1; tick < 10; ++tick) {
        const float tx = std::floor(x0 + p.w * 0.1f * static_cast<float>(tick));
        d->AddLine({tx, y + 1}, {tx, y + h - 1}, E::Ink900(0.55f));
    }
    d->AddRect({x0, y}, {x1, y + h}, E::Frost600(0.55f));
    if (!p.hasLabel || !textFont) return;
    // Label chip: covers the native text control, then draws "EXP" and the value (same four decimals, capped like the native label).
    char value[24];
    snprintf(value, sizeof(value), "%.4f%%", static_cast<double>((std::min)(p.fraction * 100.0f, 99.99f)));
    const float vw = TextWidth(textFont, SmallValueSize, value), cw = TextWidth(textFont, CaptionSize, "EXP");
    const float right = p.labelX + p.labelW + 5, height = (std::max)(p.labelH, SmallValueSize) + 4;
    const float left = (std::min)(p.labelX - 5, right - (vw + cw + 22.0f)), top = std::floor(p.labelY + p.labelH * 0.5f - height * 0.5f);
    const ImVec2 plate[4] = {{left, top}, {right, top}, {right - 4, top + height}, {left, top + height}};
    E::Polygon(d, plate, 4, top, top + height, E::Ink800(0.96f), E::Ink900(0.98f));
    E::Hairline(d, left + 2, right, top, 1, E::Gold(0.75f), E::Gold(0.10f));
    d->AddRect({left, top}, {right, top + height}, E::Frost600(0.45f), 1.5f);
    Text(d, textFont, CaptionSize, {left + 6, top + (height - CaptionSize) * 0.5f}, E::GoldLight(0.90f), "EXP");
    Text(d, textFont, SmallValueSize, {right - 5 - vw, top + (height - SmallValueSize) * 0.5f}, E::Frost100(1), value);
}
} }
