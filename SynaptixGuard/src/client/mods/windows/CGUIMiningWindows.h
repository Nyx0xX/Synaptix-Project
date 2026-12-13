#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIMiningWindows.h"

namespace Mods { namespace Windows { namespace CGUIMiningWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIMiningWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
