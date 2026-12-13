#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIGuildWindows {

inline constexpr uintptr_t GuildVtableRva = 0x6B5EEC;
inline constexpr uintptr_t GuildNpcVtableRva = 0x6B4C74;
inline constexpr uintptr_t GuildRankingVtableRva = 0x6B5074;
inline constexpr uintptr_t MasterElectionVtableRva = 0x6B4934;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;
inline constexpr uintptr_t ElectionExpectedRva = 0x1E6A20;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {GuildVtableRva, CommonExpectedRva},
    {GuildNpcVtableRva, CommonExpectedRva},
    {GuildRankingVtableRva, CommonExpectedRva},
    {MasterElectionVtableRva, ElectionExpectedRva},
};

} } }
