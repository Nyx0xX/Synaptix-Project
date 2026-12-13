#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIMiniMapWindow {

inline constexpr uintptr_t MiniMapVtableRva = 0x6B7BA4;
inline constexpr uintptr_t MiniMapExpectedRva = 0x2D1B50;

inline constexpr uintptr_t HeaderOffset = 360;
inline constexpr uintptr_t CloseButtonOffset = 688;
inline constexpr uintptr_t WorldMapButtonOffset = 848;
inline constexpr uintptr_t GridStateOffset = 1008;
inline constexpr uintptr_t GridObjectOffset = 1124;
inline constexpr uintptr_t MapCanvasOffset = 2620;
inline constexpr uintptr_t ZoomButtonOffset = 3320;
inline constexpr uintptr_t ZoomButtonStride = 268;
inline constexpr int ZoomButtonCount = 2;
inline constexpr uintptr_t DungeonMapOffset = 3856;
inline constexpr uintptr_t WorldMapOffset = 8976;
inline constexpr uintptr_t ScrollbarOffset = 9708;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {MiniMapVtableRva, MiniMapExpectedRva},
};

} } }
