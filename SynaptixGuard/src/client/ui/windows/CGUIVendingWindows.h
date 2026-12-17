#pragma once
#include "ui/windows/ChromePrimitives.h"
#include <cstdint>

namespace UI { namespace Windows { namespace CGUIVendingWindows {

enum class Kind : uint8_t {
    Unknown   = 0,
    Machine   = 1, // CGUIVendingMachineWindow (0x1C)
    Item      = 2, // CGUIVendingItemWindow    (0x1B)
    TaxRate   = 3, // CGUIVendingMachineTaxRateWindow
    RegDialog = 4, // CGUIVendingMachineRegDialogBox (modal)
};

enum class CurrencyBadgeKind : uint8_t {
    None = 0, // Native racial currency (Dalant / Disena / CP)
    Gold = 1, // EtherAtlas::AtlasRegion::IconCurrencyGold
    Cash = 2, // EtherAtlas::AtlasRegion::IconCurrencyCash
};

struct CurrencyBadge {
    Rect rect;
    CurrencyBadgeKind kind = CurrencyBadgeKind::None;
};

struct Params {
    StandardChrome chrome;
    Kind kind = Kind::Unknown;
    bool itemManageMode = false;
    CurrencyBadgeKind activeCurrency = CurrencyBadgeKind::None;
    float headerBottom = 0.0f; // Explicit clamped header bottom (<= 0 falls back to ComputeClampedHeaderBottom)

    bool hasColumnHeaderBand = false;
    Rect columnHeaderBand;

    int rowCount = 0;
    Rect rowRects[10];
    uint8_t rowActiveMask[10] = {}; // 0 = empty, 1 = occupied, 2 = selected

    int currencyBadgeCount = 0;
    CurrencyBadge currencyBadges[4];

    bool hasFooterSeparator = false;
    float footerSeparatorY = 0.0f;
};

static_assert(sizeof(Params) <= 4096, "CGUIVendingWindows::Params exceeds 4096-byte ModuleBinder scratch buffer");

// Pure testable layout helpers (headless ClientTests-safe; zero GPU/D3D9 deps).
float ComputeClampedHeaderBottom(const Params& p);
int   DeduplicateBoards(Rect* boards, int count, float tolerance = 2.0f);
bool  ComputeCurrencyBadgeRect(const Rect& anchorRect, const Rect& boundsRect,
                               bool placeLeft, float badgeSize, float gapPx,
                               Rect& outRect);

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);
void DrawFrameWithAtlas(ImDrawList* d, const Params& p, ImTextureID atlasTex, ImFont* font = nullptr);

} } }
