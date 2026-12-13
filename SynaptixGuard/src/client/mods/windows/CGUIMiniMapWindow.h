#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIMiniMapWindow.h"

namespace Mods { namespace Windows { namespace CGUIMiniMapWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIMiniMapWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
