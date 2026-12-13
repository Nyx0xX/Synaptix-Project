#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIAttackPartWindow {

inline constexpr uintptr_t VtableRva = 0x6AFD04;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

inline constexpr uintptr_t BgOffset = 328;
inline constexpr uintptr_t TitleOffset = 456;
inline constexpr uintptr_t LimbOptionOffset = 600;
inline constexpr uintptr_t LimbOptionStride = 440;
inline constexpr int LimbOptionCount = 5;
inline constexpr uintptr_t CloseButtonOffset = 2800;

} } }
