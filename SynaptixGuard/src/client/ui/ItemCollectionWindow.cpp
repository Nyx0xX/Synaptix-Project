#include "ui/ItemCollectionWindow.h"
#include "ui/EtherKit.h"
#include "ui/EtherAtlas.h"
#include "ui/NativeIconProvider.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace UI {
namespace ItemCollectionWindow {

namespace {

ImFont* g_displayFont = nullptr;
ImFont* g_bodyFont    = nullptr;

// Episode I Ether of Heaven faction & semantic status tones
constexpr Ether::Tone kBellato{227, 194, 122};   // #e3c27a
constexpr Ether::Tone kCora{169, 143, 212};      // #a98fd4
constexpr Ether::Tone kAccretia{217, 96, 108};   // #d9606c
constexpr Ether::Tone kOk{127, 214, 164};        // #7fd6a4 (Emerald Ready / Registered)
constexpr Ether::Tone kWarn{224, 178, 90};       // #e0b25a
constexpr Ether::Tone kErr{224, 122, 134};       // #e07a86
constexpr Ether::Tone kElevated{11, 18, 32};     // #0b1220
constexpr Ether::Tone kSurface{13, 21, 36};      // #0d1524

// Canonical GradeVisuals 0..11 ARGB fallback (identical to Mods::GradeVisuals::GetGradeColor)
constexpr std::array<uint32_t, 12> kCanonicalGradeArgb = {
    0xFFC8D9FFu, // Grade 0  - Blue-Lavender (Default)
    0xFFFFFF80u, // Grade 1  - Bright Yellow
    0xFFBD91FFu, // Grade 2  - Light Purple
    0xFFFC9D07u, // Grade 3  - Golden Orange
    0xFF0099FFu, // Grade 4  - Sky Blue
    0xFFFFCCFFu, // Grade 5  - Pink/Lavender
    0xFF9AF0FCu, // Grade 6  - Cyan/Aqua
    0xFF66FF66u, // Grade 7  - Neon Green
    0xFF66FF66u, // Grade 8  - Neon Green
    0xFFECD0A6u, // Grade 9  - Gold/Wheat
    0xFFFF2400u, // Grade 10 - Infernal Crimson
    0xFF2E6BFFu  // Grade 11 - Mythic Electric Cobalt
};

struct EffectFilterOption {
    uint16_t    code;
    const char* label;
};

// All 36 known Item Collection stat effect codes (plus 0 = All Effects).
constexpr EffectFilterOption kEffectFilterOptions[] = {
    {0,  "All Effects"},
    {1,  "Max SP (%)"},
    {3,  "Accuracy"},
    {4,  "Dodge"},
    {6,  "Attack Power (%)"},
    {7,  "Defense Power (%)"},
    {16, "Max FP (%)"},
    {17, "HP Absorb (%)"},
    {18, "FP Absorb (%)"},
    {19, "Critical"},
    {27, "Critical Def"},
    {28, "Shield Block (%)"},
    {29, "All Elem Resist"},
    {30, "Max HP (%)"},
    {32, "Ignore Shield (%)"},
    {37, "Max SP (Flat)"},
    {40, "Attack Power (Flat)"},
    {41, "Defense Power (Flat)"},
    {43, "Max FP (Flat)"},
    {45, "HP Recovery"},
    {46, "Max HP (Flat)"},
    {47, "SP Absorb (%)"},
    {48, "HP on Attack"},
    {49, "FP on Attack"},
    {50, "SP on Attack"},
    {51, "Block Rate (%)"},
    {52, "SP Recovery"},
    {53, "FP Recovery"},
    {54, "HP Potion Recov (%)"},
    {55, "SP Potion Recov (%)"},
    {56, "FP Potion Recov (%)"},
    {57, "MAU Repair Discount (%)"},
    {58, "Item Drop Rate (%)"},
    {59, "EXP Gain (%)"},
    {60, "Mining Speed (%)"},
    {61, "Shop Buy Discount (%)"},
    {62, "Shop Sell Bonus (%)"},
};

constexpr float kWindowWidth  = 1040.0f;
constexpr float kWindowHeight = 680.0f;
constexpr float kHeaderHeight = 66.0f;
constexpr float kTabsHeight   = 34.0f;
constexpr float kFilterHeight = 36.0f;
constexpr float kFooterHeight = 44.0f;
constexpr float kChamfer      = 10.0f;
constexpr float kRowHeight    = 96.0f;
constexpr float kRowGap       = 6.0f;
constexpr float kListSocketSz = 44.0f;
constexpr float kListSocketGp = 8.0f;

// Canonical Grade 10 (Infernal) & Grade 11 (Mythic) forged dual-comet shimmer constants
// mirroring Mods::GradeVisuals & Mods::BorderGradeTooltip (pure math, 0 D3D9 deps).
constexpr uint8_t  kGradeInfernal          = 10u;
constexpr uint8_t  kGradeMythic            = 11u;
constexpr uint32_t kShimmerInfernalTrough  = 0xFF5C0004u;
constexpr uint32_t kShimmerInfernalMid     = 0xFFF00800u;
constexpr uint32_t kShimmerInfernalPeak    = 0xFFFF7A00u;
constexpr float    kShimmerInfernalPeriod  = 1500.0f;
constexpr uint32_t kShimmerMythicTrough    = 0xFF001470u;
constexpr uint32_t kShimmerMythicMid       = 0xFF0055FFu;
constexpr uint32_t kShimmerMythicPeak      = 0xFF88E8FFu;
constexpr float    kShimmerMythicPeriod    = 1350.0f;
constexpr float    kQuarterPi              = 0.78539816339744830962f;
constexpr float    kHalfPi                 = 1.57079632679489661923f;
constexpr float    kPi                     = 3.14159265358979323846f;
constexpr float    kThreeHalfPi            = 4.71238898038468985769f;
constexpr float    kTwoPi                  = 6.28318530717958647692f;

bool HasShimmerGrade(uint8_t grade) {
    return grade == kGradeInfernal || grade == kGradeMythic;
}

uint32_t LerpArgbRgb(uint32_t c0, uint32_t c1, float t) {
    t = Ether::Clamp01(t);
    const float r0 = static_cast<float>((c0 >> 16u) & 0xFFu);
    const float g0 = static_cast<float>((c0 >> 8u)  & 0xFFu);
    const float b0 = static_cast<float>( c0         & 0xFFu);
    const float r1 = static_cast<float>((c1 >> 16u) & 0xFFu);
    const float g1 = static_cast<float>((c1 >> 8u)  & 0xFFu);
    const float b1 = static_cast<float>( c1         & 0xFFu);
    const uint32_t r = static_cast<uint32_t>(r0 + (r1 - r0) * t + 0.5f);
    const uint32_t g = static_cast<uint32_t>(g0 + (g1 - g0) * t + 0.5f);
    const uint32_t b = static_cast<uint32_t>(b0 + (b1 - b0) * t + 0.5f);
    return 0xFF000000u | (r << 16u) | (g << 8u) | b;
}

ImU32 ArgbToImU32(uint32_t argb, float alpha = 1.0f) {
    const uint8_t a = static_cast<uint8_t>(static_cast<float>((argb >> 24u) & 0xFFu) * Ether::Clamp01(alpha) + 0.5f);
    const uint8_t r = static_cast<uint8_t>((argb >> 16u) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((argb >> 8u)  & 0xFFu);
    const uint8_t b = static_cast<uint8_t>( argb         & 0xFFu);
    return IM_COL32(r, g, b, a);
}

ImU32 EvaluateShimmerImU32(uint8_t grade, uint64_t nowMs, float phaseOffsetRad, float alpha = 1.0f) {
    uint32_t trough = 0u;
    uint32_t mid    = 0u;
    uint32_t peak   = 0u;
    float periodMs  = 0.0f;
    if (grade == kGradeInfernal) {
        trough   = kShimmerInfernalTrough;
        mid      = kShimmerInfernalMid;
        peak     = kShimmerInfernalPeak;
        periodMs = kShimmerInfernalPeriod;
    } else if (grade == kGradeMythic) {
        trough   = kShimmerMythicTrough;
        mid      = kShimmerMythicMid;
        peak     = kShimmerMythicPeak;
        periodMs = kShimmerMythicPeriod;
    } else {
        return GradeColorToImU32(grade, nullptr, alpha);
    }

    const uint64_t periodInt = static_cast<uint64_t>(periodMs);
    const float phaseMs = static_cast<float>(nowMs % periodInt);
    const float angle = (kTwoPi * phaseMs) / periodMs + phaseOffsetRad;
    const float wave = std::fabs(std::cos(angle));
    const float energy = wave * wave * wave * wave;
    const uint32_t argb = (energy < 0.55f)
        ? LerpArgbRgb(trough, mid, energy / 0.55f)
        : LerpArgbRgb(mid, peak, (energy - 0.55f) / 0.45f);
    return ArgbToImU32(argb, alpha);
}

// Pure ImDrawList forged shimmer border matching BorderGradeTooltip.cpp (0 UserCallbacks).
void DrawForgedGradeRim(ImDrawList* dl, ImVec2 p0, ImVec2 p1, uint8_t grade,
                        const std::array<uint32_t, 12>* customPalette,
                        uint64_t nowMs, bool includeInnerAura) {
    if (!dl || (p1.x - p0.x) < 6.0f || (p1.y - p0.y) < 6.0f) return;
    if (!HasShimmerGrade(grade)) {
        const ImU32 gCol = GradeColorToImU32(grade, customPalette, 0.72f);
        dl->AddRect(p0, p1, gCol, 2.0f, 0, 1.0f);
        return;
    }

    const ImU32 cTop = EvaluateShimmerImU32(grade, nowMs, 0.0f, 0.98f);
    const ImU32 cRgt = EvaluateShimmerImU32(grade, nowMs, kHalfPi, 0.98f);
    const ImU32 cBot = EvaluateShimmerImU32(grade, nowMs, kPi, 0.98f);
    const ImU32 cLft = EvaluateShimmerImU32(grade, nowMs, kThreeHalfPi, 0.98f);

    // 4-edge dual-comet gradient rim (1.5px crisp outer edge)
    const float t = 1.5f;
    Ether::Quad(dl, {p0.x, p0.y}, {p1.x, p0.y}, {p1.x, p0.y + t}, {p0.x, p0.y + t}, cTop, cRgt, cRgt, cTop);
    Ether::Quad(dl, {p1.x - t, p0.y}, {p1.x, p0.y}, {p1.x, p1.y}, {p1.x - t, p1.y}, cRgt, cRgt, cBot, cBot);
    Ether::Quad(dl, {p0.x, p1.y - t}, {p1.x, p1.y - t}, {p1.x, p1.y}, {p0.x, p1.y}, cLft, cBot, cBot, cLft);
    Ether::Quad(dl, {p0.x, p0.y}, {p0.x + t, p0.y}, {p0.x + t, p1.y}, {p0.x, p1.y}, cTop, cTop, cLft, cLft);

    if (includeInnerAura && (p1.x - p0.x) > 14.0f && (p1.y - p0.y) > 14.0f) {
        // Forged 2px inner aura (+pi/4 phase offset, alpha ~170/255 = 0.67f, matching BorderGradeTooltip)
        const float auraA = 170.0f / 255.0f;
        const ImU32 aTop = EvaluateShimmerImU32(grade, nowMs, kQuarterPi, auraA);
        const ImU32 aRgt = EvaluateShimmerImU32(grade, nowMs, kHalfPi + kQuarterPi, auraA);
        const ImU32 aBot = EvaluateShimmerImU32(grade, nowMs, kPi + kQuarterPi, auraA);
        const ImU32 aLft = EvaluateShimmerImU32(grade, nowMs, kThreeHalfPi + kQuarterPi, auraA);
        const float inset = 1.5f;
        const float at = 1.5f;
        Ether::Quad(dl, {p0.x + inset, p0.y + inset}, {p1.x - inset, p0.y + inset},
                    {p1.x - inset, p0.y + inset + at}, {p0.x + inset, p0.y + inset + at}, aTop, aRgt, aRgt, aTop);
        Ether::Quad(dl, {p1.x - inset - at, p0.y + inset}, {p1.x - inset, p0.y + inset},
                    {p1.x - inset, p1.y - inset}, {p1.x - inset - at, p1.y - inset}, aRgt, aRgt, aBot, aBot);
        Ether::Quad(dl, {p0.x + inset, p1.y - inset - at}, {p1.x - inset, p1.y - inset - at},
                    {p1.x - inset, p1.y - inset}, {p0.x + inset, p1.y - inset}, aLft, aBot, aBot, aLft);
        Ether::Quad(dl, {p0.x + inset, p0.y + inset}, {p0.x + inset + at, p0.y + inset},
                    {p0.x + inset + at, p1.y - inset}, {p0.x + inset, p1.y - inset}, aTop, aTop, aLft, aLft);
    }
}

constexpr uint8_t kRaceBits[3] = {
    ItemCollectionProtocol::RaceBitBellato,
    ItemCollectionProtocol::RaceBitCora,
    ItemCollectionProtocol::RaceBitAccretia
};

uint32_t MakeItemKey(uint8_t tableCode, uint16_t itemIndex) {
    return (static_cast<uint32_t>(tableCode) << 16u) | static_cast<uint32_t>(itemIndex);
}

Ether::Tone RaceTone(uint8_t race) {
    if (race == 0) return kBellato;
    if (race == 1) return kCora;
    if (race == 2) return kAccretia;
    return Ether::Ice;
}

Ether::Tone EntryAccentTone(const ::ItemCollection::CatalogEntry& entry) {
    if (entry.raceMask == ItemCollectionProtocol::RaceBitBellato)  return kBellato;
    if (entry.raceMask == ItemCollectionProtocol::RaceBitCora)     return kCora;
    if (entry.raceMask == ItemCollectionProtocol::RaceBitAccretia) return kAccretia;
    if (entry.category == ItemCollectionProtocol::CategoryEvent)   return Ether::Violet;
    if (entry.category == ItemCollectionProtocol::CategorySpecial) return Ether::Gold;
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

bool ContainsCaseInsensitive(const std::string& haystack, const std::string& needleLower) {
    if (needleLower.empty()) return true;
    if (haystack.size() < needleLower.size()) return false;
    const size_t limit = haystack.size() - needleLower.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needleLower.size()) {
            const unsigned char c = static_cast<unsigned char>(haystack[i + j]);
            const char lc = static_cast<char>(std::tolower(c));
            if (lc != needleLower[j]) break;
            ++j;
        }
        if (j == needleLower.size()) return true;
    }
    return false;
}

std::string ToLowerCopy(const char* str) {
    std::string out;
    if (!str) return out;
    while (*str) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*str))));
        ++str;
    }
    return out;
}

uint8_t PlayerRaceBit(uint8_t playerRace) {
    return (playerRace < 3u) ? kRaceBits[playerRace] : ItemCollectionProtocol::RaceMaskAll;
}

bool IsRaceCompatible(const ::ItemCollection::CatalogEntry& entry, uint8_t playerRace) {
    if (entry.raceMask == 0 || entry.raceMask == ItemCollectionProtocol::RaceMaskAll) return true;
    return (entry.raceMask & PlayerRaceBit(playerRace)) != 0;
}

std::string FormatEffectDisplay(uint16_t effCode, float valueNative, uint8_t effFlags = 0) {
    std::string text = ::ItemCollection::FormatEffectText(effCode, valueNative);
    if (effCode == 57 || (effFlags & ::ItemCollection::kEffFlagPartialMau415) != 0) {
        text += " (MAU Frame Repair in 4.15)";
    }
    return text;
}

std::string FormatEffectValueOnly(uint16_t effCode, float valueNative) {
    char buf[64] = {};
    if (effCode == 61) {
        std::snprintf(buf, sizeof(buf), "-%.2f%%", valueNative * 100.0f);
    } else if (::ItemCollection::IsEffectPlusPctPoints(effCode)) {
        std::snprintf(buf, sizeof(buf), "+%.2f%%", valueNative);
    } else if (::ItemCollection::IsEffectPercentDisplay(effCode)) {
        std::snprintf(buf, sizeof(buf), "+%.2f%%", valueNative * 100.0f);
    } else {
        const float rounded = static_cast<float>(static_cast<int>(valueNative + (valueNative >= 0.0f ? 0.5f : -0.5f)));
        const float diff = valueNative - rounded;
        if (diff > -0.001f && diff < 0.001f) {
            std::snprintf(buf, sizeof(buf), "+%d", static_cast<int>(rounded));
        } else {
            std::snprintf(buf, sizeof(buf), "+%.1f", valueNative);
        }
    }
    return std::string(buf);
}

void DrawChamferedPanel(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float chamfer,
                        ImU32 topCol, ImU32 botCol, ImU32 borderCol) {
    const ImVec2 pts[8] = {
        {p0.x + chamfer, p0.y},
        {p1.x - chamfer, p0.y},
        {p1.x,           p0.y + chamfer},
        {p1.x,           p1.y - chamfer},
        {p1.x - chamfer, p1.y},
        {p0.x + chamfer, p1.y},
        {p0.x,           p1.y - chamfer},
        {p0.x,           p0.y + chamfer},
    };
    Ether::Polygon(dl, pts, 8, p0.y, p1.y, topCol, botCol);
    dl->AddPolyline(pts, 8, borderCol, ImDrawFlags_Closed, 1.0f);
    // Subtle top inner highlight
    Ether::Hairline(dl, p0.x + chamfer + 2.0f, p1.x - chamfer - 2.0f, p0.y + 1.0f, 1.0f,
                    Ether::Frost100(0.03f), Ether::Frost100(0.11f));
}

void DrawEtherCrest(ImDrawList* dl, ImVec2 center, float radius, float clockSec, Ether::Tone accent) {
    // Dual-tempo ceremonial rotation: 44s outer ring / 9s inner star (pure vertex primitives)
    const float ringAngle = (clockSec / 44.0f) * Ether::Tau;
    const float starAngle = (clockSec / 9.0f) * Ether::Tau;

    Ether::Glow(dl, center, radius * 1.55f, radius * 1.55f, accent(0.18f), 16);

    // 44s outer celestial ring + 4 cardinal ticks
    const float ringR = radius * 1.02f;
    dl->AddCircle(center, ringR, Ether::Gold(0.45f), 28, 1.0f);
    for (int i = 0; i < 4; ++i) {
        const float a = ringAngle + (static_cast<float>(i) * Ether::Tau * 0.25f);
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        dl->AddLine({center.x + ca * (ringR - 2.2f), center.y + sa * (ringR - 2.2f)},
                    {center.x + ca * (ringR + 2.4f), center.y + sa * (ringR + 2.4f)},
                    Ether::GoldHigh(0.85f), 1.3f);
    }

    // 9s spinning Ether::Star
    ImVec2 star[8];
    Ether::Star(center, radius * 0.86f, radius * 0.26f, starAngle, star);
    Ether::Fan(dl, center, star, 8, Ether::GoldHigh(0.95f), Ether::Gold(0.38f));
    Ether::Glint(dl, center, radius * 0.58f, 1.5f, Ether::Frost100(0.80f));
}

void DrawTierStars(ImDrawList* dl, ImVec2 startPos, uint8_t tier, float radius) {
    const uint8_t clamped = (tier > 6u) ? 6u : tier;
    for (uint8_t i = 0; i < 6u; ++i) {
        const ImVec2 c{startPos.x + static_cast<float>(i) * (radius * 2.45f) + radius, startPos.y + radius};
        ImVec2 pts[8];
        Ether::Star(c, radius, radius * 0.42f, 0.0f, pts);
        if (i < clamped) {
            Ether::Fan(dl, c, pts, 8, Ether::GoldHigh(0.95f), Ether::Gold(0.75f));
        } else {
            Ether::Fan(dl, c, pts, 8, Ether::Frost600(0.26f), Ether::Frost600(0.18f));
        }
    }
}

void DrawPill(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos,
              const char* text, ImU32 bgCol, ImU32 borderCol, ImU32 textCol, float& outWidth) {
    const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
    const float padX = 7.0f;
    const float h = fontSize + 5.0f;
    const float w = ts.x + padX * 2.0f;
    const ImVec2 p1{pos.x + w, pos.y + h};
    dl->AddRectFilled(pos, p1, bgCol, 2.0f);
    dl->AddRect(pos, p1, borderCol, 2.0f, 0, 1.0f);
    dl->AddText(font, fontSize, {pos.x + padX, pos.y + 2.5f}, textCol, text);
    outWidth = w;
}

void DrawTextClippedEllipsis(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos,
                             float maxWidth, ImU32 col, const std::string& text) {
    if (maxWidth <= 8.0f || text.empty()) return;
    const ImVec2 full = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str());
    if (full.x <= maxWidth) {
        dl->AddText(font, fontSize, pos, col, text.c_str());
        return;
    }
    const float dotsW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "...").x;
    const float avail = (std::max)(0.0f, maxWidth - dotsW);
    size_t len = text.size();
    while (len > 1 && font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str(), text.c_str() + len).x > avail) {
        --len;
    }
    std::string trimmed = text.substr(0, len);
    trimmed += "...";
    dl->AddText(font, fontSize, pos, col, trimmed.c_str());
}

enum class SlotMatchState : uint8_t {
    Registered = 0,
    Ready,
    Locked,
    UpgradeMismatch,
    Missing,
};

struct SlotMatchInfo {
    SlotMatchState status = SlotMatchState::Missing;
    std::vector<size_t> eligibleBagIndices; // Sorted: lowest upgrade first, then lowest bagSlot
    size_t firstLockedBagIdx   = static_cast<size_t>(-1);
    size_t firstMismatchBagIdx = static_cast<size_t>(-1);
};

SlotMatchInfo EvaluateSlotMatch(const State& state,
                                const ::ItemCollection::CatalogEntry& entry,
                                uint8_t slotIdx,
                                const CollectionProgress* prog) {
    SlotMatchInfo info{};
    if (slotIdx >= entry.slotCount) return info;
    if (prog && prog->IsSlotFilled(slotIdx)) {
        info.status = SlotMatchState::Registered;
        return info;
    }

    const auto& slot = entry.slots[slotIdx];
    if (!slot.IsValidIn415()) return info;

    const auto it = state.cachedBagIndex.find(MakeItemKey(slot.tableCode, slot.itemIndex));
    if (it == state.cachedBagIndex.end() || it->second.empty()) {
        info.status = SlotMatchState::Missing;
        return info;
    }

    ::ItemCollection::UpgradeCheckPolicy upgPolicy{};
    upgPolicy.requireExactUpgrade = state.policy.requireExactUpgrade;
    upgPolicy.allowHigherUpgrade  = state.policy.allowHigherUpgrade;

    for (size_t bagIdx : it->second) {
        if (bagIdx >= state.bagItems.size()) continue;
        const BagItemSnapshot& bag = state.bagItems[bagIdx];
        const auto res = ::ItemCollection::ValidateSlotUpgrade(
            slot.talicType, slot.minUpgrade, bag.dwLv, upgPolicy);
        if (res == ItemCollectionProtocol::RegisterResult::Ok) {
            if (bag.isLocked) {
                if (info.firstLockedBagIdx == static_cast<size_t>(-1)) {
                    info.firstLockedBagIdx = bagIdx;
                }
            } else {
                info.eligibleBagIndices.push_back(bagIdx);
            }
        } else {
            if (info.firstMismatchBagIdx == static_cast<size_t>(-1)) {
                info.firstMismatchBagIdx = bagIdx;
            }
        }
    }

    if (!info.eligibleBagIndices.empty()) {
        std::sort(info.eligibleBagIndices.begin(), info.eligibleBagIndices.end(),
                  [&state](size_t a, size_t b) {
                      const auto& ba = state.bagItems[a];
                      const auto& bb = state.bagItems[b];
                      if (ba.upgradeLevel != bb.upgradeLevel) return ba.upgradeLevel < bb.upgradeLevel;
                      return ba.bagSlot < bb.bagSlot;
                  });
        info.status = SlotMatchState::Ready;
    } else if (info.firstLockedBagIdx != static_cast<size_t>(-1)) {
        info.status = SlotMatchState::Locked;
    } else if (info.firstMismatchBagIdx != static_cast<size_t>(-1)) {
        info.status = SlotMatchState::UpgradeMismatch;
    } else {
        info.status = SlotMatchState::Missing;
    }
    return info;
}

bool HasAnyReadySlot(const State& state,
                     const ::ItemCollection::CatalogEntry& entry,
                     const CollectionProgress* prog) {
    if (prog && prog->IsCompleted()) return false;
    if (!IsRaceCompatible(entry, state.playerRace)) return false;
    for (uint8_t s = 0; s < entry.slotCount; ++s) {
        if (prog && prog->IsSlotFilled(s)) continue;
        const auto m = EvaluateSlotMatch(state, entry, s, prog);
        if (m.status == SlotMatchState::Ready) return true;
    }
    return false;
}

uint8_t MaxEntryTier(const ::ItemCollection::CatalogEntry& entry) {
    uint8_t maxTier = 0;
    for (uint8_t s = 0; s < entry.slotCount; ++s) {
        if (entry.slots[s].tier > maxTier) maxTier = entry.slots[s].tier;
    }
    return maxTier;
}

uint8_t CountRegisteredSlots(uint8_t slotMask, uint8_t slotCount) {
    uint8_t cnt = 0;
    for (uint8_t s = 0; s < slotCount; ++s) {
        if ((slotMask & static_cast<uint8_t>(1u << s)) != 0) ++cnt;
    }
    return cnt;
}

void RebuildBagIndexIfNeeded(State& state) {
    if (state.cachedBagGen == state.bagGeneration) return;
    state.cachedBagIndex.clear();
    state.cachedBagIndex.reserve(state.bagItems.size());
    for (size_t i = 0; i < state.bagItems.size(); ++i) {
        const auto& b = state.bagItems[i];
        if (b.tableCode == 0xFF || b.itemIndex == 0xFFFF) continue;
        state.cachedBagIndex[MakeItemKey(b.tableCode, b.itemIndex)].push_back(i);
    }
    state.cachedBagGen = state.bagGeneration;
}

void RebuildFilteredCacheIfNeeded(State& state) {
    const bool bagChanged = (state.cachedBagGen != state.bagGeneration);
    RebuildBagIndexIfNeeded(state);

    const std::string curSearch(state.searchBuf);
    const bool bagAffectsFilter = (state.activeTab == CategoryTab::Ready);
    const bool dirty =
        (state.cachedCatalogGen != state.catalogGeneration) ||
        (state.cachedProgressGen != state.progressGeneration) ||
        (bagAffectsFilter && bagChanged) ||
        (state.cachedTab != static_cast<uint8_t>(state.activeTab)) ||
        (state.cachedRaceFilter != static_cast<uint8_t>(state.raceFilter)) ||
        (state.cachedUpgradeFilt != static_cast<uint8_t>(state.upgradeFilter)) ||
        (state.cachedEffectFilter != state.effectFilterCode) ||
        (state.cachedSearchText != curSearch);

    if (!dirty) return;

    state.cachedFilteredPos.clear();
    state.cachedEnabledCount   = 0;
    state.cachedCompletedCount = 0;

    if (state.catalog && state.catalog->IsLoaded()) {
        const auto& entries = state.catalog->Entries();
        state.cachedFilteredPos.reserve(entries.size());
        const std::string needleLower = ToLowerCopy(state.searchBuf);

        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& e = entries[i];
            if (!state.catalog->IsEntryEnabled(e, state.policy.allowInactiveRows, state.policy.allowMismatch0002500)) {
                continue;
            }
            ++state.cachedEnabledCount;

            const auto progIt = state.progress.find(e.collectionIdx);
            const CollectionProgress* prog = (progIt != state.progress.end()) ? &progIt->second : nullptr;
            const bool completed = prog && prog->IsCompleted();
            const uint8_t regCount = prog ? CountRegisteredSlots(prog->slotMask, e.slotCount) : 0;
            if (completed) {
                ++state.cachedCompletedCount;
            }

            // 1. Category / status tab filter
            switch (state.activeTab) {
                case CategoryTab::All:
                    break;
                case CategoryTab::Normal:
                    if (e.category != ItemCollectionProtocol::CategoryNormal) continue;
                    break;
                case CategoryTab::Special:
                    if (e.category != ItemCollectionProtocol::CategorySpecial) continue;
                    break;
                case CategoryTab::Event:
                    if (e.category != ItemCollectionProtocol::CategoryEvent) continue;
                    break;
                case CategoryTab::InProgress:
                    if (completed || regCount == 0) continue;
                    break;
                case CategoryTab::Ready:
                    if (!HasAnyReadySlot(state, e, prog)) continue;
                    break;
                case CategoryTab::Completed:
                    if (!completed) continue;
                    break;
            }

            // 2. Race filter
            if (state.raceFilter != RaceFilter::All) {
                const uint8_t wantBit =
                    (state.raceFilter == RaceFilter::Bellato)  ? ItemCollectionProtocol::RaceBitBellato :
                    (state.raceFilter == RaceFilter::Cora)     ? ItemCollectionProtocol::RaceBitCora :
                                                                 ItemCollectionProtocol::RaceBitAccretia;
                if ((e.raceMask & wantBit) == 0) continue;
            }

            // 3. Upgrade filter
            if (state.upgradeFilter != UpgradeFilter::All) {
                uint8_t maxReq = 0;
                for (uint8_t s = 0; s < e.slotCount; ++s) {
                    if (e.slots[s].HasUpgradeReq() && e.slots[s].minUpgrade > maxReq) {
                        maxReq = e.slots[s].minUpgrade;
                    }
                }
                if (state.upgradeFilter == UpgradeFilter::Plus0 && maxReq != 0) continue;
                if (state.upgradeFilter == UpgradeFilter::Plus1 && maxReq < 1)  continue;
                if (state.upgradeFilter == UpgradeFilter::Plus3 && maxReq < 3)  continue;
                if (state.upgradeFilter == UpgradeFilter::Plus5 && maxReq < 5)  continue;
            }

            // 4. Stat effect filter
            if (state.effectFilterCode != 0) {
                bool effMatch = false;
                for (uint8_t k = 0; k < e.effCount; ++k) {
                    if (e.effects[k].code == state.effectFilterCode) {
                        effMatch = true;
                        break;
                    }
                }
                if (!effMatch) continue;
            }

            // 5. Live text search (collection name, slot item names, reward item name, effect names)
            if (!needleLower.empty()) {
                bool textMatch = ContainsCaseInsensitive(e.name, needleLower);
                if (!textMatch && !e.rewardItemName.empty()) {
                    textMatch = ContainsCaseInsensitive(e.rewardItemName, needleLower);
                }
                if (!textMatch) {
                    for (uint8_t s = 0; s < e.slotCount; ++s) {
                        if (ContainsCaseInsensitive(e.slots[s].itemName, needleLower)) {
                            textMatch = true;
                            break;
                        }
                    }
                }
                if (!textMatch) {
                    for (uint8_t k = 0; k < e.effCount; ++k) {
                        if (ContainsCaseInsensitive(::ItemCollection::EffectShortName(e.effects[k].code), needleLower)) {
                            textMatch = true;
                            break;
                        }
                    }
                }
                if (!textMatch) continue;
            }

            state.cachedFilteredPos.push_back(i);
        }

        // Keep selection valid if possible
        if (state.selectedCollection == 0xFFFFu && !state.cachedFilteredPos.empty()) {
            state.selectedCollection = entries[state.cachedFilteredPos.front()].collectionIdx;
        }
    }

    state.cachedCatalogGen   = state.catalogGeneration;
    state.cachedProgressGen  = state.progressGeneration;
    state.cachedTab          = static_cast<uint8_t>(state.activeTab);
    state.cachedRaceFilter   = static_cast<uint8_t>(state.raceFilter);
    state.cachedUpgradeFilt  = static_cast<uint8_t>(state.upgradeFilter);
    state.cachedEffectFilter = state.effectFilterCode;
    state.cachedSearchText   = curSearch;
}

// Draws an Ether-styled fallback socket glyph ONLY when native icon texture is unavailable
// (e.g. headless ClientTests or unresolved native sprite sheet).
void DrawFallbackSocketGlyph(ImDrawList* dl, ImVec2 iconMin, ImVec2 iconMax,
                             ImU32 gradeCol, float alpha) {
    const ImVec2 c{(iconMin.x + iconMax.x) * 0.5f, (iconMin.y + iconMax.y) * 0.5f};
    const float half = (std::min)(iconMax.x - iconMin.x, iconMax.y - iconMin.y) * 0.5f;
    dl->AddRectFilled(iconMin, iconMax, Ether::Ink900(0.75f * alpha), 2.0f);
    dl->AddRect(iconMin, iconMax, Ether::Fade(gradeCol, 0.34f * alpha), 2.0f, 0, 1.0f);

    ImVec2 star[8];
    Ether::Star(c, half * 0.62f, half * 0.24f, 0.0f, star);
    Ether::Fan(dl, c, star, 8, Ether::Fade(gradeCol, 0.78f * alpha), Ether::Fade(gradeCol, 0.18f * alpha));
    dl->AddCircleFilled(c, (std::max)(1.5f, half * 0.12f), Ether::Frost100(0.65f * alpha), 8);
}

// Draws a compact emerald check sigil in the bottom-right corner of a filled socket.
void DrawCheckSigil(ImDrawList* dl, ImVec2 p0, ImVec2 p1) {
    const float r = 6.5f;
    const ImVec2 c{p1.x - r - 2.0f, p1.y - r - 2.0f};
    dl->AddCircleFilled(c, r, Ether::Ink900(0.92f), 14);
    dl->AddCircle(c, r, kOk(0.95f), 14, 1.2f);
    dl->AddLine({c.x - 3.2f, c.y + 0.2f}, {c.x - 0.8f, c.y + 2.6f}, kOk(1.0f), 1.6f);
    dl->AddLine({c.x - 0.8f, c.y + 2.6f}, {c.x + 3.4f, c.y - 2.4f}, kOk(1.0f), 1.6f);
}

// Draws a compact padlock sigil in the bottom-right corner of a locked-in-bag socket.
void DrawLockSigil(ImDrawList* dl, ImVec2 p0, ImVec2 p1) {
    (void)p0;
    const ImVec2 br{p1.x - 2.5f, p1.y - 2.5f};
    const ImVec2 tl{br.x - 11.0f, br.y - 12.0f};
    dl->AddRectFilled(tl, br, Ether::Ink900(0.92f), 2.0f);
    dl->AddRect(tl, br, kErr(0.90f), 2.0f, 0, 1.0f);
    // Shackle + body
    const float cx = (tl.x + br.x) * 0.5f;
    dl->AddRect({cx - 2.5f, tl.y + 2.0f}, {cx + 2.5f, tl.y + 6.0f}, kWarn(0.95f), 2.0f, 0, 1.1f);
    dl->AddRectFilled({cx - 3.5f, tl.y + 5.5f}, {cx + 3.5f, br.y - 2.0f}, kWarn(0.95f), 1.0f);
}

struct SlotSocketDrawParams {
    uint8_t  tableCode         = 0xFFu;
    uint16_t itemIndex         = 0xFFFFu;
    uint8_t  itemGrade         = 0u;
    uint8_t  minUpgrade        = 0u;
    bool     hasUpgradeReq     = false;
    bool     registered        = false;
    bool     ready             = false;
    bool     locked            = false;
    bool     dragActive        = false;
    bool     dragEligible      = false;
    bool     dragRejectedHover = false;
    bool     hovered           = false;
    bool     compact           = false; // True inside tooltip/modal preview (omits DROP/owned micro-badges)
    size_t   ownedCount        = 0u;
    float    clockSec          = 0.0f;
    uint64_t nowMs             = 0u;
    const std::array<uint32_t, 12>* gradePalette = nullptr;
};

void DrawSlotIconSocket(ImDrawList* dl, ImFont* bodyFont, ImVec2 p0, ImVec2 p1,
                        const SlotSocketDrawParams& p) {
    if (!dl) return;

    // 1. Choose EtherAtlas socket bezel state
    EtherAtlas::SocketState sockState = EtherAtlas::SocketState::Idle;
    if (p.dragActive && p.dragEligible) {
        sockState = EtherAtlas::SocketState::Drop;
    } else if (p.registered) {
        sockState = EtherAtlas::SocketState::Filled;
    } else if (p.ready) {
        sockState = EtherAtlas::SocketState::Ready;
    }

    ImU32 socketTint = IM_COL32_WHITE;
    if (p.dragActive && p.dragEligible) {
        const float pulse = 0.88f + 0.12f * std::sin(p.clockSec * 6.5f);
        const uint8_t ch = static_cast<uint8_t>(pulse * 255.0f + 0.5f);
        socketTint = IM_COL32(255, ch, 210, 255);
    } else if (p.hovered && !p.dragRejectedHover) {
        socketTint = IM_COL32(255, 248, 232, 255);
    }

    EtherAtlas::DrawAtlasSocket(dl, p0, p1, sockState, socketTint);

    // 2. Resolve & render real native RF item icon inside the exact recessed well
    ImVec2 iconMin{}, iconMax{};
    EtherAtlas::ComputeSocketIconRect(p0, p1, iconMin, iconMax);

    const float iconAlpha = (p.registered || p.ready || p.dragEligible || p.compact)
        ? 1.0f
        : (p.locked ? 0.78f : 0.42f);
    const uint8_t aByte = static_cast<uint8_t>(Ether::Clamp01(iconAlpha) * 255.0f + 0.5f);
    const ImU32 iconTint = IM_COL32(255, 255, 255, aByte);
    const ImU32 gCol = GradeColorToImU32(p.itemGrade, p.gradePalette, 1.0f);

    const NativeIconProvider::ResolvedIcon icon =
        NativeIconProvider::ResolveServerItemIcon(p.tableCode, p.itemIndex);
    if (!NativeIconProvider::DrawResolvedIcon(dl, iconMin, iconMax, icon, iconTint)) {
        DrawFallbackSocketGlyph(dl, iconMin, iconMax, gCol, iconAlpha);
    }

    // 3. Subtle grade accent rim on icon well (and forged shimmer for Grades 10 & 11)
    if (HasShimmerGrade(p.itemGrade)) {
        DrawForgedGradeRim(dl, iconMin, iconMax, p.itemGrade, p.gradePalette, p.nowMs, false);
    } else if (p.itemGrade >= 1u) {
        dl->AddRect(iconMin, iconMax, Ether::Fade(gCol, p.registered || p.ready ? 0.52f : 0.24f), 1.0f, 0, 1.0f);
    }

    // 4. Hover / drag state outer cue
    if (p.dragActive && p.dragEligible) {
        const float pulse = 0.55f + 0.45f * std::sin(p.clockSec * 6.0f);
        dl->AddRect({p0.x - 1.0f, p0.y - 1.0f}, {p1.x + 1.0f, p1.y + 1.0f},
                    Ether::Mix(Ether::GoldHigh(0.95f), kOk(0.95f), pulse), 2.0f, 0, 1.5f);
        if (!p.compact && bodyFont) {
            const char* dropTxt = "DROP";
            const ImVec2 dt = bodyFont->CalcTextSizeA(9.5f, FLT_MAX, 0.0f, dropTxt);
            const float bw = dt.x + 6.0f;
            const float bh = 12.0f;
            const ImVec2 b0{(p0.x + p1.x - bw) * 0.5f, p1.y - bh - 1.0f};
            const ImVec2 b1{b0.x + bw, b0.y + bh};
            dl->AddRectFilled(b0, b1, Ether::Ink900(0.92f), 2.0f);
            dl->AddRect(b0, b1, Ether::GoldHigh(0.92f), 2.0f, 0, 1.0f);
            dl->AddText(bodyFont, 9.5f, {b0.x + 3.0f, b0.y + 1.0f}, Ether::GoldLight(1.0f), dropTxt);
        }
    } else if (p.dragActive && p.dragRejectedHover) {
        dl->AddRect({p0.x - 1.0f, p0.y - 1.0f}, {p1.x + 1.0f, p1.y + 1.0f}, kErr(0.96f), 2.0f, 0, 1.6f);
    } else if (p.hovered) {
        dl->AddRect(p0, p1, Ether::GoldHigh(0.85f), 2.0f, 0, 1.2f);
    } else if (p.ready && !p.registered && !p.compact) {
        const float pulse = 0.45f + 0.45f * std::sin(p.clockSec * 3.8f);
        dl->AddRect(p0, p1, Ether::GoldHigh(0.42f + 0.36f * pulse), 2.0f, 0, 1.1f);
    }

    if (p.compact) return;

    // 5. Crisp +N upgrade requirement badge (top-left, tabular-nums)
    if (p.hasUpgradeReq && p.minUpgrade > 0u && bodyFont) {
        char upgBuf[12] = {};
        std::snprintf(upgBuf, sizeof(upgBuf), "+%u", static_cast<unsigned>(p.minUpgrade));
        const ImVec2 ut = bodyFont->CalcTextSizeA(10.0f, FLT_MAX, 0.0f, upgBuf);
        const ImVec2 ub0{p0.x + 2.0f, p0.y + 2.0f};
        const ImVec2 ub1{ub0.x + ut.x + 5.0f, ub0.y + 12.5f};
        dl->AddRectFilled(ub0, ub1, Ether::Ink900(0.90f), 2.0f);
        dl->AddRect(ub0, ub1, p.ready ? Ether::GoldHigh(0.85f) : Ether::Frost200(0.30f), 2.0f, 0, 1.0f);
        dl->AddText(bodyFont, 10.0f, {ub0.x + 2.5f, ub0.y + 1.0f},
                    p.ready ? Ether::GoldLight(1.0f) : Ether::Frost100(0.94f), upgBuf);
    }

    // 6. Owned count micro-badge (bottom-left, when >1 owned and not registered/dragging)
    if (!p.registered && !p.dragEligible && p.ownedCount > 1u && bodyFont) {
        char cntBuf[16] = {};
        std::snprintf(cntBuf, sizeof(cntBuf), "x%u", static_cast<unsigned>(p.ownedCount));
        const ImVec2 ct = bodyFont->CalcTextSizeA(9.5f, FLT_MAX, 0.0f, cntBuf);
        const ImVec2 cb0{p0.x + 2.0f, p1.y - 13.5f};
        const ImVec2 cb1{cb0.x + ct.x + 5.0f, p1.y - 2.0f};
        dl->AddRectFilled(cb0, cb1, Ether::Ink900(0.90f), 2.0f);
        dl->AddText(bodyFont, 9.5f, {cb0.x + 2.5f, cb0.y + 0.5f}, Ether::Ice(0.96f), cntBuf);
    }

    // 7. Status sigil (bottom-right: Emerald Check for Registered, Padlock for Locked)
    if (p.registered) {
        DrawCheckSigil(dl, p0, p1);
    } else if (p.locked && !p.dragEligible) {
        DrawLockSigil(dl, p0, p1);
    }
}

// Native-style rich hover tooltip framed with EtherAtlas::DrawAtlasTooltipFrame tinted by
// GradeVisuals Grade 0..11 + forged shimmer rim accent (BorderGradeTooltip parity, 0 UserCallbacks).
void DrawItemSlotTooltip(const State& state,
                         const ::ItemCollection::CatalogEntry& entry,
                         uint8_t slotIdx,
                         const SlotMatchInfo& match,
                         const DragDropEvalResult* dragEval,
                         bool raceOk,
                         bool completed,
                         ImFont* bodyFont,
                         uint64_t nowMs) {
    if (state.confirmModal.active || slotIdx >= entry.slotCount) return;

    const auto& slot = entry.slots[slotIdx];
    uint8_t displayGrade = slot.itemGrade;
    if (!match.eligibleBagIndices.empty() && state.bagItems[match.eligibleBagIndices[0]].itemGrade > 0u) {
        displayGrade = state.bagItems[match.eligibleBagIndices[0]].itemGrade;
    } else if (match.firstLockedBagIdx != static_cast<size_t>(-1) &&
               state.bagItems[match.firstLockedBagIdx].itemGrade > 0u) {
        displayGrade = state.bagItems[match.firstLockedBagIdx].itemGrade;
    }

    const ImU32 gradeCol = GradeColorToImU32(displayGrade, &state.gradePaletteArgb, 1.0f);

    // Gather all bag snapshots matching (tableCode, itemIndex) for candidate preview (capped at 3)
    std::vector<const BagItemSnapshot*> bagMatches;
    const auto bagIt = state.cachedBagIndex.find(MakeItemKey(slot.tableCode, slot.itemIndex));
    if (bagIt != state.cachedBagIndex.end()) {
        bagMatches.reserve(bagIt->second.size());
        for (size_t idx : bagIt->second) {
            if (idx < state.bagItems.size()) {
                bagMatches.push_back(&state.bagItems[idx]);
            }
        }
    }

    const bool showDragBanner = state.drag.active && dragEval && dragEval->status != DragDropEligibility::None;
    const size_t shownCandidates = (std::min)(bagMatches.size(), static_cast<size_t>(3u));
    const bool hasMoreCandidates = bagMatches.size() > 3u;

    // Build reward footer summary
    std::string rewardLine;
    if (entry.rewardType == ItemCollectionProtocol::RewardTypeItem) {
        rewardLine = "Reward: [Item] ";
        rewardLine += entry.rewardItemName.empty() ? "Completion Reward" : entry.rewardItemName;
    } else {
        for (uint8_t k = 0; k < entry.effCount; ++k) {
            if (k > 0) rewardLine += " | ";
            rewardLine += FormatEffectDisplay(entry.effects[k].code,
                                              entry.effects[k].valueNative,
                                              entry.effects[k].flags);
        }
    }

    // Compute deterministic height so ImGui positions and clamps the tooltip cleanly inside viewport
    const float tipW = 324.0f;
    float tipH = 14.0f;            // Top padding
    tipH += 42.0f;                 // 36x36 icon + name + grade row
    tipH += 8.0f;                  // Divider
    if (showDragBanner) tipH += 28.0f;
    tipH += 36.0f;                 // Required upgrade/policy + Slot status lines
    if (shownCandidates > 0u) {
        tipH += 18.0f + static_cast<float>(shownCandidates) * 16.0f + (hasMoreCandidates ? 15.0f : 0.0f) + 6.0f;
    }
    tipH += 10.0f;                 // Footer divider
    tipH += 34.0f;                 // Collection name + reward summary
    tipH += 12.0f;                 // Bottom padding

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 2.0f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    if (ImGui::BeginTooltip()) {
        ImGui::Dummy(ImVec2(tipW, tipH));
        ImDrawList* tdl = ImGui::GetWindowDrawList();
        const ImVec2 tp0 = ImGui::GetWindowPos();
        const ImVec2 tp1{tp0.x + tipW, tp0.y + tipH};

        // Recessed arctic-obsidian cavity + EtherAtlas 9-slice tooltip frame tinted by Grade 0..11
        DrawChamferedPanel(tdl, tp0, tp1, 6.0f,
                           Ether::Ink800(0.97f), Ether::Ink900(0.99f), Ether::Fade(gradeCol, 0.28f));
        EtherAtlas::DrawAtlasTooltipFrame(tdl, tp0, tp1, gradeCol, 0.85f);
        DrawForgedGradeRim(tdl, {tp0.x + 1.0f, tp0.y + 1.0f}, {tp1.x - 1.0f, tp1.y - 1.0f},
                           displayGrade, &state.gradePaletteArgb, nowMs, true);

        float y = tp0.y + 13.0f;
        const float x0 = tp0.x + 14.0f;
        const float innerW = tipW - 28.0f;

        // 1. Header: 36x36 native icon + Item Name (GradeColor) + Grade Label
        const ImVec2 ico0{x0, y};
        const ImVec2 ico1{x0 + 36.0f, y + 36.0f};
        SlotSocketDrawParams icoParams{};
        icoParams.tableCode     = slot.tableCode;
        icoParams.itemIndex     = slot.itemIndex;
        icoParams.itemGrade     = displayGrade;
        icoParams.registered    = (match.status == SlotMatchState::Registered);
        icoParams.ready         = (match.status == SlotMatchState::Ready && raceOk && !completed);
        icoParams.compact       = true;
        icoParams.clockSec      = state.clockSec;
        icoParams.nowMs         = nowMs;
        icoParams.gradePalette  = &state.gradePaletteArgb;
        DrawSlotIconSocket(tdl, bodyFont, ico0, ico1, icoParams);

        const float textX = x0 + 44.0f;
        const float textMaxW = innerW - 44.0f;
        DrawTextClippedEllipsis(tdl, bodyFont, 13.5f, {textX, y + 1.0f}, textMaxW, gradeCol, slot.itemName);

        char gradeMeta[64] = {};
        std::snprintf(gradeMeta, sizeof(gradeMeta), "Grade %u  |  %s",
                      static_cast<unsigned>(displayGrade), GradeLabel(displayGrade));
        float gPillW = 0.0f;
        DrawPill(tdl, bodyFont, 10.0f, {textX, y + 20.0f}, gradeMeta,
                 Ether::Fade(gradeCol, 0.14f), Ether::Fade(gradeCol, 0.55f), gradeCol, gPillW);
        y += 42.0f;

        Ether::Hairline(tdl, x0, tp1.x - 14.0f, y + 2.0f, 1.0f,
                        Ether::Frost200(0.14f), Ether::Fade(gradeCol, 0.36f));
        y += 8.0f;

        // 2. Drag-and-Drop Banner (when dragging from native Inventory)
        if (showDragBanner) {
            const bool dropOk = (dragEval->status == DragDropEligibility::Eligible && raceOk && !completed);
            const Ether::Tone bTone = dropOk ? kOk : kErr;
            const ImVec2 db0{x0, y};
            const ImVec2 db1{tp1.x - 14.0f, y + 22.0f};
            tdl->AddRectFilled(db0, db1, bTone(0.18f), 2.0f);
            tdl->AddRect(db0, db1, bTone(0.75f), 2.0f, 0, 1.0f);
            std::string dragLine;
            if (dropOk) {
                char buf[96] = {};
                std::snprintf(buf, sizeof(buf), "DROP TO REGISTER (Bag %u-%02u, +%u)",
                              static_cast<unsigned>(state.drag.bagSlot / 20u) + 1u,
                              static_cast<unsigned>(state.drag.bagSlot % 20u) + 1u,
                              static_cast<unsigned>(state.drag.upgradeLevel));
                dragLine = buf;
            } else if (!raceOk) {
                dragLine = "Cannot drop: Incompatible race";
            } else if (completed) {
                dragLine = "Cannot drop: Collection already completed";
            } else {
                dragLine = "Cannot drop: " + dragEval->reason;
            }
            DrawTextClippedEllipsis(tdl, bodyFont, 11.0f, {db0.x + 8.0f, db0.y + 4.5f},
                                    innerW - 16.0f, bTone(1.0f), dragLine);
            y += 28.0f;
        }

        // 3. Upgrade & Talic Requirement + Exact vs >= Policy + Slot Status
        char reqBuf[128] = {};
        const bool exactPolicy = (state.policy.requireExactUpgrade || !state.policy.allowHigherUpgrade);
        if (slot.HasUpgradeReq()) {
            std::snprintf(reqBuf, sizeof(reqBuf), "Required: %s+%u  (%s)",
                          exactPolicy ? "Exact " : ">= ",
                          static_cast<unsigned>(slot.minUpgrade),
                          TalicName(slot.talicType));
        } else if (exactPolicy) {
            std::snprintf(reqBuf, sizeof(reqBuf), "Required: Exact +0  (Unupgraded)");
        } else {
            std::snprintf(reqBuf, sizeof(reqBuf), "Required: +0 or higher  (Any)");
        }
        DrawTextClippedEllipsis(tdl, bodyFont, 11.5f, {x0, y}, innerW, Ether::Frost200(0.95f), reqBuf);
        y += 17.0f;

        char stBuf[96] = {};
        ImU32 stCol = Ether::Frost400(0.92f);
        if (match.status == SlotMatchState::Registered) {
            std::snprintf(stBuf, sizeof(stBuf), "Status: Registered");
            stCol = kOk(0.98f);
        } else if (match.status == SlotMatchState::Ready) {
            std::snprintf(stBuf, sizeof(stBuf), "Status: Owned in Bag: %u  (Click or Drop to Register)",
                          static_cast<unsigned>(match.eligibleBagIndices.size()));
            stCol = Ether::GoldHigh(0.98f);
        } else if (match.status == SlotMatchState::Locked) {
            std::snprintf(stBuf, sizeof(stBuf), "Status: Owned in Bag: %u  [LOCKED]",
                          static_cast<unsigned>(bagMatches.size()));
            stCol = kErr(0.96f);
        } else if (match.status == SlotMatchState::UpgradeMismatch) {
            std::snprintf(stBuf, sizeof(stBuf), "Status: Owned in Bag: %u  (Upgrade/Talic Mismatch)",
                          static_cast<unsigned>(bagMatches.size()));
            stCol = kWarn(0.96f);
        } else {
            std::snprintf(stBuf, sizeof(stBuf), "Status: Not in Inventory");
            stCol = Ether::Frost600(0.95f);
        }
        DrawTextClippedEllipsis(tdl, bodyFont, 11.5f, {x0, y}, innerW, stCol, stBuf);
        y += 19.0f;

        // 4. Matched Bag Candidate Preview (Bag Slot, Upgrade Level, LOCKED ModItemLock warning)
        if (shownCandidates > 0u) {
            tdl->AddText(bodyFont, 10.5f, {x0, y}, Ether::Frost400(0.88f), "INVENTORY CANDIDATES:");
            y += 15.0f;
            for (size_t i = 0; i < shownCandidates; ++i) {
                const BagItemSnapshot* b = bagMatches[i];
                const unsigned bagNum  = static_cast<unsigned>(b->bagSlot / 20u) + 1u;
                const unsigned slotNum = static_cast<unsigned>(b->bagSlot % 20u) + 1u;
                char cLine[96] = {};
                std::snprintf(cLine, sizeof(cLine), "Bag %u-%02u   |   +%u",
                              bagNum, slotNum, static_cast<unsigned>(b->upgradeLevel));
                tdl->AddText(bodyFont, 11.0f, {x0 + 6.0f, y}, Ether::Frost200(0.94f), cLine);
                if (b->isLocked) {
                    const char* lockTag = "LOCKED (ModItemLock)";
                    const ImVec2 lt = bodyFont->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, lockTag);
                    tdl->AddText(bodyFont, 10.5f, {tp1.x - 14.0f - lt.x, y}, kErr(0.98f), lockTag);
                } else {
                    const char* okTag = "Eligible";
                    const ImVec2 ot = bodyFont->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, okTag);
                    // Verify upgrade compliance for this specific candidate
                    ::ItemCollection::UpgradeCheckPolicy upgPol{state.policy.requireExactUpgrade, state.policy.allowHigherUpgrade};
                    const bool upgOk = (::ItemCollection::ValidateSlotUpgrade(slot.talicType, slot.minUpgrade, b->dwLv, upgPol) ==
                                        ItemCollectionProtocol::RegisterResult::Ok);
                    if (upgOk) {
                        tdl->AddText(bodyFont, 10.5f, {tp1.x - 14.0f - ot.x, y}, kOk(0.94f), okTag);
                    } else {
                        const char* misTag = "Mismatch";
                        const ImVec2 mt = bodyFont->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, misTag);
                        tdl->AddText(bodyFont, 10.5f, {tp1.x - 14.0f - mt.x, y}, kWarn(0.92f), misTag);
                    }
                }
                y += 16.0f;
            }
            if (hasMoreCandidates) {
                char moreBuf[48] = {};
                std::snprintf(moreBuf, sizeof(moreBuf), "+%u more in inventory...",
                              static_cast<unsigned>(bagMatches.size() - shownCandidates));
                tdl->AddText(bodyFont, 10.5f, {x0 + 6.0f, y}, Ether::Frost400(0.86f), moreBuf);
                y += 15.0f;
            }
            y += 4.0f;
        }

        // 5. Collection Reward / Stat Summary Footer
        Ether::Hairline(tdl, x0, tp1.x - 14.0f, y + 2.0f, 1.0f,
                        Ether::Frost200(0.14f), Ether::Gold(0.32f));
        y += 8.0f;
        DrawTextClippedEllipsis(tdl, bodyFont, 11.0f, {x0, y}, innerW,
                                Ether::GoldLight(0.94f), entry.name);
        y += 15.0f;
        DrawTextClippedEllipsis(tdl, bodyFont, 11.0f, {x0, y}, innerW,
                                entry.rewardType == ItemCollectionProtocol::RewardTypeItem
                                    ? Ether::GoldHigh(0.95f)
                                    : Ether::Ice(0.95f),
                                rewardLine);
    }
    ImGui::EndTooltip();

    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

void OpenConfirmModalForSlot(State& state,
                             const ::ItemCollection::CatalogEntry& entry,
                             uint8_t slotIdx,
                             const SlotMatchInfo& match) {
    if (slotIdx >= entry.slotCount) return;
    const auto& slot = entry.slots[slotIdx];

    ConfirmModalState modal{};
    modal.active         = true;
    modal.pinnedFromDrag = false;
    modal.collectionIdx  = entry.collectionIdx;
    modal.slotIdx        = slotIdx;
    modal.candidateIndex = 0;
    modal.collectionName = entry.name;
    modal.itemName       = slot.itemName;
    modal.itemGrade      = slot.itemGrade;

    if (!match.eligibleBagIndices.empty()) {
        const auto& bag = state.bagItems[match.eligibleBagIndices[0]];
        modal.bagSlot          = bag.bagSlot;
        modal.itemSerial       = bag.itemSerial;
        modal.itemUpgradeLevel = bag.upgradeLevel;
        modal.itemGrade        = (bag.itemGrade > 0) ? bag.itemGrade : slot.itemGrade;
        modal.itemLocked       = bag.isLocked;
    } else if (match.firstLockedBagIdx != static_cast<size_t>(-1)) {
        const auto& bag = state.bagItems[match.firstLockedBagIdx];
        modal.bagSlot          = bag.bagSlot;
        modal.itemSerial       = bag.itemSerial;
        modal.itemUpgradeLevel = bag.upgradeLevel;
        modal.itemGrade        = (bag.itemGrade > 0) ? bag.itemGrade : slot.itemGrade;
        modal.itemLocked       = true;
    } else {
        return;
    }

    state.confirmModal = std::move(modal);
}

void RenderConfirmationModal(State& state, const Actions& actions,
                             ImFont* displayFont, ImFont* bodyFont,
                             ImVec2 winPos, ImVec2 winSize, uint64_t nowMs) {
    if (!state.confirmModal.active) return;

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        state.confirmModal.active = false;
        state.confirmModal.pinnedFromDrag = false;
        return;
    }

    const ::ItemCollection::CatalogEntry* entry =
        state.catalog ? state.catalog->FindByIndex(state.confirmModal.collectionIdx) : nullptr;
    const auto progIt = state.progress.find(state.confirmModal.collectionIdx);
    const CollectionProgress* prog = (progIt != state.progress.end()) ? &progIt->second : nullptr;

    // Re-evaluate live bag candidates so stale serials or newly-locked items are caught immediately.
    // When pre-bound via native drag-and-drop (pinnedFromDrag), keep the exact dragged (bagSlot, itemSerial)
    // locked in rather than snapping back to candidateIndex 0.
    SlotMatchInfo liveMatch{};
    bool matchedPinnedBag = false;
    if (entry) {
        liveMatch = EvaluateSlotMatch(state, *entry, state.confirmModal.slotIdx, prog);
        if (!liveMatch.eligibleBagIndices.empty()) {
            if (state.confirmModal.pinnedFromDrag) {
                for (size_t idx = 0; idx < liveMatch.eligibleBagIndices.size(); ++idx) {
                    const auto& b = state.bagItems[liveMatch.eligibleBagIndices[idx]];
                    if (b.bagSlot == state.confirmModal.bagSlot &&
                        b.itemSerial == state.confirmModal.itemSerial) {
                        state.confirmModal.candidateIndex = idx;
                        matchedPinnedBag = true;
                        break;
                    }
                }
            }
            if (!state.confirmModal.pinnedFromDrag || matchedPinnedBag) {
                if (state.confirmModal.candidateIndex >= liveMatch.eligibleBagIndices.size()) {
                    state.confirmModal.candidateIndex = 0;
                }
                const auto& bag = state.bagItems[liveMatch.eligibleBagIndices[state.confirmModal.candidateIndex]];
                state.confirmModal.bagSlot          = bag.bagSlot;
                state.confirmModal.itemSerial       = bag.itemSerial;
                state.confirmModal.itemUpgradeLevel = bag.upgradeLevel;
                state.confirmModal.itemLocked       = bag.isLocked;
                if (bag.itemGrade > 0) state.confirmModal.itemGrade = bag.itemGrade;
            }
        } else if (!state.confirmModal.pinnedFromDrag &&
                   liveMatch.firstLockedBagIdx != static_cast<size_t>(-1)) {
            const auto& bag = state.bagItems[liveMatch.firstLockedBagIdx];
            state.confirmModal.bagSlot          = bag.bagSlot;
            state.confirmModal.itemSerial       = bag.itemSerial;
            state.confirmModal.itemUpgradeLevel = bag.upgradeLevel;
            state.confirmModal.itemLocked       = true;
        }
    }

    // Dedicated top-level ImGui modal layer rendered strictly AFTER ##SynaptixItemCollection
    // and ALL child windows (##CollectionListPane / ##CollectionDetailCard / ##CumulativeBonuses)
    // with a full-viewport obsidian scrim blocking all clicks to underlying rows/slots
    // (0 UserCallbacks -> 100% RenderBridgeImGuiDrawDataFast compatible).
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 scrimPos = (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f)
        ? ImVec2(0.0f, 0.0f) : winPos;
    const ImVec2 scrimSize = (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f)
        ? io.DisplaySize : winSize;

    ImGui::SetNextWindowPos(scrimPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(scrimSize, ImGuiCond_Always);
    ImGui::SetNextWindowFocus();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    const ImGuiWindowFlags modalFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (ImGui::Begin("##ItemColConfirmModal", nullptr, modalFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Full-viewport obsidian scrim rgba(4, 7, 13, 0.72) blocking all underlying clicks
        dl->AddRectFilled(scrimPos, {scrimPos.x + scrimSize.x, scrimPos.y + scrimSize.y}, Ether::Ink900(0.72f));

        const float mw = 488.0f;
        const float mh = 316.0f;
        float mx = winPos.x + (winSize.x - mw) * 0.5f;
        float my = winPos.y + (winSize.y - mh) * 0.5f;
        if (scrimSize.x > mw + 24.0f) {
            mx = (std::max)(scrimPos.x + 12.0f, (std::min)(mx, scrimPos.x + scrimSize.x - mw - 12.0f));
        }
        if (scrimSize.y > mh + 24.0f) {
            my = (std::max)(scrimPos.y + 12.0f, (std::min)(my, scrimPos.y + scrimSize.y - mh - 12.0f));
        }
        const ImVec2 mp0{mx, my};
        const ImVec2 mp1{mp0.x + mw, mp0.y + mh};

        DrawChamferedPanel(dl, mp0, mp1, 9.0f, Ether::Ink800(0.98f), Ether::Ink900(0.99f), Ether::Gold(0.32f));
        EtherAtlas::DrawAtlasModalFrame(dl, mp0, mp1);
        Ether::Glow(dl, {mp0.x + mw * 0.5f, mp0.y + 20.0f}, mw * 0.36f, 34.0f, kWarn(0.11f), 16);

        // Modal Title
        dl->AddText(displayFont, 16.0f, {mp0.x + 24.0f, mp0.y + 18.0f},
                    Ether::GoldHigh(0.98f), "CONFIRM REGISTRATION");
        char subHdr[128] = {};
        const uint8_t totalSlots = entry ? entry->slotCount : 6u;
        std::snprintf(subHdr, sizeof(subHdr), "%s  |  Slot %u / %u",
                      state.confirmModal.collectionName.c_str(),
                      static_cast<unsigned>(state.confirmModal.slotIdx + 1u),
                      static_cast<unsigned>(totalSlots));
        DrawTextClippedEllipsis(dl, bodyFont, 12.5f, {mp0.x + 24.0f, mp0.y + 40.0f},
                                mw - 48.0f, Ether::Frost400(0.92f), subHdr);
        EtherAtlas::DrawAtlasDivider(dl, mp0.x + 20.0f, mp1.x - 20.0f, mp0.y + 64.0f, 10.0f);

        // Item details card with 48x48 Ether icon socket + Grade 0..11 forged shimmer
        const ImVec2 ic0{mp0.x + 24.0f, mp0.y + 76.0f};
        const ImVec2 ic1{mp1.x - 24.0f, mp0.y + 162.0f};
        const ImU32 gradeCol = GradeColorToImU32(state.confirmModal.itemGrade, &state.gradePaletteArgb, 1.0f);
        dl->AddRectFilled(ic0, ic1, kElevated(0.95f), 2.0f);
        DrawForgedGradeRim(dl, ic0, ic1, state.confirmModal.itemGrade, &state.gradePaletteArgb, nowMs, false);

        const ImVec2 mSock0{ic0.x + 12.0f, ic0.y + (ic1.y - ic0.y - 48.0f) * 0.5f};
        const ImVec2 mSock1{mSock0.x + 48.0f, mSock0.y + 48.0f};
        SlotSocketDrawParams mSockP{};
        if (entry && state.confirmModal.slotIdx < entry->slotCount) {
            mSockP.tableCode = entry->slots[state.confirmModal.slotIdx].tableCode;
            mSockP.itemIndex = entry->slots[state.confirmModal.slotIdx].itemIndex;
        }
        mSockP.itemGrade    = state.confirmModal.itemGrade;
        mSockP.ready        = !state.confirmModal.itemLocked;
        mSockP.locked       = state.confirmModal.itemLocked;
        mSockP.compact      = true;
        mSockP.clockSec     = state.clockSec;
        mSockP.nowMs        = nowMs;
        mSockP.gradePalette = &state.gradePaletteArgb;
        DrawSlotIconSocket(dl, bodyFont, mSock0, mSock1, mSockP);

        const float cardTxX = mSock1.x + 12.0f;
        const float cardTxW = (ic1.x - 12.0f) - cardTxX;

        char itemHeadline[160] = {};
        if (state.confirmModal.itemUpgradeLevel > 0) {
            std::snprintf(itemHeadline, sizeof(itemHeadline), "+%u %s",
                          static_cast<unsigned>(state.confirmModal.itemUpgradeLevel),
                          state.confirmModal.itemName.c_str());
        } else {
            std::snprintf(itemHeadline, sizeof(itemHeadline), "%s",
                          state.confirmModal.itemName.c_str());
        }
        DrawTextClippedEllipsis(dl, bodyFont, 15.0f, {cardTxX, ic0.y + 11.0f},
                                cardTxW, gradeCol, itemHeadline);

        const unsigned bagNum  = static_cast<unsigned>(state.confirmModal.bagSlot / 20u) + 1u;
        const unsigned slotNum = static_cast<unsigned>(state.confirmModal.bagSlot % 20u) + 1u;
        char locLine[128] = {};
        std::snprintf(locLine, sizeof(locLine), "Bag %u, Slot %02u (#%02u)  |  +%u  |  Serial %u",
                      bagNum, slotNum,
                      static_cast<unsigned>(state.confirmModal.bagSlot),
                      static_cast<unsigned>(state.confirmModal.itemUpgradeLevel),
                      static_cast<unsigned>(state.confirmModal.itemSerial));
        DrawTextClippedEllipsis(dl, bodyFont, 12.0f, {cardTxX, ic0.y + 36.0f},
                                cardTxW, Ether::Frost200(0.92f), locLine);

        // Optional candidate switcher if player owns multiple eligible copies in bag
        if (liveMatch.eligibleBagIndices.size() > 1u) {
            char copyLbl[48] = {};
            std::snprintf(copyLbl, sizeof(copyLbl), "Copy %u / %u",
                          static_cast<unsigned>(state.confirmModal.candidateIndex + 1u),
                          static_cast<unsigned>(liveMatch.eligibleBagIndices.size()));
            dl->AddText(bodyFont, 11.5f, {cardTxX, ic0.y + 60.0f}, Ether::Ice(0.92f), copyLbl);

            const ImVec2 nextPos{ic1.x - 104.0f, ic0.y + 57.0f};
            const ImVec2 nextSz{94.0f, 20.0f};
            ImGui::SetCursorScreenPos(nextPos);
            if (ImGui::InvisibleButton("##NextBagCopy", nextSz)) {
                state.confirmModal.pinnedFromDrag = false;
                state.confirmModal.candidateIndex =
                    (state.confirmModal.candidateIndex + 1u) % liveMatch.eligibleBagIndices.size();
            }
            const bool nextHov = ImGui::IsItemHovered();
            dl->AddRectFilled(nextPos, {nextPos.x + nextSz.x, nextPos.y + nextSz.y},
                              nextHov ? Ether::Ink600(0.95f) : Ether::Ink800(0.85f), 2.0f);
            dl->AddRect(nextPos, {nextPos.x + nextSz.x, nextPos.y + nextSz.y},
                        nextHov ? Ether::Ice(0.75f) : Ether::Frost200(0.25f), 2.0f);
            const char* swTxt = "Switch Copy";
            const ImVec2 swTs = bodyFont->CalcTextSizeA(11.0f, FLT_MAX, 0.0f, swTxt);
            dl->AddText(bodyFont, 11.0f,
                        {nextPos.x + (nextSz.x - swTs.x) * 0.5f, nextPos.y + (nextSz.y - swTs.y) * 0.5f},
                        Ether::Frost100(0.95f), swTxt);
        } else {
            char gradeLine[64] = {};
            std::snprintf(gradeLine, sizeof(gradeLine), "%s%s",
                          GradeLabel(state.confirmModal.itemGrade),
                          state.confirmModal.pinnedFromDrag ? "  |  Dropped from Inventory" : "");
            dl->AddText(bodyFont, 11.0f, {cardTxX, ic0.y + 60.0f},
                        state.confirmModal.pinnedFromDrag ? Ether::GoldLight(0.92f) : Ether::Frost400(0.88f),
                        gradeLine);
        }

        // Permanent consumption warning banner
        const ImVec2 wb0{mp0.x + 24.0f, mp0.y + 174.0f};
        const ImVec2 wb1{mp1.x - 24.0f, mp0.y + 232.0f};
        const Ether::Tone wTone = state.confirmModal.itemLocked ? kWarn : kErr;
        dl->AddRectFilled(wb0, wb1, wTone(0.14f), 2.0f);
        dl->AddRect(wb0, wb1, wTone(0.55f), 2.0f, 0, 1.0f);
        dl->AddText(bodyFont, 12.5f, {wb0.x + 12.0f, wb0.y + 9.0f},
                    wTone(0.98f), "WARNING: PERMANENT CONSUMPTION");
        const char* warnBody = state.confirmModal.itemLocked
            ? "This item is locked (ModItemLock). Unlock it in your bag before registering."
            : "This item will be permanently consumed and cannot be recovered.";
        dl->AddText(bodyFont, 12.0f, {wb0.x + 12.0f, wb0.y + 31.0f},
                    Ether::Frost100(0.92f), warnBody);

        // Buttons: CANCEL (secondary ghost) + CONFIRM REGISTER (primary gold CTA)
        const bool noLongerAvailable =
            !entry || (prog && prog->IsSlotFilled(state.confirmModal.slotIdx)) ||
            (!state.confirmModal.pinnedFromDrag &&
             liveMatch.eligibleBagIndices.empty() && !state.confirmModal.itemLocked);
        const bool confirmDisabled =
            state.confirmModal.itemLocked || state.registerInFlight || noLongerAvailable;

        const float btnY = mp1.y - 56.0f;
        const float btnH = 34.0f;
        const float cancelW  = 126.0f;
        const float confirmW = 196.0f;
        const ImVec2 cancelPos{mp1.x - 24.0f - confirmW - 12.0f - cancelW, btnY};
        const ImVec2 confirmPos{mp1.x - 24.0f - confirmW, btnY};

        ImGui::SetCursorScreenPos(cancelPos);
        if (ImGui::InvisibleButton("##ModalCancel", {cancelW, btnH})) {
            state.confirmModal.active = false;
            state.confirmModal.pinnedFromDrag = false;
        }
        const bool cancelHov = ImGui::IsItemHovered();
        dl->AddRectFilled(cancelPos, {cancelPos.x + cancelW, cancelPos.y + btnH},
                          cancelHov ? Ether::Ink600(0.92f) : Ether::Ink800(0.80f), 2.0f);
        dl->AddRect(cancelPos, {cancelPos.x + cancelW, cancelPos.y + btnH},
                    cancelHov ? Ether::Frost200(0.55f) : Ether::Frost200(0.22f), 2.0f, 0, 1.0f);
        const char* cancelLbl = "CANCEL";
        const ImVec2 cTs = bodyFont->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, cancelLbl);
        dl->AddText(bodyFont, 13.0f,
                    {cancelPos.x + (cancelW - cTs.x) * 0.5f, cancelPos.y + (btnH - cTs.y) * 0.5f},
                    Ether::Frost200(0.95f), cancelLbl);

        ImGui::SetCursorScreenPos(confirmPos);
        if (ImGui::InvisibleButton("##ModalConfirm", {confirmW, btnH}) && !confirmDisabled) {
            if (actions.onRegister) {
                actions.onRegister(state.confirmModal.collectionIdx,
                                   state.confirmModal.slotIdx,
                                   state.confirmModal.bagSlot,
                                   state.confirmModal.itemSerial);
            }
        }
        const bool confHov  = !confirmDisabled && ImGui::IsItemHovered();
        const bool confDown = !confirmDisabled && ImGui::IsItemActive();
        const ImU32 confBg = confirmDisabled
            ? Ether::Ink800(0.65f)
            : (confDown ? Ether::Gold(0.46f) : (confHov ? Ether::Gold(0.32f) : Ether::Gold(0.20f)));
        const ImU32 confBorder = confirmDisabled
            ? Ether::Frost600(0.30f)
            : (confHov ? Ether::GoldHigh(0.98f) : Ether::Gold(0.72f));
        const ImU32 confTxt = confirmDisabled
            ? Ether::Frost600(0.75f)
            : (confHov ? Ether::Frost100(1.0f) : Ether::GoldLight(0.98f));

        dl->AddRectFilled(confirmPos, {confirmPos.x + confirmW, confirmPos.y + btnH}, confBg, 2.0f);
        dl->AddRect(confirmPos, {confirmPos.x + confirmW, confirmPos.y + btnH}, confBorder, 2.0f, 0, 1.0f);

        const char* confLbl = state.registerInFlight
            ? "REGISTERING..."
            : (state.confirmModal.itemLocked ? "ITEM LOCKED" : "CONFIRM REGISTER");
        const ImVec2 cfTs = bodyFont->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, confLbl);
        dl->AddText(bodyFont, 13.0f,
                    {confirmPos.x + (confirmW - cfTs.x) * 0.5f, confirmPos.y + (btnH - cfTs.y) * 0.5f},
                    confTxt, confLbl);
    }
    ImGui::End();

    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);
}

} // namespace

void BindFonts(ImFont* displayFont, ImFont* bodyFont) {
    g_displayFont = displayFont;
    g_bodyFont    = bodyFont;
}

ImU32 GradeColorToImU32(uint8_t grade, const std::array<uint32_t, 12>* customPaletteArgb, float alpha) {
    const size_t idx = (grade < 12u) ? static_cast<size_t>(grade) : 0u;
    uint32_t argb = kCanonicalGradeArgb[idx];
    if (customPaletteArgb && (*customPaletteArgb)[idx] != 0u) {
        argb = (*customPaletteArgb)[idx];
    }
    const uint8_t a = static_cast<uint8_t>(static_cast<float>((argb >> 24u) & 0xFFu) * Ether::Clamp01(alpha) + 0.5f);
    const uint8_t r = static_cast<uint8_t>((argb >> 16u) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((argb >> 8u)  & 0xFFu);
    const uint8_t b = static_cast<uint8_t>( argb         & 0xFFu);
    return IM_COL32(r, g, b, a);
}

const char* GradeLabel(uint8_t grade) {
    static constexpr const char* kLabels[12] = {
        "Normal",   // 0
        "Type-A",   // 1
        "Type-B",   // 2
        "Type-C",   // 3
        "Relic",    // 4
        "PvP",      // 5
        "Leon",     // 6
        "Rare",     // 7
        "Hero",     // 8
        "Ancient",  // 9
        "Infernal", // 10
        "Mythic"    // 11
    };
    return (grade < 12u) ? kLabels[grade] : kLabels[0];
}

std::string FormatCountdown(uint32_t remainSec) {
    const uint32_t days  = remainSec / 86400u;
    const uint32_t hours = (remainSec % 86400u) / 3600u;
    const uint32_t mins  = (remainSec % 3600u) / 60u;
    const uint32_t secs  = remainSec % 60u;
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "%02ud %02u:%02u:%02u", days, hours, mins, secs);
    return std::string(buf);
}

std::string FormatDurationSummary(uint32_t periodSec) {
    if (periodSec == 0u) return "Permanent";
    char buf[32] = {};
    if (periodSec >= 86400u) {
        std::snprintf(buf, sizeof(buf), "%ud", periodSec / 86400u);
    } else if (periodSec >= 3600u) {
        std::snprintf(buf, sizeof(buf), "%uh", periodSec / 3600u);
    } else {
        std::snprintf(buf, sizeof(buf), "%um", (std::max)(1u, periodSec / 60u));
    }
    return std::string(buf);
}

const char* CategoryLabel(uint8_t category) {
    switch (category) {
        case ItemCollectionProtocol::CategoryNormal:  return "Normal";
        case ItemCollectionProtocol::CategorySpecial: return "Special";
        case ItemCollectionProtocol::CategoryEvent:   return "Event";
        default:                                      return "Other";
    }
}

const char* RaceMaskLabel(uint8_t raceMask) {
    if (raceMask == ItemCollectionProtocol::RaceBitBellato)  return "Bellato";
    if (raceMask == ItemCollectionProtocol::RaceBitCora)     return "Cora";
    if (raceMask == ItemCollectionProtocol::RaceBitAccretia) return "Accretia";
    return "All Races";
}

const char* TalicName(uint8_t talicType) {
    if (talicType == ::ItemCollection::kTalicNone) return "None";
    if (talicType == ::ItemCollection::kTalicAny)  return "Any Talic";
    // TT-1 maps to native talic index 0..13
    static constexpr const char* kNames[14] = {
        "Keen", "Destruction", "Darkness", "Chaos", "Hatred",
        "Favor", "Wisdom", "Sacred Flame", "Belief", "Guard",
        "Glory", "Grace", "Mercy", "Ignorant"
    };
    const uint8_t idx = static_cast<uint8_t>(talicType - 1u);
    return (idx < 14u) ? kNames[idx] : "Talic";
}

std::vector<StatBonusRow> ComputeLocalActiveBonuses(const State& state) {
    std::vector<StatBonusRow> out;
    if (!state.catalog || !state.catalog->IsLoaded()) return out;

    std::unordered_map<uint16_t, float> totals;
    for (const auto& kv : state.progress) {
        const CollectionProgress& prog = kv.second;
        if (!prog.IsCompleted() || prog.IsExpired(state.serverNowUtc)) continue;
        const auto* entry = state.catalog->FindByIndex(kv.first);
        if (!entry) continue;
        if (!state.catalog->IsEntryEnabled(*entry, state.policy.allowInactiveRows, state.policy.allowMismatch0002500)) {
            continue;
        }
        if (entry->rewardType != ItemCollectionProtocol::RewardTypeEffect) continue;
        for (uint8_t k = 0; k < entry->effCount; ++k) {
            const auto& eff = entry->effects[k];
            if (eff.code == 0) continue;
            totals[eff.code] += eff.valueNative;
        }
    }

    out.reserve(totals.size());
    for (const auto& kv : totals) {
        if (kv.second != 0.0f) {
            out.push_back(StatBonusRow{kv.first, kv.second});
        }
    }
    std::sort(out.begin(), out.end(), [](const StatBonusRow& a, const StatBonusRow& b) {
        return a.effCode < b.effCode;
    });
    return out;
}

DragDropEvalResult EvaluateDragDropEligibility(const NativeDragSnapshot& drag,
                                               const SlotSpec& slot,
                                               bool alreadyRegistered,
                                               PolicyState policy) {
    DragDropEvalResult out{};
    if (!drag.active || drag.tableCode == 0xFFu || drag.itemIndex == 0xFFFFu) {
        out.status = DragDropEligibility::None;
        return out;
    }
    if (alreadyRegistered) {
        out.status = DragDropEligibility::AlreadyRegistered;
        out.reason = "Slot already registered";
        return out;
    }
    if (!slot.IsValidIn415()) {
        out.status = DragDropEligibility::WrongItem;
        out.reason = "Slot unavailable";
        return out;
    }
    if (drag.tableCode != slot.tableCode || drag.itemIndex != slot.itemIndex) {
        out.status = DragDropEligibility::WrongItem;
        out.reason = "Wrong item for this slot";
        return out;
    }
    if (drag.isLocked) {
        out.status = DragDropEligibility::ItemLocked;
        out.reason = "Item locked (ModItemLock)";
        return out;
    }

    const bool exactOnly = (policy.requireExactUpgrade || !policy.allowHigherUpgrade);
    if (drag.dwLv != 0u) {
        ::ItemCollection::UpgradeCheckPolicy upgPol{};
        upgPol.requireExactUpgrade = policy.requireExactUpgrade;
        upgPol.allowHigherUpgrade  = policy.allowHigherUpgrade;
        const auto res = ::ItemCollection::ValidateSlotUpgrade(
            slot.talicType, slot.minUpgrade, drag.dwLv, upgPol);
        if (res != ItemCollectionProtocol::RegisterResult::Ok) {
            out.status = DragDropEligibility::UpgradeMismatch;
            char buf[96] = {};
            if (res == ItemCollectionProtocol::RegisterResult::TalicMismatch) {
                std::snprintf(buf, sizeof(buf), "Requires +%u %s",
                              static_cast<unsigned>(slot.minUpgrade), TalicName(slot.talicType));
            } else if (res == ItemCollectionProtocol::RegisterResult::UpgradeNotExact) {
                if (slot.HasUpgradeReq()) {
                    std::snprintf(buf, sizeof(buf), "Requires exact +%u",
                                  static_cast<unsigned>(slot.minUpgrade));
                } else {
                    std::snprintf(buf, sizeof(buf), "Requires exact +0");
                }
            } else {
                std::snprintf(buf, sizeof(buf), "Requires +%u or higher",
                              static_cast<unsigned>(slot.minUpgrade));
            }
            out.reason = buf;
            return out;
        }
    } else {
        // Fallback when synthetic/test snapshot specifies upgradeLevel without dwLv bitfield
        if (slot.HasUpgradeReq()) {
            if (slot.talicType != ::ItemCollection::kTalicAny) {
                out.status = DragDropEligibility::UpgradeMismatch;
                char buf[96] = {};
                std::snprintf(buf, sizeof(buf), "Requires +%u %s",
                              static_cast<unsigned>(slot.minUpgrade), TalicName(slot.talicType));
                out.reason = buf;
                return out;
            }
            if (drag.upgradeLevel < slot.minUpgrade) {
                out.status = DragDropEligibility::UpgradeMismatch;
                char buf[96] = {};
                std::snprintf(buf, sizeof(buf), "Requires +%u or higher",
                              static_cast<unsigned>(slot.minUpgrade));
                out.reason = buf;
                return out;
            }
            if (exactOnly && drag.upgradeLevel != slot.minUpgrade) {
                out.status = DragDropEligibility::UpgradeMismatch;
                char buf[96] = {};
                std::snprintf(buf, sizeof(buf), "Requires exact +%u",
                              static_cast<unsigned>(slot.minUpgrade));
                out.reason = buf;
                return out;
            }
        } else if (exactOnly && drag.upgradeLevel != 0u) {
            out.status = DragDropEligibility::UpgradeMismatch;
            out.reason = "Requires exact +0";
            return out;
        }
    }

    out.status = DragDropEligibility::Eligible;
    out.reason = "Eligible for registration";
    return out;
}

const SlotDropTarget* FindDropTargetAtPoint(const State& state, float x, float y) {
    for (const auto& t : state.frameDropTargets) {
        if (x >= t.rectMin.x && x <= t.rectMax.x &&
            y >= t.rectMin.y && y <= t.rectMax.y) {
            return &t;
        }
    }
    return nullptr;
}

bool ShouldSwallowNativeKeyMessage(uint32_t msg,
                                   uintptr_t wParam,
                                   bool wantCaptureKeyboard,
                                   bool wantTextInput,
                                   bool interactiveOverlayOpen) {
    constexpr uint32_t  kWmKeyDown    = 0x0100u;
    constexpr uint32_t  kWmKeyUp      = 0x0101u;
    constexpr uint32_t  kWmChar       = 0x0102u;
    constexpr uint32_t  kWmDeadChar   = 0x0103u;
    constexpr uint32_t  kWmSysKeyDown = 0x0104u;
    constexpr uint32_t  kWmSysKeyUp   = 0x0105u;
    constexpr uint32_t  kWmSysChar    = 0x0106u;
    constexpr uintptr_t kVkEscape     = 0x1Bu;

    const bool isKeyMsg =
        (msg == kWmKeyDown) || (msg == kWmKeyUp) || (msg == kWmChar) ||
        (msg == kWmDeadChar) || (msg == kWmSysKeyDown) || (msg == kWmSysKeyUp) ||
        (msg == kWmSysChar);
    if (!isKeyMsg) return false;

    if (!wantCaptureKeyboard && !wantTextInput) {
        return false;
    }

    // Allow VK_ESCAPE key-down to route cleanly to overlay ESC close handlers when an
    // interactive overlay is open (modal -> window precedence in ModItemCollection/NpcBuffer).
    if (interactiveOverlayOpen && msg == kWmKeyDown && wParam == kVkEscape) {
        return false;
    }

    return true;
}

void RenderChromePreview(ImDrawList* dl, ImVec2 origin, ImVec2 size, const State& state) {
    if (!dl || size.x < 120.0f || size.y < 120.0f) return;
    Ether::white = ImGui::GetFontTexUvWhitePixel();

    const ImVec2 p0 = origin;
    const ImVec2 p1{origin.x + size.x, origin.y + size.y};
    const Ether::Tone faction = RaceTone(state.playerRace);

    // Recessed arctic-obsidian cavity + Hybrid 9-slice EtherAtlas window frame
    DrawChamferedPanel(dl, p0, p1, kChamfer,
                       Ether::Ink800(0.96f), Ether::Ink900(0.98f), Ether::Frost200(0.12f));
    EtherAtlas::DrawAtlasWindowFrame(dl, p0, p1);

    // Top sanctuary atmospheric glow
    Ether::Glow(dl, {p0.x + size.x * 0.5f, p0.y + 18.0f},
                size.x * 0.36f, 44.0f, faction(0.09f), 20);

    // Header Crest wings (EtherAtlas) flanking canonical spinning Ether::Star
    const ImVec2 crestCenter{p0.x + 50.0f, p0.y + 33.0f};
    EtherAtlas::DrawAtlasHeaderCrest(dl, crestCenter, 34.0f);
    DrawEtherCrest(dl, crestCenter, 11.5f, state.clockSec, faction);

    // Ornamental header & footer dividers (EtherAtlas::DrawAtlasDivider)
    const float sepY = p0.y + kHeaderHeight;
    EtherAtlas::DrawAtlasDivider(dl, p0.x + 16.0f, p1.x - 16.0f, sepY, 12.0f);

    // Tabs/Filters crisp hairline
    const float filterBotY = p0.y + kHeaderHeight + kTabsHeight + kFilterHeight + 8.0f;
    Ether::Hairline(dl, p0.x + 16.0f, p1.x - 16.0f, filterBotY, 1.0f,
                    Ether::Frost200(0.14f), Ether::Frost200(0.14f));

    // Footer ornamental divider
    const float footY = p1.y - kFooterHeight;
    EtherAtlas::DrawAtlasDivider(dl, p0.x + 16.0f, p1.x - 16.0f, footY, 10.0f);
}

void Render(State& state, const Actions& actions, float dtSec, uint64_t nowMs) {
    if (!state.open) {
        state.frameDropTargets.clear();
        state.hasLastWindowRect = false;
        return;
    }

    state.frameDropTargets.clear();
    state.clockSec += (dtSec > 0.0f && dtSec < 0.25f) ? dtSec : 0.016f;
    if (state.noticeTone != NoticeTone::None && state.noticeExpire > 0.0f &&
        state.clockSec >= state.noticeExpire) {
        state.noticeTone = NoticeTone::None;
        state.noticeText.clear();
    }

    RebuildFilteredCacheIfNeeded(state);

    ImGuiIO& io = ImGui::GetIO();
    Ether::white = ImGui::GetFontTexUvWhitePixel();
    ImFont* displayFont = ResolveDisplayFont();
    ImFont* bodyFont    = ResolveBodyFont();

    const float clampedW = (io.DisplaySize.x > 300.0f) ? (std::min)(kWindowWidth, io.DisplaySize.x - 36.0f) : kWindowWidth;
    const float clampedH = (io.DisplaySize.y > 300.0f) ? (std::min)(kWindowHeight, io.DisplaySize.y - 36.0f) : kWindowHeight;
    const float anchorY  = (io.DisplaySize.y > clampedH + 100.0f)
        ? (io.DisplaySize.y - 76.0f) * 0.5f
        : io.DisplaySize.y * 0.5f;

    ImGui::SetNextWindowSize(ImVec2(clampedW, clampedH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, anchorY),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 2.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    ImGuiWindowFlags winFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (state.confirmModal.active) {
        winFlags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus;
    }

    bool wantClose = false;
    bool parentDrawn = false;
    ImVec2 winPos{};
    ImVec2 winSize{};
    if (ImGui::Begin("##SynaptixItemCollection", &state.open, winFlags)) {
        parentDrawn = true;
        winPos  = ImGui::GetWindowPos();
        winSize = ImGui::GetWindowSize();
        state.lastWindowMin     = winPos;
        state.lastWindowMax     = ImVec2(winPos.x + winSize.x, winPos.y + winSize.y);
        state.hasLastWindowRect = true;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const Ether::Tone faction = RaceTone(state.playerRace);

        // 1. Ether of Heaven Chrome
        RenderChromePreview(dl, winPos, winSize, state);

        // 2. Top Header: Title, Progress Counter, Global Progress Bar, Refresh & Close
        const float titleX = winPos.x + 94.0f;
        dl->AddText(displayFont, 19.0f, {titleX, winPos.y + 13.0f},
                    Ether::Frost100(0.98f), "ITEM COLLECTION");

        float pillW = 0.0f;
        const char* scopeTxt = (state.policy.scopeMode == ItemCollectionProtocol::ScopeAccountRace)
            ? "Account-Race Scope" : "Character Scope";
        DrawPill(dl, bodyFont, 11.0f, {titleX, winPos.y + 39.0f},
                 scopeTxt, Ether::Ink600(0.85f), Ether::Gold(0.35f), Ether::GoldLight(0.92f), pillW);
        DrawPill(dl, bodyFont, 11.0f, {titleX + pillW + 6.0f, winPos.y + 39.0f},
                 RaceMaskLabel(PlayerRaceBit(state.playerRace)),
                 faction(0.16f), faction(0.45f), faction(0.95f), pillW);

        // Global progress counter + bar
        const uint32_t totalActive = state.cachedEnabledCount;
        const uint32_t completedCnt = state.hasServerStats
            ? (std::max)(static_cast<uint32_t>(state.serverCompletedCount), state.cachedCompletedCount)
            : state.cachedCompletedCount;
        const float pct = (totalActive > 0u)
            ? (static_cast<float>(completedCnt) * 100.0f / static_cast<float>(totalActive))
            : 0.0f;
        const float pctClamped = Ether::Clamp01(pct * 0.01f);

        const float progBarW = 240.0f;
        const float progBarX = winPos.x + winSize.x - 140.0f - progBarW - 18.0f;
        const float progBarY = winPos.y + 37.0f;

        char progTxt[64] = {};
        std::snprintf(progTxt, sizeof(progTxt), "%4u / %-4u   (%5.1f%%)", completedCnt, totalActive, pct);
        const ImVec2 pTs = bodyFont->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, progTxt);
        dl->AddText(bodyFont, 12.5f, {progBarX + progBarW - pTs.x, winPos.y + 16.0f},
                    Ether::GoldHigh(0.96f), progTxt);

        dl->AddRectFilled({progBarX, progBarY}, {progBarX + progBarW, progBarY + 11.0f},
                          Ether::Ink900(0.92f), 2.0f);
        if (pctClamped > 0.001f) {
            const float fillW = (std::max)(3.0f, progBarW * pctClamped);
            Ether::Quad(dl,
                        {progBarX + 1.0f, progBarY + 1.0f},
                        {progBarX + fillW - 1.0f, progBarY + 1.0f},
                        {progBarX + fillW - 1.0f, progBarY + 10.0f},
                        {progBarX + 1.0f, progBarY + 10.0f},
                        Ether::Gold(0.85f), Ether::GoldHigh(0.98f),
                        Ether::GoldHigh(0.90f), Ether::GoldLow(0.82f));
        }
        dl->AddRect({progBarX, progBarY}, {progBarX + progBarW, progBarY + 11.0f},
                    Ether::Frost200(0.22f), 2.0f, 0, 1.0f);

        // Header Refresh Button
        const ImVec2 refPos{winPos.x + winSize.x - 126.0f, winPos.y + 19.0f};
        const ImVec2 refSz{78.0f, 26.0f};
        ImGui::SetCursorScreenPos(refPos);
        if (ImGui::InvisibleButton("##HeaderRefresh", refSz)) {
            if (actions.onRefresh) actions.onRefresh();
        }
        const bool refHov = ImGui::IsItemHovered();
        dl->AddRectFilled(refPos, {refPos.x + refSz.x, refPos.y + refSz.y},
                          refHov ? Ether::Ink600(0.95f) : Ether::Ink800(0.82f), 2.0f);
        dl->AddRect(refPos, {refPos.x + refSz.x, refPos.y + refSz.y},
                    refHov ? Ether::Ice(0.65f) : Ether::Frost200(0.22f), 2.0f, 0, 1.0f);
        const char* refLbl = state.syncing ? "Sync..." : "Refresh";
        const ImVec2 rTs = bodyFont->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, refLbl);
        dl->AddText(bodyFont, 12.0f,
                    {refPos.x + (refSz.x - rTs.x) * 0.5f, refPos.y + (refSz.y - rTs.y) * 0.5f},
                    refHov ? Ether::Frost100(1.0f) : Ether::Frost200(0.90f), refLbl);

        // Header Close Button [X]
        const ImVec2 closePos{winPos.x + winSize.x - 40.0f, winPos.y + 19.0f};
        const ImVec2 closeSz{26.0f, 26.0f};
        ImGui::SetCursorScreenPos(closePos);
        if (ImGui::InvisibleButton("##CloseBtn", closeSz)) {
            wantClose = true;
        }
        const bool closeHov = ImGui::IsItemHovered();
        dl->AddRectFilled(closePos, {closePos.x + closeSz.x, closePos.y + closeSz.y},
                          closeHov ? kErr(0.26f) : Ether::Ink600(0.65f), 2.0f);
        dl->AddRect(closePos, {closePos.x + closeSz.x, closePos.y + closeSz.y},
                    closeHov ? kErr(0.75f) : Ether::Frost200(0.20f), 2.0f, 0, 1.0f);
        const ImVec2 cx{closePos.x + closeSz.x * 0.5f, closePos.y + closeSz.y * 0.5f};
        const ImU32 xCol = closeHov ? Ether::Frost100(1.0f) : Ether::Frost400(0.90f);
        dl->AddLine({cx.x - 4.5f, cx.y - 4.5f}, {cx.x + 4.5f, cx.y + 4.5f}, xCol, 1.4f);
        dl->AddLine({cx.x + 4.5f, cx.y - 4.5f}, {cx.x - 4.5f, cx.y + 4.5f}, xCol, 1.4f);

        // 3. Category & Status Tabs
        struct TabDef { CategoryTab tab; const char* label; };
        static constexpr TabDef kTabs[] = {
            {CategoryTab::All,        "All"},
            {CategoryTab::Normal,     "Normal"},
            {CategoryTab::Special,    "Special"},
            {CategoryTab::Event,      "Event"},
            {CategoryTab::InProgress, "In Progress"},
            {CategoryTab::Ready,      "Ready"},
            {CategoryTab::Completed,  "Completed"},
        };

        float tabX = winPos.x + 16.0f;
        const float tabY = winPos.y + kHeaderHeight + 6.0f;
        const float tabH = 26.0f;
        for (const auto& t : kTabs) {
            const ImVec2 ts = bodyFont->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, t.label);
            const float tabW = ts.x + 24.0f;
            const bool active = (state.activeTab == t.tab);
            ImGui::SetCursorScreenPos({tabX, tabY});
            char tid[32];
            std::snprintf(tid, sizeof(tid), "##Tab_%u", static_cast<unsigned>(t.tab));
            if (ImGui::InvisibleButton(tid, {tabW, tabH})) {
                state.activeTab = t.tab;
            }
            const bool hov = ImGui::IsItemHovered();
            const ImU32 bg = active ? Ether::Gold(0.16f) : (hov ? Ether::Ink600(0.85f) : kElevated(0.65f));
            const ImU32 br = active ? Ether::GoldHigh(0.82f) : (hov ? Ether::Frost200(0.32f) : Ether::Frost200(0.14f));
            const ImU32 tx = active ? Ether::GoldLight(1.0f) : (hov ? Ether::Frost100(0.95f) : Ether::Frost400(0.92f));
            dl->AddRectFilled({tabX, tabY}, {tabX + tabW, tabY + tabH}, bg, 2.0f);
            dl->AddRect({tabX, tabY}, {tabX + tabW, tabY + tabH}, br, 2.0f, 0, 1.0f);
            if (active) {
                dl->AddRectFilled({tabX + 4.0f, tabY + tabH - 2.0f}, {tabX + tabW - 4.0f, tabY + tabH},
                                  Ether::GoldHigh(0.95f), 1.0f);
            }
            dl->AddText(bodyFont, 12.5f,
                        {tabX + (tabW - ts.x) * 0.5f, tabY + (tabH - ts.y) * 0.5f},
                        tx, t.label);
            tabX += tabW + 6.0f;
        }

        // Filtered count readout on right of tab bar
        char matchCnt[48] = {};
        std::snprintf(matchCnt, sizeof(matchCnt), "Showing %u",
                      static_cast<unsigned>(state.cachedFilteredPos.size()));
        const ImVec2 mcTs = bodyFont->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, matchCnt);
        dl->AddText(bodyFont, 12.0f,
                    {winPos.x + winSize.x - 18.0f - mcTs.x, tabY + 6.0f},
                    Ether::Frost400(0.90f), matchCnt);

        // 4. Filter Bar (Search + Race + Upgrade + Stat Effect)
        const float filterY = winPos.y + kHeaderHeight + kTabsHeight + 6.0f;
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.043f, 0.071f, 0.125f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.063f, 0.102f, 0.169f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.078f, 0.125f, 0.205f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.81f, 0.87f, 0.94f, 0.18f));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.027f, 0.047f, 0.082f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.85f, 0.69f, 0.40f, 0.24f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.85f, 0.69f, 0.40f, 0.38f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.96f, 0.99f, 0.96f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));

        float fx = winPos.x + 16.0f;
        const float searchW = 280.0f;
        ImGui::SetCursorScreenPos({fx, filterY});
        ImGui::SetNextItemWidth(searchW);
        ImGui::InputTextWithHint("##SearchCol", "Search collection, item, or effect...",
                                 state.searchBuf, sizeof(state.searchBuf));
        fx += searchW + 10.0f;

        // Race Filter Combo
        static constexpr const char* kRaceItems[] = {"Race: All", "Race: Bellato", "Race: Cora", "Race: Accretia"};
        int raceIdx = static_cast<int>(state.raceFilter);
        ImGui::SetCursorScreenPos({fx, filterY});
        ImGui::SetNextItemWidth(138.0f);
        if (ImGui::Combo("##RaceFilter", &raceIdx, kRaceItems, 4)) {
            state.raceFilter = static_cast<RaceFilter>(raceIdx);
        }
        fx += 148.0f;

        // Upgrade Filter Combo
        static constexpr const char* kUpgItems[] = {"Upgrade: All", "Upgrade: +0", "Upgrade: +1+", "Upgrade: +3+", "Upgrade: +5+"};
        int upgIdx = static_cast<int>(state.upgradeFilter);
        ImGui::SetCursorScreenPos({fx, filterY});
        ImGui::SetNextItemWidth(132.0f);
        if (ImGui::Combo("##UpgFilter", &upgIdx, kUpgItems, 5)) {
            state.upgradeFilter = static_cast<UpgradeFilter>(upgIdx);
        }
        fx += 142.0f;

        // Stat Effect Filter Dropdown (all 36 effects)
        const char* curEffLabel = "All Effects";
        for (const auto& opt : kEffectFilterOptions) {
            if (opt.code == state.effectFilterCode) {
                curEffLabel = opt.label;
                break;
            }
        }
        const float effW = (std::max)(180.0f, (winPos.x + winSize.x - 16.0f) - fx - 64.0f);
        ImGui::SetCursorScreenPos({fx, filterY});
        ImGui::SetNextItemWidth(effW);
        if (ImGui::BeginCombo("##EffFilter", curEffLabel)) {
            for (const auto& opt : kEffectFilterOptions) {
                const bool sel = (opt.code == state.effectFilterCode);
                if (ImGui::Selectable(opt.label, sel)) {
                    state.effectFilterCode = opt.code;
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        fx += effW + 8.0f;

        // Clear filters button
        const float clearW = (std::max)(52.0f, (winPos.x + winSize.x - 16.0f) - fx);
        ImGui::SetCursorScreenPos({fx, filterY});
        if (ImGui::InvisibleButton("##ResetFilters", {clearW, 24.0f})) {
            state.searchBuf[0]     = '\0';
            state.raceFilter       = RaceFilter::All;
            state.upgradeFilter    = UpgradeFilter::All;
            state.effectFilterCode = 0;
            state.activeTab        = CategoryTab::All;
        }
        const bool clrHov = ImGui::IsItemHovered();
        dl->AddRectFilled({fx, filterY}, {fx + clearW, filterY + 24.0f},
                          clrHov ? Ether::Ink600(0.90f) : Ether::Ink800(0.80f), 2.0f);
        dl->AddRect({fx, filterY}, {fx + clearW, filterY + 24.0f},
                    clrHov ? Ether::Gold(0.55f) : Ether::Frost200(0.20f), 2.0f, 0, 1.0f);
        const char* clrTxt = "Reset";
        const ImVec2 clTs = bodyFont->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, clrTxt);
        dl->AddText(bodyFont, 11.5f,
                    {fx + (clearW - clTs.x) * 0.5f, filterY + (24.0f - clTs.y) * 0.5f},
                    clrHov ? Ether::Frost100(1.0f) : Ether::Frost400(0.95f), clrTxt);

        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(8);

        // 5. Main Split Body: Left Pane (~64%) + Right Pane (~36%)
        const float bodyTop    = winPos.y + kHeaderHeight + kTabsHeight + kFilterHeight + 16.0f;
        const float bodyHeight = winSize.y - (bodyTop - winPos.y) - kFooterHeight - 10.0f;
        const float innerW     = winSize.x - 32.0f;
        const float splitGap   = 12.0f;
        const float leftW      = std::floor((innerW - splitGap) * 0.64f);
        const float rightW     = innerW - splitGap - leftW;
        const float leftX      = winPos.x + 16.0f;
        const float rightX     = leftX + leftW + splitGap;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.02f, 0.04f, 0.07f, 0.45f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.85f, 0.69f, 0.40f, 0.35f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.94f, 0.84f, 0.63f, 0.58f));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.94f, 0.84f, 0.63f, 0.80f));

        // --- LEFT PANE: ImGuiListClipper-virtualized Collection List ---
        ImGui::SetCursorScreenPos({leftX, bodyTop});
        if (ImGui::BeginChild("##CollectionListPane", ImVec2(leftW, bodyHeight), false)) {
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            const float availW = ImGui::GetContentRegionAvail().x;

            if (!state.catalog || !state.catalog->IsLoaded()) {
                const char* msg = state.syncing
                    ? "Synchronizing Item Collection catalog..."
                    : "Item Collection catalog not loaded.";
                const ImVec2 ts = bodyFont->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, msg);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ldl->AddText(bodyFont, 14.0f, {p.x + (availW - ts.x) * 0.5f, p.y + bodyHeight * 0.38f},
                             Ether::Frost400(0.90f), msg);
            } else if (state.cachedFilteredPos.empty()) {
                const char* msg = "No collections match the current filters.";
                const ImVec2 ts = bodyFont->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, msg);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ldl->AddText(bodyFont, 14.0f, {p.x + (availW - ts.x) * 0.5f, p.y + bodyHeight * 0.38f},
                             Ether::Frost400(0.88f), msg);
            } else {
                const auto& entries = state.catalog->Entries();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(state.cachedFilteredPos.size()), kRowHeight + kRowGap);
                while (clipper.Step()) {
                    for (int visRow = clipper.DisplayStart; visRow < clipper.DisplayEnd; ++visRow) {
                        const size_t entryPos = state.cachedFilteredPos[static_cast<size_t>(visRow)];
                        const auto& entry = entries[entryPos];
                        const auto progIt = state.progress.find(entry.collectionIdx);
                        const CollectionProgress* prog = (progIt != state.progress.end()) ? &progIt->second : nullptr;

                        const bool completed = prog && prog->IsCompleted();
                        const bool expired   = prog && prog->IsExpired(state.serverNowUtc);
                        const bool selected  = (state.selectedCollection == entry.collectionIdx);
                        const uint8_t regCnt = prog ? CountRegisteredSlots(prog->slotMask, entry.slotCount) : 0;
                        const Ether::Tone accent = EntryAccentTone(entry);

                        ImGui::PushID(static_cast<int>(entry.collectionIdx));
                        const ImVec2 rowMin = ImGui::GetCursorScreenPos();
                        const ImVec2 rowMax{rowMin.x + availW, rowMin.y + kRowHeight};

                        const bool rowHovered = !state.confirmModal.active && ImGui::IsMouseHoveringRect(rowMin, rowMax);
                        const ImU32 rowBg = selected
                            ? Ether::Ink600(0.92f)
                            : (rowHovered ? Ether::Ink600(0.70f) : kElevated(0.82f));
                        const ImU32 rowBorder = selected
                            ? Ether::GoldHigh(0.75f)
                            : (completed && !expired ? kOk(0.40f)
                               : (rowHovered ? Ether::Gold(0.40f) : Ether::Frost200(0.14f)));

                        ldl->AddRectFilled(rowMin, rowMax, rowBg, 2.0f);
                        ldl->AddRect(rowMin, rowMax, rowBorder, 2.0f, 0, 1.0f);

                        // Left race/category accent pip
                        ldl->AddRectFilled({rowMin.x, rowMin.y + 5.0f},
                                           {rowMin.x + 3.0f, rowMax.y - 5.0f},
                                           selected ? Ether::GoldHigh(0.98f) : accent(0.82f), 1.0f);

                        // Top-left: Title + 6-star tier indicator
                        const float titleMaxW = availW - 210.0f;
                        DrawTextClippedEllipsis(ldl, bodyFont, 13.5f,
                                                {rowMin.x + 11.0f, rowMin.y + 7.0f},
                                                titleMaxW,
                                                completed && !expired ? kOk(0.98f) : Ether::Frost100(0.98f),
                                                entry.name);

                        // 6-star tier badge right of title area
                        const uint8_t tier = MaxEntryTier(entry);
                        const float starsX = rowMax.x - 196.0f;
                        if (tier > 0u) {
                            DrawTierStars(ldl, {starsX, rowMin.y + 8.0f}, tier, 4.6f);
                        }

                        // Top-right: Event countdown OR progress counter (tabular-nums)
                        char rightBadge[48] = {};
                        ImU32 badgeCol = Ether::Frost400(0.92f);
                        if (entry.IsTimed() && completed) {
                            if (expired) {
                                std::snprintf(rightBadge, sizeof(rightBadge), "EXPIRED");
                                badgeCol = kErr(0.95f);
                            } else if (prog && prog->expiresAtUtc > state.serverNowUtc) {
                                const std::string cd = FormatCountdown(prog->expiresAtUtc - state.serverNowUtc);
                                std::snprintf(rightBadge, sizeof(rightBadge), "%s", cd.c_str());
                                badgeCol = kWarn(0.96f);
                            } else {
                                std::snprintf(rightBadge, sizeof(rightBadge), "ACTIVE");
                                badgeCol = kOk(0.96f);
                            }
                        } else if (completed) {
                            std::snprintf(rightBadge, sizeof(rightBadge), "COMPLETE");
                            badgeCol = kOk(0.96f);
                        } else if (entry.IsTimed()) {
                            const std::string dur = FormatDurationSummary(entry.periodSeconds);
                            std::snprintf(rightBadge, sizeof(rightBadge), "%u/%u  [%s]",
                                          static_cast<unsigned>(regCnt),
                                          static_cast<unsigned>(entry.slotCount),
                                          dur.c_str());
                            badgeCol = Ether::Violet(0.95f);
                        } else {
                            std::snprintf(rightBadge, sizeof(rightBadge), "%u / %u",
                                          static_cast<unsigned>(regCnt),
                                          static_cast<unsigned>(entry.slotCount));
                            badgeCol = (regCnt > 0) ? Ether::GoldHigh(0.95f) : Ether::Frost400(0.88f);
                        }
                        const ImVec2 rbTs = bodyFont->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, rightBadge);
                        ldl->AddText(bodyFont, 11.5f, {rowMax.x - rbTs.x - 10.0f, rowMin.y + 8.0f},
                                     badgeCol, rightBadge);

                        // Middle row: 44x44 Ether Icon Sockets (1..6) — real native RF icons + drag-drop cues
                        float sockX = rowMin.x + 11.0f;
                        const float sockY = rowMin.y + 27.0f;
                        const float listClipTop = bodyTop;
                        const float listClipBot = bodyTop + bodyHeight;

                        bool chipClicked = false;
                        const bool raceOk = IsRaceCompatible(entry, state.playerRace);

                        for (uint8_t s = 0; s < entry.slotCount; ++s) {
                            const auto& slot = entry.slots[s];
                            const SlotMatchInfo match = EvaluateSlotMatch(state, entry, s, prog);
                            const ImVec2 s0{sockX, sockY};
                            const ImVec2 s1{sockX + kListSocketSz, sockY + kListSocketSz};

                            const bool alreadyReg = (match.status == SlotMatchState::Registered);
                            const DragDropEvalResult dragEval = state.drag.active
                                ? EvaluateDragDropEligibility(state.drag, slot, alreadyReg, state.policy)
                                : DragDropEvalResult{};
                            const bool dragEligible =
                                state.drag.active && raceOk && !completed &&
                                (dragEval.status == DragDropEligibility::Eligible);

                            ImGui::SetCursorScreenPos(s0);
                            char cid[24];
                            std::snprintf(cid, sizeof(cid), "##Sock_%u", static_cast<unsigned>(s));
                            if (!state.confirmModal.active && ImGui::InvisibleButton(cid, {kListSocketSz, kListSocketSz})) {
                                chipClicked = true;
                                state.selectedCollection = entry.collectionIdx;
                                if (!state.drag.active && !completed && raceOk &&
                                    (match.status == SlotMatchState::Ready || match.status == SlotMatchState::Locked)) {
                                    OpenConfirmModalForSlot(state, entry, s, match);
                                }
                            }
                            const bool sHov = !state.confirmModal.active && ImGui::IsItemHovered();
                            const bool dragRejectedHover =
                                state.drag.active && sHov && !dragEligible &&
                                (dragEval.status != DragDropEligibility::None || !raceOk || completed);

                            // Record visible screen-space hit-target while dragging from native inventory
                            if (state.drag.active && !state.confirmModal.active) {
                                const float visTop = (std::max)(s0.y, listClipTop);
                                const float visBot = (std::min)(s1.y, listClipBot);
                                if (visBot > visTop + 4.0f) {
                                    SlotDropTarget tgt{};
                                    tgt.rectMin             = ImVec2(s0.x, visTop);
                                    tgt.rectMax             = ImVec2(s1.x, visBot);
                                    tgt.collectionIdx       = entry.collectionIdx;
                                    tgt.slotIdx             = s;
                                    tgt.raceAllowed         = raceOk;
                                    tgt.collectionCompleted = completed;
                                    tgt.eligibility         = dragEval.status;
                                    tgt.reason              = dragEval.reason;
                                    state.frameDropTargets.push_back(std::move(tgt));
                                }
                            }

                            SlotSocketDrawParams sp{};
                            sp.tableCode         = slot.tableCode;
                            sp.itemIndex         = slot.itemIndex;
                            sp.itemGrade         = slot.itemGrade;
                            sp.minUpgrade        = slot.minUpgrade;
                            sp.hasUpgradeReq     = slot.HasUpgradeReq();
                            sp.registered        = alreadyReg;
                            sp.ready             = (match.status == SlotMatchState::Ready && raceOk && !completed);
                            sp.locked            = (match.status == SlotMatchState::Locked);
                            sp.dragActive        = state.drag.active;
                            sp.dragEligible      = dragEligible;
                            sp.dragRejectedHover = dragRejectedHover;
                            sp.hovered           = sHov;
                            sp.ownedCount        = match.eligibleBagIndices.size();
                            sp.clockSec          = state.clockSec;
                            sp.nowMs             = nowMs;
                            sp.gradePalette      = &state.gradePaletteArgb;
                            DrawSlotIconSocket(ldl, bodyFont, s0, s1, sp);

                            if (sHov) {
                                DrawItemSlotTooltip(state, entry, s, match,
                                                    state.drag.active ? &dragEval : nullptr,
                                                    raceOk, completed, bodyFont, nowMs);
                            }

                            sockX += kListSocketSz + kListSocketGp;
                        }

                        // Bottom line: Reward summary
                        std::string rewardLine;
                        if (entry.rewardType == ItemCollectionProtocol::RewardTypeItem) {
                            rewardLine = "[Item] ";
                            rewardLine += entry.rewardItemName.empty() ? "Completion Reward" : entry.rewardItemName;
                        } else {
                            for (uint8_t k = 0; k < entry.effCount; ++k) {
                                if (k > 0) rewardLine += "  |  ";
                                rewardLine += FormatEffectDisplay(entry.effects[k].code,
                                                                  entry.effects[k].valueNative,
                                                                  entry.effects[k].flags);
                            }
                        }
                        DrawTextClippedEllipsis(ldl, bodyFont, 11.5f,
                                                {rowMin.x + 11.0f, rowMin.y + 75.0f},
                                                availW - 22.0f,
                                                entry.rewardType == ItemCollectionProtocol::RewardTypeItem
                                                    ? Ether::GoldLight(0.92f)
                                                    : Ether::Ice(0.90f),
                                                rewardLine);

                        // Row background click to select (when no chip captured the click)
                        ImGui::SetCursorScreenPos(rowMin);
                        if (!chipClicked && !state.confirmModal.active &&
                            ImGui::InvisibleButton("##RowHit", {availW, kRowHeight})) {
                            state.selectedCollection = entry.collectionIdx;
                        }

                        ImGui::SetCursorScreenPos({rowMin.x, rowMax.y + kRowGap});
                        ImGui::Dummy(ImVec2(availW, 0.0f));
                        ImGui::PopID();
                    }
                }
            }
        }
        ImGui::EndChild();

        // --- RIGHT PANE: Top Selected Detail Card (~58%) + Bottom Cumulative Bonuses (~42%) ---
        const float detailH  = std::floor((bodyHeight - 10.0f) * 0.58f);
        const float bonusesH = bodyHeight - detailH - 10.0f;

        // Top Right Card Frame
        const ImVec2 d0{rightX, bodyTop};
        const ImVec2 d1{rightX + rightW, bodyTop + detailH};
        dl->AddRectFilled(d0, d1, kSurface(0.88f), 2.0f);
        dl->AddRect(d0, d1, Ether::Frost200(0.16f), 2.0f, 0, 1.0f);

        ImGui::SetCursorScreenPos({d0.x + 10.0f, d0.y + 8.0f});
        if (ImGui::BeginChild("##CollectionDetailCard", ImVec2(rightW - 20.0f, detailH - 16.0f), false)) {
            ImDrawList* ddl = ImGui::GetWindowDrawList();
            const float dw = ImGui::GetContentRegionAvail().x;
            const ::ItemCollection::CatalogEntry* sel =
                (state.catalog && state.selectedCollection != 0xFFFFu)
                    ? state.catalog->FindByIndex(state.selectedCollection)
                    : nullptr;

            if (!sel) {
                const char* emptyMsg = "Select a collection on the left to inspect slots and rewards.";
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ddl->AddText(bodyFont, 12.5f, {p.x + 6.0f, p.y + 24.0f}, Ether::Frost400(0.85f), emptyMsg);
            } else {
                const auto progIt = state.progress.find(sel->collectionIdx);
                const CollectionProgress* prog = (progIt != state.progress.end()) ? &progIt->second : nullptr;
                const bool completed = prog && prog->IsCompleted();
                const bool expired   = prog && prog->IsExpired(state.serverNowUtc);
                const bool raceOk    = IsRaceCompatible(*sel, state.playerRace);

                const ImVec2 topCur = ImGui::GetCursorScreenPos();
                DrawTextClippedEllipsis(ddl, displayFont, 15.0f, topCur, dw,
                                        Ether::GoldHigh(0.98f), sel->name);

                // Metadata pills
                float mx = topCur.x;
                const float my = topCur.y + 21.0f;
                float pw = 0.0f;
                const Ether::Tone eTone = EntryAccentTone(*sel);
                DrawPill(ddl, bodyFont, 10.5f, {mx, my}, CategoryLabel(sel->category),
                         eTone(0.16f), eTone(0.45f), eTone(0.95f), pw);
                mx += pw + 5.0f;
                DrawPill(ddl, bodyFont, 10.5f, {mx, my}, RaceMaskLabel(sel->raceMask),
                         Ether::Ink600(0.85f), Ether::Frost200(0.24f),
                         raceOk ? Ether::Frost200(0.95f) : kErr(0.95f), pw);
                mx += pw + 5.0f;
                if (sel->IsTimed()) {
                    std::string tLbl;
                    if (completed && expired) {
                        tLbl = "Expired";
                    } else if (completed && prog && prog->expiresAtUtc > state.serverNowUtc) {
                        tLbl = FormatCountdown(prog->expiresAtUtc - state.serverNowUtc);
                    } else {
                        tLbl = "Duration " + FormatDurationSummary(sel->periodSeconds);
                    }
                    DrawPill(ddl, bodyFont, 10.5f, {mx, my}, tLbl.c_str(),
                             kWarn(0.14f), kWarn(0.45f), kWarn(0.96f), pw);
                }

                // Reward summary lines
                float curY = my + 22.0f;
                if (sel->rewardType == ItemCollectionProtocol::RewardTypeItem) {
                    std::string itemRew = "Reward: [Item] ";
                    itemRew += sel->rewardItemName.empty() ? "Completion Item" : sel->rewardItemName;
                    if (prog && prog->IsRewardClaimed()) itemRew += " (Claimed)";
                    DrawTextClippedEllipsis(ddl, bodyFont, 12.0f, {topCur.x, curY}, dw,
                                            Ether::GoldLight(0.95f), itemRew);
                    curY += 17.0f;
                } else {
                    for (uint8_t k = 0; k < sel->effCount; ++k) {
                        const std::string line = FormatEffectDisplay(
                            sel->effects[k].code, sel->effects[k].valueNative, sel->effects[k].flags);
                        DrawTextClippedEllipsis(ddl, bodyFont, 12.0f, {topCur.x, curY}, dw,
                                                Ether::Ice(0.95f), line);
                        curY += 16.0f;
                    }
                }

                curY += 4.0f;
                Ether::Hairline(ddl, topCur.x, topCur.x + dw, curY, 1.0f,
                                Ether::Frost200(0.14f), Ether::Frost200(0.14f));
                curY += 7.0f;
                ImGui::SetCursorScreenPos({topCur.x, curY});

                // Clickable Slot Cards (1..6) with 44x44 Ether Icon Sockets + Rich Hover Tooltips
                const float detailClipTop = d0.y + 8.0f;
                const float detailClipBot = d1.y - 8.0f;
                for (uint8_t s = 0; s < sel->slotCount; ++s) {
                    const auto& slot = sel->slots[s];
                    const SlotMatchInfo match = EvaluateSlotMatch(state, *sel, s, prog);
                    const ImU32 gCol = GradeColorToImU32(slot.itemGrade, &state.gradePaletteArgb, 1.0f);
                    const bool alreadyReg = (match.status == SlotMatchState::Registered);
                    const DragDropEvalResult dragEval = state.drag.active
                        ? EvaluateDragDropEligibility(state.drag, slot, alreadyReg, state.policy)
                        : DragDropEvalResult{};
                    const bool dragEligible =
                        state.drag.active && raceOk && !completed &&
                        (dragEval.status == DragDropEligibility::Eligible);

                    ImGui::PushID(static_cast<int>(s));
                    const ImVec2 sc0 = ImGui::GetCursorScreenPos();
                    const float cardH = 54.0f;
                    const ImVec2 sc1{sc0.x + dw, sc0.y + cardH};

                    const bool cardHovered = !state.confirmModal.active && ImGui::IsMouseHoveringRect(sc0, sc1);
                    const bool dragRejectedHover =
                        state.drag.active && cardHovered && !dragEligible &&
                        (dragEval.status != DragDropEligibility::None || !raceOk || completed);

                    const ImU32 scBg = dragEligible
                        ? Ether::Gold(0.14f)
                        : (alreadyReg
                               ? kOk(0.11f)
                               : ((match.status == SlotMatchState::Ready && raceOk && !completed)
                                      ? kOk(0.08f)
                                      : kElevated(0.86f)));
                    const ImU32 scBr = dragRejectedHover
                        ? kErr(0.92f)
                        : (dragEligible
                               ? Ether::GoldHigh(0.92f)
                               : (alreadyReg
                                      ? kOk(0.55f)
                                      : ((match.status == SlotMatchState::Ready && raceOk && !completed)
                                             ? kOk(0.65f)
                                             : (cardHovered ? Ether::Gold(0.42f) : Ether::Frost200(0.14f)))));

                    ddl->AddRectFilled(sc0, sc1, scBg, 2.0f);
                    ddl->AddRect(sc0, sc1, scBr, 2.0f, 0, dragEligible || dragRejectedHover ? 1.4f : 1.0f);

                    // Record detail card rect as a drop target when dragging from native inventory
                    if (state.drag.active && !state.confirmModal.active) {
                        const float visTop = (std::max)(sc0.y, detailClipTop);
                        const float visBot = (std::min)(sc1.y, detailClipBot);
                        if (visBot > visTop + 4.0f) {
                            SlotDropTarget tgt{};
                            tgt.rectMin             = ImVec2(sc0.x, visTop);
                            tgt.rectMax             = ImVec2(sc1.x, visBot);
                            tgt.collectionIdx       = sel->collectionIdx;
                            tgt.slotIdx             = s;
                            tgt.raceAllowed         = raceOk;
                            tgt.collectionCompleted = completed;
                            tgt.eligibility         = dragEval.status;
                            tgt.reason              = dragEval.reason;
                            state.frameDropTargets.push_back(std::move(tgt));
                        }
                    }

                    // 44x44 Ether Icon Socket on left of detail slot card
                    const ImVec2 ds0{sc0.x + 5.0f, sc0.y + (cardH - kListSocketSz) * 0.5f};
                    const ImVec2 ds1{ds0.x + kListSocketSz, ds0.y + kListSocketSz};
                    SlotSocketDrawParams dsp{};
                    dsp.tableCode         = slot.tableCode;
                    dsp.itemIndex         = slot.itemIndex;
                    dsp.itemGrade         = slot.itemGrade;
                    dsp.minUpgrade        = slot.minUpgrade;
                    dsp.hasUpgradeReq     = slot.HasUpgradeReq();
                    dsp.registered        = alreadyReg;
                    dsp.ready             = (match.status == SlotMatchState::Ready && raceOk && !completed);
                    dsp.locked            = (match.status == SlotMatchState::Locked);
                    dsp.dragActive        = state.drag.active;
                    dsp.dragEligible      = dragEligible;
                    dsp.dragRejectedHover = dragRejectedHover;
                    dsp.hovered           = cardHovered;
                    dsp.ownedCount        = match.eligibleBagIndices.size();
                    dsp.clockSec          = state.clockSec;
                    dsp.nowMs             = nowMs;
                    dsp.gradePalette      = &state.gradePaletteArgb;
                    DrawSlotIconSocket(ddl, bodyFont, ds0, ds1, dsp);

                    // Item Name + Upgrade Req
                    char slotTitle[128] = {};
                    if (slot.HasUpgradeReq()) {
                        std::snprintf(slotTitle, sizeof(slotTitle), "+%u %s",
                                      static_cast<unsigned>(slot.minUpgrade), slot.itemName.c_str());
                    } else {
                        std::snprintf(slotTitle, sizeof(slotTitle), "%s", slot.itemName.c_str());
                    }
                    const float btnW = 74.0f;
                    const float infoX = ds1.x + 8.0f;
                    const float infoMaxW = (std::max)(40.0f, (sc1.x - btnW - 14.0f) - infoX);
                    DrawTextClippedEllipsis(ddl, bodyFont, 12.5f, {infoX, sc0.y + 8.0f},
                                            infoMaxW, gCol, slotTitle);

                    // Status Line
                    char stLine[96] = {};
                    ImU32 stCol = Ether::Frost600(0.95f);
                    if (dragEligible) {
                        std::snprintf(stLine, sizeof(stLine), "Drop dragged item here to register");
                        stCol = Ether::GoldHigh(0.98f);
                    } else if (match.status == SlotMatchState::Registered) {
                        std::snprintf(stLine, sizeof(stLine), "Registered");
                        stCol = kOk(0.96f);
                    } else if (match.status == SlotMatchState::Ready) {
                        const auto& bag = state.bagItems[match.eligibleBagIndices[0]];
                        std::snprintf(stLine, sizeof(stLine), "Ready (Bag %u-%02u, +%u)",
                                      static_cast<unsigned>(bag.bagSlot / 20u) + 1u,
                                      static_cast<unsigned>(bag.bagSlot % 20u) + 1u,
                                      static_cast<unsigned>(bag.upgradeLevel));
                        stCol = kOk(0.96f);
                    } else if (match.status == SlotMatchState::Locked) {
                        std::snprintf(stLine, sizeof(stLine), "Locked (ModItemLock)");
                        stCol = kErr(0.96f);
                    } else if (match.status == SlotMatchState::UpgradeMismatch) {
                        std::snprintf(stLine, sizeof(stLine), "Upgrade Mismatch (Need +%u %s)",
                                      static_cast<unsigned>(slot.minUpgrade), TalicName(slot.talicType));
                        stCol = kWarn(0.92f);
                    } else {
                        if (slot.HasUpgradeReq()) {
                            std::snprintf(stLine, sizeof(stLine), "Missing (Req +%u %s)",
                                          static_cast<unsigned>(slot.minUpgrade), TalicName(slot.talicType));
                        } else {
                            std::snprintf(stLine, sizeof(stLine), "Not in Inventory");
                        }
                        stCol = Ether::Frost600(0.92f);
                    }
                    DrawTextClippedEllipsis(ddl, bodyFont, 11.0f, {infoX, sc0.y + 29.0f},
                                            infoMaxW, stCol, stLine);

                    // Action Button ("REGISTER" / "DONE" / "LOCKED")
                    const float btnH = 26.0f;
                    const ImVec2 b0{sc1.x - btnW - 7.0f, sc0.y + (cardH - btnH) * 0.5f};
                    const ImVec2 b1{b0.x + btnW, b0.y + btnH};
                    const bool canClick =
                        !state.confirmModal.active && !state.drag.active && !state.registerInFlight &&
                        !completed && raceOk &&
                        (match.status == SlotMatchState::Ready || match.status == SlotMatchState::Locked);

                    ImGui::SetCursorScreenPos(b0);
                    if (ImGui::InvisibleButton("##RegSlotBtn", {btnW, btnH}) && canClick) {
                        OpenConfirmModalForSlot(state, *sel, s, match);
                    }
                    const bool bHov = canClick && ImGui::IsItemHovered();
                    const bool isReady = (match.status == SlotMatchState::Ready && raceOk && !completed);

                    const ImU32 bBg = (match.status == SlotMatchState::Registered)
                        ? kOk(0.16f)
                        : (isReady ? (bHov ? Ether::Gold(0.34f) : Ether::Gold(0.18f))
                                   : Ether::Ink800(0.65f));
                    const ImU32 bBr = (match.status == SlotMatchState::Registered)
                        ? kOk(0.55f)
                        : (isReady ? (bHov ? Ether::GoldHigh(0.96f) : Ether::Gold(0.68f))
                                   : Ether::Frost600(0.28f));
                    const ImU32 bTx = (match.status == SlotMatchState::Registered)
                        ? kOk(0.96f)
                        : (isReady ? (bHov ? Ether::Frost100(1.0f) : Ether::GoldLight(0.96f))
                                   : Ether::Frost600(0.80f));

                    ddl->AddRectFilled(b0, b1, bBg, 2.0f);
                    ddl->AddRect(b0, b1, bBr, 2.0f, 0, 1.0f);

                    const char* bLbl =
                        (match.status == SlotMatchState::Registered) ? "DONE" :
                        (match.status == SlotMatchState::Locked)     ? "LOCKED" :
                                                                       "REGISTER";
                    const ImVec2 btTs = bodyFont->CalcTextSizeA(11.0f, FLT_MAX, 0.0f, bLbl);
                    ddl->AddText(bodyFont, 11.0f,
                                 {b0.x + (btnW - btTs.x) * 0.5f, b0.y + (btnH - btTs.y) * 0.5f},
                                 bTx, bLbl);

                    if (cardHovered) {
                        DrawItemSlotTooltip(state, *sel, s, match,
                                            state.drag.active ? &dragEval : nullptr,
                                            raceOk, completed, bodyFont, nowMs);
                    }

                    ImGui::SetCursorScreenPos({sc0.x, sc1.y + 5.0f});
                    ImGui::Dummy(ImVec2(dw, 0.0f));
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();

        // Bottom Right Card: Cumulative Active Bonuses
        const ImVec2 b0{rightX, bodyTop + detailH + 10.0f};
        const ImVec2 b1{rightX + rightW, bodyTop + bodyHeight};
        dl->AddRectFilled(b0, b1, kSurface(0.88f), 2.0f);
        dl->AddRect(b0, b1, Ether::Frost200(0.16f), 2.0f, 0, 1.0f);

        dl->AddText(displayFont, 13.5f, {b0.x + 12.0f, b0.y + 9.0f},
                    Ether::GoldHigh(0.96f), "ACTIVE BONUSES");
        const char* srcBadge = state.hasServerStats ? "Server Authoritative" : "Local Preview";
        const ImVec2 sbTs = bodyFont->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, srcBadge);
        dl->AddText(bodyFont, 10.5f, {b1.x - sbTs.x - 12.0f, b0.y + 11.0f},
                    state.hasServerStats ? kOk(0.88f) : Ether::Frost400(0.80f), srcBadge);
        Ether::Hairline(dl, b0.x + 10.0f, b1.x - 10.0f, b0.y + 30.0f, 1.0f,
                        Ether::Frost200(0.14f), Ether::Gold(0.32f));

        ImGui::SetCursorScreenPos({b0.x + 10.0f, b0.y + 36.0f});
        if (ImGui::BeginChild("##CumulativeBonuses", ImVec2(rightW - 20.0f, bonusesH - 44.0f), false)) {
            ImDrawList* bdl = ImGui::GetWindowDrawList();
            const float bw = ImGui::GetContentRegionAvail().x;

            std::vector<StatBonusRow> localFallback;
            const std::vector<StatBonusRow>& rows = state.hasServerStats
                ? state.serverStats
                : (localFallback = ComputeLocalActiveBonuses(state));

            if (rows.empty()) {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                bdl->AddText(bodyFont, 12.0f, {p.x + 4.0f, p.y + 14.0f},
                             Ether::Frost600(0.92f), "Complete collections to unlock permanent account/character bonuses.");
            } else {
                for (size_t i = 0; i < rows.size(); ++i) {
                    const auto& row = rows[i];
                    const ImVec2 rp = ImGui::GetCursorScreenPos();
                    const float rh = 22.0f;
                    if ((i & 1u) == 0u) {
                        bdl->AddRectFilled(rp, {rp.x + bw, rp.y + rh}, Ether::Ink900(0.45f), 2.0f);
                    }
                    std::string label = ::ItemCollection::EffectShortName(row.effCode);
                    if (row.effCode == 57) {
                        label += " (MAU Frame Repair in 4.15)";
                    }
                    const std::string valStr = FormatEffectValueOnly(row.effCode, row.valueNative);
                    const ImVec2 vTs = bodyFont->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, valStr.c_str());

                    DrawTextClippedEllipsis(bdl, bodyFont, 12.0f, {rp.x + 6.0f, rp.y + 4.0f},
                                            bw - vTs.x - 18.0f, Ether::Frost200(0.94f), label);
                    bdl->AddText(bodyFont, 12.0f, {rp.x + bw - vTs.x - 6.0f, rp.y + 4.0f},
                                 kOk(0.96f), valStr.c_str());

                    ImGui::SetCursorScreenPos({rp.x, rp.y + rh + 2.0f});
                    ImGui::Dummy(ImVec2(bw, 0.0f));
                }
            }
        }
        ImGui::EndChild();

        ImGui::PopStyleColor(5);

        // 6. Footer: Status Notice Banner
        const float footTop = winPos.y + winSize.y - kFooterHeight;
        if (state.noticeTone != NoticeTone::None && !state.noticeText.empty()) {
            const Ether::Tone nt = (state.noticeTone == NoticeTone::Success)
                ? kOk
                : ((state.noticeTone == NoticeTone::Warning) ? kWarn : kErr);
            dl->AddRectFilled({winPos.x + 16.0f, footTop + 8.0f},
                              {winPos.x + winSize.x - 16.0f, footTop + 36.0f},
                              nt(0.14f), 2.0f);
            dl->AddRect({winPos.x + 16.0f, footTop + 8.0f},
                        {winPos.x + winSize.x - 16.0f, footTop + 36.0f},
                        nt(0.45f), 2.0f, 0, 1.0f);
            DrawTextClippedEllipsis(dl, bodyFont, 12.5f,
                                    {winPos.x + 26.0f, footTop + 15.0f},
                                    winSize.x - 52.0f, nt(0.98f), state.noticeText);
        } else {
            dl->AddText(bodyFont, 11.5f, {winPos.x + 18.0f, footTop + 15.0f},
                        Ether::Frost600(0.92f),
                        "Hotkey: Ctrl+J  |  Click or Drag & Drop from Inventory to register  |  ESC closes modal/window.");
        }
    }
    ImGui::End();

    ImGui::PopStyleColor(1);
    ImGui::PopStyleVar(3);

    // 7. Top-Level Confirmation Modal Overlay (rendered strictly after parent & all child windows)
    if (parentDrawn && state.confirmModal.active) {
        RenderConfirmationModal(state, actions, displayFont, bodyFont, winPos, winSize, nowMs);
    }

    if (wantClose || !state.open) {
        state.open = false;
        state.confirmModal.active = false;
        state.confirmModal.pinnedFromDrag = false;
        state.frameDropTargets.clear();
        state.hasLastWindowRect = false;
        if (actions.onClose) actions.onClose();
    }
}

} // namespace ItemCollectionWindow
} // namespace UI
