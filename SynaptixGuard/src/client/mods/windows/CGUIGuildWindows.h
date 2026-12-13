#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIGuildWindows.h"

namespace Mods { namespace Windows { namespace CGUIGuildWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIGuildWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
