#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUICashShopWindows.h"

namespace Mods { namespace Windows { namespace CGUICashShopWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUICashShopWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
