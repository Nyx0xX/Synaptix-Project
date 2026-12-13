#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIRankingVoteWindows {

inline constexpr uintptr_t RankingVtableRva = 0x6B83B4;
inline constexpr uintptr_t VoteVtableRva = 0x6B861C;
inline constexpr uintptr_t CasteRewardVtableRva = 0x6B6ACC;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {RankingVtableRva, ExpectedRva},
    {VoteVtableRva, ExpectedRva},
    {CasteRewardVtableRva, ExpectedRva},
};

} } }
