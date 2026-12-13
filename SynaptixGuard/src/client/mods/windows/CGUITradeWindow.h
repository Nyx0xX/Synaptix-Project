#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUITradeWindow.h"

namespace Mods { namespace Windows { namespace CGUITradeWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUITradeWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
