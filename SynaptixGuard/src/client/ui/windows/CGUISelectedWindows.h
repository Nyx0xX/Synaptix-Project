#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUISelectedWindows {

enum class Kind : int {
    Menu = 0,
    OverheadChar = 1,
    MobTarget = 2,
    OverheadPlayer = 3,
};

struct Params {
    StandardChrome chrome;
    Kind kind = Kind::Menu;
    bool hasSubtitle = false;
    bool hasRightOrb = false;
    bool hasBadges = false;
    Rect badgesRect;
    int dropCount = 0;
    Rect drops[3];
};

void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
