#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIPartyWindow {

inline constexpr uintptr_t VtableRva = 0x6B61D4;
inline constexpr uintptr_t ExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {VtableRva, ExpectedRva},
};

inline constexpr uintptr_t MemberArrayOffset = 664;
inline constexpr uintptr_t MemberStride = 0x4888;
inline constexpr int NativeMaxMembers = 7;
inline constexpr int MaxMembers = 11;

inline constexpr uintptr_t MemberGaugeBaseOffset = 360;
inline constexpr uintptr_t MemberGaugeStride = 108;
inline constexpr int GaugesPerMember = 3;
inline constexpr int MaxGauges = MaxMembers * GaugesPerMember;
inline constexpr float GaugeTrackWidth = 47.0f;

} } }
