#include "net/codecs/ServerErrorsWave8.h"

namespace synaptix::net
{

// CNetMsgProcessor_Unit::ShowServerErrorMessage — sub_574080 (RF_Online_415.bin.c:339976-340170)
// Cases 1..28, 100, and default pass errCode to sub_5C1760(str, errCode); cases 31..40 pass no format arg.
ServerErrorStringSpec ResolveUnitError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1u:
        return {0x293u, true, false, false, 0};
    case 2u:
        return {0x294u, true, false, false, 0};
    case 3u:
        return {0x295u, true, false, false, 0};
    case 4u:
        return {0x296u, true, false, false, 0};
    case 5u:
        return {0x297u, true, false, false, 0};
    case 6u:
        return {0x298u, true, false, false, 0};
    case 7u:
    case 10u:
    case 11u:
        return {0x299u, true, false, false, 0};
    case 8u:
        return {0x29Au, true, false, false, 0};
    case 9u:
        return {0x29Bu, true, false, false, 0};
    case 12u:
        return {0x29Cu, true, false, false, 0};
    case 13u:
        return {0x29Du, true, false, false, 0};
    case 14u:
        return {0x29Eu, true, false, false, 0};
    case 15u:
        return {0x29Fu, true, false, false, 0};
    case 16u:
        return {0x2A0u, true, false, false, 0};
    case 17u:
        return {0x2A1u, true, false, false, 0};
    case 18u:
        return {0x2A2u, true, false, false, 0};
    case 19u:
        return {0x2A3u, true, false, false, 0};
    case 20u:
        return {0x2A4u, true, false, false, 0};
    case 21u:
        return {0x2A5u, true, false, false, 0};
    case 22u:
        return {0x2A6u, true, false, false, 0};
    case 23u:
        return {0x2A7u, true, false, false, 0};
    case 24u:
        return {0x2A8u, true, false, false, 0};
    case 25u:
        return {0x2A9u, true, false, false, 0};
    case 26u:
        return {0x2AAu, true, false, false, 0};
    case 27u:
        return {0x2ABu, true, false, false, 0};
    case 28u:
        return {0x2ACu, true, false, false, 0};
    case 31u:
        return {0x9ACu, false, false, false, 0};
    case 32u:
        return {0xC84u, false, false, false, 0};
    case 34u:
        return {0xF65u, false, false, false, 0};
    case 35u:
        return {0xFDEu, false, false, false, 0};
    case 36u:
        return {0xFDFu, false, false, false, 0};
    case 37u:
        return {0xFE0u, false, false, false, 0};
    case 38u:
        return {0xFE1u, false, false, false, 0};
    case 39u:
        return {0x1154u, false, false, false, 0};
    case 40u:
        return {0xEA4u, false, false, false, 0};
    case 100u:
        return {0x2ADu, true, false, false, 0};
    default:
        return {0x2AEu, true, false, false, 0};
    }
}

// CNetMsgProcessor_ItemTrade::ShowServerErrorMessage — sub_57CA60 (RF_Online_415.bin.c:344687-344986)
// Cases 1..100 route through sub_5C1760 (case 62 also resets UI window 0x1C via sub_4BD950);
// cases 200..205 route through sub_5C1810 (usesChannelChat = true); unknown codes return silently.
ServerErrorStringSpec ResolveItemTradeError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1u:
        return {0xB2Bu, false, false, false, 0};
    case 2u:
        return {0xB2Cu, false, false, false, 0};
    case 3u:
        return {0xB2Du, false, false, false, 0};
    case 4u:
        return {0xB2Eu, false, false, false, 0};
    case 5u:
        return {0xB2Fu, false, false, false, 0};
    case 6u:
        return {0xB30u, false, false, false, 0};
    case 7u:
        return {0xB31u, false, false, false, 0};
    case 8u:
        return {0xB32u, false, false, false, 0};
    case 9u:
        return {0xB33u, false, false, false, 0};
    case 10u:
        return {0xB34u, false, false, false, 0};
    case 11u:
        return {0xB35u, false, false, false, 0};
    case 12u:
        return {0xB36u, false, false, false, 0};
    case 13u:
        return {0xB37u, false, false, false, 0};
    case 14u:
        return {0xB38u, false, false, false, 0};
    case 15u:
        return {0xB39u, false, false, false, 0};
    case 16u:
        return {0xB3Au, false, false, false, 0};
    case 17u:
        return {0xB3Bu, false, false, false, 0};
    case 18u:
        return {0xB3Cu, false, false, false, 0};
    case 19u:
        return {0xB3Du, false, false, false, 0};
    case 20u:
        return {0xB3Eu, false, false, false, 0};
    case 21u:
        return {0xB3Fu, false, false, false, 0};
    case 22u:
        return {0xB40u, false, false, false, 0};
    case 23u:
        return {0xB41u, false, false, false, 0};
    case 24u:
        return {0xB42u, false, false, false, 0};
    case 25u:
        return {0xB43u, false, false, false, 0};
    case 26u:
    case 28u:
        return {0xB44u, false, false, false, 0};
    case 27u:
        return {0xB45u, false, false, false, 0};
    case 29u:
        return {0xB46u, false, false, false, 0};
    case 30u:
        return {0xB47u, false, false, false, 0};
    case 36u:
        return {0xB48u, false, false, false, 0};
    case 37u:
        return {0xB49u, false, false, false, 0};
    case 38u:
        return {0xB4Au, false, false, false, 0};
    case 40u:
        return {0xB4Bu, false, false, false, 0};
    case 41u:
        return {0xB4Cu, false, false, false, 0};
    case 42u:
        return {0xB4Du, false, false, false, 0};
    case 43u:
        return {0xB4Eu, false, false, false, 0};
    case 45u:
        return {0xB4Fu, false, false, false, 0};
    case 46u:
        return {0xB59u, false, false, false, 0};
    case 47u:
        return {0xB5Au, false, false, false, 0};
    case 48u:
        return {0xB5Bu, false, false, false, 0};
    case 49u:
        return {0xB5Cu, false, false, false, 0};
    case 50u:
        return {0xB50u, false, false, false, 0};
    case 51u:
        return {0xB5Du, false, false, false, 0};
    case 52u:
        return {0xB5Eu, false, false, false, 0};
    case 60u:
        return {0xB51u, false, false, false, 0};
    case 61u:
        return {0xB52u, false, false, false, 0};
    case 62u:
        return {0xB53u, false, false, false, 0};
    case 63u:
        return {0xB54u, false, false, false, 0};
    case 64u:
    case 65u:
        return {0x1EEu, false, false, false, 0};
    case 95u:
        return {0xB57u, false, false, false, 0};
    case 99u:
        return {0xB58u, false, false, false, 0};
    case 100u:
        return {0xAB1u, false, false, false, 0};
    case 200u:
        return {0xC96u, false, false, true, 0};
    case 201u:
        return {0xC97u, false, false, true, 0};
    case 202u:
        return {0xC98u, false, false, true, 0};
    case 204u:
        return {0xF65u, false, false, true, 0};
    case 205u:
        return {0x1132u, false, false, true, 0};
    default:
        return {0u, false, false, false, 0};
    }
}

// CNetMsgProcessor_ItemTrade detailed reason dialog — sub_57DBF0 (RF_Online_415.bin.c:345358-345634)
// Prefix lookup table (v85[0..3]): 0 -> 0x357u, 1 -> 0x358u, 2 -> 0x3DDu, 3 -> 0x7C6u.
// Prefixed dialog cases format template 0x7C7u with (prefix[prefixKind], reasonId) via sub_5C1760;
// case 27 emits 0x9ADu directly; cases 32/34/35 route through sub_5C1810 (usesChannelChat = true);
// default formats template 0x7DBu with (prefix[prefixKind], 0x7DCu, errCode) via sub_5C3030.
ServerErrorStringSpec ResolveItemTradeReasonError(std::uint8_t errCode, std::uint8_t prefixKind) noexcept
{
    const std::uint8_t clampedPrefix = (prefixKind <= 3u) ? prefixKind : 0u;
    switch (errCode)
    {
    case 1u:
        return {0x7C8u, false, false, false, clampedPrefix};
    case 2u:
        return {0x7C9u, false, false, false, clampedPrefix};
    case 3u:
        return {0x7CAu, false, false, false, clampedPrefix};
    case 4u:
        return {0x7CBu, false, false, false, clampedPrefix};
    case 5u:
        return {0x7CCu, false, false, false, clampedPrefix};
    case 6u:
        return {0x7CDu, false, false, false, clampedPrefix};
    case 7u:
        return {0x7CEu, false, false, false, clampedPrefix};
    case 8u:
        return {0x7CFu, false, false, false, clampedPrefix};
    case 9u:
        return {0x7D0u, false, false, false, clampedPrefix};
    case 10u:
        return {0x7D1u, false, false, false, clampedPrefix};
    case 11u:
        return {0x7D2u, false, false, false, clampedPrefix};
    case 12u:
        return {0x7D3u, false, false, false, clampedPrefix};
    case 13u:
        return {0x7D4u, false, false, false, clampedPrefix};
    case 14u:
        return {0x7D5u, false, false, false, clampedPrefix};
    case 15u:
    case 16u:
        return {0x7D6u, false, false, false, clampedPrefix};
    case 17u:
        return {0x7D7u, false, false, false, clampedPrefix};
    case 18u:
        return {0x7D8u, false, false, false, clampedPrefix};
    case 19u:
        return {0x7D9u, false, false, false, clampedPrefix};
    case 20u:
        return {0x7DAu, false, false, false, clampedPrefix};
    case 22u:
        return {0xB62u, false, false, false, clampedPrefix};
    case 26u:
        return {0x817u, false, false, false, clampedPrefix};
    case 27u:
        return {0x9ADu, false, false, false, 0};
    case 29u:
        return {0xB5Fu, false, false, false, clampedPrefix};
    case 30u:
        return {0xB60u, false, false, false, clampedPrefix};
    case 31u:
        return {0xB61u, false, false, false, clampedPrefix};
    case 32u:
        return {0xC99u, false, false, true, clampedPrefix};
    case 34u:
        return {0xC9Au, false, false, true, 0};
    case 35u:
        return {0xC9Bu, false, false, true, 0};
    case 100u:
        return {0x7FCu, false, false, false, clampedPrefix};
    default:
        return {0x7DCu, true, false, false, clampedPrefix};
    }
}

// CNetMsgProcessor_Guild::ShowServerErrorMessage — sub_594420 (RF_Online_415.bin.c:358797-359288)
// Cases routed through sub_5C1710(9, ...) set usesChannelChat = true and argValue = 9 (chat channel 9).
// Formatted currency constants in native client: case 105 -> 2,000,000,000; case 108 -> 490,000;
// cases 180/181 -> 495,000 (formatted via sub_7494E0).
ServerErrorStringSpec ResolveGuildError(std::uint8_t errCode) noexcept
{
    switch (errCode)
    {
    case 1u:
        return {0x62Cu, false, false, false, 0};
    case 2u:
        return {0x62Du, false, false, false, 0};
    case 3u:
    case 22u:
        return {0x62Eu, false, false, false, 0};
    case 4u:
        return {0x62Fu, false, false, false, 0};
    case 5u:
        return {0x514u, false, false, false, 0};
    case 7u:
        return {0x630u, false, false, false, 0};
    case 8u:
        return {0x631u, false, false, false, 0};
    case 9u:
        return {0x632u, false, false, false, 0};
    case 10u:
        return {0x633u, false, false, false, 0};
    case 11u:
        return {0x634u, false, false, false, 0};
    case 12u:
        return {0x635u, false, false, false, 0};
    case 13u:
        return {0x636u, false, false, false, 0};
    case 23u:
        return {0x637u, false, false, false, 0};
    case 24u:
        return {0x638u, false, false, false, 0};
    case 25u:
        return {0x639u, false, false, false, 0};
    case 26u:
        return {0x63Au, false, false, false, 0};
    case 61u:
        return {0x63Bu, false, false, false, 0};
    case 62u:
        return {0x63Cu, false, false, false, 0};
    case 63u:
        return {0x63Du, false, false, false, 0};
    case 64u:
        return {0x63Eu, false, false, false, 0};
    case 65u:
        return {0x63Fu, false, false, false, 0};
    case 66u:
        return {0x640u, false, false, false, 0};
    case 67u:
        return {0x937u, false, false, false, 0};
    case 70u:
        return {0x641u, false, false, false, 0};
    case 71u:
        return {0x6C1u, false, false, false, 0};
    case 81u:
        return {0x642u, false, false, false, 0};
    case 101u:
        return {0x643u, false, false, false, 0};
    case 102u:
        return {0x644u, false, false, false, 0};
    case 103u:
        return {0x645u, false, false, false, 0};
    case 104u:
        return {0x8C2u, false, false, false, 0};
    case 105u:
        return {0xB6Fu, false, false, false, 0};
    case 108u:
        return {0x16B3u, false, false, true, 9};
    case 110u:
        return {0x912u, false, false, true, 9};
    case 111u:
        return {0x913u, false, false, true, 9};
    case 112u:
        return {0x914u, false, false, true, 9};
    case 113u:
        return {0x915u, false, false, true, 9};
    case 114u:
        return {0x916u, false, false, true, 9};
    case 115u:
        return {0x917u, false, false, true, 9};
    case 116u:
        return {0x918u, false, false, true, 9};
    case 117u:
        return {0x919u, false, false, true, 9};
    case 118u:
        return {0x936u, false, false, true, 9};
    case 119u:
        return {0x9E1u, false, false, true, 9};
    case 120u:
        return {0x91Au, false, false, true, 9};
    case 121u:
        return {0x91Bu, false, false, true, 9};
    case 122u:
        return {0x91Cu, false, false, true, 9};
    case 123u:
        return {0x91Du, false, false, true, 9};
    case 124u:
        return {0x91Eu, false, false, true, 9};
    case 125u:
        return {0x91Fu, false, false, true, 9};
    case 126u:
        return {0x9EAu, false, false, true, 9};
    case 127u:
        return {0x9DFu, false, false, true, 9};
    case 130u:
        return {0x920u, false, false, true, 9};
    case 131u:
        return {0x921u, false, false, true, 9};
    case 133u:
        return {0x922u, false, false, true, 9};
    case 134u:
        return {0x923u, false, false, true, 9};
    case 135u:
        return {0x924u, false, false, true, 9};
    case 136u:
        return {0x925u, false, false, true, 9};
    case 137u:
        return {0x926u, false, false, true, 9};
    case 138u:
        return {0x927u, false, false, true, 9};
    case 139u:
        return {0xA19u, false, false, true, 9};
    case 140u:
        return {0x92Fu, false, false, true, 9};
    case 141u:
        return {0x930u, false, false, true, 9};
    case 142u:
        return {0x931u, false, false, true, 9};
    case 143u:
        return {0x932u, false, false, true, 9};
    case 144u:
        return {0x933u, false, false, true, 9};
    case 145u:
        return {0x934u, false, false, true, 9};
    case 146u:
        return {0x935u, false, false, true, 9};
    case 147u:
        return {0x9E0u, false, false, true, 9};
    case 150u:
        return {0x92Bu, false, false, true, 9};
    case 151u:
        return {0xA1Bu, false, false, true, 9};
    case 152u:
        return {0xA1Cu, false, false, true, 9};
    case 153u:
        return {0xA1Du, false, false, true, 9};
    case 163u:
        return {0x9E9u, false, false, true, 9};
    case 165u:
        return {0x9E3u, false, false, true, 9};
    case 166u:
        return {0xA1Au, false, false, true, 9};
    case 167u:
        return {0x9E5u, false, false, true, 9};
    case 171u:
        return {0xB70u, false, false, true, 9};
    case 173u:
        return {0xD9Au, false, false, false, 0};
    case 174u:
        return {0xD9Bu, false, false, false, 0};
    case 175u:
        return {0xD9Cu, false, false, false, 0};
    case 176u:
        return {0xD9Du, false, false, false, 0};
    case 177u:
        return {0xD9Eu, false, false, false, 0};
    case 178u:
        return {0xD9Fu, false, false, false, 0};
    case 179u:
        return {0xDD4u, false, false, false, 0};
    case 180u:
        return {0x16B4u, false, false, true, 9};
    case 181u:
        return {0x16B5u, false, false, true, 9};
    case 200u:
        return {0x646u, false, false, false, 0};
    case 201u:
        return {0x647u, false, false, false, 0};
    case 202u:
        return {0x648u, false, false, false, 0};
    case 203u:
        return {0x649u, false, false, false, 0};
    case 204u:
        return {0x64Au, false, false, false, 0};
    case 205u:
        return {0x64Bu, false, false, false, 0};
    case 206u:
        return {0x64Cu, false, false, false, 0};
    case 207u:
        return {0x64Du, false, false, false, 0};
    case 208u:
        return {0xA1Eu, false, false, false, 0};
    default:
        return {0x64Eu, true, false, false, 0};
    }
}

} // namespace synaptix::net
