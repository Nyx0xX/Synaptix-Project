#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIClassWindows.h"

namespace Mods { namespace Windows { namespace CGUIClassWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIClassWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
