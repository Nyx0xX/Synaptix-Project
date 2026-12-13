#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIPartyWindow.h"

namespace Mods { namespace Windows { namespace CGUIPartyWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPartyWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
