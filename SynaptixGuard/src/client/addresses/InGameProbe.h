#pragma once
#include <array>
#include <cstdint>
namespace Addresses { namespace InGameProbe {
// The program manager (IDA byte_2804680, VA 0x2804680). It owns the active game program (front end, tutorial or main game) and the
// item tooltip window. Offsets are in bytes from the manager (sub_7632F0 switches the program, sub_762F70 creates the tooltip window).
inline constexpr uintptr_t ManagerRva = 0x2404680;
inline constexpr uintptr_t ProgramOffset = 619432, ProgramTypeOffset = 619436, TooltipHostOffset = 632620;
inline constexpr uintptr_t AppWidthOffset = 178080, AppHeightOffset = 178084;
// Program types written by sub_7632F0: 0 login, 1 front end (0x37C bytes), 2 tutorial (0x244C4), 3 main game (0x24478).
inline constexpr uint8_t TypeFrontEnd = 1, TypeTutorial = 2, TypeMainGame = 3;
// CGP_MainGame vtable (VA 0xAA10E4) and the item tooltip window vtable (VA 0xAAE59C, ctor sub_608490, draw override sub_60AB90).
inline constexpr uintptr_t MainGameVtableRva = 0x6A10E4, TooltipVtableRva = 0x6AE59C;
inline constexpr uintptr_t MainGameSize = 0x24478, TooltipHostSize = 0x41858;

// Window geometry shared by every native object (see the UI Reference): +4 x, +8 y, +12 w, +16 h, +36 flags, +40 visible, +56 alpha.
inline constexpr uintptr_t X = 4, Y = 8, W = 12, H = 16, Flags = 36, Visible = 40, Alpha = 56;

// Members embedded in CGP_MainGame, from its constructor sub_537120. Label is the class when the UI Reference names it, otherwise the
// member constructor. The probe checks each primary vtable and reports the real identity, so a wrong guess shows up in the log.
struct Member { uint32_t offset; const char* label; };
inline constexpr std::array<Member,24> Members{{
    {268,    "GaugeExp(63ED30)"},   {2804,   "m(708E90)"},          {2832,   "Chat(709650)"},       {14124,  "ChatInput(70D0F0)"},
    {14468,  "m(63ACA0)"},          {33412,  "HotKeyBoard(640120)"},{36948,  "m(6357C0)"},          {39912,  "NpcSelect(6653A0)"},
    {44936,  "m(6C7DC0)"},          {50932,  "m(68E0D0)"},          {57552,  "Radar(6DF1E0)"},      {60452,  "m(6CD310)"},
    {73096,  "Option(6D8D00)"},     {89504,  "m(643CF0)"},          {90760,  "m(703ED0)"},          {92404,  "m(725810)"},
    {123164, "m(67DFA0)"},          {124716, "m(68D8E0)"},          {125416, "m(6E6A50)"},          {126372, "PvpView(7324F0)"},
    {128772, "m(6459D0)"},          {132212, "m(6DC4D0)"},          {146600, "m(6C3200)"},          {147260, "m(6C36B0)"},
}};
// The gauge member is followed by the member at +2804, which bounds it for the value probe.
inline constexpr uintptr_t GaugeOffset = 268, GaugeSize = 2804 - 268;
// The window list of the program base class (the same slot CGUISelectCharacter uses): std::list {allocator, head, size}.
inline constexpr uintptr_t ChildListOffset = 188;

// Item tooltip window: three tooltip states (main plus two comparison), stride 88880. Per state: +1572 and +34360 are the line counts
// (either non-zero means active), +34344..34356 is the box x, y, w, h that sub_60C8B0 fills. State 0 also waits for the delay at
// +90440 against the tick stored at +90444. States 1 and 2 additionally need the comparison flag at +268208.
inline constexpr uintptr_t TipStride = 88880, TipLines = 1572, TipExtraLines = 34360, TipBox = 34344, TipDelay = 90440, TipTick = 90444;
inline constexpr uintptr_t TipComparison = 268208;
inline constexpr unsigned TipStates = 3;
// The native cursor object (CGUIMouse, vtable VA 0xAADBAC) is a member of the tooltip window, drawn right after the tooltip.
inline constexpr uintptr_t MouseOffset = 332, MouseVtableRva = 0x6ADBAC;
}}
