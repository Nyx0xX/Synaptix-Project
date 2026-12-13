#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIVendingWindows {

struct Params {
    StandardChrome chrome;
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
