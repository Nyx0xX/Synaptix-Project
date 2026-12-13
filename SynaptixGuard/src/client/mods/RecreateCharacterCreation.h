#pragma once
#include "core/IClientMod.h"
namespace Mods {
// Character Creation (states 13, 16, 17) in the Ether of Heaven style. One slot-10 draw wrapper, shared by the Race, Attribute,
// Create and Rotate windows, draws only the native pieces that stay native (the race card, the class icons, the name edit box) on
// dark wells, and ImGui draws the restyled screen on the live native rectangles. Input stays fully native: no control moves and
// no hit test changes. A bounded probe log records each step.
class RecreateCharacterCreation final : public IClientMod {
public:
    static RecreateCharacterCreation& Get();
    const char* Name() const override;
    void Init() override;
    void Update(int state) override;
    void Render(int state) override;
    void SetEnabled(bool enabled) override;
    void Shutdown() override;
    static void DeviceReady(bool ready);
    static void ObserveEndScene(unsigned width, unsigned height);
    static void FinishFrame();
};
}
