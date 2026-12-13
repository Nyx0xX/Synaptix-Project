#pragma once
#include "imgui.h"
#include <array>
#include <string>
namespace UI { namespace RecreateCharacterSelection {
struct Rect { int x = 0, y = 0, w = 0, h = 0; };
// Custom rectangles (design section 5.1) for the header, the identity card and the six controls in Prev, Next, Create, Delete,
// Enter, End order. `raised` is the card's place when the controls stay on their native rectangles (fallback), clear of the
// native deck.
struct Layout { Rect header, card, raised; std::array<Rect, 6> controls{}; float scale = 1; int width = 0, height = 0; bool valid = false; };
struct Slot { bool occupied = false; };
// The latched character data. race: 0 Bellato, 1 Cora, 2 Accretia, -1 unknown. sex: 0 male, 1 female, -1 none (Accretia).
// Labels are the native currency and gold names (UTF-8, upper case), empty when unresolved. serial changes with any field.
struct Snapshot {
    std::array<Slot, 3> slots{}; int selected = 0, race = -1, sex = -1; unsigned level = 0, currency = 0, gold = 0, serial = 0;
    std::string name, currencyLabel, goldLabel;
};
// Controls in Prev, Next, Create, Delete, Enter, End order. states: 0 idle, 1 hover, 2 pressed, 3 disabled. top/bottom: dock
// progress of the native panels, 0 hidden or off-screen and 1 at rest. entry: changes with each appearance of the window and
// restarts the entrance. custom: the plates use the layout's rectangles; otherwise the native ones (`native`).
// modal: a native dialog is open, so the screen recedes.
struct Presentation {
    Layout layout; Snapshot data; std::array<Rect, 6> native{}; std::array<unsigned, 6> states{}; std::array<bool, 6> shown{};
    float top = 0, bottom = 0; unsigned entry = 0; bool modal = false, custom = true;
};
void BindFonts(ImFont* title, ImFont* controls);
bool Ready();
Layout CalculateLayout(int width, int height);
bool Prepare(const Layout& layout);
void Render(const Presentation& presentation);
// True once the entrance of `entry` reached its reveal cue, so the controls may take clicks.
bool ControlsRevealed(unsigned entry);
} }
