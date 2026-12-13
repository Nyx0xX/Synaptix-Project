#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIChipWarWindows.h"

namespace Mods { namespace Windows { namespace CGUIChipWarWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIChipWarWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
