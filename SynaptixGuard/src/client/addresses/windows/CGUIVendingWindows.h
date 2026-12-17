#pragma once
#include "mods/windows/WindowModule.h"
#include <cstdint>

namespace Addresses { namespace Windows { namespace CGUIVendingWindows {

// Primary vtable RVAs (RF_Online_415.bin, Base 0x00400000; plain draw slot 10 = sub_633B90).
inline constexpr uintptr_t MachineVtableRva   = 0x6B2F34; // CGUIVendingMachineWindow (0x1C)
inline constexpr uintptr_t ItemVtableRva      = 0x6B2E3C; // CGUIVendingItemWindow    (0x1B)
inline constexpr uintptr_t TaxRateVtableRva   = 0x6B306C; // CGUIVendingMachineTaxRateWindow
inline constexpr uintptr_t RegDialogVtableRva = 0x6B2D3C; // CGUIVendingMachineRegDialogBox (275x225 modal)
inline constexpr uintptr_t ExpectedRva        = 0x233B90;

inline constexpr ::Mods::Windows::VtableEntry kVtables[] = {
    {MachineVtableRva,   ExpectedRva},
    {ItemVtableRva,      ExpectedRva},
    {TaxRateVtableRva,   ExpectedRva},
    {RegDialogVtableRva, ExpectedRva},
};

// ----------------------------------------------------------------------------
// CGUIVendingMachineWindow verified child offsets (sub_67A800 / sub_67AEC0 / sub_67D420)
// ----------------------------------------------------------------------------
inline constexpr uintptr_t MachineOuterOutline  = 328;    // CGUIOutlineBoard
inline constexpr uintptr_t MachineTitleStrip    = 468;    // Sprite at (x+center, y+6, h=22)
inline constexpr uintptr_t MachineTitleText     = 556;    // CGUIText
inline constexpr uintptr_t MachineCloseBtn      = 668;    // CGUIButton (attached close at y+8)
// Note: +828 is an unattached legacy Help CGUIButton never added to KidsList — do NOT read!
inline constexpr uintptr_t MachineListBoard     = 988;    // CGUIOutlineBoard (x+9, y+56, 512x444)
inline constexpr uintptr_t MachineRowDividers   = 1128;   // 10x CGUIObject (stride 88, 508x2)
inline constexpr uintptr_t MachineRowDivStride  = 88;
inline constexpr uintptr_t MachineComboBase     = 2008;   // 4x CGUIComboBox (stride 2140, y+28, h=24)
inline constexpr uintptr_t MachineComboStride   = 2140;
inline constexpr int       MachineComboCount    = 4;
inline constexpr uintptr_t ComboToggleBtnOffset = 1312;   // sub_657EB0(combo) -> dropdown arrow button
inline constexpr uintptr_t MachineSearchBtn     = 10568;  // CGUIButtonEx (x+462, y+30)
inline constexpr uintptr_t MachineHeaderBase    = 10900;  // 4x CGUIText (stride 112; [1] = Price @ 11012)
inline constexpr uintptr_t MachineHeaderStride  = 112;
inline constexpr uintptr_t MachineRowBase       = 11348;  // 10x listing rows (stride 10156)
inline constexpr uintptr_t MachineRowStride     = 10156;
inline constexpr int       MachineRowCount      = 10;
inline constexpr uintptr_t MachineRowSocketOff  = 88;     // +11436: 34x34 CGUISocket
inline constexpr uintptr_t MachineRowItemOff    = 180;    // +11528: 32x32 CGUIItem
inline constexpr uintptr_t MachineRowPriceOff   = 1384;   // +12732: price CGUIText
inline constexpr uintptr_t MachineRowBgOff      = 9980;   // +21328: 508x40 row highlight CGUIObject
inline constexpr uintptr_t MachineCartTotalText = 113812; // CGUIText (x+245, footer row)
inline constexpr uintptr_t MachineBuyBtn        = 113924; // CGUIButtonEx (x+452, footer row)
inline constexpr uintptr_t MachinePager         = 114224; // CGUIPageListBoard

// ----------------------------------------------------------------------------
// CGUIVendingItemWindow verified child offsets (sub_6771B0 / sub_6777B0 / sub_677FF0 / sub_6789A0)
// ----------------------------------------------------------------------------
inline constexpr uintptr_t ItemModeFlag         = 3304;   // 1 = Manage/Cancel mode, 0 = Register mode
inline constexpr uintptr_t ItemOuterOutline     = 3308;   // CGUIOutlineBoard
inline constexpr uintptr_t ItemTitleStrip       = 3448;   // Sprite at y+6
inline constexpr uintptr_t ItemListBoard        = 4044;   // CGUIOutlineBoard (x+9, y+30, dynamic 5-vs-10 height)
inline constexpr uintptr_t ItemRowDividers      = 4184;   // 10x CGUIObject (stride 88, 206x2)
inline constexpr uintptr_t ItemRowDivStride     = 88;
inline constexpr uintptr_t ItemHeaderBase       = 5064;   // 3x CGUIText (stride 112; [1] = Price @ 5176)
inline constexpr uintptr_t ItemHeaderStride     = 112;
inline constexpr uintptr_t ItemManageRowBase    = 5404;   // 10x Manage rows (stride 1832)
inline constexpr uintptr_t ItemRegisterRowBase  = 23948;  // 10x Register rows (stride 1832)
inline constexpr uintptr_t ItemRowStride        = 1832;   // 0x728
inline constexpr int       ItemRowCount         = 10;
inline constexpr uintptr_t ItemRowSocketOff     = 0;      // 34x34 CGUISocket
inline constexpr uintptr_t ItemRowPriceBgOff    = 1184;   // 85x16 raw teal CGUIObject (-15789807)
inline constexpr uintptr_t ItemFeeLabel         = 23724;  // Manage mode total fee label CGUIText
inline constexpr uintptr_t ItemFeeValue         = 23836;  // Manage mode total fee value CGUIText
inline constexpr uintptr_t ItemNoticeOutline    = 42268;  // CGUIOutlineBoard (204 wide)
inline constexpr uintptr_t ItemNoticeTextBoard  = 42408;  // CGUITextBoard (same rect as +42268)

// ----------------------------------------------------------------------------
// CGUIVendingMachineRegDialogBox verified child offsets (sub_676150 / sub_676400 / sub_676890)
// ----------------------------------------------------------------------------
inline constexpr uintptr_t RegDialogQtyInput     = 1760;  // 140x19 CGUIInput
inline constexpr uintptr_t RegDialogPriceInput   = 2208;  // 140x19 CGUIInput
inline constexpr uintptr_t RegDialogCurrencyText = 2656;  // CGUIText (x+214, y+77)
inline constexpr uintptr_t RegDialogFeeBoard     = 2768;  // 150x21 CGUITextBoard (y+160)

} } }
