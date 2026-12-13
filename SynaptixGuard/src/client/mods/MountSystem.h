#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include <windows.h>

namespace Mods {

class ModMountSystem : public IClientMod {
public:
    static ModMountSystem& Get();

    const char* Name() const override { return ModNames::MountSystem; }
    void Init() override;
    void Shutdown() override;

    ModMountSystem() = default;
    ~ModMountSystem() = default;

    // Legacy compatibility stubs
    void OnEquipWindowInit(void* pEquipWindow);
    void OnEquipWindowDestroy();
    void OnSlotDraw(void* pSlot, int a2);
    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    void OnServerEquipMount(unsigned char tableCode, int itemIndex, int visual);
    void OnServerUnequipMount();
};

} // namespace Mods
