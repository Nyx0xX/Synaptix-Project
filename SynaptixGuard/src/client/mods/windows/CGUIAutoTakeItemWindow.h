#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIAutoTakeItemWindow.h"

namespace Mods { namespace Windows { namespace CGUIAutoTakeItemWindow {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIAutoTakeItemWindow::Params& out);
const ModuleDescriptor& Descriptor();

} } }
