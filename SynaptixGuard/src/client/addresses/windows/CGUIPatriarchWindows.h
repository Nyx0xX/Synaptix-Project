#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIPatriarchWindows {

inline constexpr uintptr_t RegVtableRva = 0x6BB63C;
inline constexpr uintptr_t VoteVtableRva = 0x6BBA44;
inline constexpr uintptr_t ResultVtableRva = 0x6BB88C;
inline constexpr uintptr_t BroadcastVtableRva = 0x6BB474;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {RegVtableRva, ExpectedRva},
    {VoteVtableRva, ExpectedRva},
    {ResultVtableRva, ExpectedRva},
    {BroadcastVtableRva, ExpectedRva},
};

} } }
