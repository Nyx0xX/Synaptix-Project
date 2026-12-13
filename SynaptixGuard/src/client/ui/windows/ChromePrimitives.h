#pragma once
#include "imgui.h"
#include <cstdint>

namespace UI { namespace Windows {

struct Rect { float x = 0, y = 0, w = 0, h = 0; };
struct Button { Rect rect; bool hover = false, pressed = false, disabled = false, active = false, spriteBacked = false; };
struct Scrollbar { bool shown = false, hasThumb = false; Rect track, thumb; Button up, down; };
struct Slot { Rect rect; bool occupied = false, selected = false, hover = false; };
struct Check { Rect rect; bool checked = false, hover = false, radio = false; };
struct Gauge { Rect rect; float ratio = 0; bool valid = false; };

struct StandardChrome {
    float x = 0, y = 0, w = 0, h = 0, time = 0;
    bool shown = false;
    bool compact = false;
    bool drawWindowShell = true;
    bool hasTitle = false;
    Rect title;
    bool hasClose = false, closeHover = false, closePressed = false, closeDisabled = false;
    Rect close;
    bool hasHelp = false, helpHover = false, helpPressed = false;
    Rect help;
    int boardCount = 0;
    Rect boards[16];
    int buttonCount = 0;
    Button buttons[24];
    int tabCount = 0;
    Button tabs[10];
    int slotCount = 0;
    Slot slots[48];
    int inputCount = 0;
    Rect inputs[12];
    int checkCount = 0;
    Check checks[20];
    int scrollCount = 0;
    Scrollbar scrolls[4];
    int gaugeCount = 0;
    Gauge gauges[8];
    ImU32 gaugeColors[8] = {};
};

void DrawBoardBox(ImDrawList* d, float x, float y, float w, float h, bool foreground);
void DrawOutlinePanel(ImDrawList* d, float x0, float y0, float x1, float y1,
                      float hdrH, float ftrH, bool foreground);
void DrawCloseChip(ImDrawList* d, float x, float y, float w, float h,
                   bool hover, bool pressed, bool disabled);
void DrawHelpChip(ImDrawList* d, ImFont* font, float x, float y, float w, float h,
                  bool hover, bool pressed);
void DrawButtonPlate(ImDrawList* d, const Button& b, bool foreground, bool tabStyle = false);
void DrawScrollbar(ImDrawList* d, const Scrollbar& s, bool foreground);
void DrawSlotWell(ImDrawList* d, const Slot& s, bool foreground);
void DrawInputWell(ImDrawList* d, const Rect& r, bool foreground);
void DrawCheckbox(ImDrawList* d, const Check& c, bool foreground);
void DrawGaugeBar(ImDrawList* d, const Gauge& g, ImU32 fillCol, bool foreground);

void DrawStandardBackdrop(ImDrawList* d, const StandardChrome& c);
void DrawStandardFrame(ImDrawList* d, const StandardChrome& c, ImFont* font = nullptr);

} }
