#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIClassWindows {

inline constexpr uintptr_t ChangeVtableRva = 0x6B1E1C;
inline constexpr uintptr_t InitializeVtableRva = 0x6B1F44;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {ChangeVtableRva, ExpectedRva},
    {InitializeVtableRva, ExpectedRva},
};

} } }
