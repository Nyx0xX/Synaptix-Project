#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIExchangeWindow.h"

namespace Mods { namespace Windows { namespace CGUIExchangeWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIExchangeWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
