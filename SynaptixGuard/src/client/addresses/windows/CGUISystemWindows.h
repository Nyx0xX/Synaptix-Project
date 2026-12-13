#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUISystemWindows {

inline constexpr uintptr_t ItemToolIndexVtableRva = 0x6BE7DC;
inline constexpr uintptr_t DailyToolIndexVtableRva = 0x6BE6CC;
inline constexpr uintptr_t PCRoomItemVtableRva = 0x6B7F94;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {ItemToolIndexVtableRva, ExpectedRva},
    {DailyToolIndexVtableRva, ExpectedRva},
    {PCRoomItemVtableRva, ExpectedRva},
};

} } }
