#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIChatInputWindow.h"

namespace Mods { namespace Windows { namespace CGUIChatInputWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIChatInputWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
