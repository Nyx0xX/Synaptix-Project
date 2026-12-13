#pragma once
#include "imgui.h"
#include <array>
#include <string>
namespace UI { namespace RecreateCharacterCreation {
// Everything is drawn on the live native rectangles (screen pixels, unscaled), so it rides the native slides and never adds a
// hit region. Labels are UTF-8, upper case, from the native string table; an empty or undrawable label takes the fallback.
struct Rect { int x = 0, y = 0, w = 0, h = 0; };
// Wells: the native fill under a kept native piece, and the panel hole over it (class icons; the name edit box).
inline constexpr int IconWell = 2, NameWellX = 5, NameWellY = 4;
inline Rect Grow(const Rect& r, int dx, int dy) { return {r.x - dx, r.y - dy, r.w + 2 * dx, r.h + 2 * dy}; }
// states: 0 idle, 1 hover, 2 pressed, 3 disabled.
struct Control { Rect rect; unsigned state = 0; bool shown = false; std::string label; };
struct Line { Rect rect; std::string text; bool shown = false; };
struct Bar { Line label; Rect track; float value = 0; bool shown = false; };
struct RaceScreen {
    bool shown = false; Rect top, bottom, card; bool cardShown = false; float cardAlpha = 1;
    std::array<Control, 3> tabs{}; Control ok, cancel; int selected = -1;
};
// Holes: native pieces drawn under the panel (class icon wells, the name well); the panel leaves them open.
struct AttributeScreen {
    bool shown = false; Rect window; std::string title; Line heading;
    std::array<Control, 4> icons{}; int selected = -1; Line name, note;
    std::array<Line, 3> sections{}; std::array<Bar, 12> bars{};
    Control ok, cancel;
};
struct CreateRow { Control left, right; Line value; bool shown = false; };
struct CreateScreen {
    bool shown = false; Rect window, well; bool wellShown = false; std::string title; Line heading, nameLabel;
    std::array<CreateRow, 7> rows{}; Control ok, cancel;
};
struct RotateScreen { bool shown = false; Rect bar; Control left, right; };
// entries: change with each appearance of a window and restart its entrance. modal: a native dialog is open.
struct Presentation {
    RaceScreen race; AttributeScreen attribute; CreateScreen create; RotateScreen rotate;
    std::array<unsigned, 4> entries{}; bool modal = false; int width = 0, height = 0;
    // V2: the window's controls sit on the custom layout (action row, BACK chip), so the stage header moves to the top left.
    std::array<bool, 4> custom{};
};
void BindFonts(ImFont* title, ImFont* controls);
bool Ready();
void Render(const Presentation& presentation);
} }
