#pragma once
#include "protocol/UIConfigProtocol.h"
#include "imgui.h"
#include <array>
namespace UI { namespace RecreateLobby {
struct Rect { int x = 0, y = 0, w = 0, h = 0; };
struct Layout { Rect identity; std::array<Rect, 3> buttons; float scale = 1; int width = 0, height = 0; bool valid = false; };
// modal: a native dialog owns the screen, so ambient layers recede. hold: the intro waits on its first frame (the camera is
// still flying back from Character Selection).
struct Presentation { Layout layout; std::array<unsigned, 3> states{}; unsigned generation = 0; bool modal = false, hold = false; };
void BindFonts(ImFont* title, ImFont* controls);
bool Ready();
Layout CalculateLayout(int width, int height);
bool Prepare(const Layout& layout, const UIConfigProtocol::LobbyText& content);
void Render(const Presentation& presentation);
// True once the action strip of this ownership generation is visibly revealed by the intro.
bool ControlsRevealed(unsigned generation);
// Opaque veil over server wait and routing warm-up on first entry or relog from gameplay.
// Returns true when it draws. Fails open after a bounded time.
bool Veil(int width, int height, bool waiting, bool returningFromGameplay);
// Lobby-styled "Protected by Synaptix" seal for the Watermark mod; follows the intro whenever the lobby presents.
void RenderWatermark(int width, int height);
} }
