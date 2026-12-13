#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIVendingWindows.h"

namespace Mods { namespace Windows { namespace CGUIVendingWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIVendingWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
