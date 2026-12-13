#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIMiningWindows {

inline constexpr uintptr_t MiningVtableRva = 0x6B129C;
inline constexpr uintptr_t AutoMiningVtableRva = 0x6BBD84;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {MiningVtableRva, ExpectedRva},
    {AutoMiningVtableRva, ExpectedRva},
};

} } }
