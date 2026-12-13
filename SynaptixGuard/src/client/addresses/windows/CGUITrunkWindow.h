#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUITrunkWindow {

inline constexpr uintptr_t VtableRva = 0x6B2C2C;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

} } }
