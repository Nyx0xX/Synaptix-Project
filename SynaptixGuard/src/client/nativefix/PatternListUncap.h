#pragma once

namespace NativeFix {
namespace PatternListUncap {

// Expands RF_Online.bin's fixed 2100-entry (0x834) PatternList.txt limit in
// sub_90CFF0 / sub_90DC80 / sub_910030 / sub_9122A0 to 16384 patterns so
// migrated 4.55 ItemEffectList entries (>= 2100) and custom mounts load cleanly.
void Init();

} // namespace PatternListUncap
} // namespace NativeFix
