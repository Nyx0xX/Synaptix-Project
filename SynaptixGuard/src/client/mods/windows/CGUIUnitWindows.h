#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIUnitWindows.h"

namespace Mods { namespace Windows { namespace CGUIUnitWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIUnitWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
