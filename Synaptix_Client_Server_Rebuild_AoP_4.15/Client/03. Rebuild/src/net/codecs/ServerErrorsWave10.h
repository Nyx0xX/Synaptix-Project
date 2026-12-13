#pragma once

#include "net/codecs/ServerErrorsWave8.h"

#include <cstdint>

namespace synaptix::net
{

// CNetMsgProcessor_Item / Economy / Store — sub_5714C0 (RF_Online_415.bin.c:338129-338252)
[[nodiscard]] ServerErrorStringSpec ResolveEconomyOrNpcError(std::uint8_t errCode) noexcept;

// CNetMsgProcessor_Patriarch / Election — sub_598CC0 (RF_Online_415.bin.c:361514-361637)
[[nodiscard]] ServerErrorStringSpec ResolveElectionOrVoteError(std::uint8_t errCode) noexcept;

} // namespace synaptix::net
