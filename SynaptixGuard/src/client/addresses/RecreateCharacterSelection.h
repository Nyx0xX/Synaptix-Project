#pragma once
#include <array>
#include <cstdint>
namespace Addresses { namespace RecreateCharacterSelection {
struct Target { const char* name; uint32_t rva; std::array<uint8_t,16> bytes; };
// Signatures read from the live RF_Online.bin (.text maps RVA 0x1000 to file offset 0x400).
inline constexpr std::array<Target,2> Targets{{
    {"Event", 0x3404c0, {{0x55,0x8b,0xec,0x83,0xec,0x48,0x53,0x56,0x57,0x89,0x4d,0xfc,0x8b,0x45,0x08,0x0f}}},
    {"ButtonState", 0x1e55b0, {{0x55,0x8b,0xec,0x83,0xec,0x44,0x53,0x56,0x57,0x89,0x4d,0xfc,0x8b,0x45,0xfc,0x83}}},
}};
// CGUISelectCharacter singleton and its vtables.
inline constexpr uintptr_t ObjectRva = 0x23AC7B8;
inline constexpr uintptr_t PrimaryVtableRva = 0x6BE25C;
inline constexpr uintptr_t ObserverVtableRva = 0x6BE254;
inline constexpr uintptr_t ButtonExVtableRva = 0x6AD21C;
inline constexpr uintptr_t ButtonVtableRva = 0x6AD184;
// Draw slots 8/9/10 of the primary vtable. Their targets are already MinHooked by RecreateLobby (Draw/Clipped/PlainDraw),
// so the function bytes are patched; identity is checked on the slot values instead.
struct Slot { uint32_t rva, expected; };
inline constexpr std::array<Slot,3> Slots{{ {0x6BE27C, 0x1E6C40}, {0x6BE280, 0x1E6AB0}, {0x6BE284, 0x233B90} }};
// Globals.
inline constexpr uintptr_t StateRva = 0xBEF950, CameraRva = 0xBEF96C, OccupiedRva = 0xBEF970, SelectedRva = 0xBEF97C;
inline constexpr uintptr_t AvatarBaseRva = 0x23BBAD4, StringsRva = 0x23BD4C0;
// Avatar record.
inline constexpr uintptr_t AvatarStride = 23112, AvatarName = 16, AvatarRaceSex = 16448, AvatarLevel = 16452, AvatarGold = 22620, AvatarCurrency = 22624;
// Object layout: controls in Prev, Next, Create, Delete, Enter, End order (Enter is a CGUIButton, the rest CGUIButtonEx).
inline constexpr std::array<uintptr_t,6> Controls{{1820, 2120, 2420, 2720, 3020, 3180}};
inline constexpr size_t EnterIndex = 4;
inline constexpr uintptr_t PanelTop = 324, PanelBottom = 1440, NotArrangedPanel = 8556, NotArrangedButton = 8684;
inline constexpr uintptr_t Observer = 128, Children = 188, ButtonObserver = 60, Flags = 36, Visible = 40;
// The bottom panel (+1440) is a plain CGUIContainer. Its input routine (slot 13, sub_5E67B0) hit-tests the panel itself (slot 15,
// sub_6005F0) before its children, so a control moved outside the panel's 471x159 rectangle gets no input. While the custom layout is
// committed the panel gets a copy of its vtable whose slot 15 also counts the six controls. 37 slots, then the next vtable's locator.
inline constexpr uintptr_t ContainerVtableRva = 0x6AD2D4, ContainerInputRva = 0x1E67B0, HitTestRva = 0x2005F0;
inline constexpr size_t ContainerSlots = 37, InputSlot = 13, HitSlot = 15;
// The native cursor, as the hit tests read it (used by the Lobby click gate too).
inline constexpr uintptr_t CursorXRva = 0x1E58E0, CursorYRva = 0x1E5900;
// Back to the Lobby (End and Esc in state 12). Key is the CGUISelectCharacter key handler (MinHooked); the rest are called.
inline constexpr Target Key{"Key", 0x340700, {{0x55,0x8b,0xec,0x83,0xec,0x5c,0x53,0x56,0x57,0x89,0x4d,0xfc,0x8b,0x4d,0xfc,0x81}}};
inline constexpr std::array<Target,5> ReturnCalls{{
    {"Slide", 0x12e2c0, {{0x55,0x8b,0xec,0x83,0xec,0x54,0x53,0x56,0x57,0xa1,0x28,0xba,0x7b,0x02,0x8b,0x48}}},
    {"BackToLobby", 0x3518e0, {{0x55,0x8b,0xec,0x83,0xec,0x40,0x53,0x56,0x57,0xc7,0x05,0x50,0xf9,0xfe,0x00,0x09}}},
    {"Sound", 0x4a73f0, {{0xd9,0x44,0x24,0x0c,0x8b,0x44,0x24,0x08,0x68,0xe8,0x1e,0x91,0x02,0x51,0x8b,0x4c}}},
    {"FindAnim", 0x4b9c10, {{0x81,0xec,0x04,0x01,0x00,0x00,0xa1,0x90,0x1d,0xbd,0x00,0x33,0xc4,0x89,0x84,0x24}}},
    {"PlayAnim", 0x4ba260, {{0x56,0x8b,0xf1,0x57,0x8b,0x7e,0x0c,0x85,0xff,0x75,0x17,0x68,0x14,0x9a,0xa9,0x00}}},
}};
enum ReturnCall : size_t { Slide, BackToLobby, Sound, FindAnim, PlayAnim };
inline constexpr size_t EndIndex = 5;
inline constexpr uintptr_t SlideScreenRva = 0x7AF0E8, SceneVariantRva = 0x7AF0EC, PendingCreateRva = 0xBEF960, PendingIntroRva = 0xBEF968, CameraRowRva = 0xBEF98C;
// Front-end camera player and its animation table (rows of {name index, start, end, -}; names are pointers).
inline constexpr uintptr_t CameraPlayerRva = 0xBEFB44, AnimNamesRva = 0x7AF148, AnimRowsRva = 0x7AF54C, AnimRowStride = 16;
inline constexpr uintptr_t CamCount = 12, CamStart = 24, CamEnd = 28, CamId = 32, CamStop = 44, CamTime = 52;
// Rows 0..2 fly Lobby -> slot; rows 23..25 replace them in the alternate Lobby scene. Row 6 (30 -> 0) only selects the
// native arrival cue for a flight that ends at frame 0.
inline constexpr size_t AlternateRows = 23;
inline constexpr int ArrivalRow = 6, SlideIdle = 4, WindowEnabled = 44, ListSize = 8;
inline constexpr uint32_t WhooshSound = 0x7D01;
} }
