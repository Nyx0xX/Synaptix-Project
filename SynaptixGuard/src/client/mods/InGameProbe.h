#pragma once
#include "core/IClientMod.h"
namespace Mods {
// Passive probe for the in-game UI (state 20). It draws nothing, patches nothing and changes no input: it reads the native windows and
// writes a bounded probe log (Synaptix\InGameProbe-probe.log, only while logging is on) that the Recreate In-Game UI subfolders design
// from. Per frame it follows the embedded windows of CGP_MainGame (identity, rectangle, visibility), the item tooltip window and the
// native cursor, and samples the gauge window for value fields.
class InGameProbe final : public IClientMod {
public:
    static InGameProbe& Get();
    const char* Name() const override;
    void Init() override;
    void Update(int state) override;
    void Render(int state) override;
    void Shutdown() override;
};
}
