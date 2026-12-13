#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUILockWindow {

inline constexpr uintptr_t VtableRva = 0x6B73EC;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

} } }
