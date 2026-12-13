#ifndef FEATURES_BORDER_GRADE_TOOLTIP_H
#define FEATURES_BORDER_GRADE_TOOLTIP_H

namespace Mods {
namespace BorderGradeTooltip {
    void Init();

    // Shared state: grade captured during SlotDraw via GetGradeColor hook
    extern unsigned char g_SlotDrawGrade;
    extern bool g_SlotDrawGradeCaptured;

    // True while the tooltip render loop is running (slots drawn during this are
    // tooltip-internal icons, not equipment-window slots).
    extern bool g_InTooltipScope;

    // Active tooltip window index being rendered (set by hkTooltipIsActive).
    extern int g_ActiveRenderIndex;

    // Grade captured for tooltip window `idx` (0..2). 0xFF if none.
    unsigned char GetTooltipGradeForIndex(int idx);

    // Grade of the tooltip window currently being rendered (for the tooltip icon
    // border). 0xFF if none/unknown. Handles 1-window and 2-window tooltips via
    // the active render index.
    unsigned char GetActiveTooltipGrade();

    // True when `widget` is one of the 7 small upgrade talic socket icons inside
    // the tooltip window currently being rendered (CGUITooltip +88880*idx +69680).
    bool IsTooltipTalicSlotWidget(const void* widget);
}
}

namespace Features {
namespace BorderGradeTooltip = Mods::BorderGradeTooltip;
}

#endif
