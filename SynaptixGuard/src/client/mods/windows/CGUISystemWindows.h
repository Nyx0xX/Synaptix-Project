#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUISystemWindows.h"

namespace Mods { namespace Windows { namespace CGUISystemWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUISystemWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
