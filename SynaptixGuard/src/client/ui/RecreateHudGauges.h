#pragma once
// Ether HUD gauge (level medallion with the DP arc, HP/FP/SP bars). Pure draw: values and time in, vertices out; nothing is read
// from the game here. The glue (mods/RecreateHudGauges.cpp) submits it inside the native draw of the gauge window.
#include "imgui.h"
namespace UI { namespace RecreateHudGauges {
struct Resource { int current = 0, maximum = 0; };
// `percent` shows each bar as a percentage instead of "current / maximum"; `hover` lights the value-mode chip.
struct Params { float x = 0, y = 0, time = 0; int level = 0; Resource hp, fp, sp, dp; bool percent = false, hover = false; };
// Value-mode chip (two segments, "#" = real values, "%" = percentage) in the free band above the plate, relative to Params x/y.
inline constexpr float ChipX = 184.0f, ChipY = 0.0f, ChipWidth = 34.0f, ChipHeight = 10.0f;
inline bool ChipContains(float originX, float originY, float pointX, float pointY) {
    return pointX >= originX + ChipX && pointX < originX + ChipX + ChipWidth && pointY >= originY + ChipY && pointY < originY + ChipY + ChipHeight;
}
// Animated fractions per resource (0 HP, 1 FP, 2 SP, 3 DP): `shown` eases to the value, `trail` is the pale loss marker.
struct Motion { float shown[4] = {}, trail[4] = {}; bool primed = false; };
// Footprint of the panel, relative to Params x/y. It stays inside the native gauge rectangle (223x69) because the PVP window draws below it.
inline constexpr float Width = 223.0f, Height = 69.0f;

// PVP counters (native window `CGUIPvpViewWindow`, rectangle 217x79 under the gauge).
// `flash` (1 -> 0) lights the Gold Point row after the gold counter went up.
struct PvpParams { float x = 0, y = 0, time = 0; int kill = 0, death = 0, temporary = 0, certain = 0, gold = 0; float flash = 0; };
inline constexpr float PvpWidth = 217.0f, PvpHeight = 79.0f;
void DrawPvp(ImDrawList* d, const PvpParams& params);

// Premium service window (native `CGUIPCBangWindow`, board 220x31 under the PVP window). The board art is drawn here; the optional detail card
// and its four text controls are mirrored from the native layout: rectangles and strings are read from the window, so the glue only moves data.
struct PcBangText { float x = 0, y = 0, w = 0, h = 0; char text[48] = {}; };
struct PcBangParams {
    float x = 0, y = 0, w = 220, h = 31, time = 0;
    bool expanded = false;
    float detailX = 0, detailY = 0, detailW = 0, detailH = 0;
    PcBangText texts[4];
};
void DrawPcBang(ImDrawList* d, const PcBangParams& params);

// EXP strip of the bottom bar (native track sprite of `CGUIHotKeyBoard`): drawn over the native strip, same rectangle.
// The label rectangle is the native "%.4f%%" text control: it is covered by an Ether chip and the value is drawn again (hasLabel = rectangle plausible).
struct ExpParams { float x = 0, y = 0, w = 0, h = 0, time = 0, fraction = 0; bool hasLabel = false; float labelX = 0, labelY = 0, labelW = 0, labelH = 0; };
struct ExpMotion { float shown = 0, trail = 0; bool primed = false; };
void StepExp(ExpMotion& motion, float target, float dt);
void DrawExp(ImDrawList* d, const ExpParams& params, const ExpMotion& motion);

// Bottom bar plate (native `CGUIHotKeyBoard`, full width at the bottom edge): drawn BEFORE the native draw, which stays on top for the tabs, icons, buttons and quick slots.
// The window rectangle and the body rectangle (x relative to the window) come from the native layout.
// `chips` are the native control groups left on top (tabs, icons, buttons), each a union rectangle that gets a glass backing; `tray` is the quick slot row
// (x range of the native link window), a recessed strip behind the slots. Both are optional: a group or the tray that could not be read is simply not drawn.
struct BarRect { float x = 0, y = 0, w = 0, h = 0; };
struct BarParams {
    float x = 0, y = 0, w = 0, h = 0, bodyX = 0, bodyW = 0, time = 0;
    BarRect chips[4]; int chipCount = 0;
    bool hasTray = false; float trayX = 0, trayW = 0;
};
void DrawBottomBar(ImDrawList* d, const BarParams& params);

// Rows 2-5 (and the active row) of the quick slot board (native `CGUILinkWindow` rows): plate and one well per cell, drawn BEFORE the native draw. Rectangles are the live row containers.
// Cell geometry of a row at scale 1 (38x38 cells, 44 apart, 24 from the row's left edge, 4 from its top).
inline constexpr int CellLeft = 24, CellStride = 44, CellTop = 4, CellSize = 38, CellCount = 10;
struct RowParams { int index = 0; float x = 0, y = 0, w = 0, h = 0; bool active = false; };
struct RowsParams { float time = 0, scale = 1; int count = 0; RowParams rows[5]; };
void DrawQuickRows(ImDrawList* d, const RowsParams& params);

// Drawn after the native link window, still inside its pass. Each plate is clipped to
// its native control rectangle; native event handling and hit rectangles stay intact.
enum class QuickGlyph { Number, Expand, Collapse, AllRows, Previous, Next };
struct QuickControl { float x = 0, y = 0, w = 0, h = 0; QuickGlyph glyph = QuickGlyph::Number; int number = 1; bool active = false, hover = false, pressed = false, disabled = false; };
struct SlotLabel { float x = 0, y = 0, w = 0, h = 0; int number = 1; bool active = false; };
struct QuickControls { QuickControl controls[15]; int count = 0; SlotLabel slots[50]; int slotCount = 0; };
void DrawQuickControls(ImDrawList* d, const QuickControls& params);

void BindFonts(ImFont* title, ImFont* text);
// Inside an ImGui frame: bakes the glyphs the panel uses, so the in-pass draw never grows the atlas.
void Prewarm();
void Step(Motion& motion, const Params& params, float dt);
void Draw(ImDrawList* d, const Params& params, const Motion& motion);
} }
