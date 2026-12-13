#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIAutoTakeItemWindow {

inline constexpr uintptr_t VtableRva = 0x6BD5FC;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

} } }
