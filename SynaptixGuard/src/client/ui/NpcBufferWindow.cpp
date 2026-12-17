#include "ui/NpcBufferWindow.h"
#include "ui/EtherAtlas.h"
#include "ui/EtherKit.h"
#include "ui/NativeIconProvider.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace UI {
namespace NpcBufferWindow {

namespace {

ImFont* g_displayFont = nullptr;
ImFont* g_bodyFont    = nullptr;

// Episode I Ether of Heaven faction & status tones (v1-ether-of-heaven.md)
constexpr Ether::Tone kBellato{227, 194, 122};  // #e3c27a
constexpr Ether::Tone kCora{169, 143, 212};     // #a98fd4
constexpr Ether::Tone kAccretia{217, 96, 108};  // #d9606c
constexpr Ether::Tone kOk{127, 214, 164};       // #7fd6a4
constexpr Ether::Tone kWarn{224, 178, 90};      // #e0b25a
constexpr Ether::Tone kErr{224, 122, 134};      // #e07a86
constexpr Ether::Tone kElevated{11, 18, 32};    // #0b1220

constexpr float kHeaderHeight       = 86.0f;
constexpr float kFooterHeight       = 58.0f;
constexpr float kRowHeight          = 64.0f;
constexpr float kRowGap             = 6.0f;
constexpr float kChamfer            = 10.0f;
constexpr float kTooltipWidth       = 324.0f;
constexpr float kCurrencyIconSize   = 14.0f;
constexpr float kMinBottomHudMargin = 116.0f;
constexpr uint64_t kClickThrottleMs = 350;

Ether::Tone RaceTone(uint8_t race) {
    if (race == 0) return kBellato;
    if (race == 1) return kCora;
    if (race == 2) return kAccretia;
    return Ether::Ice;
}

ImFont* ResolveDisplayFont() {
    if (g_displayFont) return g_displayFont;
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts && io.Fonts->Fonts.Size > 1 && io.Fonts->Fonts[1]) return io.Fonts->Fonts[1];
    if (io.Fonts && io.Fonts->Fonts.Size > 0 && io.Fonts->Fonts[0]) return io.Fonts->Fonts[0];
    return ImGui::GetFont();
}

ImFont* ResolveBodyFont() {
    if (g_bodyFont) return g_bodyFont;
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts && io.Fonts->Fonts.Size > 0 && io.Fonts->Fonts[0]) return io.Fonts->Fonts[0];
    return ImGui::GetFont();
}

void DrawChamferedFill(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float chamfer,
                       ImU32 topCol, ImU32 botCol) {
    if (!dl || p1.x <= p0.x || p1.y <= p0.y) return;
    const float c = (std::min)(chamfer, (std::min)(p1.x - p0.x, p1.y - p0.y) * 0.35f);
    const ImVec2 pts[8] = {
        {p0.x + c, p0.y},
        {p1.x - c, p0.y},
        {p1.x,     p0.y + c},
        {p1.x,     p1.y - c},
        {p1.x - c, p1.y},
        {p0.x + c, p1.y},
        {p0.x,     p1.y - c},
        {p0.x,     p0.y + c},
    };
    Ether::Polygon(dl, pts, 8, p0.y, p1.y, topCol, botCol);
}

void DrawSpinningEtherStar(ImDrawList* dl, ImVec2 center, float radius, float clockSec, Ether::Tone accent) {
    // Canonical 44-second ceremonial Ether Crest rotation (brand-emblems.md)
    const float angle = (clockSec / 44.0f) * Ether::Tau;
    const float breathe = 1.0f + 0.03f * std::sin((clockSec / 9.0f) * Ether::Tau);
    const float outer = radius * breathe;
    const float inner = outer * 0.36f;

    ImVec2 star[8];
    Ether::Star(center, outer, inner, angle, star);
    dl->AddCircle(center, radius * 1.18f, accent(0.32f), 20, 1.0f);
    Ether::Fan(dl, center, star, 8, Ether::GoldHigh(0.95f), Ether::Gold(0.36f));
    dl->AddPolyline(star, 8, Ether::GoldHigh(0.75f), ImDrawFlags_Closed, 1.0f);
    dl->AddCircleFilled(center, (std::max)(1.6f, radius * 0.24f), Ether::Frost100(0.92f), 12);
}

void DrawFallbackBuffGlyph(ImDrawList* dl, ImFont* font, ImVec2 iconMin, ImVec2 iconMax,
                           uint8_t effectCode, Ether::Tone accent) {
    if (!dl || iconMax.x <= iconMin.x || iconMax.y <= iconMin.y) return;
    const ImVec2 center{(iconMin.x + iconMax.x) * 0.5f, (iconMin.y + iconMax.y) * 0.5f};
    const float r = (std::min)(iconMax.x - iconMin.x, iconMax.y - iconMin.y) * 0.44f;

    ImVec2 star[8];
    Ether::Star(center, r, r * 0.38f, 0.0f, star);
    Ether::Fan(dl, center, star, 8, accent(0.34f), accent(0.10f));
    dl->AddPolyline(star, 8, accent(0.68f), ImDrawFlags_Closed, 1.0f);

    const char* glyph = "B";
    if (effectCode == NpcBufferProtocol::EffectCodeForce) {
        glyph = "F";
    } else if (effectCode == NpcBufferProtocol::EffectCodeSkill) {
        glyph = "S";
    } else if (effectCode == NpcBufferProtocol::EffectCodeClassSkill) {
        glyph = "C";
    }
    if (font) {
        const float fontSize = (std::clamp)(r * 1.15f, 9.5f, 13.0f);
        const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, glyph);
        dl->AddText(font, fontSize,
                    {std::floor(center.x - ts.x * 0.5f + 0.5f),
                     std::floor(center.y - ts.y * 0.5f + 0.5f)},
                    Ether::Frost100(0.94f), glyph);
    }
}

void DrawBuffIconSocket(ImDrawList* dl, ImFont* bodyFont,
                        ImVec2 socketMin, ImVec2 socketMax,
                        const BuffRow& row,
                        EtherAtlas::SocketState socketState,
                        Ether::Tone faction,
                        bool dimmed) {
    const ImU32 socketTint = dimmed ? IM_COL32(180, 185, 195, 190) : IM_COL32_WHITE;
    EtherAtlas::DrawAtlasSocket(dl, socketMin, socketMax, socketState, socketTint);

    ImVec2 iconMin{}, iconMax{};
    EtherAtlas::ComputeSocketIconRect(socketMin, socketMax, iconMin, iconMax);

    const NativeIconProvider::ResolvedIcon icon =
        NativeIconProvider::ResolveSkillForceIcon(row.effectCode, row.effectIndex);
    const ImU32 iconTint = dimmed ? IM_COL32(175, 182, 194, 170) : IM_COL32_WHITE;
    if (!NativeIconProvider::DrawResolvedIcon(dl, iconMin, iconMax, icon, iconTint)) {
        DrawFallbackBuffGlyph(dl, bodyFont, iconMin, iconMax, row.effectCode, faction);
    }
}

std::string FormatWithCommas(uint32_t value) {
    char raw[32];
    std::snprintf(raw, sizeof(raw), "%u", value);
    std::string digits(raw);
    std::string out;
    out.reserve(digits.size() + digits.size() / 3);
    const size_t len = digits.size();
    for (size_t i = 0; i < len; ++i) {
        if (i > 0 && ((len - i) % 3) == 0) out.push_back(',');
        out.push_back(digits[i]);
    }
    return out;
}

std::string FormatRaceMask(uint8_t raceMask) {
    if (raceMask == 0 || (raceMask & NpcBufferProtocol::RaceBitAll) == NpcBufferProtocol::RaceBitAll) {
        return "All Races";
    }
    std::string out;
    auto append = [&](const char* name) {
        if (!out.empty()) out.append(" / ");
        out.append(name);
    };
    if (raceMask & NpcBufferProtocol::RaceBitBellato)  append("Bellato");
    if (raceMask & NpcBufferProtocol::RaceBitCora)     append("Cora");
    if (raceMask & NpcBufferProtocol::RaceBitAccretia) append("Accretia");
    return out.empty() ? "Restricted" : out;
}

// Measures maximum ASCII digit width so tabular-nums alignment is exact even on proportional fonts.
float MeasureTabularDigitAdvance(ImFont* font, float fontSize) {
    if (!font) return fontSize * 0.55f;
    float maxW = 0.0f;
    char ch[2] = {'0', '\0'};
    for (char c = '0'; c <= '9'; ++c) {
        ch[0] = c;
        const float w = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, ch, ch + 1).x;
        if (w > maxW) maxW = w;
    }
    return (maxW > 0.0f) ? maxW : (fontSize * 0.55f);
}

float CalcTabularTextWidth(ImFont* font, float fontSize, const char* text) {
    if (!font || !text || !text[0]) return 0.0f;
    const float digitAdv = MeasureTabularDigitAdvance(font, fontSize);
    float total = 0.0f;
    const char* p = text;
    while (*p) {
        if (*p >= '0' && *p <= '9') {
            total += digitAdv;
            ++p;
        } else {
            const char* runStart = p;
            while (*p && (*p < '0' || *p > '9')) ++p;
            total += font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, runStart, p).x;
        }
    }
    return total;
}

void DrawTabularText(ImDrawList* dl, ImFont* font, float fontSize,
                     ImVec2 pos, ImU32 col, const char* text) {
    if (!dl || !font || !text || !text[0]) return;
    const float digitAdv = MeasureTabularDigitAdvance(font, fontSize);
    float x = std::floor(pos.x + 0.5f);
    const float y = std::floor(pos.y + 0.5f);
    const char* p = text;
    while (*p) {
        if (*p >= '0' && *p <= '9') {
            const float glyphW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, p, p + 1).x;
            const float offset = (digitAdv - glyphW) * 0.5f;
            dl->AddText(font, fontSize, {x + offset, y}, col, p, p + 1);
            x += digitAdv;
            ++p;
        } else {
            const char* runStart = p;
            while (*p && (*p < '0' || *p > '9')) ++p;
            dl->AddText(font, fontSize, {x, y}, col, runStart, p);
            x += font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, runStart, p).x;
        }
    }
}

std::string TruncateTextToWidth(ImFont* font, float fontSize, const std::string& text, float maxWidth) {
    if (!font || text.empty() || maxWidth <= 8.0f) return std::string();
    if (font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str()).x <= maxWidth) {
        return text;
    }
    constexpr const char* kEllipsis = "...";
    const float ellW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, kEllipsis).x;
    if (ellW >= maxWidth) return std::string();

    size_t lo = 0;
    size_t hi = text.size();
    while (lo < hi) {
        const size_t mid = lo + (hi - lo + 1) / 2;
        const float w = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str(), text.c_str() + mid).x;
        if (w + ellW <= maxWidth) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    while (lo > 0 && (text[lo - 1] == ' ' || text[lo - 1] == '\t')) --lo;
    return text.substr(0, lo) + kEllipsis;
}

std::string FlattenSingleLine(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    bool prevSpace = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '\r') continue;
        if (ch == '\n') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            if (!out.empty()) out.append("| ");
            prevSpace = true;
            continue;
        }
        if (ch == ' ' || ch == '\t') {
            if (!prevSpace && !out.empty()) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        out.push_back(ch);
        prevSpace = false;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '|')) out.pop_back();
    return out;
}

ImU32 CurrencyIconTint(NpcBufferProtocol::Currency currency, Ether::Tone faction) {
    if (currency == NpcBufferProtocol::Currency::Race) {
        // Subtle faction-tinted silver-gold so racial currency is visually distinct from pure Gold.
        return Ether::Mix(IM_COL32_WHITE, faction(1.0f), 0.35f);
    }
    return IM_COL32_WHITE;
}

float MeasurePillWidth(ImFont* font, float fontSize, const char* text, bool hasIcon) {
    const float padX = 8.0f;
    const float iconSpan = hasIcon ? (13.0f + 5.0f) : 0.0f;
    const float textW = font ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text).x : 0.0f;
    return textW + iconSpan + padX * 2.0f;
}

void DrawPill(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos,
              const char* text, ImU32 bgCol, ImU32 borderCol, ImU32 textCol,
              bool hasIcon, EtherAtlas::AtlasRegion iconRegion, ImU32 iconTint,
              float& outWidth) {
    const float padX = 8.0f;
    const float h = fontSize + 6.0f;
    const float w = MeasurePillWidth(font, fontSize, text, hasIcon);
    const ImVec2 p1{pos.x + w, pos.y + h};
    dl->AddRectFilled(pos, p1, bgCol, 2.0f);
    dl->AddRect(pos, p1, borderCol, 2.0f, 0, 1.0f);

    float textX = pos.x + padX;
    if (hasIcon) {
        const float iconSz = 13.0f;
        const float iconY = pos.y + (h - iconSz) * 0.5f;
        EtherAtlas::DrawAtlasSprite(dl, {textX, iconY}, {textX + iconSz, iconY + iconSz},
                                    iconRegion, iconTint);
        textX += iconSz + 5.0f;
    }
    if (font) {
        dl->AddText(font, fontSize, {textX, pos.y + 3.0f}, textCol, text);
    }
    outWidth = w;
}

} // namespace

void BindFonts(ImFont* displayFont, ImFont* bodyFont) {
    g_displayFont = displayFont;
    g_bodyFont    = bodyFont;
}

std::string FormatDuration(uint16_t seconds) {
    char buf[32];
    if (seconds == 0) {
        return "--";
    }
    const unsigned mins = seconds / 60u;
    const unsigned secs = seconds % 60u;
    if (mins > 0) {
        std::snprintf(buf, sizeof(buf), "%um %02us", mins, secs);
    } else {
        std::snprintf(buf, sizeof(buf), "%us", secs);
    }
    return std::string(buf);
}

std::string FormatCost(uint32_t cost, NpcBufferProtocol::Currency currency, uint8_t playerRace) {
    if (cost == 0 || currency == NpcBufferProtocol::Currency::Free) {
        return "Free";
    }
    std::string out = FormatWithCommas(cost);
    out.push_back(' ');
    out.append(NpcBufferProtocol::CurrencyLabel(currency, playerRace));
    return out;
}

const char* EffectKindLabel(uint8_t effectCode) {
    switch (effectCode) {
        case NpcBufferProtocol::EffectCodeSkill:      return "SKILL";
        case NpcBufferProtocol::EffectCodeForce:      return "FORCE";
        case NpcBufferProtocol::EffectCodeClassSkill: return "CLASS";
        default:                                      return "BUFF";
    }
}

const char* EffectKindDisplayLabel(uint8_t effectCode) {
    switch (effectCode) {
        case NpcBufferProtocol::EffectCodeSkill:      return "Skill";
        case NpcBufferProtocol::EffectCodeForce:      return "Force";
        case NpcBufferProtocol::EffectCodeClassSkill: return "Class Skill";
        default:                                      return "Enhancement";
    }
}

std::string EffectSummary(const BuffRow& row) {
    if (!row.description.empty()) {
        return row.description;
    }

    const char* kind = "Sanctuary";
    switch (row.effectCode) {
        case NpcBufferProtocol::EffectCodeForce:      kind = "Force"; break;
        case NpcBufferProtocol::EffectCodeSkill:      kind = "Combat Skill"; break;
        case NpcBufferProtocol::EffectCodeClassSkill: kind = "Class Skill"; break;
        default:                                      kind = "Sanctuary"; break;
    }

    char buf[160];
    if (row.durationSec > 0) {
        const std::string dur = FormatDuration(row.durationSec);
        std::snprintf(buf, sizeof(buf), "%s enhancement (Mastery Lv. %u) - active for %s.",
                      kind, static_cast<unsigned>(row.level), dur.c_str());
    } else {
        std::snprintf(buf, sizeof(buf), "%s enhancement (Mastery Lv. %u).",
                      kind, static_cast<unsigned>(row.level));
    }
    return std::string(buf);
}

bool CurrencyAtlasRegion(NpcBufferProtocol::Currency currency, EtherAtlas::AtlasRegion& outRegion) {
    switch (currency) {
        case NpcBufferProtocol::Currency::Gold:
        case NpcBufferProtocol::Currency::Race:
            outRegion = EtherAtlas::AtlasRegion::IconCurrencyGold;
            return true;
        case NpcBufferProtocol::Currency::PvpCash:
        case NpcBufferProtocol::Currency::CashUnsupported:
            outRegion = EtherAtlas::AtlasRegion::IconCurrencyCash;
            return true;
        case NpcBufferProtocol::Currency::Free:
        default:
            outRegion = EtherAtlas::AtlasRegion::IconCurrencyGold;
            return false;
    }
}

BuffTooltipSummary BuildBuffTooltipSummary(const BuffRow& row, const State& state) {
    BuffTooltipSummary out{};
    out.displayName = row.name.empty() ? "Enhancement" : row.name;
    out.kindLabel   = EffectKindDisplayLabel(row.effectCode);

    char lvBuf[16];
    std::snprintf(lvBuf, sizeof(lvBuf), "Lv. %u", static_cast<unsigned>(row.level));
    out.levelLabel = lvBuf;

    out.durationLabel = FormatDuration(row.durationSec);

    const bool charged = state.isCharged && row.cost > 0 &&
                         row.currency != NpcBufferProtocol::Currency::Free;
    const NpcBufferProtocol::Currency effCurrency = charged
        ? row.currency
        : NpcBufferProtocol::Currency::Free;
    const uint32_t effCost = charged ? row.cost : 0u;
    out.costLabel = FormatCost(effCost, effCurrency, state.playerRace);
    out.hasCurrencyIcon = CurrencyAtlasRegion(effCurrency, out.currencyIcon);
    out.effectDescription = EffectSummary(row);

    const uint8_t raceBit = NpcBufferProtocol::RaceToBit(state.playerRace);
    if (row.raceMask != 0 && raceBit != 0 && (row.raceMask & raceBit) == 0) {
        out.eligibility = EligibilityStatus::RaceRestricted;
        out.eligibilityLabel = "Race Restricted (" + FormatRaceMask(row.raceMask) + ")";
    } else if (state.isCharged && row.currency == NpcBufferProtocol::Currency::CashUnsupported) {
        out.eligibility = EligibilityStatus::CurrencyUnavailable;
        out.eligibilityLabel = "Cash Coin Unavailable";
    } else if (state.premiumRequired && !state.playerIsPremium) {
        out.eligibility = EligibilityStatus::PremiumRequired;
        out.eligibilityLabel = "Premium Required";
    } else {
        out.eligibility = EligibilityStatus::Eligible;
        out.eligibilityLabel = "Eligible";
    }

    return out;
}

float GetBottomHudSafeMargin(float workH) {
    if (!std::isfinite(workH) || workH <= 0.0f) {
        return kMinBottomHudMargin;
    }
    const float scaled = std::floor(workH * 0.11f + 0.5f);
    return (std::max)(kMinBottomHudMargin, scaled);
}

ImVec2 ComputeSafeViewportAnchor(float workPosX, float workPosY,
                                 float workW, float workH,
                                 float winW, float winH) {
    const float baseX = std::isfinite(workPosX) ? workPosX : 0.0f;
    const float baseY = std::isfinite(workPosY) ? workPosY : 0.0f;
    const float safeW = (std::isfinite(workW) && workW > 0.0f) ? workW : 1280.0f;
    const float safeH = (std::isfinite(workH) && workH > 0.0f) ? workH : 720.0f;
    const float clampedWinW = (std::isfinite(winW) && winW > 0.0f) ? winW : kDefaultWindowWidth;
    const float clampedWinH = (std::isfinite(winH) && winH > 0.0f) ? winH : kDefaultWindowHeight;

    constexpr float kOuterMargin = 16.0f;
    constexpr float kTopMargin   = 24.0f;
    constexpr float kGaugeWidth  = 270.0f; // CGUIGaugeExpWindow top-left (~260x90 + buffer)
    constexpr float kRadarWidth  = 204.0f; // CGUIRadarWindow top-right (~200x200 + buffer)

    const float chatWidth    = std::floor(safeW * 0.233f); // Native CGUIChatWindow width
    const float bottomMargin = GetBottomHudSafeMargin(safeH);

    // Safe horizontal band strictly clear of top-left gauges, bottom-left chat, and top-right radar.
    const float leftClearX     = (std::max)(chatWidth, kGaugeWidth) + kOuterMargin;
    const float rightClearMaxX = safeW - kRadarWidth - kOuterMargin - clampedWinW;

    // Slight center-right bias keeps character center clear while avoiding all four HUD zones.
    float localX = safeW * 0.58f - clampedWinW * 0.5f;
    if (leftClearX <= rightClearMaxX) {
        localX = (std::clamp)(localX, leftClearX, rightClearMaxX);
    } else {
        const float maxX = safeW - clampedWinW - kOuterMargin;
        if (maxX >= kOuterMargin) {
            localX = (std::clamp)(localX, kOuterMargin, maxX);
        } else {
            localX = (std::max)(0.0f, (safeW - clampedWinW) * 0.5f);
        }
    }

    // Safe vertical band strictly above bottom quickslot bar (>= 116px scaled).
    const float usableH = safeH - kTopMargin - bottomMargin;
    float localY = kTopMargin + (usableH - clampedWinH) * 0.48f;
    const float maxY = safeH - bottomMargin - clampedWinH;
    if (maxY >= kTopMargin) {
        localY = (std::clamp)(localY, kTopMargin, maxY);
    } else {
        const float fallbackMaxY = (std::max)(0.0f, safeH - clampedWinH);
        localY = (std::clamp)(localY, 0.0f, fallbackMaxY);
    }

    return ImVec2(
        std::floor(baseX + localX + 0.5f),
        std::floor(baseY + localY + 0.5f));
}

void RenderChromePreview(ImDrawList* dl, ImVec2 origin, ImVec2 size, const State& state) {
    if (!dl || size.x < 64.0f || size.y < 64.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    const ImVec2 p0 = origin;
    const ImVec2 p1{origin.x + size.x, origin.y + size.y};
    const Ether::Tone faction = RaceTone(state.playerRace);

    // 1. Recessed obsidian sanctuary backdrop (lightweight vector geometry, never rasterized bg)
    DrawChamferedFill(dl, p0, p1, kChamfer, Ether::Ink800(0.95f), Ether::Ink900(0.97f));
    Ether::Hairline(dl, p0.x + kChamfer + 6.0f, p1.x - kChamfer - 6.0f, p0.y + 1.5f, 1.0f,
                    Ether::Frost200(0.04f), Ether::Frost200(0.11f));

    // 2. Contiguous EtherAtlas chrome layer (batches into 1 single ImDrawCmd on GPU)
    const float sepY  = p0.y + kHeaderHeight;
    const float footY = p1.y - kFooterHeight;
    const ImVec2 crestCenter{p0.x + size.x * 0.5f, p0.y + 20.0f};

    EtherAtlas::DrawAtlasWindowFrame(dl, p0, p1, IM_COL32_WHITE, 0.85f);
    EtherAtlas::DrawAtlasHeaderCrest(dl, crestCenter, 26.0f, IM_COL32_WHITE);
    EtherAtlas::DrawAtlasDivider(dl, p0.x + 18.0f, p1.x - 18.0f, sepY, 14.0f, IM_COL32_WHITE);
    EtherAtlas::DrawAtlasDivider(dl, p0.x + 18.0f, p1.x - 18.0f, footY, 12.0f,
                                 IM_COL32(215, 226, 240, 210));

    // 3. Canonical spinning Ether Crest star inside open header ornament ring
    DrawSpinningEtherStar(dl, crestCenter, 7.8f, state.clockSec, faction);
}

void DrawBuffRowTooltip(ImDrawList* dl, const BuffRow& row, const State& state,
                        ImVec2 anchorPos, ImVec2 viewportPos, ImVec2 viewportSize) {
    if (!dl) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    ImFont* bodyFont = ResolveBodyFont();
    if (!bodyFont) return;

    const BuffTooltipSummary summary = BuildBuffTooltipSummary(row, state);
    const Ether::Tone faction = RaceTone(state.playerRace);

    const float tipW    = kTooltipWidth;
    const float padX    = 14.0f;
    const float padY    = 12.0f;
    const float contentW = tipW - padX * 2.0f;

    const ImVec2 descSize = bodyFont->CalcTextSizeA(
        12.5f, contentW, contentW, summary.effectDescription.c_str());

    const float headerH  = 42.0f; // 36x36 icon socket + breathing room
    const float divGap   = 12.0f;
    const float descH    = (std::max)(18.0f, descSize.y);
    const float kvRowH   = 19.0f;
    const float kvBlockH = kvRowH * 3.0f + 6.0f;
    const float tipH     = padY + headerH + divGap + descH + 14.0f + kvBlockH + padY;

    const float vpX = std::isfinite(viewportPos.x) ? viewportPos.x : 0.0f;
    const float vpY = std::isfinite(viewportPos.y) ? viewportPos.y : 0.0f;
    const float vpW = (std::isfinite(viewportSize.x) && viewportSize.x > 0.0f) ? viewportSize.x : 1280.0f;
    const float vpH = (std::isfinite(viewportSize.y) && viewportSize.y > 0.0f) ? viewportSize.y : 720.0f;
    const float bottomSafe = GetBottomHudSafeMargin(vpH);

    float tx = anchorPos.x + 18.0f;
    float ty = anchorPos.y + 14.0f;
    if (tx + tipW > vpX + vpW - 10.0f) {
        tx = anchorPos.x - tipW - 14.0f;
    }
    if (ty + tipH > vpY + vpH - bottomSafe) {
        ty = anchorPos.y - tipH - 12.0f;
    }
    tx = (std::clamp)(tx, vpX + 8.0f, (std::max)(vpX + 8.0f, vpX + vpW - tipW - 8.0f));
    ty = (std::clamp)(ty, vpY + 8.0f, (std::max)(vpY + 8.0f, vpY + vpH - tipH - 8.0f));

    const ImVec2 p0{std::floor(tx + 0.5f), std::floor(ty + 0.5f)};
    const ImVec2 p1{p0.x + tipW, p0.y + tipH};

    // 1. Deep obsidian tooltip surface + EtherAtlas 9-slice tooltip frame
    DrawChamferedFill(dl, p0, p1, 6.0f, Ether::Ink800(0.97f), Ether::Ink900(0.98f));
    const ImU32 frameTint = Ether::Mix(IM_COL32_WHITE, faction(1.0f), 0.20f);
    EtherAtlas::DrawAtlasTooltipFrame(dl, p0, p1, frameTint, 0.80f);

    // 2. Header: 36x36 native Skill/Force icon + Display Name + Kind badge + Lv. N
    const ImVec2 sockMin{p0.x + padX, p0.y + padY};
    const ImVec2 sockMax{sockMin.x + kBuffSocketSize, sockMin.y + kBuffSocketSize};
    const bool ineligible = (summary.eligibility != EligibilityStatus::Eligible);
    DrawBuffIconSocket(dl, bodyFont, sockMin, sockMax, row,
                       ineligible ? EtherAtlas::SocketState::Idle : EtherAtlas::SocketState::Ready,
                       faction, ineligible);

    const float titleX = sockMax.x + 10.0f;
    const float titleMaxW = (p1.x - padX) - titleX;
    const std::string titleClip = TruncateTextToWidth(bodyFont, 14.5f, summary.displayName, titleMaxW);
    dl->AddText(bodyFont, 14.5f, {titleX, sockMin.y + 1.0f}, Ether::Frost100(0.99f), titleClip.c_str());

    // Kind badge + Mastery Lv. N
    float subX = titleX;
    const float subY = sockMin.y + 20.0f;
    float pillW = 0.0f;
    DrawPill(dl, bodyFont, 10.5f, {subX, subY}, summary.kindLabel.c_str(),
             faction(0.18f), faction(0.48f), faction(0.98f),
             false, EtherAtlas::AtlasRegion::IconCurrencyGold, IM_COL32_WHITE, pillW);
    subX += pillW + 8.0f;
    DrawTabularText(dl, bodyFont, 12.0f, {subX, subY + 2.0f},
                    Ether::GoldHigh(0.96f), summary.levelLabel.c_str());

    // 3. Ornamental divider
    const float divY = p0.y + padY + headerH + 4.0f;
    EtherAtlas::DrawAtlasDivider(dl, p0.x + padX, p1.x - padX, divY, 10.0f,
                                 IM_COL32(225, 232, 245, 225));

    // 4. Stat / effect breakdown description
    const float descY = divY + 8.0f;
    dl->AddText(bodyFont, 12.5f, {p0.x + padX, descY}, Ether::Frost200(0.94f),
                summary.effectDescription.c_str(), nullptr, contentW);

    // 5. Hairline + structured tabular-nums metadata rows
    const float kvSepY = descY + descH + 8.0f;
    Ether::Hairline(dl, p0.x + padX, p1.x - padX, kvSepY, 1.0f,
                    Ether::Frost200(0.14f), Ether::Frost200(0.14f));

    float rowY = kvSepY + 7.0f;
    const float rightX = p1.x - padX;

    // Row A: Duration
    dl->AddText(bodyFont, 11.0f, {p0.x + padX, rowY + 1.5f}, Ether::Frost400(0.90f), "DURATION");
    const float durW = CalcTabularTextWidth(bodyFont, 12.5f, summary.durationLabel.c_str());
    DrawTabularText(dl, bodyFont, 12.5f, {rightX - durW, rowY},
                    Ether::Ice(0.96f), summary.durationLabel.c_str());
    rowY += kvRowH;

    // Row B: Cost + Currency icon
    dl->AddText(bodyFont, 11.0f, {p0.x + padX, rowY + 1.5f}, Ether::Frost400(0.90f), "COST");
    const bool isFree = (summary.costLabel == "Free");
    const float costW = CalcTabularTextWidth(bodyFont, 12.5f, summary.costLabel.c_str());
    const float costX = rightX - costW;
    if (summary.hasCurrencyIcon) {
        const float ix = costX - kCurrencyIconSize - 5.0f;
        const float iy = rowY + 0.5f;
        EtherAtlas::DrawAtlasSprite(dl, {ix, iy}, {ix + kCurrencyIconSize, iy + kCurrencyIconSize},
                                    summary.currencyIcon,
                                    CurrencyIconTint(state.isCharged ? row.currency : NpcBufferProtocol::Currency::Free, faction));
    }
    DrawTabularText(dl, bodyFont, 12.5f, {costX, rowY},
                    isFree ? kOk(0.96f) : Ether::GoldHigh(0.96f), summary.costLabel.c_str());
    rowY += kvRowH;

    // Row C: Eligibility / Premium / Race status
    dl->AddText(bodyFont, 11.0f, {p0.x + padX, rowY + 1.5f}, Ether::Frost400(0.90f), "STATUS");
    ImU32 statusCol = kOk(0.96f);
    if (summary.eligibility == EligibilityStatus::PremiumRequired) {
        statusCol = kWarn(0.96f);
    } else if (summary.eligibility == EligibilityStatus::RaceRestricted ||
               summary.eligibility == EligibilityStatus::CurrencyUnavailable) {
        statusCol = kErr(0.96f);
    }
    const float stW = bodyFont->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, summary.eligibilityLabel.c_str()).x;
    dl->AddText(bodyFont, 12.0f, {rightX - stW, rowY + 0.5f}, statusCol, summary.eligibilityLabel.c_str());
}

void Render(State& state, const Actions& actions, float dtSec, uint64_t nowMs) {
    if (!state.open) return;

    state.clockSec += (dtSec > 0.0f && dtSec < 0.25f) ? dtSec : 0.016f;
    if (state.noticeTone != NoticeTone::None && state.noticeExpire > 0.0f &&
        state.clockSec >= state.noticeExpire) {
        state.noticeTone = NoticeTone::None;
        state.noticeText.clear();
    }

    ImGuiIO& io = ImGui::GetIO();
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    ImFont* displayFont = ResolveDisplayFont();
    ImFont* bodyFont    = ResolveBodyFont();

    ImVec2 workPos{0.0f, 0.0f};
    ImVec2 workSize = io.DisplaySize;
    if (const ImGuiViewport* vp = ImGui::GetMainViewport()) {
        if (vp->WorkSize.x > 0.0f && vp->WorkSize.y > 0.0f) {
            workPos  = vp->WorkPos;
            workSize = vp->WorkSize;
        }
    }
    if (workSize.x <= 0.0f) workSize.x = 1280.0f;
    if (workSize.y <= 0.0f) workSize.y = 720.0f;

    const float bottomSafe = GetBottomHudSafeMargin(workSize.y);
    const float winW = (std::min)(kDefaultWindowWidth, (std::max)(340.0f, workSize.x - 32.0f));
    const float winH = (std::min)(kDefaultWindowHeight, (std::max)(280.0f, workSize.y - bottomSafe - 24.0f));

    const bool viewportChanged =
        !state.anchorApplied ||
        std::fabs(workSize.x - state.lastWorkW) > 1.0f ||
        std::fabs(workSize.y - state.lastWorkH) > 1.0f;

    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    if (viewportChanged) {
        const ImVec2 safeAnchor = ComputeSafeViewportAnchor(
            workPos.x, workPos.y, workSize.x, workSize.y, winW, winH);
        ImGui::SetNextWindowPos(safeAnchor, ImGuiCond_Always);
        state.anchorApplied = true;
        state.lastWorkW     = workSize.x;
        state.lastWorkH     = workSize.y;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 2.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    const ImGuiWindowFlags winFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    bool wantClose = false;
    int hoveredRowIdx = -1;

    if (ImGui::Begin("##SynaptixNpcBuffer", &state.open, winFlags)) {
        const ImVec2 winPos  = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const Ether::Tone faction = RaceTone(state.playerRace);

        // 1. Ether of Heaven 9-slice chrome backdrop + header crest + ornamental dividers
        RenderChromePreview(dl, winPos, winSize, state);

        // 2. Centered cathedral title & status badges
        const char* titleText = "SANCTUARY BUFFER";
        const ImVec2 titleTs = displayFont->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, titleText);
        dl->AddText(displayFont, 17.0f,
                    {std::floor(winPos.x + (winSize.x - titleTs.x) * 0.5f + 0.5f), winPos.y + 34.0f},
                    Ether::Frost100(0.98f), titleText);

        // Centered header pills
        const char* raceLbl = NpcBufferProtocol::RaceLabel(state.playerRace);
        const char* modeLbl = state.isCharged
            ? NpcBufferProtocol::CurrencyLabel(state.currency, state.playerRace)
            : "Free Service";
        EtherAtlas::AtlasRegion modeIcon = EtherAtlas::AtlasRegion::IconCurrencyGold;
        const bool showModeIcon = state.isCharged && CurrencyAtlasRegion(state.currency, modeIcon);

        const float pillGap = 6.0f;
        float totalPillsW = MeasurePillWidth(bodyFont, 11.0f, raceLbl, false) +
                            pillGap + MeasurePillWidth(bodyFont, 11.0f, modeLbl, showModeIcon);
        const char* premLbl = state.playerIsPremium ? "Premium Active" : "Premium Only";
        if (state.premiumRequired) {
            totalPillsW += pillGap + MeasurePillWidth(bodyFont, 11.0f, premLbl, false);
        }
        if (state.gmTestMode) {
            totalPillsW += pillGap + MeasurePillWidth(bodyFont, 11.0f, "Test Mode", false);
        }

        float badgeX = std::floor(winPos.x + (winSize.x - totalPillsW) * 0.5f + 0.5f);
        const float badgeY = winPos.y + 57.0f;
        float w = 0.0f;

        DrawPill(dl, bodyFont, 11.0f, {badgeX, badgeY}, raceLbl,
                 faction(0.16f), faction(0.45f), faction(0.95f),
                 false, EtherAtlas::AtlasRegion::IconCurrencyGold, IM_COL32_WHITE, w);
        badgeX += w + pillGap;

        DrawPill(dl, bodyFont, 11.0f, {badgeX, badgeY}, modeLbl,
                 Ether::Ink600(0.86f), Ether::Gold(0.40f), Ether::GoldHigh(0.95f),
                 showModeIcon, modeIcon, CurrencyIconTint(state.currency, faction), w);
        badgeX += w + pillGap;

        if (state.premiumRequired) {
            const Ether::Tone pTone = state.playerIsPremium ? kOk : kWarn;
            DrawPill(dl, bodyFont, 11.0f, {badgeX, badgeY}, premLbl,
                     pTone(0.14f), pTone(0.42f), pTone(0.95f),
                     false, EtherAtlas::AtlasRegion::IconCurrencyGold, IM_COL32_WHITE, w);
            badgeX += w + pillGap;
        }
        if (state.gmTestMode) {
            DrawPill(dl, bodyFont, 11.0f, {badgeX, badgeY}, "Test Mode",
                     Ether::Violet(0.16f), Ether::Violet(0.45f), Ether::Violet(0.95f),
                     false, EtherAtlas::AtlasRegion::IconCurrencyGold, IM_COL32_WHITE, w);
        }

        // Top-right close button [X]
        const ImVec2 closePos{winPos.x + winSize.x - 40.0f, winPos.y + 14.0f};
        const ImVec2 closeSize{24.0f, 24.0f};
        ImGui::SetCursorScreenPos(closePos);
        if (ImGui::InvisibleButton("##CloseBtn", closeSize)) {
            wantClose = true;
        }
        const bool closeHover = ImGui::IsItemHovered();
        dl->AddRectFilled(closePos, {closePos.x + closeSize.x, closePos.y + closeSize.y},
                          closeHover ? kErr(0.24f) : Ether::Ink600(0.68f), 2.0f);
        dl->AddRect(closePos, {closePos.x + closeSize.x, closePos.y + closeSize.y},
                    closeHover ? kErr(0.70f) : Ether::Frost200(0.22f), 2.0f, 0, 1.0f);
        const ImVec2 cx{closePos.x + closeSize.x * 0.5f, closePos.y + closeSize.y * 0.5f};
        const ImU32 xCol = closeHover ? Ether::Frost100(1.0f) : Ether::Frost400(0.90f);
        dl->AddLine({cx.x - 4.5f, cx.y - 4.5f}, {cx.x + 4.5f, cx.y + 4.5f}, xCol, 1.4f);
        dl->AddLine({cx.x + 4.5f, cx.y - 4.5f}, {cx.x - 4.5f, cx.y + 4.5f}, xCol, 1.4f);

        // 3. Scrollable Buff List region
        const float listPadX   = 16.0f;
        const float listTop    = winPos.y + kHeaderHeight + 10.0f;
        const float listHeight = (std::max)(60.0f, winSize.y - kHeaderHeight - kFooterHeight - 20.0f);
        ImGui::SetCursorScreenPos({winPos.x + listPadX, listTop});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.02f, 0.04f, 0.07f, 0.42f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.85f, 0.69f, 0.40f, 0.36f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.94f, 0.84f, 0.63f, 0.60f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.94f, 0.84f, 0.63f, 0.82f));

        if (ImGui::BeginChild("##BuffCatalogList", ImVec2(winSize.x - listPadX * 2.0f, listHeight), false)) {
            ImDrawList* rdl = ImGui::GetWindowDrawList();
            const float availW = ImGui::GetContentRegionAvail().x;
            const bool listHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            const ImVec2 listClipMin = ImGui::GetWindowPos();
            const ImVec2 listClipMax{listClipMin.x + ImGui::GetWindowWidth(),
                                     listClipMin.y + ImGui::GetWindowHeight()};

            if (state.loading && state.rows.empty()) {
                const char* msg = "Synchronizing sanctuary enhancements...";
                const ImVec2 ts = bodyFont->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, msg);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                rdl->AddText(bodyFont, 13.5f,
                             {p.x + (availW - ts.x) * 0.5f, p.y + listHeight * 0.36f},
                             Ether::Frost400(0.90f), msg);
            } else if (state.rows.empty()) {
                const char* msg = "No enhancements are available for your race.";
                const ImVec2 ts = bodyFont->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, msg);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                rdl->AddText(bodyFont, 13.5f,
                             {p.x + (availW - ts.x) * 0.5f, p.y + listHeight * 0.36f},
                             Ether::Frost400(0.85f), msg);
            } else {
                for (size_t i = 0; i < state.rows.size(); ++i) {
                    const BuffRow& row = state.rows[i];
                    ImGui::PushID(static_cast<int>(i));

                    const ImVec2 rowMin = ImGui::GetCursorScreenPos();
                    const ImVec2 rowMax{rowMin.x + availW, rowMin.y + kRowHeight};

                    const bool visibleHovered =
                        listHovered &&
                        ImGui::IsMouseHoveringRect(
                            {(std::max)(rowMin.x, listClipMin.x), (std::max)(rowMin.y, listClipMin.y)},
                            {(std::min)(rowMax.x, listClipMax.x), (std::min)(rowMax.y, listClipMax.y)});
                    if (visibleHovered) {
                        hoveredRowIdx = static_cast<int>(i);
                    }

                    const bool blockedCash = (state.isCharged &&
                        row.currency == NpcBufferProtocol::Currency::CashUnsupported);
                    const bool premBlocked = (state.premiumRequired && !state.playerIsPremium);
                    const bool dimmedRow   = blockedCash;

                    // Row card backdrop (three-tier depth + top-edge inner highlight)
                    const ImU32 cardBg = visibleHovered ? Ether::Ink600(0.84f) : kElevated(0.84f);
                    const ImU32 cardBorder = visibleHovered ? Ether::Gold(0.48f) : Ether::Frost200(0.14f);
                    rdl->AddRectFilled(rowMin, rowMax, cardBg, 2.0f);
                    Ether::Hairline(rdl, rowMin.x + 4.0f, rowMax.x - 4.0f, rowMin.y + 1.0f, 1.0f,
                                    Ether::Frost200(0.05f), Ether::Frost200(0.08f));
                    rdl->AddRect(rowMin, rowMax, cardBorder, 2.0f, 0, 1.0f);

                    // Left faction accent rail
                    rdl->AddRectFilled({rowMin.x, rowMin.y + 6.0f},
                                       {rowMin.x + 2.5f, rowMax.y - 6.0f},
                                       visibleHovered ? Ether::GoldHigh(0.94f) : faction(0.65f), 1.0f);

                    // Left-aligned 36x36 Ether socket with real native Skill/Force icon
                    const ImVec2 sockMin{rowMin.x + 12.0f, rowMin.y + (kRowHeight - kBuffSocketSize) * 0.5f};
                    const ImVec2 sockMax{sockMin.x + kBuffSocketSize, sockMin.y + kBuffSocketSize};
                    const EtherAtlas::SocketState sockState =
                        (visibleHovered && !dimmedRow) ? EtherAtlas::SocketState::Ready
                                                       : EtherAtlas::SocketState::Idle;
                    DrawBuffIconSocket(rdl, bodyFont, sockMin, sockMax, row, sockState, faction, dimmedRow);

                    // Right-side Purchase CTA geometry (compute first so columns never collide)
                    const float btnW = 86.0f;
                    const float btnH = 30.0f;
                    const ImVec2 btnMin{rowMax.x - btnW - 10.0f, rowMin.y + (kRowHeight - btnH) * 0.5f};
                    const ImVec2 btnMax{btnMin.x + btnW, btnMin.y + btnH};

                    // Right-aligned tabular-nums column (Duration + Cost with currency icon)
                    const float metaRightX = btnMin.x - 12.0f;
                    const std::string durStr = FormatDuration(row.durationSec);
                    const bool rowCharged = state.isCharged && row.cost > 0 &&
                                            row.currency != NpcBufferProtocol::Currency::Free;
                    const NpcBufferProtocol::Currency rowCurrency = rowCharged
                        ? row.currency
                        : NpcBufferProtocol::Currency::Free;
                    const std::string costStr = FormatCost(rowCharged ? row.cost : 0u, rowCurrency, state.playerRace);

                    EtherAtlas::AtlasRegion rowCurIcon = EtherAtlas::AtlasRegion::IconCurrencyGold;
                    const bool hasRowCurIcon = CurrencyAtlasRegion(rowCurrency, rowCurIcon);

                    const float durW  = CalcTabularTextWidth(bodyFont, 12.0f, durStr.c_str());
                    const float costW = CalcTabularTextWidth(bodyFont, 12.5f, costStr.c_str());
                    const float costTotalW = costW + (hasRowCurIcon ? (kCurrencyIconSize + 5.0f) : 0.0f);
                    const float metaColW = (std::max)(88.0f, (std::max)(durW, costTotalW));

                    // Top right: Duration (tabular-nums)
                    DrawTabularText(rdl, bodyFont, 12.0f,
                                    {metaRightX - durW, rowMin.y + 12.0f},
                                    Ether::Ice(0.94f), durStr.c_str());

                    // Bottom right: Cost + currency badge (tabular-nums)
                    const float costTextX = metaRightX - costW;
                    if (hasRowCurIcon) {
                        const float ix = costTextX - kCurrencyIconSize - 5.0f;
                        const float iy = rowMin.y + 35.0f;
                        EtherAtlas::DrawAtlasSprite(
                            rdl, {ix, iy}, {ix + kCurrencyIconSize, iy + kCurrencyIconSize},
                            rowCurIcon, CurrencyIconTint(rowCurrency, faction));
                    }
                    DrawTabularText(rdl, bodyFont, 12.5f,
                                    {costTextX, rowMin.y + 34.0f},
                                    rowCharged ? Ether::GoldHigh(0.95f) : kOk(0.95f),
                                    costStr.c_str());

                    // Middle info column: Name + Kind/Lv badge + single-line effect preview
                    const float infoX = sockMax.x + 10.0f;
                    const float infoMaxW = (std::max)(48.0f, (metaRightX - metaColW - 10.0f) - infoX);

                    char lvStr[16];
                    std::snprintf(lvStr, sizeof(lvStr), "Lv. %u", static_cast<unsigned>(row.level));
                    const float lvW = CalcTabularTextWidth(bodyFont, 11.5f, lvStr);
                    const char* kindShort = EffectKindLabel(row.effectCode);
                    const float kindW = bodyFont->CalcTextSizeA(9.5f, FLT_MAX, 0.0f, kindShort).x + 8.0f;

                    const float nameMaxW = (std::max)(40.0f, infoMaxW - lvW - kindW - 12.0f);
                    const std::string nameClip = TruncateTextToWidth(bodyFont, 14.5f, row.name, nameMaxW);
                    const float nameW = bodyFont->CalcTextSizeA(14.5f, FLT_MAX, 0.0f, nameClip.c_str()).x;
                    rdl->AddText(bodyFont, 14.5f, {infoX, rowMin.y + 10.0f},
                                 dimmedRow ? Ether::Frost400(0.75f) : Ether::Frost100(0.98f),
                                 nameClip.c_str());

                    // Level tag (tabular-nums) + subtle kind micro-tag
                    float tagX = infoX + nameW + 7.0f;
                    DrawTabularText(rdl, bodyFont, 11.5f, {tagX, rowMin.y + 12.5f},
                                    Ether::GoldHigh(0.92f), lvStr);
                    tagX += lvW + 6.0f;
                    if (tagX + kindW <= infoX + infoMaxW + 2.0f) {
                        const ImVec2 kp0{tagX, rowMin.y + 12.0f};
                        const ImVec2 kp1{tagX + kindW, rowMin.y + 25.5f};
                        rdl->AddRectFilled(kp0, kp1, faction(0.14f), 2.0f);
                        rdl->AddRect(kp0, kp1, faction(0.36f), 2.0f, 0, 1.0f);
                        rdl->AddText(bodyFont, 9.5f, {kp0.x + 4.0f, kp0.y + 2.0f},
                                     faction(0.92f), kindShort);
                    }

                    // Single-line stat/effect snippet (hover for full tooltip)
                    const std::string flatDesc = FlattenSingleLine(EffectSummary(row));
                    const std::string descClip = TruncateTextToWidth(bodyFont, 11.5f, flatDesc, infoMaxW);
                    rdl->AddText(bodyFont, 11.5f, {infoX, rowMin.y + 35.0f},
                                 premBlocked ? kWarn(0.84f) : Ether::Frost400(0.88f),
                                 descClip.c_str());

                    // Purchase CTA button
                    const bool throttled = (state.lastBuyKey == row.buffKey) &&
                                           (nowMs >= state.lastBuyMs) &&
                                           ((nowMs - state.lastBuyMs) < kClickThrottleMs);
                    const bool disabled = throttled || blockedCash;

                    ImGui::SetCursorScreenPos(btnMin);
                    if (ImGui::InvisibleButton("##BuyBtn", {btnW, btnH}) && !disabled) {
                        state.lastBuyMs  = nowMs;
                        state.lastBuyKey = row.buffKey;
                        if (actions.onPurchase) {
                            actions.onPurchase(row.buffKey, row.level);
                        }
                    }
                    const bool btnHover = !disabled && ImGui::IsItemHovered();
                    const bool btnDown  = !disabled && ImGui::IsItemActive();

                    const ImU32 btnBg = disabled
                        ? Ether::Ink800(0.62f)
                        : (btnDown ? Ether::Gold(0.42f)
                                   : (btnHover ? Ether::Gold(0.28f) : Ether::Gold(0.15f)));
                    const ImU32 btnBorder = disabled
                        ? Ether::Frost600(0.28f)
                        : (btnHover ? Ether::GoldHigh(0.94f) : Ether::Gold(0.60f));
                    const ImU32 btnText = disabled
                        ? Ether::Frost600(0.75f)
                        : (btnHover ? Ether::Frost100(1.0f) : Ether::GoldLight(0.96f));

                    rdl->AddRectFilled(btnMin, btnMax, btnBg, 2.0f);
                    rdl->AddRect(btnMin, btnMax, btnBorder, 2.0f, 0, 1.0f);

                    const char* cta = blockedCash ? "Unavailable" : (throttled ? "Applying..." : "Purchase");
                    const ImVec2 ctaTs = bodyFont->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, cta);
                    rdl->AddText(bodyFont, 12.5f,
                                 {btnMin.x + (btnW - ctaTs.x) * 0.5f, btnMin.y + (btnH - ctaTs.y) * 0.5f},
                                 btnText, cta);

                    // Advance cursor past row card + gap
                    ImGui::SetCursorScreenPos({rowMin.x, rowMax.y + kRowGap});
                    ImGui::Dummy(ImVec2(availW, 0.0f));
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(5);

        // 4. Footer: Status notice OR currency service summary + Refresh CTA
        const float footTop = winPos.y + winSize.y - kFooterHeight;
        const float btnY    = footTop + 15.0f;
        const float noticeMaxX = winPos.x + winSize.x - 118.0f;

        if (state.noticeTone != NoticeTone::None && !state.noticeText.empty()) {
            const Ether::Tone nt = (state.noticeTone == NoticeTone::Success)
                ? kOk
                : ((state.noticeTone == NoticeTone::Warning) ? kWarn : kErr);
            dl->AddRectFilled({winPos.x + 16.0f, footTop + 12.0f},
                              {noticeMaxX, footTop + 44.0f},
                              nt(0.12f), 2.0f);
            dl->AddRect({winPos.x + 16.0f, footTop + 12.0f},
                        {noticeMaxX, footTop + 44.0f},
                        nt(0.42f), 2.0f, 0, 1.0f);
            const std::string noticeClip = TruncateTextToWidth(
                bodyFont, 12.0f, state.noticeText, (std::max)(40.0f, noticeMaxX - (winPos.x + 32.0f)));
            dl->AddText(bodyFont, 12.0f, {winPos.x + 24.0f, footTop + 21.5f},
                        nt(0.96f), noticeClip.c_str());
        } else {
            float fx = winPos.x + 18.0f;
            if (showModeIcon) {
                const float iy = footTop + 21.0f;
                EtherAtlas::DrawAtlasSprite(dl, {fx, iy}, {fx + kCurrencyIconSize, iy + kCurrencyIconSize},
                                            modeIcon, CurrencyIconTint(state.currency, faction));
                fx += kCurrencyIconSize + 6.0f;
            }
            const char* hint = "Hover any enhancement for details. Press ESC to close.";
            const std::string hintClip = TruncateTextToWidth(
                bodyFont, 11.5f, hint, (std::max)(40.0f, noticeMaxX - fx - 6.0f));
            dl->AddText(bodyFont, 11.5f, {fx, footTop + 22.0f},
                        Ether::Frost400(0.88f), hintClip.c_str());
        }

        // Refresh secondary button
        const ImVec2 refPos{winPos.x + winSize.x - 106.0f, btnY};
        const ImVec2 refSize{90.0f, 28.0f};
        ImGui::SetCursorScreenPos(refPos);
        if (ImGui::InvisibleButton("##RefreshBtn", refSize)) {
            if (actions.onRefresh) actions.onRefresh();
        }
        const bool refHover = ImGui::IsItemHovered();
        dl->AddRectFilled(refPos, {refPos.x + refSize.x, refPos.y + refSize.y},
                          refHover ? Ether::Ink600(0.95f) : Ether::Ink800(0.86f), 2.0f);
        dl->AddRect(refPos, {refPos.x + refSize.x, refPos.y + refSize.y},
                    refHover ? Ether::Ice(0.62f) : Ether::Frost200(0.22f), 2.0f, 0, 1.0f);
        const char* refLbl = "Refresh";
        const ImVec2 refTs = bodyFont->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, refLbl);
        dl->AddText(bodyFont, 12.5f,
                    {refPos.x + (refSize.x - refTs.x) * 0.5f, refPos.y + (refSize.y - refTs.y) * 0.5f},
                    refHover ? Ether::Frost100(1.0f) : Ether::Frost200(0.90f), refLbl);
    }
    ImGui::End();

    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);

    // 5. Render rich Skill/Force hover tooltip on ForegroundDrawList (never clips or z-fights)
    if (hoveredRowIdx >= 0 && static_cast<size_t>(hoveredRowIdx) < state.rows.size()) {
        DrawBuffRowTooltip(ImGui::GetForegroundDrawList(),
                           state.rows[static_cast<size_t>(hoveredRowIdx)],
                           state,
                           io.MousePos,
                           workPos,
                           workSize);
    }

    if (wantClose || !state.open) {
        state.open = false;
        state.anchorApplied = false;
        if (actions.onClose) actions.onClose();
    }
}

} // namespace NpcBufferWindow
} // namespace UI
