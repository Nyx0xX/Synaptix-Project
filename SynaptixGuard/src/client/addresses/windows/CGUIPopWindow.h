#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIPopWindow {

inline constexpr uintptr_t VtableRva = 0x6B09D4;
inline constexpr uintptr_t ExpectedRva = 0x246000;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

inline constexpr uintptr_t CloseButtonOffset = 324;
inline constexpr uintptr_t AdverPopOffset = 412;
inline constexpr uintptr_t AdverPopItemOffset = 1360;
inline constexpr uintptr_t AdverPopBgOffset = 2776;
inline constexpr uintptr_t EventPopOffset = 2864;
inline constexpr uintptr_t EventPopBgOffset = 3108;
inline constexpr uintptr_t HeaderSpriteOffset = 3196;
inline constexpr uintptr_t SlideContainerOffset = 3284;
inline constexpr uintptr_t ClipRectOffset = 3416;

} } }
