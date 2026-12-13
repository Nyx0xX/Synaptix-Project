#include "core/Globals.h"
#include "ui/RecreateLobby.h"
#include "ui/EtherKit.h"
#include "core/Logger.h"
#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <string>
#include <vector>
namespace UI { namespace RecreateLobby {
using namespace UI::Ether;
namespace {
// Full intro cues, in seconds after the stable-frame hold. Re-entry maps a faster clock onto the tail from Crest onward.
namespace Cue {
constexpr float AnnounceIn = .3f, AnnounceSettle = 1.7f, AnnounceOut = 2.3f, AnnounceOutLen = .75f, CurtainOut = 2.0f, CurtainLen = 1.3f;
constexpr float BarsOut = 2.8f, BarsLen = 1.2f, AmbientIn = 2.1f, AmbientLen = 1.9f, Crest = 2.9f, Title = 3.0f, TitleStep = .045f, TitleLen = .9f;
constexpr float Subtitle = 3.9f, Rule = 4.1f, Tagline = 4.4f, Deck = 3.7f, Buttons = 4.0f, ButtonStep = .12f, ButtonLen = .65f;
constexpr float Seal = 4.5f, Reveal = 4.6f, End = 5.4f;
}
// The clock only starts once frames are stable, and slow frames slow the intro down instead of skipping it.
constexpr float ShortRate = 3.4f, SkipRate = 6.0f, HoldMinimum = .45f, HoldLimit = 3.0f, StableFrame = .05f, MaxStep = 1.0f / 30;
constexpr int StableFrames = 12;
struct Zones {
    std::array<ImVec4, 3> rects; float feather;
    static float Inside(const ImVec4& r, ImVec2 q, float feather) {
        return Clamp01((std::min)((std::min)(q.x - r.x, r.z - q.x), (std::min)(q.y - r.y, r.w - q.y)) / feather + 1);
    }
    float operator()(ImVec2 q) const {
        float inside = 0; for (const auto& r : rects) inside = (std::max)(inside, Inside(r, q, feather));
        return 1 - .75f * inside;
    }
};
ImFont* titleFont = nullptr;
ImFont* controlFont = nullptr;
std::array<Field, 6> fields;
Field kicker, announce, sealKicker, sealBrand, waitText;
// waited: the server-wait cue was shown, so it carries through the routing warm-up and the intro hold before fading out.
bool prepared = false, announceReady = false, played = false, waited = false, veilWaiting = false;
int preparedWidth = 0, preparedHeight = 0, lastFrame = -1, veilAttemptFrame = -100, veilFrame = -1, sealFrame = -100;
float titleY = 0, subtitleY = 0, ruleY = 0, taglineY = 0, blockHeight = 0, calm = 1, sealScale = 0, waitScale = 0;
double veilStart = 0, sealSince = 0;
ImFont* sealFonts[2] = {};
unsigned warnings = 0;
Timeline timeline;
std::array<ButtonFx, 3> effects{};
float Intro() { return timeline.full ? timeline.clock : Cue::Crest + timeline.clock * ShortRate; }
bool Stack(float s, int height) {
    titleY = 6 * s; subtitleY = titleY + fields[0].height + 10 * s; ruleY = subtitleY + fields[1].height + 15 * s; taglineY = ruleY + 14 * s;
    blockHeight = fields[2].glyphs.empty() ? ruleY + 4 * s : taglineY + fields[2].height;
    return blockHeight <= static_cast<float>(height) + 1;
}

struct Shaft { ImVec2 top, bottom; float spread, alpha; };
Shaft RayShaft(int k, float W, float H, float s, float t) {
    const float fk = static_cast<float>(k), x = W * (.6f + .1f * fk) + std::sin(t * .05f + fk * 1.9f) * 24 * s;
    return {{x, -H * .04f}, {x - W * .38f, H * .9f}, (34 + 22 * static_cast<float>(k & 1)) * s, .032f + .024f * (.5f + .5f * std::sin(t * .33f + fk * 1.7f))};
}
void Ambient(ImDrawList* d, float W, float H, float s, float t, float a, float dawn, const Zones& zones) {
    if (a <= .003f) return;
    d->AddRectFilled({0, 0}, {W, H}, Grade(.07f * a));
    d->AddRectFilledMultiColor({0, 0}, {W, H * .32f}, Ink900(.45f * a), Ink900(.45f * a), Ink900(0), Ink900(0));
    d->AddRectFilledMultiColor({0, 0}, {W * .5f, H}, Ink900(.5f * a), Ink900(0), Ink900(0), Ink900(.5f * a));
    d->AddRectFilledMultiColor({0, H * .52f}, {W, H}, Ink900(0), Ink900(0), Ink900(.72f * a), Ink900(.72f * a));
    d->AddRectFilledMultiColor({W * .72f, 0}, {W, H}, Ink900(0), Ink900(.28f * a), Ink900(.28f * a), Ink900(0));
    // God rays from the upper right; they flare once as the curtain lifts.
    for (int k = 0; k < 4; ++k) {
        const Shaft r = RayShaft(k, W, H, s, t); const float alpha = r.alpha * a * (1 + 1.8f * dawn), wide = r.spread * 2.8f;
        Quad(d, {r.top.x - r.spread, r.top.y}, r.top, r.bottom, {r.bottom.x - wide, r.bottom.y}, Ray(0), Ray(alpha), Ray(alpha * .08f), Ray(0));
        Quad(d, r.top, {r.top.x + r.spread, r.top.y}, {r.bottom.x + wide, r.bottom.y}, r.bottom, Ray(alpha), Ray(0), Ray(0), Ray(alpha * .08f));
    }
    // Dust drifting down inside the light shafts.
    for (int k = 0; k < 34; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 9001u;
        const float h1 = Hash(n), h2 = Hash(n + 1), h3 = Hash(n + 2), h4 = Hash(n + 3);
        const Shaft r = RayShaft(k % 4, W, H, s, t); const float u = Wrap(h1 + t * .011f * (.5f + h2), 1);
        const ImVec2 q{r.top.x + (r.bottom.x - r.top.x) * u + (h3 * 2 - 1) * r.spread * (.4f + 1.8f * u) + std::sin(t * .6f + h4 * 9) * 6 * s,
            r.top.y + (r.bottom.y - r.top.y) * u};
        const float alpha = (.28f + .4f * (.5f + .5f * std::sin(t * (2 + 3 * h4) + h3 * 30))) * Bell(u) * a * (1 + dawn) * zones(q);
        Glow(d, q, 4 * s, 4 * s, Ray(alpha * .5f), 8);
        d->AddCircleFilled(q, (.7f + .8f * h4) * s, Flake(alpha), 6);
    }
    // Low drifting fog bank.
    const int segments = 18; const float y0 = H * .54f, ym = H * .645f, y1 = H * .75f; float px = 0, pa = 0;
    for (int k = 0; k <= segments; ++k) {
        const float x = W * static_cast<float>(k) / static_cast<float>(segments);
        const float fa = .11f * a * (.35f + .65f * (.5f + .5f * std::sin(x / (160 * s) + t * .16f + 1.4f * std::sin(t * .05f + static_cast<float>(k) * .55f))));
        if (k) {
            Quad(d, {px, y0}, {x, y0}, {x, ym}, {px, ym}, Fog(0), Fog(0), Fog(fa), Fog(pa));
            Quad(d, {px, ym}, {x, ym}, {x, y1}, {px, y1}, Fog(pa), Fog(fa), Fog(0), Fog(0));
        }
        px = x; pa = fa;
    }
    // Out-of-focus bokeh drifting through the foreground depth.
    for (int k = 0; k < 14; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 5501u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3), r = (18 + 30 * hs) * s;
        const ImVec2 q{Wrap(hx * (W + 200 * s) + t * (4 + 6 * hp) * s, W + 200 * s) - 100 * s, hy * H * .9f + std::sin(t * .1f + hp * 6) * 20 * s};
        const float alpha = (.03f + .04f * hp) * (.6f + .4f * std::sin(t * .3f + hs * 9)) * a * zones(q);
        const Tone& tone = k % 3 == 0 ? GoldLight : (k % 3 == 1 ? Ice : Violet);
        Glow(d, q, r, r, tone(alpha * .7f), 24);
        d->AddCircleFilled(q, r * .58f, tone(alpha), 28);
        d->AddCircle(q, r * .58f, tone(alpha * 1.3f), 28, 1.2f * s);
    }
    // Rising ether motes.
    for (int k = 0; k < 40; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 3301u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float span = H * .7f, travel = Wrap(hy * span + t * (10 + 16 * hs) * s, span), life = travel / span;
        const ImVec2 q{hx * W + std::sin(t * (.2f + .3f * hp) + hp * 9) * (18 + 24 * hs) * s, H * 1.02f - travel};
        const float fade = Smooth(Clamp01(life / .2f)) * Smooth(Clamp01((1 - life) / .35f));
        const float alpha = (.22f + .3f * hs) * fade * (.55f + .45f * std::sin(t * (1.5f + 2 * hs) + hp * 20)) * a * zones(q);
        const Tone& tone = k % 5 == 0 ? Violet : (k % 5 == 1 ? GoldLight : Ice);
        Glow(d, q, (8 + 8 * hs) * s, (8 + 8 * hs) * s, tone(alpha * .5f), 12);
        d->AddCircleFilled(q, (1 + .9f * hs) * s, Frost100(alpha * 1.8f), 6);
    }
    // Star glints popping across the sky, biased toward the light source.
    for (int k = 0; k < 30; ++k) {
        const float period = 2.6f + 2.4f * Hash(static_cast<unsigned>(k) + 7700u), cycle = t / period + Hash(static_cast<unsigned>(k) + 7800u);
        const float life = Wrap(cycle, 1); if (life > .35f) continue;
        const unsigned n = static_cast<unsigned>(std::floor(cycle)) * 131u + static_cast<unsigned>(k) * 7u + 7900u;
        const ImVec2 q{W * (.1f + .88f * std::sqrt(Hash(n))), H * (.04f + .58f * Hash(n + 1))};
        const float shine = std::pow(Bell(life / .35f), 2.0f), size = (9 + 16 * Hash(n + 2)) * s;
        Glint(d, q, size * shine, 1.4f * s, (k % 4 == 0 ? GoldLight : Flake)(.75f * shine * a * zones(q)));
    }
    // An occasional ether streak across the upper sky.
    const float streak = std::fmod(t + 5.0f, 9.0f) / 1.1f;
    if (streak < 1) {
        const unsigned n = static_cast<unsigned>(std::floor((t + 5.0f) / 9.0f)) * 17u + 4242u;
        const ImVec2 from{W * (.55f + .4f * Hash(n)), H * (.04f + .2f * Hash(n + 1))};
        const float dy = .38f + .2f * Hash(n + 2), len = std::sqrt(1 + dy * dy), travel = W * .35f * EaseOut(streak), tail = 150 * s * (1 - .4f * streak);
        const ImVec2 dir{-1 / len, dy / len}, head{from.x + dir.x * travel, from.y + dir.y * travel}, end{head.x - dir.x * tail, head.y - dir.y * tail};
        const ImVec2 normal{-dir.y * 1.3f * s, dir.x * 1.3f * s}; const float alpha = .8f * Bell(streak) * a;
        Quad(d, {head.x + normal.x, head.y + normal.y}, {head.x - normal.x, head.y - normal.y}, end, end, Flake(alpha), Flake(alpha), Ice(0), Ice(0));
        Glow(d, head, 9 * s, 9 * s, Ice(alpha * .6f), 12);
    }
}
void Snow(ImDrawList* d, float W, float H, float s, float t, float a, bool front, const Zones& zones) {
    if (a <= .003f) return;
    const int count = front ? 44 : 160; const unsigned salt = front ? 7919u : 104729u;
    for (int k = 0; k < count; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 4u + salt;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float speed = (front ? 42 + 40 * hs : 13 + 16 * hs) * s, wind = (front ? -22.0f : -9.0f) * s;
        const float sway = (front ? 10 + 16 * hp : 5 + 10 * hp) * s * std::sin(t * (.3f + .45f * hs) + hp * Tau);
        const ImVec2 q{Wrap(hx * (W + 80) + t * wind + sway, W + 80) - 40, Wrap(hy * (H + 40) + t * speed, H + 40) - 20};
        const float twinkle = front ? 1 : .65f + .35f * std::sin(t * (2 + 3 * hs) + hp * 40);
        const float alpha = (front ? .42f + .3f * hp : .2f + .3f * hp) * twinkle * a * zones(q), r = (front ? 1.7f + 1.5f * hs : .7f + .8f * hs) * s;
        if (front) Glow(d, q, r * 3.4f, r * 3.4f, Flake(alpha * .16f), 10);
        d->AddCircleFilled(q, r, Flake(alpha), front ? 8 : 6);
    }
}
// Gold embers lifting off the action strip, densest above START.
void Embers(ImDrawList* d, const Layout& L, float t, float a) {
    if (a <= .003f) return;
    const float s = L.scale, x0 = static_cast<float>(L.buttons[0].x), width = static_cast<float>(L.buttons[2].x + L.buttons[2].w) - x0, span = 150 * s;
    for (int k = 0; k < 28; ++k) {
        const unsigned n = static_cast<unsigned>(k) * 5u + 6100u;
        const float hx = Hash(n), hy = Hash(n + 1), hs = Hash(n + 2), hp = Hash(n + 3);
        const float travel = Wrap(hy * span + t * (14 + 18 * hs) * s, span), life = travel / span;
        const ImVec2 q{x0 + std::pow(hx, 1.7f) * width + std::sin(t * (.8f + hp) + hp * 12) * 7 * s, static_cast<float>(L.buttons[0].y) + 4 * s - travel};
        const float alpha = (.35f + .4f * hp) * Smooth(Clamp01(life / .15f)) * Smooth(Clamp01((1 - life) / .5f)) * (.6f + .4f * std::sin(t * (3 + 4 * hs) + hp * 25)) * a;
        Glow(d, q, 6 * s, 6 * s, Gold(alpha * .45f), 10);
        d->AddCircleFilled(q, (.8f + .7f * hs) * s, GoldLight(alpha), 6);
    }
}
// Web crest: rotating dashed ring, cardinal ticks, breathing four-point star, inner ring and core. `lt` is seconds since the draw-in began.
void Sigil(ImDrawList* d, ImVec2 c, float u, float t, float lt, float master) {
    const float ring = EaseInOut(Phase(lt, 0, .9f)), ticks = Smooth(Phase(lt, .45f, .35f)), star = EaseInOut(Phase(lt, .2f, .8f));
    const float core = EaseOut(Phase(lt, .85f, .35f)), glow = Smooth(Phase(lt, .6f, .9f)) * master;
    if (ring <= 0) return;
    const float breathe = .5f - .5f * std::cos(t * Tau / 9), scale = 1 + .03f * breathe, opacity = (.88f + .12f * breathe) * master;
    Glow(d, c, 40 * u, 40 * u, Gold(.15f * glow * (.8f + .2f * breathe)));
    Glow(d, c, 15 * u, 15 * u, GoldLight(.12f * glow));
    const float spin = t * Tau / 44;
    d->PathClear(); d->PathArcTo(c, 27 * u, -Tau / 4, -Tau / 4 + Tau * ring, 48); d->PathStroke(Gold(.16f * master), 0, u);
    for (int k = 0; k < 36; ++k) {
        if (k % 3 == 2 || static_cast<float>(k) / 36 > ring) continue;
        const float a0 = spin + Tau * static_cast<float>(k) / 36, a1 = a0 + Tau / 36 * .8f;
        d->PathClear(); d->PathArcTo(c, 27 * u, a0, a1, 3); d->PathStroke(Gold(.45f * master), 0, 1.1f * u);
    }
    for (int k = 0; k < 4; ++k) {
        const float a = Tau * static_cast<float>(k) / 4, x = std::cos(a), y = std::sin(a);
        d->AddLine({c.x + x * 21 * u, c.y + y * 21 * u}, {c.x + x * 27 * u, c.y + y * 27 * u}, Gold(.6f * ticks * master), 1.1f * u);
    }
    if (star > 0) {
        ImVec2 p[8]; Star(c, 23 * u * scale, 9.6f * u * scale, breathe * Tau / 2, p);
        Fan(d, c, p, 8, Gold(.18f * star * opacity), Gold(.04f * star * opacity));
        if (star >= 1) d->AddPolyline(p, 8, Gold(.95f * opacity), ImDrawFlags_Closed, 1.3f * u);
        else {
            // Trace the outline progressively, like the web crest's stroke draw-in.
            ImVec2 path[9]; int count = 1; path[0] = p[0]; float length = 0;
            for (int k = 0; k < 8; ++k) length += std::hypot(p[(k + 1) % 8].x - p[k].x, p[(k + 1) % 8].y - p[k].y);
            float budget = length * star;
            for (int k = 0; k < 8 && budget > 0; ++k) {
                const ImVec2 a = p[k], b = p[(k + 1) % 8]; const float edge = std::hypot(b.x - a.x, b.y - a.y), f = (std::min)(1.0f, budget / edge);
                path[count++] = {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f}; budget -= edge;
            }
            d->AddPolyline(path, count, Gold(.95f * opacity), 0, 1.3f * u);
        }
        d->AddCircle(c, 9 * u, Gold(.5f * star * master), 32, u);
    }
    if (core > 0) { d->AddCircleFilled(c, 4.4f * u * core, Gold(.92f * master), 20); d->AddCircleFilled(c, 1.8f * u * core, GoldLight(.9f * master), 12); }
}

void Identity(ImDrawList* d, const Layout& L, float t, float it) {
    const float s = L.scale, ox = static_cast<float>(L.identity.x), oy = static_cast<float>(L.identity.y), textX = ox + 76 * s;
    const float master = Smooth(Phase(it, Cue::Crest - .1f, 1.0f));
    Glow(d, {ox + L.identity.w * .36f, oy + blockHeight * .5f}, L.identity.w * .74f, blockHeight * .95f + 44 * s, Ink900(.42f * master), 32);
    Sigil(d, {ox + 30 * s, oy + titleY + fields[0].size * .52f}, .95f * s, t, it - Cue::Crest, 1);
    // Title: staggered glyph rise with contracting tracking and a short motion trail.
    const Field& title = fields[0]; const ImVec2 titleAt{textX, oy + titleY};
    auto rise = [&](size_t i) { return EaseOut(Phase(it, Cue::Title + Cue::TitleStep * static_cast<float>(i), Cue::TitleLen)); };
    auto titleMotion = [&](size_t i, const Glyph& g, ImVec2& at, float& alpha) {
        const float e = rise(i); if (e <= 0) return false;
        at.x += static_cast<float>(g.column) * (1 - e) * .12f * title.size; at.y += (1 - e) * 8 * s; alpha = Smooth(e); return true;
    };
    for (int k = 0; k < 8; ++k) {
        const float a = Tau * static_cast<float>(k) / 8;
        Emit(d, title, titleAt, {std::cos(a) * 3.5f * s, std::sin(a) * 3.5f * s}, Ink900(.1f), titleMotion, Plain);
    }
    Emit(d, title, titleAt, {0, 2 * s}, Ink900(.72f), titleMotion, Plain);
    if (it < Cue::End) for (int k = 1; k <= 2; ++k) Emit(d, title, titleAt, {0, 0}, Frost200(1), [&](size_t i, const Glyph& g, ImVec2& at, float& alpha) {
        const float e = rise(i); if (e <= 0 || e >= 1) return false;
        at.x += static_cast<float>(g.column) * (1 - e) * .12f * title.size; at.y += (1 - e) * (8 + 7 * static_cast<float>(k)) * s; alpha = .22f * (1 - e) * Smooth(e); return true;
    }, Plain);
    Emit(d, title, titleAt, {0, 0}, Frost100(1), titleMotion, Gradient(d, Frost100(1), TitleLow(1), title.size));
    // Periodic slanted sheen across the settled title.
    const float sheen = Phase(std::fmod(t + 4.0f, 9.0f), 0, 1.5f), gate = Smooth(Phase(it, Cue::End, .5f));
    if (sheen > 0 && sheen < 1 && gate > 0) {
        const float band = textX - 100 * s + EaseInOut(sheen) * ((std::max)(title.widths[0], title.widths[1]) + 200 * s), width = 64 * s;
        Emit(d, title, titleAt, {0, 0}, GoldLight(1), [&](size_t, const Glyph& g, ImVec2& at, float&) {
            return std::fabs(at.x + g.advance * .5f - band) < width + g.advance + title.size;
        }, Sheen(d, band, width, .6f * gate));
    }
    // Subtitle slides in, its tracking settling.
    const Field& sub = fields[1]; const float se = EaseOut(Phase(it, Cue::Subtitle, .8f));
    if (se > 0) {
        const ImVec2 subAt{textX + 2 * s - 18 * s * (1 - se), oy + subtitleY};
        auto motion = [&](size_t, const Glyph& g, ImVec2& at, float& alpha) { at.x += static_cast<float>(g.column) * .1f * sub.size * (1 - se); alpha = se; return true; };
        for (int k = 0; k < 6; ++k) {
            const float a = Tau * static_cast<float>(k) / 6;
            Emit(d, sub, subAt, {std::cos(a) * 2.5f * s, std::sin(a) * 2.5f * s}, Ink900(.12f), motion, Plain);
        }
        Emit(d, sub, subAt, {0, 1.5f * s}, Ink900(.65f), motion, Plain);
        Emit(d, sub, subAt, {0, 0}, GoldHigh(1), motion, Gradient(d, GoldHigh(1), GoldLow(1), sub.size));
    }
    // Gold rule drawn out from a diamond, with a travelling spark.
    const float re = EaseInOut(Phase(it, Cue::Rule, .8f));
    if (re > 0) {
        const float y = oy + ruleY, x0 = textX + 14 * s, length = ((std::min)(static_cast<float>(L.identity.w) - 80 * s, 340 * s) - 14 * s) * re, th = (std::max)(1.0f, s);
        const ImVec2 dc{textX + 4 * s, y + th * .5f}; const float r = 4 * s * Smooth(Clamp01(re * 3));
        const ImVec2 diamond[] = {{dc.x, dc.y - r}, {dc.x + r, dc.y}, {dc.x, dc.y + r}, {dc.x - r, dc.y}};
        d->AddConvexPolyFilled(diamond, 4, Gold(.9f));
        Hairline(d, x0, x0 + length, y, th, Gold(.75f), Gold(.75f * (1 - .85f * re)));
        Hairline(d, x0, x0 + length * .55f, y + 3 * s, 1, Frost200(.14f), Frost200(0));
        if (re < 1) Glow(d, {x0 + length, y}, 14 * s, 6 * s, GoldLight(.55f * (1 - re)), 12);
    }
    const Field& tag = fields[2]; const float te = EaseOut(Phase(it, Cue::Tagline, .7f));
    if (te > 0) {
        const ImVec2 tagAt{textX, oy + taglineY + 6 * s * (1 - te)};
        auto motion = [&](size_t, const Glyph&, ImVec2&, float& alpha) { alpha = te; return true; };
        Emit(d, tag, tagAt, {0, 1.5f * s}, Ink900(.7f), motion, Plain);
        Emit(d, tag, tagAt, {0, 0}, Frost200(.88f), motion, Plain);
    }
}

void Button(ImDrawList* d, const Rect& r, size_t i, unsigned state, ButtonFx& fx, float s, float t, float it, float dt) {
    const float e = EaseOut(Phase(it, Cue::Buttons + Cue::ButtonStep * static_cast<float>(i), Cue::ButtonLen));
    if (e <= 0) return;
    const bool disabled = state == 3, pressed = state == 2, start = i == 0;
    const bool engaged = !disabled && (state == 1 || pressed), wasEngaged = fx.last == 1 || fx.last == 2;
    if (engaged && !wasEngaged) fx.sweep = 0;
    if (pressed && fx.last != 2) fx.flash = 1;
    fx.last = state;
    fx.hover += ((engaged ? 1.0f : 0.0f) - fx.hover) * (std::min)(1.0f, dt * 12);
    fx.flash = (std::max)(0.0f, fx.flash - dt * 5);
    if (fx.sweep >= 0) fx.sweep = fx.sweep + dt / .55f > 1 ? -1 : fx.sweep + dt / .55f;
    const float h = fx.hover, alpha = Smooth(e) * (disabled ? .55f : 1), press = pressed ? 1.0f : 0.0f, c = 10 * s;
    const float x0 = static_cast<float>(r.x), x1 = static_cast<float>(r.x + r.w), y0 = static_cast<float>(r.y) + 18 * s * (1 - e), y1 = y0 + static_cast<float>(r.h);
    const float cy = (y0 + y1) * .5f, w = x1 - x0, bh = y1 - y0;
    const ImVec2 poly[] = {{x0 + c, y0}, {x1, y0}, {x1, y1 - c}, {x1 - c, y1}, {x0, y1}, {x0, y0 + c}};
    d->AddRectFilledMultiColor({x0 + 3 * s, y1}, {x1 + 3 * s, y1 + 10 * s}, Ink900(.5f * alpha), Ink900(.5f * alpha), Ink900(0), Ink900(0));
    if (start && !disabled) {
        const float breathe = .5f + .5f * std::sin(t * Tau / 4.5f);
        Glow(d, {(x0 + x1) * .5f, y1 + 2 * s}, w * .62f, bh * .9f, Gold((.07f + .05f * breathe + .1f * h) * alpha), 28);
    }
    Polygon(d, poly, 6, y0, y1, pressed ? Ink800(.92f * alpha) : Ink600(.8f * alpha), pressed ? Ink900(.95f * alpha) : Ink800(.88f * alpha));
    if (start) Polygon(d, poly, 6, y0, y1, Gold((.16f + .08f * h) * alpha), Gold(.05f * alpha));
    else Polygon(d, poly, 6, y0, y1, Frost100(.05f * h * alpha), Frost100(0));
    Polygon(d, poly, 6, y0, y1, (start ? Gold : Ice)(0), (start ? Gold : Ice)(.18f * h * alpha));
    d->AddLine({x0 + c + 2, y0 + 1.5f}, {x1 - 3, y0 + 1.5f}, Frost100((.1f + .1f * h) * alpha * (1 - press)));
    // Hover light sweep, plus an idle shimmer on the primary action.
    float sweep = fx.sweep, sweepAlpha = .13f;
    const float idle = std::fmod(t, 6.5f) / 1.1f;
    if (sweep < 0 && start && !disabled && it > Cue::End && idle < 1) { sweep = idle; sweepAlpha = .08f; }
    if (sweep >= 0) {
        const float band = x0 - .3f * w + EaseInOut(sweep) * 1.6f * w, half = .14f * w, slant = .5f * bh; const Tone& tone = start ? GoldLight : Frost100;
        d->PushClipRect({x0, y0}, {x1, y1}, true);
        Quad(d, {band - half + slant, y0}, {band + slant, y0}, {band, y1}, {band - half, y1}, tone(0), tone(sweepAlpha * alpha), tone(sweepAlpha * alpha), tone(0));
        Quad(d, {band + slant, y0}, {band + half + slant, y0}, {band + half, y1}, {band, y1}, tone(sweepAlpha * alpha), tone(0), tone(0), tone(sweepAlpha * alpha));
        d->PopClipRect();
    }
    if (fx.flash > 0) Polygon(d, poly, 6, y0, y1, GoldLight(.22f * fx.flash * alpha), GoldLight(.1f * fx.flash * alpha));
    const ImU32 edge = disabled ? Frost600(.35f * alpha) : (start ? Gold((.42f + .4f * h) * alpha) : Frost200((.22f + .32f * h) * alpha));
    d->AddPolyline(poly, 6, edge, ImDrawFlags_Closed, 1 + .4f * h);
    const Tone& accent = start ? Gold : Ice;
    if (h > .01f) {
        const float o = 2.1f * s;
        d->AddLine({x0 - o, y0 + c - o}, {x0 + c - o, y0 - o}, accent(.7f * h * alpha), 1.2f);
        d->AddLine({x1 + o, y1 - c + o}, {x1 - c + o, y1 + o}, accent(.7f * h * alpha), 1.2f);
    }
    const float bracket = (7 + 7 * h) * s, o = (2 + 2 * h) * s; const ImU32 bc = accent((.25f + .6f * h) * alpha * (disabled ? 0 : 1));
    const ImVec2 tr[] = {{x1 + o - bracket, y0 - o}, {x1 + o, y0 - o}, {x1 + o, y0 - o + bracket}};
    const ImVec2 bl[] = {{x0 - o, y1 + o - bracket}, {x0 - o, y1 + o}, {x0 - o + bracket, y1 + o}};
    d->AddPolyline(tr, 3, bc, 0, 1); d->AddPolyline(bl, 3, bc, 0, 1);
    float areaLeft = x0, areaRight = x1;
    if (start) {
        const ImVec2 sc{x0 + 28 * s + press, cy + press}; ImVec2 p[8]; Star(sc, 7 * s, 2.2f * s, t * Tau / 14, p);
        Glow(d, sc, (12 + 4 * h) * s, (12 + 4 * h) * s, Gold((.22f + .2f * h) * alpha), 14);
        Fan(d, sc, p, 8, GoldLight(.95f * alpha), Gold(.85f * alpha));
        d->AddLine({x0 + 48 * s, cy - bh * .26f}, {x0 + 48 * s, cy + bh * .26f}, Gold(.32f * alpha));
        areaLeft = x0 + 48 * s; areaRight = x1 - 4 * s;
    }
    const Field& label = fields[3 + i]; if (label.glyphs.empty()) return;
    const float extra = .06f * label.size * h, lx = std::floor((areaLeft + areaRight - label.Width(0, extra)) * .5f) + press, ly = std::floor(cy - label.size * .52f) + press;
    auto motion = [&](size_t, const Glyph& g, ImVec2& at, float& a) { at.x += static_cast<float>(g.column) * extra; a = alpha; return true; };
    Emit(d, label, {lx, ly}, {0, 1}, Ink900(.75f), motion, Plain);
    const ImU32 ink = disabled ? IM_COL32(125, 138, 146, 190) : (start ? Mix(GoldLight(1), IM_COL32(255, 247, 228, 255), h) : Mix(Frost200(1), Frost100(1), h));
    Emit(d, label, {lx, ly}, {0, 0}, ink, motion, Plain);
}
// Episode announce: tracking contracts in from wide, ghosts converge under an anamorphic flare, then it dissolves into the scene.
void Announce(ImDrawList* d, float W, float H, float s, float it) {
    const float shown = Smooth(Phase(it, Cue::AnnounceIn, .7f)) * (1 - Smooth(Phase(it, Cue::AnnounceOut, Cue::AnnounceOutLen)));
    if (!announceReady || shown <= 0) return;
    const float settle = EaseOut(Phase(it, Cue::AnnounceIn, Cue::AnnounceSettle - Cue::AnnounceIn));
    const float extra = announce.size * (.3f * (1 - settle) + .025f * Phase(it, Cue::AnnounceSettle, .6f) + .06f * Phase(it, Cue::AnnounceOut, Cue::AnnounceOutLen));
    const float width = announce.Width(0, extra), y = std::floor(H * .5f - announce.size * .5f + 6 * s), cx = W * .5f, cy = y + announce.size * .5f;
    const ImVec2 at{std::floor(cx - width * .5f), y};
    auto motion = [&](size_t, const Glyph& g, ImVec2& p, float& a) { p.x += static_cast<float>(g.column) * extra; a = shown; return true; };
    const float flare = EaseOut(Phase(it, Cue::AnnounceIn + .2f, 1.2f));
    Glow(d, {cx, cy}, W * .42f * flare, 2.6f * s, Ice(.5f * shown), 24);
    Hairline(d, cx - W * .3f * flare, cx, cy, 1, Ice(0), Frost100(.45f * shown));
    Hairline(d, cx, cx + W * .3f * flare, cy, 1, Frost100(.45f * shown), Ice(0));
    Glow(d, {cx, cy}, width * .62f + 40 * s, announce.size * 1.7f, Ice((.11f + .06f * Bell(Phase(it, 1.4f, 1.0f))) * shown), 32);
    for (int k = -1; k <= 1; k += 2)
        Emit(d, announce, at, {static_cast<float>(k) * 14 * s * (1 - settle), 0}, Ice(.28f * (1 - settle)), motion, Plain);
    Emit(d, announce, at, {0, 0}, Frost100(1), motion, Gradient(d, Frost100(1), IM_COL32(170, 210, 236, 255), announce.size));
    const float line = EaseOut(Phase(it, .9f, .9f)) * (width * .35f), ly = y + announce.size + 14 * s;
    Hairline(d, cx - line, cx, ly, 1, Gold(0), Gold(.6f * shown));
    Hairline(d, cx, cx + line, ly, 1, Gold(.6f * shown), Gold(0));
    const float r = 3 * s; const ImVec2 diamond[] = {{cx, ly - r}, {cx + r, ly + .5f}, {cx, ly + 1 + r}, {cx - r, ly + .5f}};
    d->AddConvexPolyFilled(diamond, 4, Gold(.85f * shown));
    if (kicker.glyphs.empty()) return;
    const float ke = EaseOut(Phase(it, Cue::AnnounceIn + .35f, 1.0f)), kextra = .2f * kicker.size * (1 - ke), kw = kicker.Width(0, kextra);
    const float kShown = shown * Smooth(Phase(it, Cue::AnnounceIn + .35f, .5f));
    auto kmotion = [&](size_t, const Glyph& g, ImVec2& p, float& a) { p.x += static_cast<float>(g.column) * kextra; a = kShown; return true; };
    Emit(d, kicker, {std::floor(cx - kw * .5f), y - 20 * s - kicker.size}, {0, 0}, Frost400(.85f), kmotion, Plain);
}
// Cinematic letterbox: opaque bars with gold edge hairlines; `bars` is the remaining height fraction.
void Letterbox(ImDrawList* d, float W, float H, float s, float bars, float alpha) {
    if (bars <= 0 || alpha <= 0) return;
    const float bh = H * .095f * bars;
    d->AddRectFilled({0, 0}, {W, bh}, Ink900(alpha)); d->AddRectFilled({0, H - bh}, {W, H}, Ink900(alpha));
    d->AddRectFilledMultiColor({0, bh}, {W, bh + 14 * s}, Ink900(.5f * bars * alpha), Ink900(.5f * bars * alpha), Ink900(0), Ink900(0));
    d->AddRectFilledMultiColor({0, H - bh - 14 * s}, {W, H - bh}, Ink900(0), Ink900(0), Ink900(.5f * bars * alpha), Ink900(.5f * bars * alpha));
    for (float y : {bh, H - bh - 1}) {
        Hairline(d, W * .15f, W * .5f, y, 1, Gold(0), Gold(.35f * bars * alpha)); Hairline(d, W * .5f, W * .85f, y, 1, Gold(.35f * bars * alpha), Gold(0));
    }
}
// Server-wait cue on the held intro: the crest turning over a tracked status line with an indeterminate glint.
void Waiting(ImDrawList* d, float W, float H, float s, float t, float a) {
    if (a <= .003f) return;
    if (waitScale != s || waitText.font != controlFont) {
        Build(waitText, controlFont, "WAITING FOR SERVER RESPONSE", (std::max)(11.0f, 11.5f * s), .34f, FLT_MAX, 1, 0); waitScale = s;
    }
    const ImVec2 c{std::floor(W * .5f), std::floor(H * .5f - 24 * s)};
    Sigil(d, c, .8f * s, t, 10, a);
    const float breathe = .62f + .38f * (.5f + .5f * std::sin(t * Tau / 2.6f)), ty = c.y + 42 * s;
    auto motion = [&](size_t, const Glyph&, ImVec2&, float& alpha) { alpha = a * breathe; return true; };
    Emit(d, waitText, {std::floor(c.x - waitText.widths[0] * .5f), ty}, {0, 0}, Frost400(.9f), motion, Plain);
    const float y = ty + waitText.size + 14 * s, half = 92 * s, sweep = std::fmod(t, 2.6f) / 1.3f;
    Hairline(d, c.x - half, c.x, y, 1, Frost400(0), Frost400(.22f * a));
    Hairline(d, c.x, c.x + half, y, 1, Frost400(.22f * a), Frost400(0));
    const float x = c.x - half + 2 * half * EaseInOut(sweep < 1 ? sweep : 2 - sweep);
    Glow(d, {x, y + .5f}, 24 * s, 2.5f * s, GoldLight(.75f * a), 12);
}
// Synaptix seal: hex shield with a scanning arc, aligned to the action row on the right.
void Emblem(ImDrawList* d, ImVec2 c, float r, float t, float e) {
    Glow(d, c, r * 2.4f, r * 2.4f, Ice(.12f * e), 24);
    ImVec2 hex[6], inner[6];
    for (int k = 0; k < 6; ++k) {
        const float a = -Tau / 4 + Tau * static_cast<float>(k) / 6;
        hex[k] = {c.x + std::cos(a) * r, c.y + std::sin(a) * r}; inner[k] = {c.x + std::cos(a) * r * .7f, c.y + std::sin(a) * r * .7f};
    }
    Polygon(d, hex, 6, c.y - r, c.y + r, Ink600(.9f * e), Ink900(.92f * e));
    d->AddPolyline(hex, 6, Gold(.6f * e), ImDrawFlags_Closed, 1.1f);
    d->AddPolyline(inner, 6, Frost200(.16f * e), ImDrawFlags_Closed, 1.0f);
    const float pulse = .5f + .5f * std::sin(t * Tau / 3.2f); ImVec2 star[8]; Star(c, r * .5f, r * .17f, 0, star);
    Glow(d, c, r * .95f, r * .95f, Ice((.18f + .14f * pulse) * e), 16);
    Fan(d, c, star, 8, Frost100(.95f * e), Ice(.85f * e));
    const float a0 = t * Tau / 3.6f;
    for (int k = 0; k < 4; ++k) {
        d->PathClear(); d->PathArcTo(c, r * 1.38f, a0 - .35f * static_cast<float>(k + 1), a0 - .35f * static_cast<float>(k), 6);
        d->PathStroke(Ice(.7f * e * (1 - .25f * static_cast<float>(k))), 0, 1.2f);
    }
    const float p = std::fmod(t, 4.5f) / 1.6f;
    if (p < 1) d->AddCircle(c, r * (1.05f + .9f * EaseOut(p)), Ice(.35f * (1 - p) * e), 36, 1.0f);
}
}
void BindFonts(ImFont* title, ImFont* controls) { titleFont = title; controlFont = controls; prepared = false; sealScale = 0; }
bool Ready() {
    return titleFont && controlFont && titleFont->IsLoaded() && controlFont->IsLoaded() &&
        Glyphs(titleFont, UIConfigProtocol::Defaults[0]) && Glyphs(titleFont, UIConfigProtocol::Defaults[1]);
}
Layout CalculateLayout(int width, int height) {
    Layout result; result.width = width; result.height = height;
    if (width < 1024 || height < 720 || width > 3840 || height > 2160) return result;
    const float s = (std::min)(width / 1366.0f, height / 768.0f); result.scale = s;
    result.identity = {Pixel(64*s),Pixel(58*s),Pixel(700*s),Pixel(190*s)};
    const int widths[] = {300,176,144}; int x = Pixel(64*s);
    for (size_t i = 0; i < 3; ++i) {
        result.buttons[i] = {x,height-Pixel(120*s),Pixel(widths[i]*s),(std::max)(40,Pixel(56*s))};
        x += result.buttons[i].w + Pixel(16*s);
    }
    result.valid = x < width-24 && result.identity.x + result.identity.w < width-24 && result.buttons[0].y + result.buttons[0].h < height-40 &&
        result.identity.y + result.identity.h < result.buttons[0].y-24;
    return result;
}
bool Prepare(const Layout& layout, const UIConfigProtocol::LobbyText& content) {
    prepared = false;
    if (!layout.valid || !Ready()) return false;
    const float s = layout.scale, column = static_cast<float>(layout.identity.w) - 80 * s;
    struct Spec { ImFont* font; float size, minimum, tracking, width, slack; int lines; };
    const Spec specs[6] = {
        {titleFont, 46*s, 24, .07f, column, 0, 2}, {titleFont, 19*s, 14, .2f, column, 0, 2}, {controlFont, 15*s, 14, .05f, column, 0, 2},
        {controlFont, 16*s, 14, .24f, static_cast<float>(layout.buttons[0].w) - 84*s, .06f, 1},
        {controlFont, 16*s, 14, .24f, static_cast<float>(layout.buttons[1].w) - 36*s, .06f, 1},
        {controlFont, 16*s, 14, .24f, static_cast<float>(layout.buttons[2].w) - 36*s, .06f, 1}};
    auto fit = [&](size_t i, const std::string& value) {
        const auto& p = specs[i]; return Fit(fields[i], p.font, value, (std::max)(p.minimum, p.size), p.minimum, p.tracking, p.width, p.lines, p.slack);
    };
    auto warn = [&](size_t i) { if (!(warnings & (1u<<i))) { warnings |= 1u<<i; } };
    for (size_t i = 0; i < 6; ++i) if (!fit(i, content.text[i])) { warn(i); if (!fit(i, UIConfigProtocol::Defaults[i])) return false; }
    // The whole identity block must fit, not merely each independently wrapped field.
    if (!Stack(s, layout.identity.h)) {
        warn(6);
        for (size_t i = 0; i < 3; ++i) if (!fit(i, UIConfigProtocol::Defaults[i])) return false;
        if (!Stack(s, layout.identity.h)) return false;
    }
    std::string upper = fields[0].text;
    for (auto& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    announceReady = Fit(announce, titleFont, fields[1].text, 36*s, 20, .3f, layout.width * .86f, 1, 0) && !announce.glyphs.empty();
    if (!Fit(kicker, controlFont, upper, (std::max)(12.0f, 13*s), 12, .42f, layout.width * .8f, 1, .2f)) kicker = Field{};
    preparedWidth = layout.width; preparedHeight = layout.height; prepared = true;
    return true;
}
bool ControlsRevealed(unsigned generation) {
    return timeline.started && timeline.running && timeline.generation == generation && Intro() >= Cue::Reveal;
}
bool Veil(int width, int height, bool waiting, bool returningFromGameplay) {
    if (played && !returningFromGameplay) return false;
    const Layout L = CalculateLayout(width, height);
    if (!L.valid || !Ready()) return false;
    const double now = ImGui::GetTime();
    const int frame = ImGui::GetFrameCount();
    // A new run or phase has its own budget. Slow consecutive frames still count toward it.
    if (frame > veilAttemptFrame + 1 || waiting != veilWaiting) veilStart = now;
    veilAttemptFrame = frame; veilWaiting = waiting;
    if (!played) waited = waited || waiting;
    // Fail open: if the lobby never arrives, the native screen (and any native dialog on it) is uncovered again.
    const float alpha = 1 - Smooth(Phase(static_cast<float>(now - veilStart), waiting ? 20.0f : 3.0f, .6f));
    if (alpha <= 0) return false;
    veilFrame = frame;
    auto* d = ImGui::GetBackgroundDrawList(); white = ImGui::GetFontTexUvWhitePixel();
    const float W = static_cast<float>(width), H = static_cast<float>(height), t = static_cast<float>(std::fmod(now, 3600.0));
    d->AddRectFilled({0, 0}, {W, H}, Ink900(alpha));
    Letterbox(d, W, H, L.scale, 1, alpha);
    if (waiting || (!played && waited)) Waiting(d, W, H, L.scale, t, alpha);
    return true;
}
void Render(const Presentation& p) {
    const Layout& L = p.layout;
    if (!L.valid || !prepared || L.width != preparedWidth || L.height != preparedHeight || !Ready()) return;
    auto* d = ImGui::GetBackgroundDrawList();
    white = ImGui::GetFontTexUvWhitePixel(); lastFrame = ImGui::GetFrameCount();
    const float raw = (std::max)(ImGui::GetIO().DeltaTime, 0.0f), dt = (std::min)(raw, .1f), t = static_cast<float>(std::fmod(ImGui::GetTime(), 3600.0));
    if (!timeline.started || timeline.generation != p.generation) {
        timeline = Timeline{}; timeline.started = true; timeline.full = !played; timeline.generation = p.generation; played = true; effects = {};
    } else if (!timeline.running) {
        // Hold on the first frame until frame pacing settles after the state change.
        timeline.hold += (std::min)(raw, .5f); timeline.stable = raw < StableFrame ? timeline.stable + 1 : 0;
        const bool settled = timeline.full ? timeline.stable >= StableFrames && timeline.hold >= HoldMinimum : timeline.stable >= 4;
        timeline.running = !p.hold && (settled || timeline.hold >= HoldLimit);
    } else {
        // Any click or Space fast-forwards the intro; buttons stay inert until revealed.
        if (Intro() < Cue::End && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Space, false))) timeline.skipping = true;
        timeline.clock = (std::min)(60.0f, timeline.clock + (std::min)(dt, MaxStep) * (timeline.skipping ? SkipRate : 1.0f));
    }
    const float it = Intro(), s = L.scale, W = static_cast<float>(L.width), H = static_cast<float>(L.height);
    if (!timeline.running) { for (const auto& f : fields) Prewarm(d, f); Prewarm(d, kicker); Prewarm(d, announce); }
    calm += ((p.modal ? .35f : 1.0f) - calm) * (std::min)(1.0f, dt * 6);
    const auto& id = L.identity; const auto& b0 = L.buttons[0]; const auto& b2 = L.buttons[2];
    const Zones zones{{{{id.x - 24 * s, id.y - 12 * s, static_cast<float>(id.x + id.w), id.y + blockHeight + 16 * s},
        {b0.x - 12 * s, b0.y - 26 * s, b2.x + b2.w + 12 * s, b0.y + b0.h + 12 * s},
        {W - 380 * s, b0.y - 30 * s, W - 40 * s, b0.y + b0.h + 12 * s}}}, 28 * s};
    const float ambient = Smooth(Phase(it, Cue::AmbientIn, Cue::AmbientLen)) * calm, dawn = timeline.full ? Bell(Phase(it, Cue::CurtainOut + .3f, 1.8f)) : 0;
    Ambient(d, W, H, s, t, ambient, dawn, zones);
    Snow(d, W, H, s, t, ambient, false, zones);
    Identity(d, L, t, it);
    // Control deck rule above the action strip, with a periodic glint.
    const float deck = Smooth(Phase(it, Cue::Deck, .7f));
    if (deck > 0) {
        const float y = b0.y - 18 * s, x0 = static_cast<float>(b0.x), x1 = static_cast<float>(b2.x + b2.w) + 160 * s;
        Hairline(d, x0, x1, y, 1, Frost400(.26f * deck), Frost400(0));
        Hairline(d, x0, x0 + b0.w * .6f, y, 1, Gold(.45f * deck), Gold(0));
        d->AddRectFilled({x0, y - 3 * s}, {x0 + std::ceil(2 * s), y + 4 * s}, Gold(.7f * deck));
        const float glint = std::fmod(t + 2.0f, 7.0f) / 2.2f;
        if (glint < 1 && it > Cue::End) Glow(d, {x0 + (x1 - x0) * EaseInOut(glint), y + .5f}, 26 * s, 3 * s, GoldLight(.5f * Bell(glint)), 14);
    }
    for (size_t i = 0; i < 3; ++i) Button(d, L.buttons[i], i, p.states[i], effects[i], s, t, it, dt);
    Embers(d, L, t, Smooth(Phase(it, Cue::Deck, 1.0f)) * calm);
    Snow(d, W, H, s, t, ambient, true, zones);
    if (!timeline.full) return;
    // Letterbox bars retract once the curtain lifts.
    Letterbox(d, W, H, s, 1 - EaseInOut(Phase(it, Cue::BarsOut, Cue::BarsLen)), 1);
    const float curtain = 1 - Smooth(Phase(it, Cue::CurtainOut, Cue::CurtainLen));
    if (curtain > 0) d->AddRectFilled({0, 0}, {W, H}, Ink900(curtain));
    // The server-wait cue stays through the hold, then hands over to the announce.
    if (waited) Waiting(d, W, H, s, t, timeline.running ? 1 - Smooth(Phase(it, 0, .35f)) : 1);
    Announce(d, W, H, s, it);
}
void RenderWatermark(int width, int height) {
    if (width <= 0 || height <= 0) return;
    const int frame = ImGui::GetFrameCount(); const double now = ImGui::GetTime();
    if (veilFrame == frame) return;
    auto* d = ImGui::GetBackgroundDrawList(); white = ImGui::GetFontTexUvWhitePixel();
    // Follow the lobby intro when it presents this frame; otherwise fade in on its own.
    bool prewarm = false; float e = 1;
    if (lastFrame == frame) { prewarm = !timeline.running; e = timeline.running ? EaseOut(Phase(Intro(), Cue::Seal, .9f)) : 0; }
    else { if (frame - sealFrame > 30) sealSince = now; e = EaseOut(Phase(static_cast<float>(now - sealSince), .15f, .7f)); }
    sealFrame = frame;
    if (e <= 0 && !prewarm) return;
    const float W = static_cast<float>(width), H = static_cast<float>(height); const Layout L = CalculateLayout(width, height);
    const float s = L.valid ? L.scale : (std::max)(.6f, (std::min)(3.0f, (std::min)(W / 1366, H / 768)));
    const float cy = L.valid ? L.buttons[0].y + L.buttons[0].h * .5f : H - 92 * s, deckY = L.valid ? L.buttons[0].y - 18 * s : cy - 46 * s;
    ImFont* display = Ready() ? titleFont : ImGui::GetFont(); ImFont* text = Ready() ? controlFont : ImGui::GetFont();
    if (sealScale != s || sealFonts[0] != display || sealFonts[1] != text) {
        Build(sealKicker, text, "PROTECTED BY", (std::max)(10.0f, 10.5f * s), .34f, FLT_MAX, 1, 0);
        Build(sealBrand, display, "SYNAPTIX", (std::max)(14.0f, 19 * s), .24f, FLT_MAX, 1, 0);
        sealScale = s; sealFonts[0] = display; sealFonts[1] = text;
    }
    if (prewarm) { Prewarm(d, sealKicker); Prewarm(d, sealBrand); return; }
    const float t = static_cast<float>(std::fmod(now, 3600.0)), right = W - 64 * s, gap = 4 * s;
    const float block = (std::max)(sealKicker.widths[0], sealBrand.widths[0]), textLeft = right - block, r = 15 * s * (.85f + .15f * e);
    const float top = std::floor(cy - (sealKicker.size + gap + sealBrand.size) * .5f), slide = 12 * s * (1 - e);
    const ImVec2 ec{textLeft - 24 * s - r, cy};
    Glow(d, {(ec.x + right) * .5f, cy}, (right - ec.x) * .75f + 30 * s, 46 * s, Ink900(.42f * e), 28);
    // Hairline shares the control deck's baseline and draws in from the right edge.
    const float x0 = ec.x - r - 40 * s, reach = right - (right - x0) * EaseInOut(e);
    Hairline(d, reach, right, deckY, 1, Frost400(0), Frost400(.3f * e));
    Hairline(d, (std::max)(reach, right - 90 * s), right, deckY, 1, Gold(0), Gold(.5f * e));
    const float dr = 3 * s; const ImVec2 diamond[] = {{right, deckY - dr}, {right + dr, deckY + .5f}, {right, deckY + 1 + dr}, {right - dr, deckY + .5f}};
    d->AddConvexPolyFilled(diamond, 4, Gold(.85f * e));
    Emblem(d, ec, r, t, e);
    d->AddLine({textLeft - 11 * s, cy - 13 * s}, {textLeft - 11 * s, cy + 13 * s}, Gold(.3f * e));
    auto fade = [&](size_t, const Glyph&, ImVec2& at, float& a) { at.x += slide; a = e; return true; };
    const ImVec2 kickAt{std::floor(right - sealKicker.widths[0]), top}, brandAt{std::floor(right - sealBrand.widths[0]), top + sealKicker.size + gap};
    Emit(d, sealKicker, kickAt, {0, 1}, Ink900(.7f), fade, Plain);
    Emit(d, sealKicker, kickAt, {0, 0}, Frost400(.9f), fade, Plain);
    for (int k = 0; k < 6; ++k) {
        const float a = Tau * static_cast<float>(k) / 6;
        Emit(d, sealBrand, brandAt, {std::cos(a) * 2 * s, std::sin(a) * 2 * s}, Ink900(.12f), fade, Plain);
    }
    Emit(d, sealBrand, brandAt, {0, 1.5f * s}, Ink900(.7f), fade, Plain);
    Emit(d, sealBrand, brandAt, {0, 0}, Frost100(1), fade, Gradient(d, Frost100(1), TitleLow(1), sealBrand.size));
    const float sheen = Phase(std::fmod(t + 1.0f, 8.0f), 0, 1.2f);
    if (sheen > 0 && sheen < 1 && e >= 1) {
        const float band = brandAt.x - 40 * s + EaseInOut(sheen) * (sealBrand.widths[0] + 80 * s);
        Emit(d, sealBrand, brandAt, {0, 0}, GoldLight(1), Still, Sheen(d, band, 34 * s, .55f));
    }
}
} }
