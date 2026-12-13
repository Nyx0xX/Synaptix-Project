#pragma once
#include "ui/windows/ChromePrimitives.h"

namespace UI { namespace Windows { namespace CGUIEventNoticeWindows {

struct Params {
    StandardChrome chrome;
    bool event = false, notice = false, hasInfo = false, hasNoticeIcon = false;
    Rect info;
    Rect noticeIcon;
    Button noticeClose;
    int itemCount = 0, buttonCount = 0, pageButtonCount = 0, totalCount = 0, firstIndex = 0;
    Rect items[3];
    Rect itemHitboxes[3];
    unsigned itemOrdinals[3] = {};
    Button buttons[2];
    Button pageButtons[2];
};

Rect EventPanelBounds(const Params& p);
void DrawBackdrop(ImDrawList* d, const Params& p);
void DrawFrame(ImDrawList* d, const Params& p, ImFont* font = nullptr);

} } }
