#pragma once

#include "core/Globals.h"
#include "core/IClientMod.h"
#include "protocol/AuctionHouseProtocol.h"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Mods {

// ============================================================================
// PURE TESTABLE AUCTION HOUSE LOGIC (header-only; headless ClientTests-safe)
// ============================================================================
namespace AuctionHouseLogic {

struct BoardRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

struct BoardPos {
    int x = 0;
    int y = 0;
};

struct ViewportSafeMargins {
    int left   = 16;
    int top    = 24;
    int right  = 16;
    int bottom = 76; // Clears native bottom CGUIHotKeyBoard (47-71px) across 720p-4K
};

enum class PortableLinkAction : uint8_t {
    None         = 0, // Portable link is not owned
    KeepAsserted = 1, // Owned and at least one vending board remains open -> re-assert bUseNpcLink=1
    Release      = 2, // Owned and gameState != 20 or both 0x1B/0x1C are hidden -> release link
};

inline bool RectsOverlapWithGap(int ax, int ay, int aw, int ah, const BoardRect& b, int gap) {
    if (aw <= 0 || ah <= 0 || b.w <= 0 || b.h <= 0) return false;
    return (ax < b.x + b.w + gap) && (ax + aw + gap > b.x) &&
           (ay < b.y + b.h + gap) && (ay + ah + gap > b.y);
}

// Deterministically clamps a native vending board (0x1B / 0x1C) inside safe viewport bounds
// across 1280x720..3840x2160 and avoids colliding with an open sibling/Inventory board when space permits.
inline BoardPos ClampPortableBoardPosition(const BoardRect& current,
                                           int viewportW,
                                           int viewportH,
                                           const BoardRect* avoidRect = nullptr,
                                           ViewportSafeMargins margins = {}) {
    const int vpW = (viewportW > 0) ? viewportW : 1280;
    const int vpH = (viewportH > 0) ? viewportH : 720;
    const int w   = (current.w > 0) ? current.w : 0;
    const int h   = (current.h > 0) ? current.h : 0;

    int minX = margins.left;
    int maxX = vpW - margins.right - w;
    if (maxX < minX) {
        minX = 0;
        maxX = (std::max)(0, vpW - w);
    }

    int minY = margins.top;
    int maxY = vpH - margins.bottom - h;
    if (maxY < minY) {
        minY = 0;
        maxY = (std::max)(0, vpH - h);
    }

    int x = current.x;
    int y = current.y;
    if (x == 0 && y == 0 && w > 0 && h > 0) {
        x = (vpW - w) / 2;
        y = (vpH - margins.bottom - h) / 2;
    }

    x = (std::clamp)(x, minX, maxX);
    y = (std::clamp)(y, minY, maxY);

    if (avoidRect && avoidRect->w > 0 && avoidRect->h > 0 &&
        RectsOverlapWithGap(x, y, w, h, *avoidRect, 8)) {
        const int dockLeft  = avoidRect->x - w - 12;
        const int dockRight = avoidRect->x + avoidRect->w + 12;
        if (dockLeft >= minX && dockLeft <= maxX) {
            x = dockLeft;
        } else if (dockRight >= minX && dockRight <= maxX) {
            x = dockRight;
        }
    }

    return {x, y};
}

inline PortableLinkAction EvaluatePortableLinkState(bool portableLinkOwned,
                                                    int gameState,
                                                    bool vendingMachineVisible,
                                                    bool vendingItemVisible) {
    if (!portableLinkOwned) return PortableLinkAction::None;
    if (gameState != 20 || (!vendingMachineVisible && !vendingItemVisible)) {
        return PortableLinkAction::Release;
    }
    return PortableLinkAction::KeepAsserted;
}

inline bool ShouldReleasePortableLink(bool portableLinkOwned,
                                      int gameState,
                                      bool vendingMachineVisible,
                                      bool vendingItemVisible) {
    return EvaluatePortableLinkState(portableLinkOwned, gameState,
                                     vendingMachineVisible, vendingItemVisible) == PortableLinkAction::Release;
}

inline bool ShouldAllowPortableHotkey(bool modEnabled,
                                      bool isKeyDown,
                                      bool isRepeat,
                                      bool ctrlHeld,
                                      bool altHeld,
                                      bool shiftHeld,
                                      bool isForeground,
                                      int gameState,
                                      bool nativeEditFocused,
                                      bool imguiWantKeyboard,
                                      bool imguiWantTextInput) {
    if (!modEnabled || !isKeyDown || isRepeat) return false;
    if (!ctrlHeld || altHeld || shiftHeld) return false;
    if (!isForeground || gameState != 20) return false;
    if (nativeEditFocused || imguiWantKeyboard || imguiWantTextInput) return false;
    return true;
}

// Trims whitespace, falls back to mode default, and bounds label length so native
// AuctionHouse price columns (142px machine / 44px item register) never clip or overlap.
inline size_t SanitizeCurrencyLabel(const char* rawLabel,
                                    AuctionHouseProtocol::CurrencyMode mode,
                                    char* outBuf,
                                    size_t outBufSize,
                                    size_t maxDisplayChars = 8) {
    if (!outBuf || outBufSize == 0) return 0;
    outBuf[0] = '\0';

    const char* start = rawLabel;
    const char* end   = rawLabel;
    if (rawLabel) {
        while (*start != '\0' && std::isspace(static_cast<unsigned char>(*start))) {
            ++start;
        }
        end = start + std::strlen(start);
        while (end > start && std::isspace(static_cast<unsigned char>(*(end - 1)))) {
            --end;
        }
    }

    if (!start || start == end) {
        const char* fallback = AuctionHouseProtocol::Logic::DefaultCurrencyLabel(mode);
        start = fallback ? fallback : "";
        end   = start + std::strlen(start);
    }

    const size_t avail = static_cast<size_t>(end - start);
    const size_t cap   = (std::min)(maxDisplayChars, outBufSize - 1);
    const size_t len   = (std::min)(avail, cap);
    if (len > 0) {
        std::memcpy(outBuf, start, len);
    }
    outBuf[len] = '\0';
    return len;
}

// Locale-independent comma-grouped unsigned 64-bit formatter (tabular-nums safe, zero 32-bit overflow).
inline size_t FormatCommaGroupedU64(uint64_t value, char* outBuf, size_t outBufSize) {
    if (!outBuf || outBufSize == 0) return 0;
    outBuf[0] = '\0';

    char rev[32]{};
    size_t revLen = 0;
    int groupDigits = 0;
    do {
        if (groupDigits == 3 && revLen < sizeof(rev)) {
            rev[revLen++] = ',';
            groupDigits = 0;
        }
        if (revLen < sizeof(rev)) {
            rev[revLen++] = static_cast<char>('0' + (value % 10ull));
        }
        value /= 10ull;
        ++groupDigits;
    } while (value > 0ull);

    const size_t writeLen = (std::min)(revLen, outBufSize - 1);
    for (size_t i = 0; i < writeLen; ++i) {
        outBuf[i] = rev[revLen - 1 - i];
    }
    outBuf[writeLen] = '\0';
    return writeLen;
}

// Formats "<comma-grouped amount> <sanitized label>" safely up to MaxAuctionPriceCap and multi-item totals.
inline size_t FormatCurrencyTotal(uint64_t amount,
                                  const char* currencyLabel,
                                  char* outBuf,
                                  size_t outBufSize,
                                  AuctionHouseProtocol::CurrencyMode mode = AuctionHouseProtocol::CurrencyMode::Gold) {
    if (!outBuf || outBufSize == 0) return 0;
    outBuf[0] = '\0';

    char numBuf[32]{};
    const size_t numLen = FormatCommaGroupedU64(amount, numBuf, sizeof(numBuf));

    char lblBuf[AuctionHouseProtocol::CurrencyLabelBufSize]{};
    const size_t lblLen = SanitizeCurrencyLabel(currencyLabel, mode, lblBuf, sizeof(lblBuf));

    size_t pos = 0;
    const size_t maxChars = outBufSize - 1;
    const size_t copyNum = (std::min)(numLen, maxChars);
    if (copyNum > 0) {
        std::memcpy(outBuf, numBuf, copyNum);
        pos += copyNum;
    }
    if (lblLen > 0 && pos + 1 < maxChars) {
        outBuf[pos++] = ' ';
        const size_t copyLbl = (std::min)(lblLen, maxChars - pos);
        if (copyLbl > 0) {
            std::memcpy(outBuf + pos, lblBuf, copyLbl);
            pos += copyLbl;
        }
    }
    outBuf[pos] = '\0';
    return pos;
}

} // namespace AuctionHouseLogic

class ModAuctionHouse : public IClientMod {
public:
    static ModAuctionHouse& Get();

    const char* Name() const override { return "AuctionHouse"; }

    void Init() override;
    void Update(int gameState) override;
    void OnPacket(unsigned short opcode, const char* data, int size) override;
    void Shutdown() override;
    void SetEnabled(bool enabled) override;

    bool CanDisable() const override { return true; }

    // Wired into Hooks::Input::hkWndProc in Wave 2 (Ctrl+H portable open)
    bool HandleWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // Wired into client-integrator's single shared 0x00438CE0 chat-command hook (/ah)
    bool HandleChatCommand(const char* line);

    // Opens the Auction House boards (0x1C search/buy) portably with bUseNpcLink=1
    bool OpenPortableAuctionHouse();

    // Runtime state accessors (for diagnostics/tests/chrome reader)
    AuctionHouseProtocol::CurrencyMode GetCurrencyMode() const;
    uint64_t GetCachedCashBalance() const;
    const char* GetCurrencyLabel() const;

private:
    ModAuctionHouse() = default;
    ~ModAuctionHouse() override = default;

    void RegisterNpcButtonIfNeeded();
    void UnregisterNpcButton();
    void RequestServerBalanceSync(uint8_t reason);
    void ResetPortableLinkIfOwned();
};

} // namespace Mods
