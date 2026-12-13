#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIChatInputWindow {

inline constexpr uintptr_t VtableRva = 0x6BAB6C;
inline constexpr uintptr_t ExpectedRva = 0x30D4F0;
inline constexpr uintptr_t InputPointer = 328;
inline constexpr uintptr_t InputFocusRva = 0x1EA1D0;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

} } }
