#include "net/codecs/ServerErrorsWave10.h"

namespace synaptix::net
{

// CNetMsgProcessor_Item / Economy / Store — sub_5714C0 (RF_Online_415.bin.c:338129-338252)
ServerErrorStringSpec ResolveEconomyOrNpcError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1u:
        return {0x71Bu, false, false, false, 0};
    case 2u:
        return {0x71Cu, false, false, false, 0};
    case 3u:
        return {0x71Du, false, false, false, 0};
    case 4u:
        return {0x71Eu, false, false, false, 0};
    case 5u:
        return {0x71Fu, false, false, false, 0};
    case 6u:
        return {0x720u, false, false, false, 0};
    case 7u:
        return {0x721u, false, false, false, 0};
    case 8u:
    case 13u:
        return {0x722u, false, false, false, 0};
    case 9u:
        return {0x723u, false, false, false, 0};
    case 10u:
        return {0x724u, false, false, false, 0};
    case 11u:
        return {0x725u, false, false, false, 0};
    case 12u:
        return {0x726u, false, false, false, 0};
    case 14u:
        return {0x727u, false, false, false, 0};
    case 15u:
        return {0x76Fu, false, false, false, 0};
    case 16u:
        return {0x770u, false, false, false, 0};
    case 17u:
        return {0x7ACu, false, false, false, 0};
    case 18u:
        return {0x7ADu, false, false, false, 0};
    case 20u:
        return {0x8BFu, false, false, false, 0};
    case 21u:
        return {0x8C0u, false, false, false, 0};
    case 22u:
        // Native sub_571800(window5, 1) updates UI flag without emitting an error text prompt.
        return {0u, false, false, false, 0};
    case 23u:
        return {0xB10u, false, false, false, 0};
    case 24u:
        return {0xC80u, false, false, true, 0};
    default:
        return {0x728u, true, false, false, 0};
    }
}

// CNetMsgProcessor_Patriarch / Election — sub_598CC0 (RF_Online_415.bin.c:361514-361637)
ServerErrorStringSpec ResolveElectionOrVoteError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 0u:
        return {0u, false, false, false, 0};
    case 1u:
        return {0x938u, true, false, false, 0};
    case 2u:
        return {0x939u, true, false, false, 0};
    case 3u:
        return {0x93Au, true, false, false, 0};
    case 4u:
        return {0x93Bu, true, false, false, 0};
    case 5u:
        return {0x93Cu, true, false, false, 0};
    case 6u:
    case 12u:
        return {0x93Du, true, false, false, 0};
    case 7u:
        return {0x93Eu, true, false, false, 0};
    case 8u:
        return {0x93Fu, true, false, false, 0};
    case 9u:
        return {0x940u, true, false, false, 0};
    case 10u:
        return {0x941u, true, false, false, 0};
    case 11u:
        return {0x942u, true, false, false, 0};
    case 13u:
        return {0x943u, true, false, false, 0};
    case 14u:
        return {0x944u, true, false, false, 0};
    case 15u:
        return {0x945u, false, false, false, 0};
    case 18u:
        return {0xCD9u, false, false, true, 0};
    case 19u:
        return {0xCDAu, false, false, true, 0};
    case 20u:
        return {0xCDBu, false, false, true, 0};
    case 21u:
        return {0xCDCu, false, false, true, 0};
    case 22u:
        return {0xCDDu, false, false, true, 0};
    case 23u:
        return {0xCDEu, false, false, true, 0};
    case 24u:
        return {0xCDFu, false, false, true, 0};
    default:
        return {0xB73u, true, false, false, 0};
    }
}

} // namespace synaptix::net
