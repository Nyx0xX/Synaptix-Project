#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIBattleWindows {

inline constexpr uintptr_t ScrambleRequestVtableRva = 0x6B682C;
inline constexpr uintptr_t LcbCommanderVtableRva = 0x6BD29C;
inline constexpr uintptr_t LcbRankingVtableRva = 0x6BD3CC;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;
inline constexpr uintptr_t ScrambleReqExpectedRva = 0x1E6A20;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {ScrambleRequestVtableRva, ScrambleReqExpectedRva},
    {LcbCommanderVtableRva, CommonExpectedRva},
    {LcbRankingVtableRva, CommonExpectedRva},
};

} } }
