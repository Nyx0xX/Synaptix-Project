#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIPortalWindows {

inline constexpr uintptr_t DungeonGateVtableRva = 0x6B9144;
inline constexpr uintptr_t MapMoveVtableRva = 0x6B767C;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {DungeonGateVtableRva, ExpectedRva},
    {MapMoveVtableRva, ExpectedRva},
};

} } }
