#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIPartyWindow {

struct Params {
    StandardChrome chrome;
    int memberStart = 0, memberCount = 0;
    int extraGaugeCount = 0;
    Gauge extraGauges[21];
    ImU32 extraGaugeColors[21] = {};
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
