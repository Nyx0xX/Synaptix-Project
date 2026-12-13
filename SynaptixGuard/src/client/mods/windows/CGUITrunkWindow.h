#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUITrunkWindow.h"

namespace Mods { namespace Windows { namespace CGUITrunkWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUITrunkWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
