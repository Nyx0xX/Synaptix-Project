#pragma once

#include <cstdint>

namespace synaptix::net
{

/// Resolved client localization entry for a native ZoneServer error/status code.
/// Maps ZoneServer response codes handled in ShowServerErrorMessage / warp handlers
/// to NDLanguage.edf string IDs (passed to sub_5DE430 in the legacy client).
struct ServerErrorStringSpec
{
    std::uint32_t stringId = 0;   // NDLanguage.edf lookup ID (sub_5DE430)
    bool formatWithCode = false;  // true if default/unknown code formats errCode into message (sub_5C1760)
    bool usesBindSpotArg = false; // true for recall warp notices formatted with bind spot name (0xD7E / 0xD82)
    bool usesChannelChat = false; // true when routed to green/system channel (sub_5C1810) vs dialog/chat (sub_5C1760)
    std::uint8_t argValue = 0;    // extra constant argument embedded in formatted string (e.g. level/slot threshold)
};

// CNetMsgProcessor_TransportShip::ShowServerErrorMessage — sub_5639A0 (.c:329885)
[[nodiscard]] ServerErrorStringSpec ResolveTransportShipError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_Dungeon::ShowServerErrorMessage — sub_565370 (.c:330849)
[[nodiscard]] ServerErrorStringSpec ResolveDungeonError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_Dungeon recall / guild-hall warp response — sub_568FE0 (.c:333296)
[[nodiscard]] ServerErrorStringSpec ResolveRecallWarpNotice(std::uint8_t retCode, std::uint8_t failReason) noexcept;

// CNetMsgProcessor_HSKQuest::ShowServerErrorMessage — sub_5899B0 (.c:352579)
[[nodiscard]] ServerErrorStringSpec ResolveHskQuestError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_Unit::ShowServerErrorMessage — sub_574080 (.c:339976)
[[nodiscard]] ServerErrorStringSpec ResolveUnitError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_ItemTrade::ShowServerErrorMessage — sub_57CA60 (.c:344687)
[[nodiscard]] ServerErrorStringSpec ResolveItemTradeError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_ItemTrade detailed reason dialog — sub_57DBF0 (.c:345358)
[[nodiscard]] ServerErrorStringSpec ResolveItemTradeReasonError(std::uint8_t errCode, std::uint8_t prefixKind = 0) noexcept;

// CNetMsgProcessor_Guild::ShowServerErrorMessage — sub_594420 (.c:358797)
[[nodiscard]] ServerErrorStringSpec ResolveGuildError(std::uint8_t errCode) noexcept;

} // namespace synaptix::net
