#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIItemCraftWindows.h"

namespace Mods { namespace Windows { namespace CGUIItemCraftWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIItemCraftWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
