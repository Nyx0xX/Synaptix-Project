#pragma once
#include <cstdint>
namespace Addresses { namespace RecreateHudGauges {
// Program manager (VA 0x2804680): active program pointer and type (3 = CGP_MainGame, vtable VA 0xAA10E4). Same layout the InGameProbe read.
inline constexpr uintptr_t ManagerRva = 0x2404680;
inline constexpr uintptr_t ProgramOffset = 619432, ProgramTypeOffset = 619436;
inline constexpr uint8_t TypeMainGame = 3;
inline constexpr uintptr_t MainGameVtableRva = 0x6A10E4;

// CGUIGaugeExpWindow, embedded in CGP_MainGame at +268 (ctor sub_63ED30, primary vtable VA 0xAB0414, rectangle 0,0,223,69).
inline constexpr uintptr_t GaugeOffset = 268, GaugeVtableRva = 0x6B0414;
// The gauge vtable (63EEA0 .. ) holds three draws, the same trio RecreateCharacterSelection patches: slot 8 (+32) the alpha draw
// sub_5E6C40 (float, int), slot 9 (+36) the clipped draw sub_5E6AB0, slot 10 (+40) the plain draw sub_633B90 (int) that the tooltip
// host's own slot 10 and the frame loop use. Spike run 1 patched slot 8 only and it was never called: the HUD is drawn through slot 10.
// RecreateLobby MinHooks 0x1E6C40, 0x1E6AB0 and 0x233B90, so the class slots are patched instead of the functions.
inline constexpr uintptr_t AlphaSlotRva = GaugeVtableRva + 32, AlphaExpectedRva = 0x1E6C40;
inline constexpr uintptr_t PlainSlotRva = GaugeVtableRva + 40, PlainExpectedRva = 0x233B90;
// Native window fields shared by every window: +4 x, +8 y, +12 w, +16 h, +40 visible.
inline constexpr uintptr_t X = 4, Y = 8, W = 12, H = 16, Visible = 40;
// Gauge window: level byte written by sub_63F8E0.
inline constexpr uintptr_t LevelOffset = 2532;

// Local player object (global VA 0x27BB9A0): current and maximum values written by the stat setters sub_419840.. (dword index * 4).
inline constexpr uintptr_t PlayerPointerRva = 0x23BB9A0;
inline constexpr uintptr_t MaxHp = 22556, Hp = 22560, MaxFp = 22572, Fp = 22576, MaxSp = 22588, Sp = 22592, MaxDp = 22604, Dp = 22608;

// CGUIPvpViewWindow, member of CGP_MainGame at +126372 (ctor sub_7324F0, primary vtable VA 0xABD014, rectangle 0,69,217,79). Same draw trio
// as the gauge: slot 10 (+40) is the plain draw sub_633B90. The five counters are text controls (stride 112) at +1412 whose string pointer
// is at +92 inside the control: KILL, DEATH, Temporary, Certain, Gold. Kill and death only exist as text (packet handler sub_56D4F0);
// the three points are also dwords 5660, 5661, 5664 of the player object. The setters are sub_733100/150/1A0/220/2A0.
inline constexpr uintptr_t PvpVtableRva = 0x6BD014, PvpPlainSlotRva = PvpVtableRva + 40;
inline constexpr uintptr_t PvpTextBase = 1412, PvpTextStride = 112, PvpStringPointer = 92, PvpRows = 5;

// CGUIPCBangWindow ("premium service" board), member of CGP_MainGame at +125416 (ctor sub_6E6A50, primary vtable VA 0xAB8874, rectangle
// 0,148,220,31, global dword_27BBAC0). Same draw trio: slot 10 (+40) is sub_633B90. Children: board sprite at +324 (size = window size),
// detail sprite at +412, text controls at +500, +612, +724 ("%d:%d" time) and +836 (level digit), stride 112, string pointer +92.
// sub_6E7020 expands/collapses it and sets the dword at +952 (index 238) to 1/0. Children share the window field layout: +4 x, +8 y, +12 w, +16 h.
inline constexpr uintptr_t PcBangVtableRva = 0x6B8874, PcBangPlainSlotRva = PcBangVtableRva + 40;
inline constexpr uintptr_t PcBangDetailSprite = 412, PcBangExpanded = 952, PcBangStringPointer = 92;
inline constexpr uintptr_t PcBangTexts[4] = {500, 612, 724, 836};

// CGUIHotKeyBoard, the bottom bar (member of CGP_MainGame at +33412, ctor sub_640120, primary vtable VA 0xAB055C, rectangle 0,705,1366,63). Same draw
// trio. The EXP strip is two sprites laid out by sub_640C30: the track at +1780 (x/y/w/h at +4/+8/+12/+16, width 1024 * scale) along the bottom of the
// body art and the fill at +1692 (width = fraction * 1024 * scale). The fraction (0..1) is the float at +1868, written by sub_641AF0 together with the
// native "%.4f%%" text (control at +1560).
inline constexpr uintptr_t HotKeyVtableRva = 0x6B055C, HotKeyPlainSlotRva = HotKeyVtableRva + 40;
inline constexpr uintptr_t ExpTrack = 1780, ExpFraction = 1868, ExpLabel = 1560;

// Bottom Bar art sprites of the same window (CGUIObject layout): body at +324, six side fillers at +452 + 88 * i, two corner wings at +980 + 88 * i. They are drawn by the
// bar's plain draw before the quick slot window (spike S4a: `hlLH`), so hiding them (visibility dword +40 = 0) around the native draw lets an Ether plate drawn first show through.
inline constexpr uintptr_t BarBody = 324, BarSideFirst = 452, BarSideStride = 88, BarSideCount = 6, BarWingFirst = 980, BarWingCount = 2;

// CGUILinkWindow (the 5x10 quick slots), embedded at +20 of `CLinkBoard` (ctor sub_4FB7A0, board vtable VA 0xA9F72C). Primary vtable VA 0xAB019C (the last of the five table addresses the ctor writes); slot 10
// (+40) is the same plain draw sub_633B90. Bottom Bar spike: only the draw order against the bar is recorded.
inline constexpr uintptr_t LinkVtableRva = 0x6B019C, LinkPlainSlotRva = LinkVtableRva + 40;
// Rows of the link window (ctor sub_63C150, layout sub_63CC60): five CGUIContainer rows (a sprite with a child list) of 0x2D00 bytes from +324, 461x46 at scale 1. The scale is the float at
// +58920, the active row the byte at +58912. A row's own texture (the grey frame) is tinted by the dword at +56 whose high byte is the alpha (sub_47CD30 writes 0xDA). Ten cells per row, 38x38 at
// row + (24 + 44 j, 4) times the scale.
inline constexpr uintptr_t LinkRows = 324, LinkRowStride = 0x2D00, LinkRowCount = 5, LinkScale = 58920, LinkActiveRow = 58912, RowColor = 56, RowAlphaByte = 59, LinkPage = 57924;
// sub_63CC60 layout, sub_63D550 numbers, sub_63E7B0 event routing (secondary this = full+128).
inline constexpr uintptr_t RowToggle = 216, RowNumber = 380, RowEnabled = 376;
inline constexpr uintptr_t PageExpand = 58052, PageAll = 58212, PagePrevious = 58372, PageNext = 58532, PageNumber = 58692;
inline constexpr uintptr_t LinkExpanded = 58916, ButtonFlags = 36;
// sub_63D550 (.c:435052) puts main.spr resource 4/group 1/frame 1 on
// row+128: a 408x11 bitmap containing all ten column numbers. sub_63CC60
// places it at row+(40,5). This is a separate CGUIObject, not font text.
inline constexpr uintptr_t RowNumberStrip = 128, SpriteObjectVtableRva = 0x6ADF04, SpritePlainRva = 0x1FF490;
inline bool IsQuickNumberStrip(uintptr_t vtable, uintptr_t imageBase, unsigned resource, unsigned group, unsigned frame) {
    return vtable == imageBase + SpriteObjectVtableRva && resource == 4 && group == 1 && frame == 1;
}

// sub_63E560 (.c:435396): closed rows are detached from window+88, not
// hidden through +40. The active row instead belongs to LinkPage+88.
// Read accepts an address and returns one native 32-bit word. Keeping this
// traversal independent of process memory allows detached-row regression tests.
template<typename Reader> unsigned AttachedQuickRows(uintptr_t window, Reader read) {
    const auto scan = [&](uintptr_t owner) -> unsigned {
        const uintptr_t list = owner + 88, head = read(list + 4);
        const auto count = read(list + 8);
        if (!head || count > 32) return 0;
        uintptr_t node = read(head);
        unsigned mask = 0;
        for (uintptr_t n = 0; n < count; ++n) {
            if (!node || node == head) return 0;
            const uintptr_t child = read(node + 8);
            for (unsigned row = 0; row < LinkRowCount; ++row)
                if (child == window + LinkRows + LinkRowStride * row) mask |= 1u << row;
            if (child == window + LinkPage) mask |= 1u << LinkRowCount;
            node = read(node);
        }
        return node == head ? mask : 0;
    };
    unsigned mask = scan(window);
    if ((mask & (1u << LinkRowCount)) && read(window + LinkPage + Visible))
        mask |= scan(window + LinkPage) & ((1u << LinkRowCount) - 1);
    return mask & ((1u << LinkRowCount) - 1);
}
} }
