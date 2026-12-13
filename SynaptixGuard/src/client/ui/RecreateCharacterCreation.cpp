#include "ui/RecreateCharacterCreation.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
namespace UI { namespace RecreateCharacterCreation {
using namespace UI::Ether;
namespace {
enum class Style { Primary, Secondary, Ghost };
enum class Icon { None, Left, Right };
// Entrance (design section 4.5): the windows slide in natively, so only the contents stagger in.
constexpr float MaxStep = 1.0f / 30, GroupStart = .08f, GroupStep = .04f, GroupLen = .3f;
constexpr const char* RaceNames[3] = {"BELLATO", "CORA", "ACCRETIA"};
constexpr const char* SectionNames[3] = {"STATUS", "COMBAT", "CRAFT"};
constexpr const char* BarNames[12] = {"HP", "FP", "SP", "MELEE", "RANGE", "SPECIAL", "DEFENSE", "SHIELD", "AVOID", "WEAPON", "ARMOR", "BULLET"};
constexpr const char* RowNames[7] = {nullptr, "HAIR", "FACE", "UPPER", "LOWER", "ARMS", "FEET"};
ImFont* titleFont = nullptr;
ImFont* controlFont = nullptr;
float calm = 1;

// A tracked text field, rebuilt only when its text, size or room changes.
struct Label { Field field; std::string key; float size = -1, width = -1; bool ok = false; };
struct Clock { unsigned entry = ~0u; float time = 0; };
struct RaceState { std::array<Label, 3> tabs; Label ok, cancel, kicker, heading, stageTitle; std::array<ButtonFx, 3> tabFx{}; ButtonFx okFx, cancelFx; };
struct AttributeState {
    Label kicker, title, heading, name, note, ok, cancel; std::array<Label, 3> sections; std::array<Label, 12> bars;
    std::array<float, 12> meters{}; std::array<ButtonFx, 4> iconFx{}; ButtonFx okFx, cancelFx;
};
struct CreateState {
    Label kicker, title, heading, nameLabel, ok, cancel; std::array<Label, 7> values;
    std::array<ButtonFx, 7> leftFx{}, rightFx{}; ButtonFx okFx, cancelFx;
};
struct RotateState { Label left, right; ButtonFx leftFx, rightFx; };
std::array<Clock, 4> clocks;
RaceState race;
AttributeState attribute;
CreateState create;
RotateState rotate;

// `text`, or `fallback` when it is empty or can't be drawn, at `size` shrinking to `minimum`, then cut with "...".
bool Ensure(Label& l, ImFont* font, const std::string& text, const char* fallback, float size, float minimum, float tracking, float width) {
    if (l.key == text && l.size == size && l.width == width) return l.ok;
    l.key = text; l.size = size; l.width = width; l.ok = false; l.field = Field{};
    if (!font || width < 4) return false;
    auto fit = [&](const std::string& value) {
        if (value.empty()) return false;
        if (Fit(l.field, font, value, (std::max)(size, minimum), minimum, tracking, width, 1, 0)) return true;
        if (!Glyphs(font, value) || !Glyphs(font, ".")) return false;
        std::string cut = value;
        while (!cut.empty()) {
            size_t n = cut.size() - 1;
            while (n && (static_cast<uint8_t>(cut[n]) & 0xC0) == 0x80) --n;
            cut.resize(n);
            while (!cut.empty() && cut.back() == ' ') cut.pop_back();
            if (!cut.empty() && Build(l.field, font, cut + "...", minimum, tracking, width, 1, 0)) return true;
        }
        return false;
    };
    l.ok = fit(text) || (fallback && fit(fallback));
    if (!l.ok) l.field = Field{};
    return l.ok;
}
void Text(ImDrawList* d, const Field& f, ImVec2 at, ImU32 color, float alpha) {
    if (f.glyphs.empty() || alpha <= .003f) return;
    auto fade = [alpha](size_t, const Glyph&, ImVec2&, float& a) { a = alpha; return true; };
    Emit(d, f, at, {0, 1}, Ink900(.72f), fade, Plain);
    Emit(d, f, at, {0, 0}, color, fade, Plain);
}
// Centred on (cx, cy).
void Centred(ImDrawList* d, const Label& l, float cx, float cy, ImU32 color, float alpha) {
    if (l.ok) Text(d, l.field, {std::floor(cx - l.field.Width(0, 0) * .5f), std::floor(cy - l.field.size * .56f)}, color, alpha);
}
void Diamond(ImDrawList* d, ImVec2 c, float r, ImU32 color) {
    const ImVec2 p[] = {{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
    d->AddConvexPolyFilled(p, 4, color);
}
float CentreY(const Rect& r, float fallback) { return static_cast<float>(r.y) + (r.h > 0 ? static_cast<float>(r.h) : fallback) * .5f; }
unsigned Hover(ButtonFx& fx, unsigned state, float dt) {
    const bool engaged = state == 1 || state == 2;
    fx.hover += ((engaged ? 1.0f : 0.0f) - fx.hover) * (std::min)(1.0f, dt * 12);
    fx.last = state;
    return state;
}

// The three creation stages as pips: done ones filled, the current one gold, later ones outlined.
void Steps(ImDrawList* d, ImVec2 c, int current, float a, float t) {
    if (a <= .003f) return;
    const float step = 20, r = 3.5f;
    for (int i = 0; i < 2; ++i)
        Hairline(d, c.x + step * (static_cast<float>(i) - 1) + r + 3, c.x + step * static_cast<float>(i) - r - 3, c.y, 1, Frost400(.3f * a), Frost400(.3f * a));
    for (int i = 0; i < 3; ++i) {
        const ImVec2 p{c.x + step * static_cast<float>(i - 1), c.y};
        if (i == current) {
            Glow(d, p, 12, 12, Gold(.3f * a), 14);
            Diamond(d, p, r * 1.15f, Gold(a));
            Glint(d, p, 7 + 2 * std::sin(t * Tau / 3.2f), 1.2f, GoldLight(.5f * a));
        } else if (i < current) Diamond(d, p, r, Frost200(.9f * a));
        else {
            const ImVec2 q[] = {{p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}};
            d->AddPolyline(q, 4, Frost400(.5f * a), ImDrawFlags_Closed, 1);
        }
    }
}
// Corner brackets just outside a rectangle (top-right and bottom-left, as the plates; all four when `full`).
void Brackets(ImDrawList* d, float x0, float y0, float x1, float y1, float o, float len, ImU32 color, bool full) {
    const ImVec2 tr[] = {{x1 + o - len, y0 - o}, {x1 + o, y0 - o}, {x1 + o, y0 - o + len}};
    const ImVec2 bl[] = {{x0 - o, y1 + o - len}, {x0 - o, y1 + o}, {x0 - o + len, y1 + o}};
    d->AddPolyline(tr, 3, color, 0, 1); d->AddPolyline(bl, 3, color, 0, 1);
    if (!full) return;
    const ImVec2 tl[] = {{x0 - o, y0 - o + len}, {x0 - o, y0 - o}, {x0 - o + len, y0 - o}};
    const ImVec2 br[] = {{x1 + o - len, y1 + o}, {x1 + o, y1 + o}, {x1 + o, y1 + o - len}};
    d->AddPolyline(tl, 3, color, 0, 1); d->AddPolyline(br, 3, color, 0, 1);
}
// The Character Selection panel material (chamfered ink slab, frost edge, gold top hairline). Holes on one row stay open over
// the native wells: the slab is cut into a top part, the strips between the holes, and a bottom part.
void Panel(ImDrawList* d, const Rect& R, const Rect* holes, int count, float a) {
    if (a <= .003f || R.w < 24 || R.h < 24) return;
    const float x0 = static_cast<float>(R.x), y0 = static_cast<float>(R.y), x1 = x0 + static_cast<float>(R.w), y1 = y0 + static_cast<float>(R.h), c = 12;
    const ImU32 top = Ink800(.88f * a), bottom = Ink900(.92f * a);
    auto shade = [&](float y) { return Mix(top, bottom, (y - y0) / (y1 - y0)); };
    d->AddRectFilledMultiColor({x0 + 4, y1}, {x1 + 4, y1 + 10}, Ink900(.4f * a), Ink900(.4f * a), Ink900(0), Ink900(0));
    const ImVec2 poly[] = {{x0 + c, y0}, {x1, y0}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}, {x0, y0 + c}};
    std::array<Rect, 4> cut{}; int n = 0;
    float hy0 = y1, hy1 = y0;
    for (int i = 0; i < count && n < 4; ++i) {
        const Rect& h = holes[i];
        if (h.w <= 0 || h.h <= 0 || h.x < R.x || h.x + h.w > R.x + R.w || h.y < R.y + c || h.y + h.h > R.y + R.h - c) continue;
        cut[static_cast<size_t>(n++)] = h;
        hy0 = (std::min)(hy0, static_cast<float>(h.y)); hy1 = (std::max)(hy1, static_cast<float>(h.y + h.h));
    }
    if (!n) Polygon(d, poly, 6, y0, y1, top, bottom);
    else {
        std::sort(cut.begin(), cut.begin() + n, [](const Rect& l, const Rect& r) { return l.x < r.x; });
        const ImVec2 upper[] = {{x0 + c, y0}, {x1, y0}, {x1, hy0}, {x0, hy0}, {x0, y0 + c}};
        const ImVec2 lower[] = {{x0, hy1}, {x1, hy1}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}};
        Polygon(d, upper, 5, y0, y1, top, bottom); Polygon(d, lower, 5, y0, y1, top, bottom);
        auto fill = [&](float l, float r, float t0, float t1) {
            if (r - l > .1f && t1 - t0 > .1f) Quad(d, {l, t0}, {r, t0}, {r, t1}, {l, t1}, shade(t0), shade(t0), shade(t1), shade(t1));
        };
        float cursor = x0;
        for (int i = 0; i < n; ++i) {
            const Rect& h = cut[static_cast<size_t>(i)];
            const float hx0 = (std::max)(cursor, static_cast<float>(h.x)), hx1 = static_cast<float>(h.x + h.w);
            fill(cursor, hx0, hy0, hy1);
            if (hx1 > hx0) { fill(hx0, hx1, hy0, static_cast<float>(h.y)); fill(hx0, hx1, static_cast<float>(h.y + h.h), hy1); }
            cursor = (std::max)(cursor, hx1);
        }
        fill(cursor, x1, hy0, hy1);
        for (int i = 0; i < n; ++i) {
            const Rect& h = cut[static_cast<size_t>(i)];
            d->AddRect({static_cast<float>(h.x) - .5f, static_cast<float>(h.y) - .5f}, {static_cast<float>(h.x + h.w) + .5f, static_cast<float>(h.y + h.h) + .5f},
                Frost400(.32f * a));
        }
    }
    d->AddPolyline(poly, 6, Frost400(.2f * a), ImDrawFlags_Closed, 1);
    Hairline(d, x0 + c, x0 + c + (x1 - x0) * .62f, y0, 1, Gold(.8f * a), Gold(0));
    Brackets(d, x0, y0, x1, y1, 4, 12, Gold(.4f * a), false);
}
// The panel header: the title left, the step rail right, a gold rule under both.
void Header(ImDrawList* d, const Rect& R, Label& title, const std::string& text, int step, float a, float t) {
    const float x0 = static_cast<float>(R.x), x1 = x0 + static_cast<float>(R.w), y0 = static_cast<float>(R.y);
    if (Ensure(title, controlFont, text, "CREATE", 13, 10, .42f, static_cast<float>(R.w) - 96)) Text(d, title.field, {x0 + 16, y0 + 9}, Frost200(.95f), a);
    Steps(d, {x1 - 36, y0 + 17}, step, a, t);
    Hairline(d, x0 + 16, x1 - 16, y0 + 31, 1, Gold(.5f * a), Gold(0));
}

// V2 stage header, top left under the BACK chip's row: kicker, title, step rail and a gold rule. Scales with the screen.
void StageHeader(ImDrawList* d, Label& kicker, Label& title, const std::string& text, int step, int width, int height, float a, float t) {
    if (a <= .003f) return;
    const float s = (std::min)(static_cast<float>(width) / 1366, static_cast<float>(height) / 768), m = 64 * s, y = 58 * s;
    // The scene behind is bright at stage 17, so the header sits on the same ink slab as the side panels.
    Panel(d, {static_cast<int>(std::lround(m - 18 * s)), static_cast<int>(std::lround(y - 14 * s)), static_cast<int>(std::lround(290 * s)), static_cast<int>(std::lround(104 * s))}, nullptr, 0, a);
    if (Ensure(kicker, controlFont, "CHARACTER CREATION", nullptr, 11, 9, .42f, 300 * s)) Text(d, kicker.field, {m, std::floor(y)}, Frost400(1), a);
    if (Ensure(title, titleFont, text, "CREATE", (std::max)(20.0f, 26 * s), 16, .06f, 300 * s)) {
        const ImVec2 at{m, std::floor(y + 14 * s)};
        auto fade = [a](size_t, const Glyph&, ImVec2&, float& ga) { ga = a; return true; };
        Emit(d, title.field, at, {0, 2}, Ink900(.72f), fade, Plain);
        Emit(d, title.field, at, {0, 0}, Frost100(1), fade, Gradient(d, Frost100(1), TitleLow(1), title.field.size));
    }
    Steps(d, {m + 20, std::floor(y + 58 * s)}, step, a, t);
    Hairline(d, m, m + 250 * s, std::floor(y + 72 * s), 1, Gold(.6f * a), Gold(0));
}
// Legibility under the action row (OK, BACK is on top): the Race and Rotate screens have their own gradients.
void RowScrim(ImDrawList* d, int width, int height, float a) {
    const float s = (std::min)(static_cast<float>(width) / 1366, static_cast<float>(height) / 768), H = static_cast<float>(height);
    const float top = H - 150 * s;
    d->AddRectFilledMultiColor({0, top}, {static_cast<float>(width), H}, Ink900(0), Ink900(0), Ink900(.55f * a), Ink900(.55f * a));
}

// The Lobby plate material (Character Selection's copy), on a native rectangle; `u` scales the details with its height.
void Plate(ImDrawList* d, const Rect& r, const Field& label, unsigned state, ButtonFx& fx, Style style, Icon icon, float alpha, float t, float dt) {
    if (alpha <= .003f || r.w < 8 || r.h < 8) return;
    const float u = (std::clamp)(static_cast<float>(r.h) / 44, .7f, 1.4f);
    const bool disabled = state == 3, pressed = state == 2, gold = style == Style::Primary && !disabled, ghost = style == Style::Ghost;
    const bool engaged = !disabled && (state == 1 || pressed), wasEngaged = fx.last == 1 || fx.last == 2;
    if (engaged && !wasEngaged) fx.sweep = 0;
    if (pressed && fx.last != 2) fx.flash = 1;
    fx.last = state;
    fx.hover += ((engaged ? 1.0f : 0.0f) - fx.hover) * (std::min)(1.0f, dt * 12);
    fx.flash = (std::max)(0.0f, fx.flash - dt * 5);
    if (fx.sweep >= 0) fx.sweep = fx.sweep + dt / .55f > 1 ? -1 : fx.sweep + dt / .55f;
    const float h = fx.hover, a = alpha * (disabled ? .55f : 1), press = pressed ? 1.0f : 0.0f;
    const float x0 = static_cast<float>(r.x), x1 = static_cast<float>(r.x + r.w), y0 = static_cast<float>(r.y), y1 = static_cast<float>(r.y + r.h);
    const float w = x1 - x0, bh = y1 - y0, cx = (x0 + x1) * .5f, cy = (y0 + y1) * .5f, c = (std::min)(10 * u, bh * .24f);
    const ImVec2 poly[] = {{x0 + c, y0}, {x1, y0}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}, {x0, y0 + c}};
    d->AddRectFilledMultiColor({x0 + 3 * u, y1}, {x1 + 3 * u, y1 + 8 * u}, Ink900(.45f * a), Ink900(.45f * a), Ink900(0), Ink900(0));
    if (gold) {
        const float breathe = .5f + .5f * std::sin(t * Tau / 4.5f);
        Glow(d, {cx, y1 + 2 * u}, w * .62f, bh * .9f, Gold((.07f + .05f * breathe + .1f * h) * a), 28);
    }
    if (ghost) Polygon(d, poly, 6, y0, y1, Ink800((.3f + .45f * h) * a), Ink900((.45f + .4f * h) * a));
    else Polygon(d, poly, 6, y0, y1, pressed ? Ink800(.92f * a) : Ink600(.8f * a), pressed ? Ink900(.95f * a) : Ink800(.88f * a));
    if (gold) Polygon(d, poly, 6, y0, y1, Gold((.16f + .08f * h) * a), Gold(.05f * a));
    else Polygon(d, poly, 6, y0, y1, Frost100(.05f * h * a), Frost100(0));
    const Tone& accent = gold ? Gold : Ice;
    Polygon(d, poly, 6, y0, y1, accent(0), accent(.18f * h * a));
    d->AddLine({x0 + c + 2, y0 + 1.5f}, {x1 - 3, y0 + 1.5f}, Frost100((.1f + .1f * h) * a * (1 - press)));
    float sweep = fx.sweep, sweepAlpha = .13f;
    const float idle = std::fmod(t, 6.5f) / 1.1f;
    if (sweep < 0 && gold && idle < 1) { sweep = idle; sweepAlpha = .08f; }
    if (sweep >= 0) {
        const float band = x0 - .3f * w + EaseInOut(sweep) * 1.6f * w, half = .14f * w, slant = .5f * bh; const Tone& tone = gold ? GoldLight : Frost100;
        d->PushClipRect({x0, y0}, {x1, y1}, true);
        Quad(d, {band - half + slant, y0}, {band + slant, y0}, {band, y1}, {band - half, y1}, tone(0), tone(sweepAlpha * a), tone(sweepAlpha * a), tone(0));
        Quad(d, {band + slant, y0}, {band + half + slant, y0}, {band + half, y1}, {band, y1}, tone(sweepAlpha * a), tone(0), tone(0), tone(sweepAlpha * a));
        d->PopClipRect();
    }
    if (fx.flash > 0) Polygon(d, poly, 6, y0, y1, GoldLight(.22f * fx.flash * a), GoldLight(.1f * fx.flash * a));
    const ImU32 edge = disabled ? Frost600(.35f * a) : (gold ? Gold((.42f + .4f * h) * a) : Frost200(((ghost ? .3f : .22f) + (ghost ? .4f : .32f) * h) * a));
    d->AddPolyline(poly, 6, edge, ImDrawFlags_Closed, 1 + .4f * h);
    if (h > .01f) {
        const float o = 2.1f * u;
        d->AddLine({x0 - o, y0 + c - o}, {x0 + c - o, y0 - o}, accent(.7f * h * a), 1.2f);
        d->AddLine({x1 + o, y1 - c + o}, {x1 - c + o, y1 + o}, accent(.7f * h * a), 1.2f);
    }
    const float bracket = (std::min)((7 + 7 * h) * u, bh * .4f), o = (2 + 2 * h) * u;
    Brackets(d, x0, y0, x1, y1, o, bracket, accent((.25f + .6f * h) * a * (disabled ? 0 : 1)), false);
    float left = x0, right = x1;
    const float ly = std::floor(cy - label.size * .52f) + press;
    if (icon == Icon::Left || icon == Icon::Right) {
        const float k = 4.5f * u, dir = icon == Icon::Left ? 1.0f : -1.0f, x = (icon == Icon::Left ? x0 + 16 * u : x1 - 16 * u) - dir * 2 * u * h + press;
        const ImVec2 v[] = {{x + dir * k * .6f, cy - k + press}, {x - dir * k * .6f, cy + press}, {x + dir * k * .6f, cy + k + press}};
        d->AddPolyline(v, 3, (gold ? GoldLight : Frost200)((.7f + .3f * h) * a), 0, 1.6f * u);
        if (icon == Icon::Left) left = x0 + 22 * u; else right = x1 - 22 * u;
    }
    if (label.glyphs.empty()) return;
    const float extra = .06f * label.size * h, lx = std::floor((left + right - label.Width(0, extra)) * .5f) + press;
    auto motion = [&](size_t, const Glyph& g, ImVec2& at, float& ga) { at.x += static_cast<float>(g.column) * extra; ga = a; return true; };
    Emit(d, label, {lx, ly}, {0, 1}, Ink900(.75f), motion, Plain);
    const ImU32 ink = disabled ? IM_COL32(125, 138, 146, 190) : (gold ? Mix(GoldLight(1), IM_COL32(255, 247, 228, 255), h) : Mix(Frost200(1), Frost100(1), h));
    Emit(d, label, {lx, ly}, {0, 0}, ink, motion, Plain);
}
// A plate whose label is the control's native text (or `fallback`), fitted to the rectangle.
void Button(ImDrawList* d, const Control& c, Label& label, const char* fallback, ButtonFx& fx, Style style, Icon icon, float alpha, float t, float dt) {
    if (!c.shown) { fx = ButtonFx{}; return; }
    const float h = static_cast<float>(c.rect.h), u = (std::clamp)(h / 44, .7f, 1.4f);
    const float room = static_cast<float>(c.rect.w) - (icon == Icon::None ? 24 * u : 52 * u);
    Ensure(label, controlFont, c.label, fallback, (std::clamp)(h * .34f, 12.0f, 16.0f), 10, .24f, room);
    Plate(d, c.rect, label.field, c.state, fx, style, icon, alpha, t, dt);
}
// A row arrow: a chevron at the arrow rectangle's outer edge, so the row text can use the inner part.
void Arrow(ImDrawList* d, const Control& c, ButtonFx& fx, float dir, float a, float dt) {
    if (!c.shown || a <= .003f) { fx = ButtonFx{}; return; }
    const unsigned state = Hover(fx, c.state, dt);
    const bool disabled = state == 3, pressed = state == 2;
    const float h = disabled ? 0 : fx.hover, k = 3.6f, cy = static_cast<float>(c.rect.y) + static_cast<float>(c.rect.h) * .5f + (pressed ? 1 : 0);
    const float x = (dir < 0 ? static_cast<float>(c.rect.x) + 8 : static_cast<float>(c.rect.x + c.rect.w) - 8) + dir * 1.5f * h;
    Glow(d, {x, cy}, 8 + 3 * h, 8 + 3 * h, Ice((.04f + .18f * h) * a), 12);
    const ImVec2 v[] = {{x - dir * k * .6f, cy - k}, {x + dir * k * .6f, cy}, {x - dir * k * .6f, cy + k}};
    d->AddPolyline(v, 3, (pressed ? GoldLight : Frost200)((disabled ? .3f : .65f + .35f * h) * a), 0, 1.6f);
}

// V2 scene treatment (custom layout only), light so the character stays the focus: side vignettes, a top gradient, a pedestal light
// above the action row, sparse snow (thinned over the race card) and a few embers lifting off the OK button.
float sceneAlpha = 0;
void Scene(ImDrawList* d, int width, int height, const Rect* card, bool rightPanel, float t, float a) {
    if (a <= .003f) return;
    const float s = (std::min)(static_cast<float>(width) / 1366, static_cast<float>(height) / 768), W = static_cast<float>(width), H = static_cast<float>(height);
    const float side = 260 * s, row = H - 120 * s;
    d->AddRectFilledMultiColor({0, 0}, {side, H}, Ink900(.45f * a), Ink900(0), Ink900(0), Ink900(.45f * a));
    // The right edge is left alone beside a native panel: a vignette there would dim the kept native icons and the name box.
    if (!rightPanel) d->AddRectFilledMultiColor({W - side, 0}, {W, H}, Ink900(0), Ink900(.45f * a), Ink900(.45f * a), Ink900(0));
    d->AddRectFilledMultiColor({0, 0}, {W, 120 * s}, Ink900(.4f * a), Ink900(.4f * a), Ink900(0), Ink900(0));
    const float breathe = .8f + .2f * std::sin(t * Tau / 6);
    Glow(d, {W * .5f, row - 30 * s}, 220 * s, 24 * s, Ice(.09f * breathe * a), 32);
    Glow(d, {W * .5f, row - 30 * s}, 100 * s, 10 * s, Gold(.05f * breathe * a), 24);
    for (int k = 0; k < 36; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 4u + 21013u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float speed = (30 + 30 * hs) * s, sway = (8 + 12 * hp) * s * std::sin(t * (.3f + .4f * hs) + hp * Tau);
        const ImVec2 q{Wrap(hx * (W + 80) + t * -14 * s + sway, W + 80) - 40, Wrap(hy * (H + 40) + t * speed, H + 40) - 20};
        float thin = 1;
        if (card && card->w > 0 && q.x > card->x - 12 && q.x < card->x + card->w + 12 && q.y > card->y - 12 && q.y < card->y + card->h + 12) thin = .2f;
        const float alpha = (.1f + .15f * hp) * a * thin, r = (1.2f + 1.2f * hs) * s;
        if (alpha <= .003f) continue;
        Glow(d, q, r * 3.2f, r * 3.2f, Flake(alpha * .16f), 10);
        d->AddCircleFilled(q, r, Flake(alpha), 8);
    }
    const float x0 = W * .5f - 140 * s, span = 120 * s;
    for (int k = 0; k < 10; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 9300u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float travel = Wrap(hy * span + t * (12 + 16 * hs) * s, span), life = travel / span;
        const ImVec2 q{x0 + hx * 280 * s + std::sin(t * (.8f + hp) + hp * 12) * 6 * s, row + 2 * s - travel};
        const float alpha = (.3f + .35f * hp) * Smooth(Clamp01(life / .15f)) * Smooth(Clamp01((1 - life) / .5f)) * (.6f + .4f * std::sin(t * (3 + 4 * hs) + hp * 25)) * a;
        if (alpha <= .003f) continue;
        Glow(d, q, 6 * s, 6 * s, Gold(alpha * .45f), 10);
        d->AddCircleFilled(q, (.8f + .7f * hs) * s, GoldLight(alpha), 6);
    }
}

void RenderRace(ImDrawList* d, const RaceScreen& s, const Clock& clock, bool custom, int width, int height, float t, float dt) {
    auto group = [&](int k) { return Smooth(Phase(clock.time, GroupStart + GroupStep * static_cast<float>(k), GroupLen)) * calm; };
    const float W = static_cast<float>(width), H = static_cast<float>(height);
    // Legibility gradients above and below the card only: the card art itself is never drawn over.
    const float a = group(0);
    const float topEnd = s.cardShown ? (std::min)(static_cast<float>(s.card.y) - 6, 170.0f) : 170.0f;
    const float bottomStart = s.cardShown ? (std::max)(static_cast<float>(s.card.y + s.card.h) + 6, H - 170) : H - 170;
    if (topEnd > 0) d->AddRectFilledMultiColor({0, 0}, {W, topEnd}, Ink900(.5f * a), Ink900(.5f * a), Ink900(0), Ink900(0));
    if (bottomStart < H) d->AddRectFilledMultiColor({0, bottomStart}, {W, H}, Ink900(0), Ink900(0), Ink900(.6f * a), Ink900(.6f * a));
    // Header in the native top container.
    if (custom) StageHeader(d, race.kicker, race.stageTitle, "SELECT YOUR RACE", 0, width, height, group(1), t);
    else {
        const float cx = static_cast<float>(s.top.x) + static_cast<float>(s.top.w) * .5f, ty = static_cast<float>(s.top.y);
        const float h1 = group(1);
        Glow(d, {cx, ty + 44}, 300, 64, Ink900(.4f * h1), 28);
        if (Ensure(race.kicker, controlFont, "CHARACTER CREATION", nullptr, 11, 10, .42f, static_cast<float>(s.top.w)))
            Centred(d, race.kicker, cx, ty + 12, Frost400(1), h1);
        if (Ensure(race.heading, titleFont, "SELECT YOUR RACE", nullptr, 26, 18, .06f, static_cast<float>(s.top.w))) {
            const ImVec2 at{std::floor(cx - race.heading.field.Width(0, 0) * .5f), std::floor(ty + 24 + 6 * (1 - h1))};
            auto fade = [h1](size_t, const Glyph&, ImVec2&, float& ga) { ga = h1; return true; };
            Emit(d, race.heading.field, at, {0, 2}, Ink900(.72f), fade, Plain);
            Emit(d, race.heading.field, at, {0, 0}, Frost100(1), fade, Gradient(d, Frost100(1), TitleLow(1), race.heading.field.size));
        }
        Steps(d, {cx, ty + 72}, 0, group(2), t);
    }
    // Race tabs: the chosen race gold.
    for (size_t i = 0; i < 3; ++i)
        Button(d, s.tabs[i], race.tabs[i], RaceNames[i], race.tabFx[i], static_cast<int>(i) == s.selected ? Style::Primary : Style::Secondary, Icon::None,
            group(3 + static_cast<int>(i)), t, dt);
    // Card frame, outside the native card and fading with it.
    if (s.cardShown && s.card.w > 16 && s.card.h > 16) {
        const float fa = group(3) * Clamp01(s.cardAlpha);
        const float x0 = static_cast<float>(s.card.x), y0 = static_cast<float>(s.card.y), x1 = x0 + static_cast<float>(s.card.w), y1 = y0 + static_cast<float>(s.card.h);
        const float mid = (x0 + x1) * .5f;
        d->AddRect({x0 - 1.5f, y0 - 1.5f}, {x1 + 1.5f, y1 + 1.5f}, Frost400(.28f * fa));
        Hairline(d, x0, mid, y0 - 5, 1, Gold(0), Gold(.85f * fa)); Hairline(d, mid, x1, y0 - 5, 1, Gold(.85f * fa), Gold(0));
        Hairline(d, x0, mid, y1 + 4, 1, Frost400(0), Frost400(.45f * fa)); Hairline(d, mid, x1, y1 + 4, 1, Frost400(.45f * fa), Frost400(0));
        Diamond(d, {mid, y0 - 4.5f}, 3.5f, Gold(fa));
        Glint(d, {mid, y0 - 4.5f}, 9 + 2 * std::sin(t * Tau / 3.2f), 1.2f, GoldLight(.45f * fa));
        Brackets(d, x0, y0, x1, y1, 6, 16, Gold(.55f * fa), true);
    }
    // Footer in the native bottom container.
    const float fa = group(6);
    Glow(d, {static_cast<float>(s.bottom.x) + static_cast<float>(s.bottom.w) * .5f, static_cast<float>(s.bottom.y) + static_cast<float>(s.bottom.h) * .6f},
        static_cast<float>(s.bottom.w) * .62f, 52, Ink900(.38f * fa), 28);
    Button(d, s.ok, race.ok, "OK", race.okFx, Style::Primary, Icon::None, fa, t, dt);
    Button(d, s.cancel, race.cancel, "CANCEL", race.cancelFx, Style::Ghost, Icon::Left, group(7), t, dt);
}

void RenderAttribute(ImDrawList* d, const AttributeScreen& s, const Clock& clock, bool custom, int width, int height, float t, float dt) {
    auto group = [&](int k) { return Smooth(Phase(clock.time, GroupStart + GroupStep * static_cast<float>(k), GroupLen)) * calm; };
    std::array<Rect, 4> holes{}; int n = 0;
    for (const auto& icon : s.icons) if (icon.shown) holes[static_cast<size_t>(n++)] = Grow(icon.rect, IconWell, IconWell);
    Panel(d, s.window, holes.data(), n, calm);
    const Rect& R = s.window;
    const float x0 = static_cast<float>(R.x), x1 = x0 + static_cast<float>(R.w), cx = (x0 + x1) * .5f, inner = static_cast<float>(R.w) - 32;
    if (custom) {
        RowScrim(d, width, height, group(0));
        StageHeader(d, attribute.kicker, attribute.title, s.title, 1, width, height, group(0), t);
        Hairline(d, x0 + 16, x1 - 16, static_cast<float>(R.y) + 31, 1, Gold(.5f * group(0)), Gold(0));
    } else Header(d, R, attribute.title, s.title, 1, group(0), t);
    if (s.heading.shown && Ensure(attribute.heading, controlFont, s.heading.text, "CLASS", 11, 9, .32f, inner))
        Centred(d, attribute.heading, cx, CentreY(s.heading.rect, 12), Frost400(1), group(1));
    // Class icons: a frost ring per well, ice on hover, a gold ring and underline on the chosen class (no brackets: the native icons
    // can sit close enough that they would reach into the next well).
    for (size_t i = 0; i < 4; ++i) {
        const Control& icon = s.icons[i];
        if (!icon.shown) { attribute.iconFx[i] = ButtonFx{}; continue; }
        const unsigned state = Hover(attribute.iconFx[i], icon.state, dt);
        const float a = group(2), h = attribute.iconFx[i].hover;
        const Rect w = Grow(icon.rect, IconWell + 2, IconWell + 2);
        const float wx0 = static_cast<float>(w.x), wy0 = static_cast<float>(w.y), wx1 = wx0 + static_cast<float>(w.w), wy1 = wy0 + static_cast<float>(w.h);
        const bool chosen = static_cast<int>(i) == s.selected;
        d->AddRect({wx0, wy0}, {wx1, wy1}, chosen ? Gold(.9f * a) : (state == 2 ? GoldLight(.8f * a) : Mix(Frost400(.35f * a), Ice(.8f * a), h)), 0, 0, chosen ? 1.5f : 1);
        if (chosen) {
            Hairline(d, wx0, (wx0 + wx1) * .5f, wy1 + 5, 2, Gold(0), Gold(.9f * a)); Hairline(d, (wx0 + wx1) * .5f, wx1, wy1 + 5, 2, Gold(.9f * a), Gold(0));
            Glint(d, {(wx0 + wx1) * .5f, wy1 + 6}, 7 + 2 * std::sin(t * Tau / 3.2f), 1.2f, GoldLight(.5f * a));
        }
    }
    if (s.name.shown && Ensure(attribute.name, controlFont, s.name.text, nullptr, 14, 10, .16f, inner))
        Centred(d, attribute.name, cx, CentreY(s.name.rect, 14), Frost100(1), group(3));
    if (s.note.shown && Ensure(attribute.note, controlFont, s.note.text, nullptr, 11, 9, .08f, inner))
        Centred(d, attribute.note, cx, CentreY(s.note.rect, 12), Frost400(1), group(3));
    // Sections: a gold kicker with a rule to the edge.
    for (size_t i = 0; i < 3; ++i) {
        const Line& line = s.sections[i];
        if (!line.shown || !Ensure(attribute.sections[i], controlFont, line.text, SectionNames[i], 11, 9, .3f, inner * .62f)) continue;
        const float a = group(4 + static_cast<int>(i)), cy = CentreY(line.rect, 12), tx = x0 + 26;
        Diamond(d, {x0 + 19, cy}, 2.6f, Gold(.9f * a));
        Text(d, attribute.sections[i].field, {tx, std::floor(cy - attribute.sections[i].field.size * .56f)}, GoldHigh(1), a);
        const float rule = tx + attribute.sections[i].field.Width(0, 0) + 8;
        if (rule < x1 - 20) Hairline(d, rule, x1 - 16, std::floor(cy), 1, Gold(.45f * a), Gold(0));
    }
    // Bars: the native value eases in on each entry and class change. Status ice, combat gold, craft violet.
    for (size_t i = 0; i < 12; ++i) {
        const Bar& bar = s.bars[i];
        if (!bar.shown || bar.track.w < 8 || bar.track.h < 2) { attribute.meters[i] = 0; continue; }
        const int section = i < 3 ? 0 : (i < 9 ? 1 : 2);
        const float a = group(4 + section);
        float& m = attribute.meters[i];
        m += (Clamp01(bar.value) - m) * (std::min)(1.0f, dt * 7);
        const float bx0 = static_cast<float>(bar.track.x), by0 = static_cast<float>(bar.track.y), bx1 = bx0 + static_cast<float>(bar.track.w);
        const float by1 = by0 + static_cast<float>(bar.track.h), cy = (by0 + by1) * .5f;
        if (bar.label.shown && Ensure(attribute.bars[i], controlFont, bar.label.text, BarNames[i], 10.5f, 8.5f, .1f, bx0 - (x0 + 16) - 6))
            Text(d, attribute.bars[i].field, {x0 + 16, std::floor(cy - attribute.bars[i].field.size * .56f)}, Frost200(.92f), a);
        d->AddRectFilled({bx0, by0}, {bx1, by1}, Ink900(.92f * a));
        const Tone& tone = section == 0 ? Ice : (section == 1 ? Gold : Violet);
        const float fx = bx0 + 1 + (bx1 - bx0 - 2) * m;
        if (fx > bx0 + 1.5f) {
            Quad(d, {bx0 + 1, by0 + 1}, {fx, by0 + 1}, {fx, by1 - 1}, {bx0 + 1, by1 - 1}, tone(.45f * a), tone(.95f * a), tone(.95f * a), tone(.45f * a));
            d->AddLine({bx0 + 1, by0 + 1.5f}, {fx, by0 + 1.5f}, Frost100(.22f * a));
            Glow(d, {fx, cy}, 6, 5, tone(.35f * a), 10);
        }
        d->AddRect({bx0 - .5f, by0 - .5f}, {bx1 + .5f, by1 + .5f}, Frost600(.5f * a));
    }
    Button(d, s.ok, attribute.ok, "OK", attribute.okFx, Style::Primary, Icon::None, group(8), t, dt);
    Button(d, s.cancel, attribute.cancel, "CANCEL", attribute.cancelFx, Style::Ghost, Icon::None, group(8), t, dt);
}

void RenderCreate(ImDrawList* d, const CreateScreen& s, const Clock& clock, bool custom, int width, int height, float t, float dt) {
    auto group = [&](int k) { return Smooth(Phase(clock.time, GroupStart + GroupStep * static_cast<float>(k), GroupLen)) * calm; };
    Panel(d, s.window, &s.well, s.wellShown ? 1 : 0, calm);
    const Rect& R = s.window;
    const float x0 = static_cast<float>(R.x), x1 = x0 + static_cast<float>(R.w), cx = (x0 + x1) * .5f, inner = static_cast<float>(R.w) - 32;
    if (custom) {
        StageHeader(d, create.kicker, create.title, s.title, 2, width, height, group(0), t);
        Hairline(d, x0 + 16, x1 - 16, static_cast<float>(R.y) + 31, 1, Gold(.5f * group(0)), Gold(0));
    } else Header(d, R, create.title, s.title, 2, group(0), t);
    if (s.heading.shown && Ensure(create.heading, controlFont, s.heading.text, "APPEARANCE", 11, 9, .32f, inner))
        Centred(d, create.heading, cx, CentreY(s.heading.rect, 12), Frost400(1), group(1));
    // Rows: an ink strip across both arrows; the item text may use the arrows' inner part.
    for (size_t i = 0; i < s.rows.size(); ++i) {
        const CreateRow& row = s.rows[i];
        if (!row.shown) { create.leftFx[i] = create.rightFx[i] = ButtonFx{}; continue; }
        const float a = group(2 + static_cast<int>(i) / 2);
        const float rx0 = static_cast<float>(row.left.rect.x), rx1 = static_cast<float>(row.right.rect.x + row.right.rect.w);
        const float ry0 = static_cast<float>((std::min)(row.left.rect.y, row.right.rect.y));
        const float ry1 = ry0 + static_cast<float>((std::max)(row.left.rect.h, row.right.rect.h)), c = 4;
        if (rx1 - rx0 > 12 && ry1 - ry0 > 6) {
            const ImVec2 strip[] = {{rx0 + c, ry0}, {rx1, ry0}, {rx1, ry1 - c}, {rx1 - c, ry1}, {rx0, ry1}, {rx0, ry0 + c}};
            Polygon(d, strip, 6, ry0, ry1, Ink600(.55f * a), Ink900(.75f * a));
            d->AddPolyline(strip, 6, Frost400(.16f * a), ImDrawFlags_Closed, 1);
        }
        Arrow(d, row.left, create.leftFx[i], -1, a, dt);
        Arrow(d, row.right, create.rightFx[i], 1, a, dt);
        const float room = static_cast<float>(row.value.rect.w) + 2 * static_cast<float>((std::max)(0, (std::min)(row.left.rect.w, row.right.rect.w) - 13));
        if (row.value.shown && Ensure(create.values[i], controlFont, row.value.text, RowNames[i], 10.5f, 8.5f, .14f, room))
            Centred(d, create.values[i], static_cast<float>(row.value.rect.x) + static_cast<float>(row.value.rect.w) * .5f, (ry0 + ry1) * .5f,
                i == 0 ? GoldHigh(1) : Frost200(1), a);
    }
    if (s.nameLabel.shown && Ensure(create.nameLabel, controlFont, s.nameLabel.text, "NAME", 11, 9, .32f, inner))
        Centred(d, create.nameLabel, cx, CentreY(s.nameLabel.rect, 12), Frost400(1), group(6));
    if (s.wellShown) {
        const float a = group(6), wx0 = static_cast<float>(s.well.x), wx1 = wx0 + static_cast<float>(s.well.w), wy1 = static_cast<float>(s.well.y + s.well.h);
        Hairline(d, wx0, (wx0 + wx1) * .5f, wy1 + 3, 1, Gold(0), Gold(.6f * a)); Hairline(d, (wx0 + wx1) * .5f, wx1, wy1 + 3, 1, Gold(.6f * a), Gold(0));
    }
    Button(d, s.ok, create.ok, "OK", create.okFx, Style::Primary, Icon::None, group(7), t, dt);
    Button(d, s.cancel, create.cancel, "CANCEL", create.cancelFx, Style::Ghost, Icon::None, group(7), t, dt);
}

void RenderRotate(ImDrawList* d, const RotateScreen& s, const Clock& clock, int width, int height, float t, float dt) {
    auto group = [&](int k) { return Smooth(Phase(clock.time, GroupStart + GroupStep * static_cast<float>(k), GroupLen)) * calm; };
    const float W = static_cast<float>(width), H = static_cast<float>(height), top = (std::max)(0.0f, static_cast<float>(s.bar.y) - 50);
    if (top < H) d->AddRectFilledMultiColor({0, top}, {W, H}, Ink900(0), Ink900(0), Ink900(.5f * group(0)), Ink900(.5f * group(0)));
    Button(d, s.left, rotate.left, "ROTATE LEFT", rotate.leftFx, Style::Secondary, Icon::Left, group(1), t, dt);
    Button(d, s.right, rotate.right, "ROTATE RIGHT", rotate.rightFx, Style::Secondary, Icon::Right, group(2), t, dt);
}
void Advance(size_t i, unsigned entry, bool shown, float dt) {
    Clock& c = clocks[i];
    if (c.entry != entry) {
        c = Clock{}; c.entry = entry;
        if (i == 0) { race.tabFx = {}; race.okFx = race.cancelFx = ButtonFx{}; }
        if (i == 1) { attribute.meters = {}; attribute.iconFx = {}; attribute.okFx = attribute.cancelFx = ButtonFx{}; }
        if (i == 2) { create.leftFx = {}; create.rightFx = {}; create.okFx = create.cancelFx = ButtonFx{}; }
        if (i == 3) rotate.leftFx = rotate.rightFx = ButtonFx{};
    }
    if (shown) c.time = (std::min)(60.0f, c.time + (std::min)(dt, MaxStep));
}
}
void BindFonts(ImFont* title, ImFont* controls) { titleFont = title; controlFont = controls; race = RaceState{}; attribute = AttributeState{}; create = CreateState{}; rotate = RotateState{}; }
bool Ready() {
    return titleFont && controlFont && titleFont->IsLoaded() && controlFont->IsLoaded() && Glyphs(titleFont, "SELECT YOUR RACE") &&
        Glyphs(controlFont, "CHARACTER CREATION OK CANCEL BELLATO CORA ACCRETIA ROTATE LEFT RIGHT CLASS STATUS COMBAT CRAFT APPEARANCE NAME...");
}
void Render(const Presentation& p) {
    if (!Ready()) return;
    auto* d = ImGui::GetBackgroundDrawList(); white = ImGui::GetFontTexUvWhitePixel();
    const float dt = (std::min)((std::max)(ImGui::GetIO().DeltaTime, 0.0f), .1f), t = static_cast<float>(std::fmod(ImGui::GetTime(), 3600.0));
    calm += ((p.modal ? .45f : 1.0f) - calm) * (std::min)(1.0f, dt * 6);
    const bool shown[4] = {p.race.shown, p.attribute.shown, p.create.shown, p.rotate.shown};
    for (size_t i = 0; i < 4; ++i) Advance(i, p.entries[i], shown[i], dt);
    const bool anyCustom = (p.race.shown && p.custom[0]) || (p.attribute.shown && p.custom[1]) || (p.create.shown && p.custom[2]) || (p.rotate.shown && p.custom[3]);
    sceneAlpha += ((anyCustom ? 1.0f : 0.0f) - sceneAlpha) * (std::min)(1.0f, dt * (anyCustom ? 2.5f : 1.5f));
    Scene(d, p.width, p.height, p.race.shown && p.race.cardShown ? &p.race.card : nullptr, p.attribute.shown || p.create.shown, t, sceneAlpha * calm);
    if (p.race.shown) RenderRace(d, p.race, clocks[0], p.custom[0], p.width, p.height, t, dt);
    if (p.rotate.shown) RenderRotate(d, p.rotate, clocks[3], p.width, p.height, t, dt);
    if (p.attribute.shown) RenderAttribute(d, p.attribute, clocks[1], p.custom[1], p.width, p.height, t, dt);
    if (p.create.shown) RenderCreate(d, p.create, clocks[2], p.custom[2], p.width, p.height, t, dt);
}
} }
