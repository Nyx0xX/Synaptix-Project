#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIPortalWindows.h"

namespace Mods { namespace Windows { namespace CGUIPortalWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIPortalWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
