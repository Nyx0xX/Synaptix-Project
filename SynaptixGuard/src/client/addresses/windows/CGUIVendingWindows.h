#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIVendingWindows {

inline constexpr uintptr_t MachineVtableRva = 0x6B2F34;
inline constexpr uintptr_t ItemVtableRva = 0x6B2E3C;
inline constexpr uintptr_t TaxRateVtableRva = 0x6B306C;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {MachineVtableRva, ExpectedRva},
    {ItemVtableRva, ExpectedRva},
    {TaxRateVtableRva, ExpectedRva},
};

} } }
