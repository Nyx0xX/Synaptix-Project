#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIEventNoticeWindows {

inline constexpr uintptr_t EventVtableRva = 0x6B6BDC;
inline constexpr uintptr_t NoticeVtableRva = 0x6B7D6C;

inline constexpr uintptr_t EventExpectedRva = 0x2C1620;
inline constexpr uintptr_t NoticeExpectedRva = 0x233B90;
inline constexpr uintptr_t EventItems = 324, EventItemStride = 88, EventItemCount = 3;
inline constexpr uintptr_t EventPageUp = 588, EventPageDown = 748;
inline constexpr uintptr_t EventInfo = 908, EventAccept = 1036, EventDecline = 1336;
inline constexpr uintptr_t EventQueueSize = 1884;
inline constexpr uintptr_t NoticeBackground = 324, NoticeIcon = 464, NoticeClose = 552;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {EventVtableRva, EventExpectedRva},
    {NoticeVtableRva, NoticeExpectedRva},
};

} } }
