#include "ui/RecreateCharacterSelection.h"
#include "ui/EtherKit.h"
#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <string>
namespace UI { namespace RecreateCharacterSelection {
using namespace UI::Ether;
namespace {
enum class Style { Primary, Secondary, Ghost };
// Lead: the Lobby START mark (star, then a divider) before the label. Chevron*: a centred chevron and no label (square Prev/Next).
// Star/Left/Right: the fallback plates on the native rectangles.
enum class Icon { None, Lead, ChevronLeft, ChevronRight, Star, Left, Right };
constexpr const char* NativeLabels[6] = {"PREV", "NEXT", "CREATE", "DELETE", "ENTER", "BACK"};
constexpr const char* Races[3] = {"BELLATO", "CORA", "ACCRETIA"};
constexpr const char* Sexes[2] = {"MALE", "FEMALE"};
constexpr const char* Currencies[3] = {"DALANT", "DISENA", "CP"};
// Design section 5.3. Deck order: Create, Delete, Prev, ENTER, Next, BACK.
namespace Cue {
constexpr float Scene = 0, SceneLen = .6f, Header = .15f, HeaderLen = .5f, Pips = .3f, PipStep = .08f, Card = .35f, CardLen = .6f;
constexpr float Kicker = .5f, Name = .55f, NameStep = .035f, Level = .8f, Rule = .9f, RuleLen = .5f, Rows = 1.0f, RowStep = .1f, Part = .35f;
constexpr float Deck = .6f, DeckStep = .08f, DeckLen = .55f, Reveal = 1.25f, End = 1.4f;
}
constexpr std::array<int, 6> DeckOrder{{2, 4, 0, 1, 3, 5}};
// The Lobby's hold rules: the clock only starts once frames are stable, and slow frames slow the entrance instead of skipping it.
constexpr float ShortRate = 3.4f, SkipRate = 6.0f, HoldMinimum = .45f, HoldLimit = 3.0f, StableFrame = .05f, MaxStep = 1.0f / 30;
constexpr int StableFrames = 12;
ImFont* titleFont = nullptr;
ImFont* controlFont = nullptr;
bool prepared = false, played = false;
int preparedWidth = 0, preparedHeight = 0;
unsigned builtSerial = 0;
bool built = false;
float calm = 1;
Timeline timeline;
// Static copy, built by Prepare for the current scale.
Field heading, levelLabel, emptyTitle, emptyHint;
std::array<Field, 3> slotText;
// Character fields, rebuilt when the snapshot changes.
Field raceText, sexText, nameText, levelText, currencyLabel, currencyText, goldLabel, goldText;
// Deck labels on the custom rectangles (built by Prepare), and fallback labels that follow the native rectangles.
std::array<Field, 6> deckLabels, labels;
std::array<Rect, 6> labelFor{};
std::array<ButtonFx, 6> effects{};
// A first entry plays everything; a re-entry starts at the card cue, three and a half times faster.
float Intro() { return timeline.full ? timeline.clock : Cue::Card + timeline.clock * ShortRate; }

bool Make(Field& f, ImFont* font, const std::string& text, float size, float minimum, float tracking, float width, int lines = 1) {
    return Fit(f, font, text, (std::max)(minimum, size), minimum, tracking, width, lines, 0);
}
// Make, or else the longest prefix that fits at the minimum size, ended with "...".
bool Clip(Field& f, ImFont* font, const std::string& text, float size, float minimum, float tracking, float width) {
    if (Make(f, font, text, size, minimum, tracking, width)) return true;
    if (!Glyphs(font, text) || !Glyphs(font, ".")) return false;
    std::string cut = text;
    while (!cut.empty()) {
        size_t n = cut.size() - 1;
        while (n && (static_cast<uint8_t>(cut[n]) & 0xC0) == 0x80) --n;
        cut.resize(n);
        while (!cut.empty() && cut.back() == ' ') cut.pop_back();
        if (!cut.empty() && Build(f, font, cut + "...", minimum, tracking, width, 1, 0)) return true;
    }
    return false;
}
std::string Thousands(unsigned value) {
    char digits[16]; const int n = snprintf(digits, sizeof(digits), "%u", value);
    std::string out;
    for (int i = 0; i < n; ++i) { if (i && (n - i) % 3 == 0) out += ','; out += digits[i]; }
    return out;
}
void Text(ImDrawList* d, const Field& f, ImVec2 at, ImU32 color, float alpha) {
    if (f.glyphs.empty() || alpha <= .003f) return;
    auto fade = [alpha](size_t, const Glyph&, ImVec2&, float& a) { a = alpha; return true; };
    Emit(d, f, at, {0, 1}, Ink900(.72f), fade, Plain);
    Emit(d, f, at, {0, 0}, color, fade, Plain);
}
void Diamond(ImDrawList* d, ImVec2 c, float r, ImU32 color) {
    const ImVec2 p[] = {{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
    d->AddConvexPolyFilled(p, 4, color);
}
void BuildData(const Snapshot& data, const Layout& L) {
    const float s = L.scale, column = static_cast<float>(L.card.w) - 48 * s;
    const bool known = data.race >= 0 && data.race < 3;
    if (!Make(raceText, controlFont, known ? Races[data.race] : "UNKNOWN", 12.5f * s, 11, .34f, column)) raceText = Field{};
    if (data.sex < 0 || data.sex > 1 || !Make(sexText, controlFont, Sexes[data.sex], 12.5f * s, 11, .34f, column)) sexText = Field{};
    // A name the title face can't draw falls back to the control face, then to an ellipsis, then to the font's fallback glyph.
    if (!Make(nameText, titleFont, data.name, 40 * s, 22, .04f, column) && !Clip(nameText, controlFont, data.name, 34 * s, 18, .02f, column) &&
        !Build(nameText, controlFont, data.name, (std::max)(18.0f, 24 * s), .02f, FLT_MAX, 1, 0)) nameText = Field{};
    if (!Make(levelText, titleFont, std::to_string(data.level), 30 * s, 18, .04f, column)) levelText = Field{};
    const float half = column * .5f;
    if (data.currencyLabel.empty() || !Clip(currencyLabel, controlFont, data.currencyLabel, 12 * s, 11, .3f, half))
        if (!Make(currencyLabel, controlFont, known ? Currencies[data.race] : "CURRENCY", 12 * s, 11, .3f, half)) currencyLabel = Field{};
    if (data.goldLabel.empty() || !Clip(goldLabel, controlFont, data.goldLabel, 12 * s, 11, .3f, half))
        if (!Make(goldLabel, controlFont, "GOLD", 12 * s, 11, .3f, half)) goldLabel = Field{};
    if (!Make(currencyText, controlFont, Thousands(data.currency), 17 * s, 12, .04f, half)) currencyText = Field{};
    if (!Make(goldText, controlFont, Thousands(data.gold), 17 * s, 12, .04f, half)) goldText = Field{};
    builtSerial = data.serial; built = true;
}
void BuildLabel(size_t i, const Rect& r) {
    labelFor[i] = r;
    const bool square = i == 4, chevron = i < 2;
    const float h = static_cast<float>(r.h), u = (std::clamp)(h / 44, .7f, 1.4f);
    const float size = square ? (std::clamp)(static_cast<float>(r.w) * .18f, 10.0f, 13.0f) : (std::clamp)(h * .34f, 12.0f, 16.0f);
    const float room = static_cast<float>(r.w) - (square ? 8 : (chevron ? 44 * u : 24 * u));
    if (!Fit(labels[i], controlFont, NativeLabels[i], size, 10, .24f, room, 1, .06f)) labels[i] = Field{};
}

// Light scene treatment: vignettes and gradients for legibility, a pedestal light under the character, sparse snow and a few
// embers over the action row (custom layout only). `a` is the scene cue times dock progress.
float Clear(const Layout& L, const Rect& card, ImVec2 q) {
    const float s = L.scale, feather = 24 * s;
    auto inside = [&](const Rect& r, float pad) {
        const float x0 = r.x - pad, y0 = r.y - pad, x1 = static_cast<float>(r.x + r.w) + pad, y1 = static_cast<float>(r.y + r.h) + pad;
        return Clamp01((std::min)((std::min)(q.x - x0, x1 - q.x), (std::min)(q.y - y0, y1 - q.y)) / feather + 1);
    };
    const Rect row{L.controls[2].x, L.controls[2].y, L.controls[1].x + L.controls[1].w - L.controls[2].x, L.controls[2].h};
    return 1 - .8f * (std::max)((std::max)(inside(card, 12 * s), inside(row, 14 * s)), inside(L.controls[5], 10 * s));
}
void Scene(ImDrawList* d, const Layout& L, bool custom, float t, float a, float deck) {
    if (a <= .003f) return;
    const float s = L.scale, W = static_cast<float>(L.width), H = static_cast<float>(L.height), side = 420 * s;
    d->AddRectFilledMultiColor({0, 0}, {side, H}, Ink900(.55f * a), Ink900(0), Ink900(0), Ink900(.55f * a));
    d->AddRectFilledMultiColor({W - side, 0}, {W, H}, Ink900(0), Ink900(.55f * a), Ink900(.55f * a), Ink900(0));
    d->AddRectFilledMultiColor({0, H - 220 * s}, {W, H}, Ink900(0), Ink900(0), Ink900(.7f * a), Ink900(.7f * a));
    d->AddRectFilledMultiColor({0, 0}, {W, 140 * s}, Ink900(.45f * a), Ink900(.45f * a), Ink900(0), Ink900(0));
    // Pedestal light, breathing on 6 s.
    const float row = static_cast<float>(L.controls[4].y), breathe = .8f + .2f * std::sin(t * Tau / 6), p = a * deck;
    Glow(d, {W * .5f, row - 34 * s}, 230 * s, 26 * s, Ice(.10f * breathe * p), 32);
    Glow(d, {W * .5f, row - 34 * s}, 110 * s, 11 * s, Gold(.05f * breathe * p), 24);
    // Front snow, thinned over the card and the controls.
    for (int k = 0; k < 48; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 4u + 15013u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float speed = (30 + 30 * hs) * s, sway = (8 + 12 * hp) * s * std::sin(t * (.3f + .4f * hs) + hp * Tau);
        const ImVec2 q{Wrap(hx * (W + 80) + t * -14 * s + sway, W + 80) - 40, Wrap(hy * (H + 40) + t * speed, H + 40) - 20};
        const float alpha = (.1f + .15f * hp) * a * Clear(L, custom ? L.card : L.raised, q), r = (1.2f + 1.2f * hs) * s;
        if (alpha <= .003f) continue;
        Glow(d, q, r * 3.2f, r * 3.2f, Flake(alpha * .16f), 10);
        d->AddCircleFilled(q, r, Flake(alpha), 8);
    }
    // Embers lifting off the centre cluster (Prev, ENTER, Next).
    if (!custom) return;
    const float x0 = static_cast<float>(L.controls[0].x), width = static_cast<float>(L.controls[1].x + L.controls[1].w) - x0, span = 130 * s;
    for (int k = 0; k < 12; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 7300u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float travel = Wrap(hy * span + t * (12 + 16 * hs) * s, span), life = travel / span;
        const ImVec2 q{x0 + (.5f + (hx - .5f) * std::fabs(hx - .5f) * 2) * width + std::sin(t * (.8f + hp) + hp * 12) * 6 * s, row + 4 * s - travel};
        const float alpha = (.3f + .35f * hp) * Smooth(Clamp01(life / .15f)) * Smooth(Clamp01((1 - life) / .5f)) * (.6f + .4f * std::sin(t * (3 + 4 * hs) + hp * 25)) * p;
        if (alpha <= .003f) continue;
        Glow(d, q, 6 * s, 6 * s, Gold(alpha * .45f), 10);
        d->AddCircleFilled(q, (.8f + .7f * hs) * s, GoldLight(alpha), 6);
    }
}

// `e` is the header cue times top-panel progress; `pre` is the intro clock for the cues before the card.
void Header(ImDrawList* d, const Layout& L, const Snapshot& data, float e, float dock, float pre, float t) {
    if (dock <= .003f) return;
    const float s = L.scale, x = static_cast<float>(L.header.x), y = static_cast<float>(L.header.y) - 8 * s * (1 - e);
    Glow(d, {x + 150 * s, y + 20 * s}, 280 * s, 60 * s, Ink900(.38f * e), 28);
    Text(d, heading, {x, y}, Frost200(.92f), e);
    // Slot rail: occupied pips filled, empty ones outlined, the selected one gold. Display only.
    const float cy = std::floor(y + heading.size + 16 * s), step = 26 * s, r = 3.5f * s;
    for (int i = 0; i < 3; ++i) {
        const float pe = EaseOut(Phase(pre, Cue::Pips + Cue::PipStep * static_cast<float>(i), Cue::Part)) * dock;
        if (pe <= .003f) continue;
        const ImVec2 c{x + r + step * static_cast<float>(i), cy};
        const float k = .6f + .4f * pe;
        if (i == data.selected) {
            Glow(d, c, 13 * s, 13 * s, Gold(.3f * pe), 14);
            Diamond(d, c, r * 1.15f * k, Gold(pe));
            Glint(d, c, (7 + 2 * std::sin(t * Tau / 3.2f)) * s * k, 1.2f * s, GoldLight(.5f * pe));
        } else if (data.slots[static_cast<size_t>(i)].occupied) Diamond(d, c, r * k, Frost200(.9f * pe));
        else {
            const ImVec2 p[] = {{c.x, c.y - r * k}, {c.x + r * k, c.y}, {c.x, c.y + r * k}, {c.x - r * k, c.y}};
            d->AddPolyline(p, 4, Frost400(.5f * pe), ImDrawFlags_Closed, 1);
        }
    }
    const Field& slot = slotText[static_cast<size_t>((std::clamp)(data.selected, 0, 2))];
    Text(d, slot, {std::floor(x + r * 2 + step * 2 + 14 * s), std::floor(cy - slot.size * .56f)}, Frost400(1), EaseOut(Phase(pre, Cue::Pips + .24f, Cue::Part)) * dock);
}

// `e` is the card cue times top-panel progress; the parts inside follow their own cues on the intro clock `it`.
void Card(ImDrawList* d, const Rect& R, float s, const Snapshot& data, float e, float it) {
    if (e <= .003f) return;
    const float pad = 24 * s, c = 10 * s;
    const float x0 = static_cast<float>(R.x) - 24 * s * (1 - e), y0 = static_cast<float>(R.y), x1 = x0 + static_cast<float>(R.w), y1 = y0 + static_cast<float>(R.h);
    const ImVec2 poly[] = {{x0 + c, y0}, {x1, y0}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}, {x0, y0 + c}};
    Glow(d, {(x0 + x1) * .5f, (y0 + y1) * .5f}, static_cast<float>(R.w) * .78f, static_cast<float>(R.h) * .85f, Ink900(.3f * e), 28);
    Polygon(d, poly, 6, y0, y1, Ink800(.78f * e), Ink900(.88f * e));
    d->AddPolyline(poly, 6, Frost400(.14f * e), ImDrawFlags_Closed, 1);
    Hairline(d, x0 + c, x0 + c + (x1 - x0) * .62f, y0, (std::max)(1.0f, s), Gold(.8f * e), Gold(0));
    auto part = [&](float start) { return Smooth(Phase(it, start, Cue::Part)) * e; };
    const float tx = x0 + pad;
    if (!data.slots[static_cast<size_t>((std::clamp)(data.selected, 0, 2))].occupied) {
        Text(d, emptyTitle, {tx, std::floor(y0 + 66 * s)}, Frost200(1), part(Cue::Name));
        Text(d, emptyHint, {tx, std::floor(y0 + 66 * s + emptyTitle.size + 14 * s)}, Frost400(1), part(Cue::Level));
        return;
    }
    // Race and sex kicker, separated by a small gold diamond.
    const float ky = std::floor(y0 + 22 * s), kicker = part(Cue::Kicker);
    Text(d, raceText, {tx, ky}, GoldHigh(1), kicker);
    if (!sexText.glyphs.empty()) {
        const float dx = tx + raceText.Width(0, 0) + 10 * s;
        Diamond(d, {dx, ky + raceText.size * .55f}, 2.5f * s, Gold(.9f * kicker));
        Text(d, sexText, {dx + 10 * s, ky}, GoldHigh(1), kicker);
    }
    // Name: each glyph rises into place in turn under a soft halo and a drop shadow, then takes the frost gradient.
    if (!nameText.glyphs.empty()) {
        const ImVec2 at{tx, std::floor(y0 + 44 * s + (40 * s - nameText.size) * .5f)};
        auto cascade = [&](size_t i, const Glyph&, ImVec2& p, float& a) {
            const float g = EaseOut(Phase(it, Cue::Name + Cue::NameStep * static_cast<float>(i), .45f));
            p.y += (1 - g) * 10 * s; a = g * e; return true;
        };
        for (int k = 0; k < 8; ++k) {
            const float a = Tau * static_cast<float>(k) / 8;
            Emit(d, nameText, at, {std::cos(a) * 3 * s, std::sin(a) * 3 * s}, Ink900(.1f), cascade, Plain);
        }
        Emit(d, nameText, at, {0, 2 * s}, Ink900(.72f), cascade, Plain);
        Emit(d, nameText, at, {0, 0}, Frost100(1), cascade, Gradient(d, Frost100(1), TitleLow(1), nameText.size));
    }
    const float ly = std::floor(y0 + 98 * s), level = part(Cue::Level);
    Text(d, levelLabel, {tx, std::floor(ly + (levelText.size - levelLabel.size) * .5f + 2 * s)}, Frost400(1), level);
    Text(d, levelText, {std::floor(tx + levelLabel.Width(0, 0) + 12 * s), ly}, Frost100(1), level);
    const float rule = EaseOut(Phase(it, Cue::Rule, Cue::RuleLen));
    if (rule > 0) Hairline(d, tx, tx + (x1 - pad - tx) * rule, std::floor(y0 + 144 * s), 1, Gold(.55f * e), Gold(0));
    auto row = [&](const Field& label, const Field& value, float cy, float a) {
        Text(d, label, {tx, std::floor(cy - label.size * .55f)}, Frost400(1), a);
        if (value.glyphs.empty() || a <= .003f) return;
        const float vx = std::floor(x1 - pad - value.Width(0, 0));
        Diamond(d, {vx - 10 * s, cy}, 3 * s, Gold(.9f * a));
        Text(d, value, {vx, std::floor(cy - value.size * .56f)}, Frost100(1), a);
    };
    row(currencyLabel, currencyText, y0 + 170 * s, part(Cue::Rows));
    row(goldLabel, goldText, y0 + 202 * s, part(Cue::Rows + Cue::RowStep));
}

// The Lobby plate material. `u` is the screen scale on the custom rectangles, or a scale from the rectangle's height on the native
// ones (which don't scale).
void Plate(ImDrawList* d, const Rect& r, const Field& label, unsigned state, ButtonFx& fx, Style style, Icon icon, float u, float alpha, float t, float dt) {
    if (alpha <= .003f || r.w < 8 || r.h < 8) return;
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
    // Hover light sweep, plus an idle shimmer on the primary action.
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
    const float bracket = (std::min)((7 + 7 * h) * u, bh * .4f), o = (2 + 2 * h) * u; const ImU32 bc = accent((.25f + .6f * h) * a * (disabled ? 0 : 1));
    const ImVec2 tr[] = {{x1 + o - bracket, y0 - o}, {x1 + o, y0 - o}, {x1 + o, y0 - o + bracket}};
    const ImVec2 bl[] = {{x0 - o, y1 + o - bracket}, {x0 - o, y1 + o}, {x0 - o + bracket, y1 + o}};
    d->AddPolyline(tr, 3, bc, 0, 1); d->AddPolyline(bl, 3, bc, 0, 1);
    float left = x0, right = x1, ly = std::floor(cy - label.size * .52f) + press;
    const Tone& markLight = gold ? GoldLight : Frost100; const Tone& markEdge = gold ? Gold : Frost200;
    if (icon == Icon::Lead) {
        // The Lobby START mark: a turning star, then a divider; the label centres in the rest.
        const ImVec2 sc{x0 + 28 * u + press, cy + press}; ImVec2 p[8]; Star(sc, 7 * u, 2.2f * u, t * Tau / 14, p);
        Glow(d, sc, (12 + 4 * h) * u, (12 + 4 * h) * u, (gold ? Gold : Ice)((.22f + .2f * h) * a), 14);
        Fan(d, sc, p, 8, markLight(.95f * a), markEdge(.85f * a));
        d->AddLine({x0 + 48 * u, cy - bh * .26f}, {x0 + 48 * u, cy + bh * .26f}, (gold ? Gold : Frost400)(.32f * a));
        left = x0 + 48 * u; right = x1 - 4 * u;
    } else if (icon == Icon::ChevronLeft || icon == Icon::ChevronRight) {
        const float k = 6 * u, dir = icon == Icon::ChevronLeft ? 1.0f : -1.0f, x = cx - dir * 2 * u * h + press;
        const ImVec2 v[] = {{x + dir * k * .55f, cy - k + press}, {x - dir * k * .55f, cy + press}, {x + dir * k * .55f, cy + k + press}};
        Glow(d, {x, cy + press}, (10 + 4 * h) * u, (10 + 4 * h) * u, Ice((.08f + .14f * h) * a), 12);
        d->AddPolyline(v, 3, Frost200((.75f + .25f * h) * a), 0, 1.8f * u);
        return;
    } else if (icon == Icon::Star) {
        // The square native ENTER control: the star above, the label below.
        const ImVec2 sc{cx + press, y0 + bh * .38f + press}; ImVec2 p[8]; Star(sc, bh * .16f, bh * .055f, t * Tau / 14, p);
        Glow(d, sc, bh * (.22f + .06f * h), bh * (.22f + .06f * h), (gold ? Gold : Ice)((.22f + .2f * h) * a), 14);
        Fan(d, sc, p, 8, markLight(.95f * a), markEdge(.85f * a));
        ly = std::floor(y1 - label.size - bh * .12f) + press;
    } else if (icon == Icon::Left || icon == Icon::Right) {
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
}
void BindFonts(ImFont* title, ImFont* controls) { titleFont = title; controlFont = controls; prepared = false; }
bool Ready() {
    return titleFont && controlFont && titleFont->IsLoaded() && controlFont->IsLoaded() && Glyphs(titleFont, "EMPTY SLOT 0123456789") &&
        Glyphs(controlFont, "CHARACTER SELECTION SLOT / 0123456789, LEVEL GOLD PREV NEXT CREATE DELETE ENTER WORLD BACK Create a new hero to claim this slot...");
}
Layout CalculateLayout(int width, int height) {
    Layout result; result.width = width; result.height = height;
    if (width < 1024 || height < 720 || width > 3840 || height > 2160) return result;
    const float s = (std::min)(width / 1366.0f, height / 768.0f); result.scale = s;
    const int m = Pixel(64 * s), row = height - Pixel(120 * s), h = (std::max)(40, Pixel(56 * s)), gap = Pixel(16 * s);
    result.header = {m, Pixel(58 * s), Pixel(420 * s), Pixel(48 * s)};
    // The action row is the Lobby's row, so the watermark seal lines up on the right; BACK sits top right.
    auto& c = result.controls;
    c[4] = {width / 2 - Pixel(140 * s), row, Pixel(280 * s), h};
    c[0] = {c[4].x - gap - h, row, h, h};
    c[1] = {c[4].x + c[4].w + gap, row, h, h};
    c[2] = {m, row, Pixel(176 * s), h};
    c[3] = {m + c[2].w + gap, row, Pixel(144 * s), h};
    c[5] = {width - m - Pixel(132 * s), Pixel(40 * s), Pixel(132 * s), (std::max)(32, Pixel(40 * s))};
    const int w = Pixel(380 * s), ch = Pixel(236 * s);
    result.card = {m, row - Pixel(28 * s) - ch, w, ch};
    // On the native rectangles (471x169 deck, bottom centre, unscaled) the card rises clear of the deck, as in P2.
    int bottom = height - Pixel(148 * s);
    if (m + w + Pixel(16 * s) > (width - 471) / 2) bottom = (std::min)(bottom, height - 169 - Pixel(20 * s));
    result.raised = {m, bottom - ch, w, ch};
    const int below = result.header.y + result.header.h + Pixel(24 * s);
    result.valid = c[3].x + c[3].w + Pixel(24 * s) < c[0].x && c[1].x + c[1].w + Pixel(24 * s) < width - m - Pixel(220 * s) &&
        result.card.y > below && result.card.x + w <= width / 2 - Pixel(220 * s) && result.raised.y > below;
    return result;
}
bool Prepare(const Layout& layout) {
    prepared = false; built = false; labelFor = {};
    if (!layout.valid || !Ready()) return false;
    const float s = layout.scale, header = static_cast<float>(layout.header.w), column = static_cast<float>(layout.card.w) - 48 * s;
    if (!Make(heading, controlFont, "CHARACTER SELECTION", 13 * s, 12, .42f, header)) return false;
    for (size_t i = 0; i < 3; ++i) {
        char text[16]; snprintf(text, sizeof(text), "SLOT %u / 3", static_cast<unsigned>(i + 1));
        if (!Make(slotText[i], controlFont, text, 12 * s, 11, .3f, header)) return false;
    }
    if (!Make(levelLabel, controlFont, "LEVEL", 12 * s, 11, .3f, column) || !Make(emptyTitle, titleFont, "EMPTY SLOT", 34 * s, 22, .08f, column) ||
        !Make(emptyHint, controlFont, "Create a new hero to claim this slot.", 14 * s, 12, .02f, column, 2)) return false;
    // Deck labels, sized as the Lobby's (16s, tracking .24); ENTER WORLD leaves room for the lead mark, BACK for its chevron.
    const auto& c = layout.controls;
    deckLabels[0] = deckLabels[1] = Field{};
    if (!Fit(deckLabels[2], controlFont, "CREATE", 16 * s, 12, .24f, static_cast<float>(c[2].w) - 36 * s, 1, .06f) ||
        !Fit(deckLabels[3], controlFont, "DELETE", 16 * s, 12, .24f, static_cast<float>(c[3].w) - 36 * s, 1, .06f) ||
        !Fit(deckLabels[4], controlFont, "ENTER WORLD", 16 * s, 12, .24f, static_cast<float>(c[4].w) - 84 * s, 1, .06f) ||
        !Fit(deckLabels[5], controlFont, "BACK", (std::max)(12.0f, 14 * s), 11, .3f, static_cast<float>(c[5].w) - 44 * s, 1, .06f)) return false;
    preparedWidth = layout.width; preparedHeight = layout.height; prepared = true;
    return true;
}
bool ControlsRevealed(unsigned entry) {
    return timeline.started && timeline.running && timeline.generation == entry && Intro() >= Cue::Reveal;
}
void Render(const Presentation& p) {
    const Layout& L = p.layout;
    if (!L.valid || !prepared || L.width != preparedWidth || L.height != preparedHeight || !Ready()) return;
    auto* d = ImGui::GetBackgroundDrawList(); white = ImGui::GetFontTexUvWhitePixel();
    const float raw = (std::max)(ImGui::GetIO().DeltaTime, 0.0f), dt = (std::min)(raw, .1f), t = static_cast<float>(std::fmod(ImGui::GetTime(), 3600.0));
    if (!timeline.started || timeline.generation != p.entry) {
        timeline = Timeline{}; timeline.started = true; timeline.full = !played; timeline.generation = p.entry; played = true; effects = {};
    } else if (!timeline.running) {
        // Hold on the first frames until frame pacing settles after the window appears.
        timeline.hold += (std::min)(raw, .5f); timeline.stable = raw < StableFrame ? timeline.stable + 1 : 0;
        const bool settled = timeline.full ? timeline.stable >= StableFrames && timeline.hold >= HoldMinimum : timeline.stable >= 4;
        timeline.running = settled || timeline.hold >= HoldLimit;
    } else {
        // A click or Space fast-forwards the first entrance; the controls stay inert until revealed.
        if (timeline.full && Intro() < Cue::End && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Space, false)))
            timeline.skipping = true;
        timeline.clock = (std::min)(60.0f, timeline.clock + (std::min)(dt, MaxStep) * (timeline.skipping ? SkipRate : 1.0f));
    }
    if (!built || p.data.serial != builtSerial) BuildData(p.data, L);
    if (!timeline.running) {
        for (const Field* f : {&heading, &nameText, &levelText, &raceText, &sexText, &currencyText, &goldText, &currencyLabel, &goldLabel, &emptyTitle})
            Prewarm(d, *f);
        for (const auto& f : deckLabels) Prewarm(d, f);
    }
    const float it = Intro(), pre = timeline.full ? it : Cue::End, s = L.scale;
    calm += ((p.modal ? .45f : 1.0f) - calm) * (std::min)(1.0f, dt * 6);
    // Every element also follows its panel's dock progress, so the screen leaves and returns with the native slide (R15).
    const float top = EaseOut(Clamp01(p.top)), bottom = Clamp01(p.bottom), deck = Smooth(Clamp01(bottom * 1.25f));
    Scene(d, L, p.custom, t, Smooth(Phase(pre, Cue::Scene, Cue::SceneLen)) * (std::max)(top, deck), deck * calm);
    Header(d, L, p.data, Smooth(Phase(pre, Cue::Header, Cue::HeaderLen)) * top * calm, top * calm, pre, t);
    Card(d, p.custom ? L.card : L.raised, s, p.data, EaseOut(Phase(it, Cue::Card, Cue::CardLen)) * top * calm, it);
    const bool occupied = p.data.slots[static_cast<size_t>((std::clamp)(p.data.selected, 0, 2))].occupied;
    for (size_t i = 0; i < 6; ++i) {
        if (!p.shown[i]) { effects[i] = ButtonFx{}; continue; }
        const Style style = i == 5 ? Style::Ghost : ((i == 4 && occupied) || (i == 2 && !occupied) ? Style::Primary : Style::Secondary);
        if (!p.custom) {
            // Fallback: the P2 plates on the native rectangles, riding the bottom panel.
            const Rect& r = p.native[i];
            if (r.w != labelFor[i].w || r.h != labelFor[i].h) BuildLabel(i, r);
            const Icon icon = i == 0 ? Icon::Left : (i == 1 ? Icon::Right : (i == 4 ? Icon::Star : Icon::None));
            Plate(d, r, labels[i], p.states[i], effects[i], style, icon, (std::clamp)(static_cast<float>(r.h) / 44, .7f, 1.4f), deck * calm, t, dt);
            continue;
        }
        const float e = EaseOut(Phase(it, Cue::Deck + Cue::DeckStep * static_cast<float>(DeckOrder[i]), Cue::DeckLen));
        Rect r = L.controls[i];
        float alpha = Smooth(e);
        if (i == 5) { alpha *= top * calm; r.y -= Pixel(12 * s * (1 - top)); }
        else { alpha *= deck * calm; r.y += Pixel(18 * s * (1 - e) + 24 * s * (1 - EaseOut(bottom))); }
        const Icon icon = i == 0 ? Icon::ChevronLeft : (i == 1 ? Icon::ChevronRight : (i == 4 ? Icon::Lead : (i == 5 ? Icon::Left : Icon::None)));
        Plate(d, r, deckLabels[i], p.states[i], effects[i], style, icon, s, alpha, t, dt);
    }
}
} }
