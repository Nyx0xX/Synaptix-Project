#include "mods/Watermark.h"
#include "mods/GameCredits.h"
#include "core/Globals.h"
#include "ui/RecreateLobby.h"
#include "imgui.h"

namespace Mods {
namespace Watermark {

void Render() {
  // Never render the lobby seal on top of the fullscreen Credits roll
  if (Mods::GameCredits::IsOpen())
    return;

  // Lobby-styled seal, right-aligned with the action row; it follows the
  // Recreate Lobby intro when that owns the screen.
  const ImGuiIO &io = ImGui::GetIO();
  UI::RecreateLobby::RenderWatermark(static_cast<int>(io.DisplaySize.x),
                                     static_cast<int>(io.DisplaySize.y));
}

} // namespace Watermark
} // namespace Mods
