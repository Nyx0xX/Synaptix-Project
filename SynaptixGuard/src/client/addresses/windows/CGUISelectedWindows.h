#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUISelectedWindows {

inline constexpr uintptr_t CharMenuVtableRva = 0x6B0E2C;
inline constexpr uintptr_t CharWinVtableRva = 0x6B0F3C;
inline constexpr uintptr_t MobInfoWinVtableRva = 0x6B102C;
inline constexpr uintptr_t PlayerInfoWinVtableRva = 0x6B113C;

inline constexpr uintptr_t CommonExpectedRva = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {CharMenuVtableRva, CommonExpectedRva},
    {CharWinVtableRva, CommonExpectedRva},
    {MobInfoWinVtableRva, CommonExpectedRva},
    {PlayerInfoWinVtableRva, CommonExpectedRva},
};

inline constexpr uintptr_t CharWinBgOffset = 324;
inline constexpr uintptr_t CharWinHpGaugeOffset = 412;

inline constexpr uintptr_t MobInfoTargetTypeOffset = 324;
inline constexpr uintptr_t MobInfoTitleOffset = 328;
inline constexpr uintptr_t MobInfoSubTitleOffset = 440;
inline constexpr uintptr_t MobInfoHpGaugeOffset = 552;
inline constexpr uintptr_t MobInfoRightOrbOffset = 1188;
inline constexpr uintptr_t MobInfoOrnamentBaseOffset = 660, MobInfoOrnamentStride = 88;
inline constexpr unsigned MobInfoOrnamentCount = 7;
inline constexpr uintptr_t MobInfoBadgeBaseOffset = 1276, MobInfoBadgeStride = 88;
inline constexpr unsigned MobInfoBadgeCount = 4;
inline constexpr uintptr_t MobInfoDetailPanelOffset = 4904;
inline constexpr uintptr_t MobInfoExtBoardOffset = 5048;
inline constexpr uintptr_t MobInfoDropBaseOffset = 1628, MobInfoDropStride = 1092;
inline constexpr unsigned MobInfoDropCount = 3;

inline constexpr uintptr_t PlayerInfoBarsContainerOffset = 328;
inline constexpr uintptr_t PlayerInfoTrackBaseOffset = 456;
inline constexpr uintptr_t PlayerInfoTrackStride = 88;
inline constexpr uintptr_t PlayerInfoGaugeBaseOffset = 720;
inline constexpr uintptr_t PlayerInfoGaugeStride = 108;
inline constexpr int PlayerInfoGaugeCount = 3;

inline constexpr uintptr_t PlayerInfoDpContainerOffset = 1044;
inline constexpr uintptr_t PlayerInfoDpTrackOffset = 1172;
inline constexpr uintptr_t PlayerInfoDpGaugeOffset = 1260;

} } }
