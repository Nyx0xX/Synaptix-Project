#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIMiningWindows {

struct Params {
    StandardChrome chrome;
    int extraSlotCount = 0;
    Slot extraSlots[36];
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
