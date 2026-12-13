#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUILockWindow.h"

namespace Mods { namespace Windows { namespace CGUILockWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUILockWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
