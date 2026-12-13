#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIItemCraftWindows {

inline constexpr uintptr_t MakeVtableRva = 0x6B3CF4;
inline constexpr uintptr_t LeonCombineVtableRva = 0x6B4064;
inline constexpr uintptr_t TalikMixingVtableRva = 0x6B36CC;
inline constexpr uintptr_t EnchantVtableRva = 0x6B37FC;
inline constexpr uintptr_t GradeupVtableRva = 0x6B3984;
inline constexpr uintptr_t LevelupVtableRva = 0x6B3AB4;
inline constexpr uintptr_t RankupVtableRva = 0x6B3E04;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;
inline constexpr uintptr_t EnchantOrnamentOffset = 324;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {MakeVtableRva, CommonExpectedRva},
    {LeonCombineVtableRva, CommonExpectedRva},
    {TalikMixingVtableRva, CommonExpectedRva},
    {EnchantVtableRva, CommonExpectedRva},
    {GradeupVtableRva, CommonExpectedRva},
    {LevelupVtableRva, CommonExpectedRva},
    {RankupVtableRva, CommonExpectedRva},
};

} } }
