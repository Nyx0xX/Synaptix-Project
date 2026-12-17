#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace AuctionHouseProtocol {

// ============================================================================
// SYNAPTIX AUCTION HOUSE PROTOCOL CONTRACT (Contract Freeze v1)
// ============================================================================
// - Native game-socket packet pair: [85, 19] (0x55, 0x13)
//   Verified free in ZoneServer ClientLineAnalysis (0x16EE90) and client
//   sub_553FA0 / sub_554000. All mutations and authenticated balance/claim
//   messages travel strictly on the authenticated native game socket (CTR-009).
// - Control-plane read-only config pair (TCP 10005): 1500 / 1501.
// ============================================================================

constexpr uint8_t  PacketType0            = 85;
constexpr uint8_t  PacketType1            = 19;
constexpr uint16_t PacketWireType         = static_cast<uint16_t>((static_cast<uint16_t>(PacketType1) << 8) | PacketType0); // 0x1355

constexpr uint16_t SyncConfigRequestOp    = 1500;
constexpr uint16_t SyncConfigReplyOp      = 1501;

constexpr uint32_t DefaultNpcButtonId     = 157;
constexpr uint32_t MaxAuctionPriceCap     = 2000000000u;
constexpr uint8_t  MaxTaxRatePercent      = 20;
constexpr size_t   CurrencyLabelBufSize   = 16;

enum class CurrencyMode : uint8_t {
    Racial = 0, // Native Dalant / Disena / CP (m_dwDalant)
    Gold   = 1, // Universal Gold (m_dwGold) — recommended default
    Cash   = 2  // Billing Cash Coin (RF_BILLING.tbl_UserStatus.Cash; config-gated)
};

enum class SubOp : uint8_t {
    S2C_ConfigAndBalance  = 1, // Server -> Client: active config + cached Cash balance
    C2S_RequestSync       = 2, // Client -> Server: request fresh config & Cash balance
    S2C_PendingPayClaimed = 3, // Server -> Client: offline payout delivered on login
    S2C_ErrorNotice       = 4  // Server -> Client: structured AuctionHouse error
};

enum class ErrorCode : uint8_t {
    None               = 0,
    Disabled           = 1,
    CashBillingOffline = 2,
    ListingBusy        = 3,
    ItemLocked         = 4,
    PriceOutOfRange    = 5,
    InsufficientFunds  = 6,
    PendingPayOverflow = 7,
    PortableDisallowed = 8
};

#pragma pack(push, 1)

struct ConfigPayload {
    uint8_t  enabled;                           // 0 = disabled, 1 = enabled
    uint8_t  crossRace;                         // 0 = racial partition, 1 = 3-race global
    uint8_t  currencyMode;                      // CurrencyMode (0=Racial, 1=Gold, 2=Cash)
    uint8_t  zeroTax;                           // 1 = 0% sale tax & zero patriarch vault deposit
    uint8_t  allowPortable;                     // 1 = allow Ctrl+H / /ah / NPC button 157 portable open
    uint8_t  taxRatePercent;                    // 0..20 (ignored when zeroTax == 1)
    uint16_t npcButtonId;                       // Default 157 (Hooks::NpcButtonHook::ButtonIdAuctionHouse)
    uint32_t maxPrice;                          // Authoritative listing price cap (<= 2,000,000,000)
    char     currencyLabel[CurrencyLabelBufSize]; // Null-terminated UI label (e.g. "Gold", "Cash", "")
};
static_assert(sizeof(ConfigPayload) == 28, "ConfigPayload must be exactly 28 bytes");

struct S2CConfigAndBalancePacket {
    uint8_t       subOp;       // SubOp::S2C_ConfigAndBalance (1)
    ConfigPayload config;      // 28B
    uint64_t      cashBalance; // Current authoritative Cash balance (0 when non-Cash mode)
};
static_assert(sizeof(S2CConfigAndBalancePacket) == 37, "S2CConfigAndBalancePacket must be exactly 37 bytes");

struct C2SRequestSyncPacket {
    uint8_t subOp;  // SubOp::C2S_RequestSync (2)
    uint8_t reason; // 0 = login/init, 1 = portable open, 2 = manual refresh
};
static_assert(sizeof(C2SRequestSyncPacket) == 2, "C2SRequestSyncPacket must be exactly 2 bytes");

struct S2CPendingPayClaimedPacket {
    uint8_t  subOp;        // SubOp::S2C_PendingPayClaimed (3)
    uint8_t  currencyMode; // CurrencyMode
    uint32_t payoutCount;  // Number of pending sale rows claimed
    uint64_t totalAmount;  // Total net currency credited
};
static_assert(sizeof(S2CPendingPayClaimedPacket) == 14, "S2CPendingPayClaimedPacket must be exactly 14 bytes");

struct S2CErrorNoticePacket {
    uint8_t  subOp;     // SubOp::S2C_ErrorNotice (4)
    uint8_t  errorCode; // ErrorCode
    uint32_t param;     // Optional serial / limit context
};
static_assert(sizeof(S2CErrorNoticePacket) == 6, "S2CErrorNoticePacket must be exactly 6 bytes");

#pragma pack(pop)

// ============================================================================
// PURE LOGIC HELPERS (shared by server, client, and unit tests)
// ============================================================================
namespace Logic {

inline bool EqualsIgnoreCase(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

inline bool ParseCurrencyMode(const char* name, CurrencyMode& outMode) {
    if (!name || name[0] == '\0') return false;
    if (EqualsIgnoreCase(name, "gold")) {
        outMode = CurrencyMode::Gold;
        return true;
    }
    if (EqualsIgnoreCase(name, "racial") || EqualsIgnoreCase(name, "dalant") || EqualsIgnoreCase(name, "race")) {
        outMode = CurrencyMode::Racial;
        return true;
    }
    if (EqualsIgnoreCase(name, "cash") || EqualsIgnoreCase(name, "cashcoin")) {
        outMode = CurrencyMode::Cash;
        return true;
    }
    return false;
}

inline const char* DefaultCurrencyLabel(CurrencyMode mode) {
    switch (mode) {
    case CurrencyMode::Gold: return "Gold";
    case CurrencyMode::Cash: return "Cash";
    case CurrencyMode::Racial:
    default: return "";
    }
}

inline void CopySafeLabel(char (&dst)[CurrencyLabelBufSize], const char* src) {
    std::memset(dst, 0, sizeof(dst));
    if (!src) return;
    size_t i = 0;
    for (; i + 1 < CurrencyLabelBufSize && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

inline bool ValidateConfigPayload(const ConfigPayload& cfg) {
    if (cfg.enabled > 1 || cfg.crossRace > 1 || cfg.zeroTax > 1 || cfg.allowPortable > 1) {
        return false;
    }
    if (cfg.currencyMode > static_cast<uint8_t>(CurrencyMode::Cash)) {
        return false;
    }
    if (cfg.taxRatePercent > MaxTaxRatePercent) {
        return false;
    }
    if (cfg.maxPrice == 0 || cfg.maxPrice > MaxAuctionPriceCap) {
        return false;
    }
    // Must be null-terminated inside fixed buffer
    bool hasNull = false;
    for (size_t i = 0; i < CurrencyLabelBufSize; ++i) {
        if (cfg.currencyLabel[i] == '\0') {
            hasNull = true;
            break;
        }
    }
    return hasNull;
}

inline bool ValidatePrice(uint32_t price, uint32_t maxPrice) {
    const uint32_t effectiveCap = (maxPrice == 0 || maxPrice > MaxAuctionPriceCap)
        ? MaxAuctionPriceCap
        : maxPrice;
    return price >= 1u && price <= effectiveCap;
}

inline uint32_t ComputeRegFee(uint32_t price, bool zeroTax, uint32_t flatRegFee) {
    if (flatRegFee > 0u) {
        return flatRegFee;
    }
    if (zeroTax) {
        return 0u;
    }
    return price / 1000u;
}

inline uint32_t ComputeSaleTax(uint32_t price, bool zeroTax, uint8_t taxRatePercent) {
    if (zeroTax || price == 0u || taxRatePercent == 0u) {
        return 0u;
    }
    const uint8_t clampedRate = (taxRatePercent > MaxTaxRatePercent) ? MaxTaxRatePercent : taxRatePercent;
    const uint64_t rawTax = (static_cast<uint64_t>(price) * static_cast<uint64_t>(clampedRate)) / 100ull;
    if (rawTax >= static_cast<uint64_t>(price)) {
        return price - 1u;
    }
    return static_cast<uint32_t>(rawTax);
}

inline uint32_t ComputeNetProceeds(uint32_t price, uint32_t tax) {
    return (price > tax) ? (price - tax) : 0u;
}

inline bool CanAddBalanceSafe(uint64_t current, uint64_t add, uint64_t cap) {
    if (add > cap || current > cap) {
        return false;
    }
    return add <= (cap - current);
}

// Matches `/ah` (case-insensitive, optional leading/trailing whitespace, no extra args)
inline bool IsAuctionHouseChatCommand(const char* line) {
    if (!line) return false;
    const char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (p[0] != '/') return false;
    if (std::tolower(static_cast<unsigned char>(p[1])) != 'a') return false;
    if (std::tolower(static_cast<unsigned char>(p[2])) != 'h') return false;
    p += 3;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return *p == '\0';
}

// Return-address classifiers for client currency-label & money-sync hooks
// Verified against RF_Online_415.bin (base 0x00400000).
inline bool IsAuctionCurrencyLabelCaller(uintptr_t retAddr, uintptr_t clientBase = 0x00400000u) {
    if (retAddr < clientBase) return false;
    const uintptr_t rva = retAddr - clientBase;
    // Board chat/summary formatters: sub_4BC550..sub_4BF500
    if (rva >= 0x0BC550u && rva < 0x0BF500u) return true;
    // History chat formatter: sub_57AF60..sub_57B200
    if (rva >= 0x17AF60u && rva < 0x17B200u) return true;
    // CGUIVendingMachineRegDialogBox / CGUIVendingItemWindow / CGUIVendingMachineWindow
    if (rva >= 0x276400u && rva < 0x27E200u) return true;
    return false;
}

inline bool IsAuctionMoneySyncCaller(uintptr_t retAddr, uintptr_t clientBase = 0x00400000u) {
    if (retAddr < clientBase) return false;
    const uintptr_t rva = retAddr - clientBase;
    // S2C [30, 9/10/26/28/31/37] handlers: sub_579EC0..sub_57C600
    return (rva >= 0x179E00u && rva < 0x17C600u);
}

inline bool IsAuctionCartCheckCaller(uintptr_t retAddr, uintptr_t clientBase = 0x00400000u) {
    if (retAddr < clientBase) return false;
    const uintptr_t rva = retAddr - clientBase;
    // CVendingMachineBoard cart-add balance check: sub_4BE440..sub_4BE730
    return (rva >= 0x0BE440u && rva < 0x0BE730u);
}

// Per-dwRegistSerial in-flight anti-dupe lock table with TTL sweep.
class InFlightSerialGuard {
public:
    bool TryAcquire(uint32_t registSerial, uint64_t nowMs, uint64_t ttlMs = 30000ull) {
        if (registSerial == 0u) return false;
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_active.find(registSerial);
        if (it != m_active.end()) {
            if (nowMs >= it->second && (nowMs - it->second) < ttlMs) {
                return false;
            }
        }
        m_active[registSerial] = nowMs;
        return true;
    }

    void Release(uint32_t registSerial) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_active.erase(registSerial);
    }

    bool IsLocked(uint32_t registSerial, uint64_t nowMs, uint64_t ttlMs = 30000ull) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_active.find(registSerial);
        if (it == m_active.end()) return false;
        return (nowMs >= it->second) && ((nowMs - it->second) < ttlMs);
    }

    size_t SweepExpired(uint64_t nowMs, uint64_t ttlMs = 30000ull) {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t removed = 0;
        for (auto it = m_active.begin(); it != m_active.end(); ) {
            if (nowMs >= it->second && (nowMs - it->second) >= ttlMs) {
                it = m_active.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

    size_t ActiveCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_active.size();
    }

    void Clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_active.clear();
    }

private:
    mutable std::mutex m_mutex;
    std::unordered_map<uint32_t, uint64_t> m_active;
};

} // namespace Logic
} // namespace AuctionHouseProtocol
