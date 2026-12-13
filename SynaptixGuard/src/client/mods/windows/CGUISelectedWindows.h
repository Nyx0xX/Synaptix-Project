#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUISelectedWindows.h"

namespace Mods { namespace Windows { namespace CGUISelectedWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUISelectedWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
