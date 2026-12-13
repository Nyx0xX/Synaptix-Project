#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIPatriarchWindows.h"

namespace Mods { namespace Windows { namespace CGUIPatriarchWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPatriarchWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
