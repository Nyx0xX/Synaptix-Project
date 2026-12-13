#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIAttackPartWindow.h"

namespace Mods { namespace Windows { namespace CGUIAttackPartWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIAttackPartWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
