#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIPopWindow.h"

namespace Mods { namespace Windows { namespace CGUIPopWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPopWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
