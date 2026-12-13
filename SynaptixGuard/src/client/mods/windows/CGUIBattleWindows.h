#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIBattleWindows.h"

namespace Mods { namespace Windows { namespace CGUIBattleWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIBattleWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
