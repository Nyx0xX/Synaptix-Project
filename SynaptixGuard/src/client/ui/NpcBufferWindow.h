#pragma once
// ============================================================================
// SYNAPTIX CLIENT UI: ETHER OF HEAVEN NPC BUFFER WINDOW
// ============================================================================
// Pure EtherKit + ImGui presentation layer (zero game-binary pointers, zero
// ImDrawCallback / UserCallback -> RenderBridgeImGuiDrawDataFast-safe).

#include "protocol/NpcBufferProtocol.h"
#include "ui/EtherAtlas.h"
#include "imgui.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace UI {
namespace NpcBufferWindow {

enum class NoticeTone : uint8_t {
    None = 0,
    Success,
    Warning,
    Error,
};

enum class EligibilityStatus : uint8_t {
    Eligible = 0,
    PremiumRequired,
    RaceRestricted,
    CurrencyUnavailable,
};

struct BuffRow {
    uint16_t buffKey     = 0;
    uint8_t  effectCode  = NpcBufferProtocol::EffectCodeForce;
    uint16_t effectIndex = 0;
    uint8_t  level       = NpcBufferProtocol::DefaultBuffLevel;
    uint8_t  raceMask    = 0;
    NpcBufferProtocol::Currency currency = NpcBufferProtocol::Currency::Race;
    uint32_t cost        = 0;
    uint16_t durationSec = 0;
    std::string name;
    std::string description; // Native NDSkillForce.edf stat/effect description (empty -> deterministic fallback)
};

struct BuffTooltipSummary {
    std::string              displayName;
    std::string              kindLabel;         // "Skill", "Force", "Class Skill", "Enhancement"
    std::string              levelLabel;        // "Lv. 6"
    std::string              durationLabel;     // "12m 00s"
    std::string              costLabel;         // "10,000 Dalant" / "Free"
    std::string              effectDescription; // Native breakdown or deterministic fallback
    std::string              eligibilityLabel;  // "Eligible" / "Premium Required" / "Race Restricted (...)"
    EligibilityStatus        eligibility     = EligibilityStatus::Eligible;
    bool                     hasCurrencyIcon = false;
    EtherAtlas::AtlasRegion  currencyIcon    = EtherAtlas::AtlasRegion::IconCurrencyGold;
};

struct State {
    bool open            = false;
    bool loading         = false;
    bool gmTestMode      = false;
    bool premiumRequired = false;
    bool playerIsPremium = false;
    bool isCharged       = true;
    uint8_t playerRace   = 0; // 0=Bellato, 1=Cora, 2=Accretia
    NpcBufferProtocol::Currency currency = NpcBufferProtocol::Currency::Race;
    uint32_t npcSerial   = 0;
    uint64_t lastBuyMs   = 0;
    uint16_t lastBuyKey  = 0;
    float    clockSec    = 0.0f;

    bool  anchorApplied  = false;
    float lastWorkW      = 0.0f;
    float lastWorkH      = 0.0f;

    NoticeTone  noticeTone    = NoticeTone::None;
    std::string noticeText;
    float       noticeExpire  = 0.0f;

    std::vector<BuffRow> rows;
};

struct Actions {
    std::function<void(uint16_t buffKey, uint8_t level)> onPurchase;
    std::function<void()> onRefresh;
    std::function<void()> onClose;
};

// Default logical dimensions for NpcBuffer window (clamped automatically on tight viewports).
inline constexpr float kDefaultWindowWidth  = 532.0f;
inline constexpr float kDefaultWindowHeight = 476.0f;
inline constexpr float kBuffSocketSize      = 36.0f;

// Optional font binding from Hooks::D3D (falls back cleanly to io.Fonts if unset).
void BindFonts(ImFont* displayFont, ImFont* bodyFont);

// Pure, unit-testable formatters & metadata helpers.
std::string FormatDuration(uint16_t seconds);
std::string FormatCost(uint32_t cost, NpcBufferProtocol::Currency currency, uint8_t playerRace);
const char* EffectKindLabel(uint8_t effectCode);
const char* EffectKindDisplayLabel(uint8_t effectCode);
std::string EffectSummary(const BuffRow& row);
bool        CurrencyAtlasRegion(NpcBufferProtocol::Currency currency, EtherAtlas::AtlasRegion& outRegion);
BuffTooltipSummary BuildBuffTooltipSummary(const BuffRow& row, const State& state);

// Pure, unit-testable native HUD clearance & viewport anchor math (1280x720 .. 3840x2160 4K).
// Guarantees clearance from bottom quickslot bar (>= 116px scaled), top-left HP/FP/SP gauges,
// bottom-left chat box (int(W * 0.233)), and top-right minimap/radar (~200x200).
float  GetBottomHudSafeMargin(float workH);
ImVec2 ComputeSafeViewportAnchor(float workPosX, float workPosY,
                                 float workW, float workH,
                                 float winW, float winH);

// Render the interactive Ether of Heaven ImGui window (safe under D3D9 & D3D11 bridge).
void Render(State& state, const Actions& actions, float dtSec, uint64_t nowMs);

// Headless geometry render passes into a caller-provided ImDrawList (used by unit tests).
void RenderChromePreview(ImDrawList* dl, ImVec2 origin, ImVec2 size, const State& state);
void DrawBuffRowTooltip(ImDrawList* dl, const BuffRow& row, const State& state,
                        ImVec2 anchorPos, ImVec2 viewportPos, ImVec2 viewportSize);

} // namespace NpcBufferWindow
} // namespace UI
