#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUICashShopWindows {

inline constexpr uintptr_t ShopVtableRva = 0x6B1A04;
inline constexpr uintptr_t BasketVtableRva = 0x6B1BFC;
inline constexpr uintptr_t SetPlusEventVtableRva = 0x6B1B0C;
inline constexpr uintptr_t LimitedEditionVtableRva = 0x6B1D0C;
inline constexpr uintptr_t ItemBuyBoardVtableRva = 0x6B190C;
inline constexpr uintptr_t BuffShopVtableRva = 0x6B16EC;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {ShopVtableRva, CommonExpectedRva},
    {BasketVtableRva, CommonExpectedRva},
    {SetPlusEventVtableRva, CommonExpectedRva},
    {LimitedEditionVtableRva, CommonExpectedRva},
    {ItemBuyBoardVtableRva, CommonExpectedRva},
    {BuffShopVtableRva, CommonExpectedRva},
};

} } }
