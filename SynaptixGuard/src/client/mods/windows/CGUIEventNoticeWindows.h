#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIEventNoticeWindows.h"

namespace Mods { namespace Windows { namespace CGUIEventNoticeWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIEventNoticeWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
