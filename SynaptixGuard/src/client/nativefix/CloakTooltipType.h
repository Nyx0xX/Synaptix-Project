#pragma once

namespace NativeFix {
namespace CloakTooltipType {

// Fixes native CCR bug in sub_5DEA70 (0x005DEA70) where equipment subtype 6
// (CloakItem) returns string ID 0x22 ("Upper") instead of "Cloak".
void Init();

} // namespace CloakTooltipType
} // namespace NativeFix
