#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIChipWarWindows {

inline constexpr uintptr_t CrystalHpVtableRva = 0x6B9D4C;
inline constexpr uintptr_t TimeBarVtableRva = 0x6B8504;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {CrystalHpVtableRva, CommonExpectedRva},
    {TimeBarVtableRva, CommonExpectedRva},
};

inline constexpr uintptr_t CrystalHpGaugeGroupA = 660;
inline constexpr uintptr_t CrystalHpGaugeGroupB = 984;
inline constexpr uintptr_t CrystalHpGaugeStride = 108;
inline constexpr int CrystalHpGaugePerGroup = 3;

inline constexpr uintptr_t TimeBarGaugeOffset = 324;
inline constexpr uintptr_t TimeBarDurationOffset = 544;
inline constexpr uintptr_t TimeBarElapsedOffset = 552;

} } }
