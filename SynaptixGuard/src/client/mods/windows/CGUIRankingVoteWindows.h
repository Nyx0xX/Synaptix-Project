#pragma once
#include "mods/windows/WindowModule.h"
#include "ui/windows/CGUIRankingVoteWindows.h"

namespace Mods { namespace Windows { namespace CGUIRankingVoteWindows {

bool Read(uintptr_t window, const ReadContext& ctx, UI::Windows::CGUIRankingVoteWindows::Params& out);
const ModuleDescriptor& Descriptor();

} } }
