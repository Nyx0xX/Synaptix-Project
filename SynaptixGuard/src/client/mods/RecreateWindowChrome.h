#pragma once
#include "core/IClientMod.h"
#include <windows.h>
namespace Mods {
// Ether window chrome for the player-opened windows (Skill, Force, Journal, Mailbox, Buddy, Options, Macro). Slice S5 of Recreate In-Game UI.
// Current build: spike S5a. It patches slot 10 of each window class, keeps the native draw, and after it overlays the live window rectangle and
// numbered outlines of the native children; the first frames of each open are written to Synaptix\RecreateWindowChrome-probe.log (child list with
// rectangle, visibility, texture ids and colour). A flag file `Synaptix\window_chrome_native.flag` turns the overlay off without a rebuild.
class RecreateWindowChrome final : public IClientMod {
public:
    static RecreateWindowChrome& Get();
    const char* Name() const override;
    void Init() override;
    void Render(int state) override;
    bool HandleWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    void SetEnabled(bool enabled) override;
    void Shutdown() override;
};
}
