#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIUnitWindows {

inline constexpr uintptr_t StoreVtableRva = 0x6B9314;
inline constexpr uintptr_t TuningVtableRva = 0x6B9424;
inline constexpr uintptr_t ControlBoardVtableRva = 0x6B071C;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;
inline constexpr uintptr_t TuningExpectedRva = 0x2F6E40;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {StoreVtableRva, CommonExpectedRva},
    {TuningVtableRva, TuningExpectedRva},
    {ControlBoardVtableRva, CommonExpectedRva},
};

} } }
