#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIMiniMapWindow {

struct Params {
    StandardChrome chrome;
    bool hasViewport = false;
    Rect viewport;
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
