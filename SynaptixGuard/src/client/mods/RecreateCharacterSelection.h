#pragma once
#include "core/IClientMod.h"
namespace Mods {
// Character Selection (state 12) in the Ether of Heaven style. The slot-10 draw wrapper hides the two native panels for the
// duration of the window's draw and ImGui draws the restyled screen in their place: the identity card, header and slot rail,
// and the action row. Once the panels rest, the six native controls move to the custom rectangles (the bottom panel's hit test
// is widened to cover them) and keep owning input behind a press lease; they go back to their native rectangles when the screen
// is left. End and Esc return to the Lobby with the reverse camera flight instead of opening the exit confirmation. A bounded
// probe log records each step.
class RecreateCharacterSelection final : public IClientMod {
public:
    static RecreateCharacterSelection& Get();
    const char* Name() const override;
    void Init() override;
    void Update(int state) override;
    void Render(int state) override;
    void SetEnabled(bool enabled) override;
    void Shutdown() override;
    static void InvalidateInput();
    static void InvalidateLayout();
    static void DeviceReady(bool ready);
    static void ObserveEndScene(unsigned width, unsigned height);
    static void FinishFrame();
    // True while the return flight to the Lobby plays; the Lobby holds its intro until it ends. Bounded to 5 s.
    static bool IsReturning();
};
}
