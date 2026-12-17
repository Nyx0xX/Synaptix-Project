#pragma once
// ============================================================================
// SYNAPTIX SHARED PROTOCOL: NPC BUFFER ([17, 115] C2S / [17, 116] S2C)
// ============================================================================
// Authenticated native game-socket extension (Main 17 = Effect / Assist).
// Zero TCP 10005 control-plane opcodes required; catalog synchronization and
// buff purchase both ride over the live authenticated ZoneServer session.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace NpcBufferProtocol {

// Native RF Online game-socket opcodes (verified FREE in 4.15 ZoneServer
// ClientLineAnalysis case 16 and Client CNetMsgProcessor_Assist sub_57E470).
constexpr uint8_t  PacketType0        = 17;
constexpr uint8_t  PacketSubRequest   = 115; // C2S: catalog query or purchase
constexpr uint8_t  PacketSubReply     = 116; // S2C: catalog snapshot or purchase result
constexpr uint32_t ButtonId           = 156; // Hooks::NpcButtonHook::ButtonIdNpcBuffer

constexpr uint8_t  MinBuffLevel       = 1;
constexpr uint8_t  MaxBuffLevel       = 7;
constexpr uint8_t  DefaultBuffLevel   = 6;
constexpr uint8_t  MaxCatalogEntries  = 16;
constexpr size_t   MaxBuffNameLen     = 32;  // Includes NUL terminator
constexpr uint16_t UnknownNpcIndex    = 0xFFFFu;

// Request flags (RequestPacket::byFlags)
constexpr uint8_t  ReqFlagGmTestMode  = 0x01; // Opened via /buffer or GM %npcbuff

// Reply flags (ReplyHeader::byFlags)
constexpr uint8_t  RepFlagPremiumReq  = 0x01; // Server requires active premium
constexpr uint8_t  RepFlagCharged     = 0x02; // Buffs cost currency
constexpr uint8_t  RepFlagSlashTest   = 0x04; // Server permits /buffer test command
constexpr uint8_t  RepFlagIsPremium   = 0x08; // Requesting player currently has premium

// Race bitmasks (playerRace: 0 = Bellato, 1 = Cora, 2 = Accretia)
constexpr uint8_t  RaceBitBellato     = 0x01;
constexpr uint8_t  RaceBitCora        = 0x02;
constexpr uint8_t  RaceBitAccretia    = 0x04;
constexpr uint8_t  RaceBitAll         = 0x07;

// Native RF effect table indices (m_tblEffectData[code])
constexpr uint8_t  EffectCodeSkill      = 0; // Skill.dat
constexpr uint8_t  EffectCodeForce      = 1; // Force.dat
constexpr uint8_t  EffectCodeClassSkill = 2; // ClassSkill.dat

enum class Op : uint8_t {
    CatalogQuery = 0,
    BuyBuff      = 1,
};

enum class Currency : uint8_t {
    Free            = 0,
    Race            = 1, // Dalant (Bellato), Disena (Cora), CP (Accretia) -> m_dwDalant
    Gold            = 2, // m_dwGold
    PvpCash         = 3, // CPvpOrderView::m_dPvpCash (requires Lv>39 & class grade>=1)
    CashUnsupported = 4, // External Billing CashCoin (blocked without Billing DB)
};

enum class Result : uint8_t {
    Ok                  = 0,
    OutOfRange          = 1,
    InsufficientFunds   = 2,
    InCombat            = 3,
    NotPremium          = 4,
    RaceMismatch        = 5,
    NpcInvalid          = 6,
    BuffInvalid         = 7,
    InsertFailed        = 8,
    RateLimited         = 9,
    Disabled            = 10,
    BadLevel            = 11,
    InvalidState        = 12,
    LevelOrGradeTooLow  = 13,
    CurrencyUnsupported = 14,
};

#pragma pack(push, 1)

// C2S [17, 115] — 12 bytes
struct RequestPacket {
    uint8_t  byOp;        // Op::CatalogQuery (0) or Op::BuyBuff (1)
    uint8_t  byFlags;     // ReqFlag* bitmask
    uint16_t wNpcIndex;   // 0..499 or UnknownNpcIndex (0xFFFF -> lookup by dwNpcSerial)
    uint32_t dwNpcSerial; // CNpc world object serial (0 when opened via GM/test command)
    uint16_t wBuffKey;    // PackBuffKey(effectCode, effectIndex)
    uint8_t  byLevel;     // Requested level 1..7 (0 = server catalog default)
    uint8_t  byReserved;  // Must be 0
};
static_assert(sizeof(RequestPacket) == 12, "NpcBufferProtocol::RequestPacket must be 12 bytes");

// S2C [17, 116] per-buff catalog row — 44 bytes
struct CatalogEntry {
    uint16_t wBuffKey;               // PackBuffKey(effectCode, effectIndex)
    uint8_t  byLevel;                // Configured mastery level (1..7)
    uint8_t  byCurrency;             // Currency enum
    uint32_t dwCost;                 // 0 when free
    uint16_t wDurationSec;           // Resolved dynamically from Force/Skill/ClassSkill .dat
    uint8_t  byRaceMask;             // RaceBit* mask
    uint8_t  byReserved;             // 0
    char     szName[MaxBuffNameLen]; // NUL-terminated display name
};
static_assert(sizeof(CatalogEntry) == 44, "NpcBufferProtocol::CatalogEntry must be 44 bytes");

// S2C [17, 116] header — 12 bytes, followed by byCount * CatalogEntry (only when byOp == 0)
struct ReplyHeader {
    uint8_t  byOp;         // Op::CatalogQuery (0) or Op::BuyBuff (1)
    uint8_t  byResult;     // Result enum
    uint16_t wBuffKey;     // Echoed buff key on buy (0 on catalog)
    uint8_t  byLevel;      // Applied level on buy, default level on catalog
    uint8_t  byCurrency;   // Active server currency mode
    uint8_t  byCount;      // Number of trailing CatalogEntry records (0..MaxCatalogEntries)
    uint8_t  byFlags;      // RepFlag* bitmask
    uint16_t wDurationSec; // Applied duration in seconds on buy (0 on catalog)
    uint16_t wReserved;    // 0
};
static_assert(sizeof(ReplyHeader) == 12, "NpcBufferProtocol::ReplyHeader must be 12 bytes");

#pragma pack(pop)

constexpr size_t MaxReplyPayloadBytes =
    sizeof(ReplyHeader) + static_cast<size_t>(MaxCatalogEntries) * sizeof(CatalogEntry);

// ── Pure Bit / Validation Helpers ───────────────────────────────────────────

constexpr uint16_t PackBuffKey(uint8_t effectCode, uint16_t effectIndex) {
    return static_cast<uint16_t>((effectIndex & 0x0FFFu) |
                                 (static_cast<uint16_t>(effectCode & 0x0Fu) << 12));
}

constexpr uint8_t UnpackEffectCode(uint16_t buffKey) {
    return static_cast<uint8_t>((buffKey >> 12) & 0x0Fu);
}

constexpr uint16_t UnpackEffectIndex(uint16_t buffKey) {
    return static_cast<uint16_t>(buffKey & 0x0FFFu);
}

constexpr uint8_t ClampBuffLevel(uint8_t level) {
    if (level == 0) return DefaultBuffLevel;
    if (level < MinBuffLevel) return MinBuffLevel;
    if (level > MaxBuffLevel) return MaxBuffLevel;
    return level;
}

constexpr bool IsValidBuffLevel(uint8_t level) {
    return level >= MinBuffLevel && level <= MaxBuffLevel;
}

constexpr uint8_t RaceToBit(uint8_t playerRace) {
    return (playerRace < 3) ? static_cast<uint8_t>(1u << playerRace) : 0u;
}

inline bool IsValidRequestPayload(const void* data, size_t payloadBytes) {
    if (!data || payloadBytes != sizeof(RequestPacket)) return false;
    RequestPacket req{};
    std::memcpy(&req, data, sizeof(req));
    if (req.byReserved != 0) return false;
    if (req.byOp > static_cast<uint8_t>(Op::BuyBuff)) return false;
    return true;
}

inline bool ParseReplyPayload(const void* data, size_t payloadBytes,
                              ReplyHeader& outHeader,
                              const CatalogEntry*& outEntries) {
    outEntries = nullptr;
    if (!data || payloadBytes < sizeof(ReplyHeader)) return false;
    std::memcpy(&outHeader, data, sizeof(ReplyHeader));
    if (outHeader.byOp > static_cast<uint8_t>(Op::BuyBuff)) return false;
    if (outHeader.byCount > MaxCatalogEntries) return false;
    const size_t expectedBytes =
        sizeof(ReplyHeader) + static_cast<size_t>(outHeader.byCount) * sizeof(CatalogEntry);
    if (payloadBytes != expectedBytes) return false;
    if (outHeader.byCount > 0) {
        outEntries = reinterpret_cast<const CatalogEntry*>(
            static_cast<const uint8_t*>(data) + sizeof(ReplyHeader));
    }
    return true;
}

inline const char* CurrencyLabel(Currency currency, uint8_t playerRace) {
    switch (currency) {
        case Currency::Free:
            return "Free";
        case Currency::Race:
            if (playerRace == 0) return "Dalant";
            if (playerRace == 1) return "Disena";
            if (playerRace == 2) return "CP";
            return "Currency";
        case Currency::Gold:
            return "Gold";
        case Currency::PvpCash:
            return "PvP Cash";
        case Currency::CashUnsupported:
            return "Cash Coin (Unavailable)";
        default:
            return "Unknown";
    }
}

inline const char* RaceLabel(uint8_t playerRace) {
    switch (playerRace) {
        case 0: return "Bellato";
        case 1: return "Cora";
        case 2: return "Accretia";
        default: return "Unknown";
    }
}

inline const char* ResultMessage(Result result) {
    switch (result) {
        case Result::Ok:                  return "Enhancement applied.";
        case Result::OutOfRange:          return "Move closer to the Buffer NPC.";
        case Result::InsufficientFunds:   return "Insufficient funds for this enhancement.";
        case Result::InCombat:            return "Cannot purchase buffs while in combat.";
        case Result::NotPremium:          return "Active Premium service is required.";
        case Result::RaceMismatch:        return "This enhancement is not available for your race.";
        case Result::NpcInvalid:          return "Target is not a valid Buffer NPC.";
        case Result::BuffInvalid:         return "Selected enhancement is unavailable.";
        case Result::InsertFailed:        return "Could not apply enhancement (buff bar full or blocked).";
        case Result::RateLimited:         return "Please wait a moment before purchasing again.";
        case Result::Disabled:            return "NPC Buffer is currently disabled.";
        case Result::BadLevel:            return "Invalid enhancement mastery level.";
        case Result::InvalidState:        return "Cannot purchase buffs while dead or trading.";
        case Result::LevelOrGradeTooLow:  return "Character level or class grade is too low.";
        case Result::CurrencyUnsupported: return "Cash Coin mode is unavailable without Billing DB.";
        default:                          return "NPC Buffer request failed.";
    }
}

} // namespace NpcBufferProtocol
