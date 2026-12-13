#pragma once
#include <array>
#include <cstdint>
namespace Addresses { namespace RecreateCharacterCreation {
// The four creation-flow windows (singletons). Each primary vtable's slot 10 (+0x28) holds sub_633B90, read from the live
// RF_Online.bin; the observer vtable sits at +128.
struct Window { const char* name; uintptr_t objectRva, primaryRva, observerRva; };
enum Screen : size_t { Race, Attribute, Create, Rotate, ScreenCount };
inline constexpr std::array<Window,ScreenCount> Windows{{
    {"Race", 0xBF5238, 0x6BE36C, 0x6BE364},
    {"Attribute", 0xBF0510, 0x6BD944, 0x6BD93C},
    {"Create", 0xBF3B50, 0x6BD854, 0x6BD84C},
    {"Rotate", 0xBEFB88, 0x6BDA34, 0x6BDA2C},
}};
inline constexpr uintptr_t DrawSlot = 0x28, DrawRva = 0x233B90;
// Called: the sub-window list draw (sub_633BD0), the solid fill of sprite-less windows (sub_8B9700, __cdecl x0,y0,x1,y1,argb)
// and the string table getter (sub_5DE430, MinHooked by ClientStrings, so its bytes are not checked).
inline constexpr uintptr_t SubWindowsRva = 0x233BD0, FillRva = 0x4B9700, GetStringRva = 0x1DE430, StringsRva = 0x23BD4C0;
inline constexpr std::array<uint8_t,16> FillBytes{{0xdb,0x44,0x24,0x08,0x8b,0x44,0x24,0x14,0x50,0x6a,0x00,0xd9,0x5c,0x24,0x10,0x83}};
inline constexpr std::array<uint8_t,16> SubWindowsBytes{{0x55,0x8b,0xec,0x83,0xec,0x54,0x53,0x56,0x57,0x89,0x4d,0xfc,0x8b,0x4d,0xfc,0x81}};
inline constexpr uintptr_t StateRva = 0xBEF950, CameraRva = 0xBEF96C, SlideScreenRva = 0x7AF0E8;
inline constexpr int SlideIdle = 4;
// CGUIWindow fields. Flags: 1 hover, 2 pressed, 4 disabled. The child list is a std::list {allocator, head, size}; nodes are
// {next, prev, window}.
inline constexpr uintptr_t Flags = 36, Visible = 40, Colour = 56, ChildList = 88, Observer = 128;
inline constexpr size_t ListLimit = 64;

// V2-P1 ownership. A parent's mouse path is slot 13, which hit-tests the parent itself (slot 15, sub_6005F0) before its children, so a
// control moved outside its parent is dead. The Race bottom container (+1692) is a plain CGUIContainer (slot 13 sub_5E67B0); the
// four windows use sub_633C80, which ends in sub_5E67B0. The moved controls are CGUIButtonEx. While committed, the parent's own vtable
// pointer moves to a copy (RTTI locator first) whose slot 15 also accepts the moved controls; the shared vtable is never written.
// The longest of the five vtables has 60 slots, so 64 are copied.
inline constexpr uintptr_t ContainerVtableRva = 0x6AD2D4, ContainerInputRva = 0x1E67B0, WindowInputRva = 0x233C80, HitTestRva = 0x2005F0;
inline constexpr uintptr_t ButtonExVtableRva = 0x6AD21C;
inline constexpr size_t CopySlots = 64, InputSlot = 13, HitSlot = 15;
inline constexpr std::array<int,Screen::ScreenCount> StageState{{13, 16, 17, 17}};

// CGUISelectRace. Tabs in Bellato, Cora, Accretia order (event sub_743240); +2508 is the chosen race, 3 = none.
namespace RaceWindow {
inline constexpr std::array<uintptr_t,3> Tabs{{704, 1004, 1304}};
inline constexpr uintptr_t Ok = 1908, Cancel = 2208, Card = 1604, Top = 324, Bottom = 1692, Selected = 2508;
inline constexpr std::array<unsigned,3> TabStrings{{0x4C0, 0x4C1, 2}};
inline constexpr unsigned OkString = 0x4C2, CancelString = 0x4C3;
}
// CGUISelectAttribute. Icons +1324 + 160i (Accretia removes icon 2 in sub_738C30). Bar values are floats [race][class][n].
namespace AttributeWindow {
inline constexpr uintptr_t Ok = 612, Cancel = 912, Icons = 1324, IconStride = 160, NameLine = 1964, NoteLine = 2076, Heading = 1212;
inline constexpr uintptr_t Sections = 2188, SectionStride = 112, LabelStride = 112, BarStride = 88;
inline constexpr uintptr_t StatusLabels = 2524, StatusBars = 2860, CombatLabels = 3448, CombatBars = 4120, CraftLabels = 5296, CraftBars = 5632;
inline constexpr uintptr_t StatusValues = 6220, CombatValues = 6364, CraftValues = 6652, Class = 6796, RaceIndex = 6797;
inline constexpr unsigned TitleString = 0x48F, HeadingString = 0x498, OkString = 0x35D, CancelString = 0x35E, NameBase = 74;
inline constexpr std::array<unsigned,3> SectionStrings{{0x499, 0x49A, 0x49B}};
inline constexpr std::array<unsigned,3> StatusStrings{{0x49C, 0x49D, 0x49E}};
// Combat row 2 depends on the race (sub_738C30): 0x4A0, 0x4A7, 0x4A8; the table holds the Bellato id.
inline constexpr std::array<unsigned,6> CombatStrings{{0x49F, 0x363, 0x4A0, 0x4A1, 0x4A2, 0x4A3}};
inline constexpr std::array<unsigned,3> CombatRaceStrings{{0x4A0, 0x4A7, 0x4A8}};
inline constexpr std::array<unsigned,3> CraftStrings{{0x4A4, 0x4A5, 0x4A6}};
}
// CGUICreateCharacter. Seven CGUISelectItem rows (row 0 gender); each row: left arrow +132, right arrow +292, label +452,
// item list +540 {allocator, head +544, size +548}, current item node +552 (node+8 is the item's char*; sub_613AC0).
namespace CreateWindow {
inline constexpr uintptr_t Ok = 616, Cancel = 916, Heading = 1216, NameLabel = 1328, Rows = 1440, RowStride = 568, Edit = 5416;
inline constexpr uintptr_t RowLeft = 132, RowRight = 292, RowLabel = 452, RowHead = 544, RowItems = 548, RowCurrent = 552, NodeValue = 8;
inline constexpr size_t RowCount = 7;
inline constexpr unsigned TitleString = 0x48F, HeadingString = 0x490, NameString = 0x491, OkString = 0x35D, CancelString = 0x35E;
}
// CGUIRotateCharacter: press and hold (sub_73A250).
namespace RotateWindow {
inline constexpr uintptr_t Bar = 324, Left = 412, Right = 712;
inline constexpr unsigned LeftString = 0x4A9, RightString = 0x4AA;
}
// Esc = the stage's CANCEL (Race, Attribute, Create). Slot 14 of the primary vtable is the key path (window, message, key, extra);
// the native Cancel is the observer's slot-0 handler (+128) receiving {sender = the Cancel control, kind 4}, which is exactly what a
// click on the control posts. Race and Attribute share sub_633EA0; Create has sub_737020.
inline constexpr uintptr_t KeySlot = 14 * sizeof(uintptr_t);
inline constexpr std::array<uintptr_t,3> KeyRva{{0x233EA0, 0x233EA0, 0x337020}};
inline constexpr std::array<uintptr_t,3> HandlerRva{{0x343240, 0x339C50, 0x336E30}};
inline constexpr std::array<uintptr_t,3> CancelOffset{{RaceWindow::Cancel, AttributeWindow::Cancel, CreateWindow::Cancel}};
} }
