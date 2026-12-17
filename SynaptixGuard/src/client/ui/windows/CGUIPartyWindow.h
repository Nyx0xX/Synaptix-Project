#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIPartyWindow {

inline constexpr int kMaxMembers = 11;
inline constexpr int kMaxExtraGauges = kMaxMembers * 3; // 33

struct Params {
    StandardChrome chrome;
    int memberStart = 0, memberCount = 0;
    int memberBoardCount = 0;
    Rect memberBoards[kMaxMembers] = {};
    int extraGaugeCount = 0;
    Gauge extraGauges[kMaxExtraGauges];
    ImU32 extraGaugeColors[kMaxExtraGauges] = {};
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
