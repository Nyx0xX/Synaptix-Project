#include "hooks/Grade.h"
#include "core/Logger.h"
#include "mods/BorderGradeTooltip.h"
#include "mods/BorderGradeIcon.h"
#include "hooks/UI.h"

namespace Hooks {
namespace Grade {

void Init() {
    // 0. Shared hook dispatchers (seeds & propagators before blitters)
    Hooks::UI::SlotDraw::Init();
    Hooks::UI::CItemSetVisual::Init();
    Hooks::UI::NativeSetGrade::Init();
    Hooks::UI::TrunkSetSlot::Init();
    Hooks::UI::StoreUpdateSlot::Init();
    Hooks::UI::SetSlotItem::Init();
    Hooks::UI::ClearSlot::Init();
    // [Aether] Bugfix Visual Cache Pointer Reuse: hook CGUIItem destructor (0x005F45D0)
    Hooks::UI::DestroySlot::Init();
    Hooks::UI::MapChange::Init();
    Hooks::UI::IconBlit::Init();
    Hooks::UI::LayerFlush::Init();

    // 1. Tooltip Logic
    Features::BorderGradeTooltip::Init();

    // 2. Icon Border Logic (now via UIHooks subscriber)
    Features::BorderGradeIcon::Init();
}

} // namespace Grade
} // namespace Hooks
