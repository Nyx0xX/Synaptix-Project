#include "net/codecs/ServerErrorsWave8.h"

namespace synaptix::net
{

// CNetMsgProcessor_TransportShip::ShowServerErrorMessage — sub_5639A0 (RF_Online_415.bin.c:329885)
ServerErrorStringSpec ResolveTransportShipError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1:
        return {0x23Eu, false, false, false, 0};
    case 2:
        return {0x23Fu, false, false, false, 0};
    case 3:
        return {0x240u, false, false, false, 0};
    case 4:
        return {0x241u, false, false, false, 0};
    case 5:
        return {0x242u, false, false, false, 0};
    case 6:
        return {0x243u, false, false, false, 0};
    case 7:
        return {0x244u, false, false, false, 0};
    case 8:
        return {0x245u, false, false, false, 0};
    case 9:
        return {0x246u, false, false, false, 0};
    case 10:
        return {0x247u, false, false, false, 0};
    case 11:
        return {0x83Du, false, false, false, 0};
    case 12:
        return {0x83Eu, false, false, false, 0};
    case 13:
    case 28:
    case 100:
        return {0xF65u, false, false, false, 0};
    case 14:
        return {0x83Fu, false, false, false, 0};
    case 15:
        return {0x840u, false, false, false, 0};
    case 16:
        return {0x841u, false, false, false, 0};
    case 17:
        return {0x842u, false, false, false, 0};
    case 18:
        return {0x843u, false, false, false, 0};
    case 19:
        return {0x907u, false, false, false, 0};
    case 20:
        return {0x9ABu, false, false, false, 0};
    case 29:
        return {0xF66u, false, false, false, 0};
    default:
        return {0x248u, true, false, false, 0};
    }
}

// CNetMsgProcessor_Dungeon::ShowServerErrorMessage — sub_565370 (RF_Online_415.bin.c:330849)
ServerErrorStringSpec ResolveDungeonError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 0x11u:
        return {0xAEAu, false, false, false, 10};
    case 0x12u:
        return {0xAEBu, false, false, true, 0};
    case 0x13u:
        return {0xC47u, false, false, true, 0};
    case 0x14u:
        return {0xAEDu, false, false, true, 0};
    case 0x15u:
        return {0xAEEu, false, false, true, 0};
    case 0x16u:
        return {0xC48u, false, false, true, 0};
    case 0x19u:
        return {0xD66u, false, false, true, 0};
    case 0x1Bu:
    case 0x1Cu:
    case 0x1Du:
        return {0xDDDu, false, false, false, 0};
    case 0x1Eu:
        return {0xE08u, false, false, false, 0};
    case 0x1Fu:
        return {0xE07u, false, false, false, 0};
    case 0x21u:
        return {0xEA7u, false, false, false, 0};
    case 0x22u:
        return {0xE85u, false, false, false, 0};
    case 0x23u:
        return {0xE96u, false, false, false, 0};
    case 0x24u:
        return {0xE97u, false, false, false, 0};
    case 0x25u:
        return {0xEFAu, false, false, false, 0};
    case 0x2Du:
        return {0x1059u, false, false, false, 0};
    case 0x2Eu:
    case 0x2Fu:
        return {0xA0u, false, false, false, 0};
    default:
        return {0xAEFu, true, false, false, 0};
    }
}

// CNetMsgProcessor_Dungeon recall / guild-hall warp — sub_568FE0 (RF_Online_415.bin.c:333296)
ServerErrorStringSpec ResolveRecallWarpNotice(std::uint8_t retCode, std::uint8_t failReason) noexcept
{
    if (failReason != 0)
    {
        switch (failReason)
        {
        case 1:
        case 3:
        case 4:
            return {0x866u, false, false, false, 0};
        case 2:
            return {0xC5Au, false, false, false, 0};
        case 5:
        case 6:
            return {0x7A0u, false, false, false, 0};
        case 7:
        case 8:
            return {0xD80u, false, false, false, 0};
        case 9:
            return {0xD81u, false, false, false, 0};
        case 0xAu:
            return {0x871u, false, false, false, 0};
        default:
            return {0x27Bu, true, false, false, 0};
        }
    }
    if (retCode != 0)
    {
        return {0xD82u, false, true, false, 0};
    }
    return {0xD7Eu, false, true, false, 0};
}

// CNetMsgProcessor_HSKQuest::ShowServerErrorMessage — sub_5899B0 (RF_Online_415.bin.c:352579)
ServerErrorStringSpec ResolveHskQuestError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1u:
        return {0x4D4u, false, false, false, 0};
    case 2u:
        return {0x4D5u, false, false, false, 0};
    case 3u:
        return {0x4D6u, false, false, false, 0};
    case 4u:
        return {0x4D7u, false, false, false, 0};
    case 5u:
        return {0x4D8u, false, false, false, 0};
    case 6u:
        return {0x4D9u, false, false, false, 0};
    case 7u:
        return {0x4DAu, false, false, false, 0};
    case 8u:
        return {0x4DBu, false, false, false, 0};
    case 9u:
        return {0x4DCu, false, false, false, 0};
    case 0xAu:
        return {0x4DDu, false, false, false, 0};
    case 0xCu:
        return {0x4DEu, false, false, false, 0};
    case 0xDu:
        return {0x4DFu, false, false, false, 0};
    case 0xEu:
        // Native sub_589D50 (.c:352720) activates the HolyStoneKeeper UI panel without emitting a text error.
        return {0u, false, false, false, 0};
    case 0xFu:
        return {0xA5Cu, false, false, false, 0};
    case 0x10u:
        return {0xA5Du, false, false, false, 0};
    case 0x11u:
        return {0xA59u, false, false, false, 0};
    case 0x12u:
        return {0xA58u, false, false, false, 0};
    case 0x14u:
        return {0xA5Au, false, false, false, 0};
    case 0x15u:
        return {0xA5Fu, false, false, false, 0};
    case 0x17u:
        return {0xA5Bu, false, false, false, 0};
    case 0x18u:
        return {0xA5Eu, false, false, false, 0};
    case 0x19u:
        return {0xA60u, false, false, false, 0};
    case 0x1Au:
        return {0xB6Au, false, false, false, 0};
    case 0x1Bu:
        return {0xD91u, false, false, false, 0};
    case 0x21u:
        return {0xF65u, false, false, false, 0};
    default:
        return {0x4E0u, true, false, false, 0};
    }
}

} // namespace synaptix::net
