#pragma once
#include "core/IClientMod.h"
namespace Mods {
// Ether restyle of the HUD gauge window (level, HP, FP, SP, DP). Slice S1 of Recreate In-Game UI.
// Current build: spike. It patches the draw slot of the gauge window class, hides the native gauge art and draws a test panel in the
// native pass (a per-window ImGui draw list submitted from the draw call), so the user can check that the panel keeps the native order:
// cursor and tooltips above it, later windows over it, Alt+H hides it. A flag file `Synaptix\hud_gauges_native.flag` restores the
// native look without a rebuild.
class RecreateHudGauges final : public IClientMod {
public:
    static RecreateHudGauges& Get();
    const char* Name() const override;
    void Init() override;
    void Render(int state) override;
    void SetEnabled(bool enabled) override;
    void Shutdown() override;
};
}
