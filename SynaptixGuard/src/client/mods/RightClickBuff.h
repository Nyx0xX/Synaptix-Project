#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include <windows.h>
#include <cstdint>

namespace Mods {

class ModRightClickBuff : public IClientMod {
public:
    static ModRightClickBuff& Get();

    const char* Name() const override { return ModNames::RightClickBuff; }
    void Init() override;
    void Shutdown() override;
    bool CanDisable() const override { return true; }

    ModRightClickBuff() = default;
    ~ModRightClickBuff() = default;

    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

private:
    void SendCancel(uint8_t contType, uint16_t effectCode, uint32_t rawCode);
    bool HitTestBuff(int mouseX, int mouseY, uint8_t& outCont, int& outRow, int& outCount, uint32_t& outRawCode, uint16_t& outEffectCode);

    bool     m_bBuffRDown = false;
    uint16_t m_lastSentCode = 0;
    DWORD    m_lastSentTick = 0;
};

} // namespace Mods
