#include "core/Globals.h"
#include "mods/RightClickBuff.h"
#include "core/Logger.h"
#include "core/SafeRead.h"
#include "protocol/Protocol.h"
#include <cstdio>

namespace Mods {

ModRightClickBuff& ModRightClickBuff::Get() {
    static ModRightClickBuff instance;
    return instance;
}

void ModRightClickBuff::Init() {
    m_bEnabled = true;
    m_lastSentCode = 0;
    m_lastSentTick = 0;
    // Core::Log("[RightClickBuff] Initialized.");
}

void ModRightClickBuff::Shutdown() {
    m_bEnabled = false;
}

void ModRightClickBuff::SendCancel(uint8_t contType, uint16_t effectCode, uint32_t rawCode) {
    void* pNetMgr = *(void**)0x027BB994;
    if (!pNetMgr || SafeRead::IsBad(pNetMgr, 8)) {
        return;
    }

    _effect_cancel_request_zocl req;
    req.byContType = contType;
    req.byReserved = 0;
    req.wEffectCode = effectCode;
    req.dwRawCode = rawCode;

    unsigned char hdr[2] = { 17, 110 };

    typedef int (__thiscall *tSendNetMessage)(void* pThis, int nChannel, unsigned char* pHdr2, char* pPayload, int nSize, int nUnused);
    tSendNetMessage fnSend = (tSendNetMessage)0x00553C40;
    fnSend(pNetMgr, 0, hdr, (char*)&req, sizeof(req), 0);
}

bool ModRightClickBuff::HitTestBuff(int mouseX, int mouseY, uint8_t& outCont, int& outRow, int& outCount, uint32_t& outRawCode, uint16_t& outEffectCode) {
    void* queue = *(void**)0x027BBA8C;
    if (!queue || SafeRead::IsBad(queue, 1024)) return false;

    typedef void* (__thiscall *tGetChild)(void* pBoard, short index);
    tGetChild fnGetChild = (tGetChild)0x005E6560;

    // Iterate cont types: c = 1 (helpful buffs only; debuffs c = 0 are ignored)
    for (int c = 1; c < 2; ++c) {
        void* board = (void*)((char*)queue + 332 + 128 * c);
        if (SafeRead::IsBad(board, 128)) continue;

        int x = (c == 0) ? *(int*)((char*)queue + 336) : *(int*)((char*)queue + 464);
        int y = (c == 0) ? *(int*)((char*)queue + 340) : *(int*)((char*)queue + 468);
        int childCount = *(int*)((char*)board + 96);

        if (childCount <= 0 || childCount > 16) continue;

        // Hit test with 2px margin of error
        if (mouseX >= x - 2 && mouseX <= x + 34 &&
            mouseY >= y - 2 && mouseY <= y + 32 * childCount + 2) {

            int relY = mouseY - y;
            if (relY < 0) relY = 0;
            int row = relY / 32;
            if (row >= childCount) row = childCount - 1;

            void* childCtrl = fnGetChild(board, (short)row);
            if (!childCtrl) {
                void* head = *(void**)((char*)board + 92);
                if (head && !SafeRead::IsBad(head, 12)) {
                    void* node = *(void**)head;
                    for (int r = 0; r < row && node != head && !SafeRead::IsBad(node, 12); ++r) {
                        node = *(void**)node;
                    }
                    if (node != head && !SafeRead::IsBad(node, 12)) {
                        childCtrl = *(void**)((char*)node + 8);
                    }
                }
            }

            if (!childCtrl || SafeRead::IsBad(childCtrl, 100)) continue;

            char* unit = (char*)childCtrl - 4;
            if (SafeRead::IsBad(unit, 100)) continue;

            outCont = (uint8_t)c;
            outRow = row;
            outCount = childCount;
            outRawCode = *(uint32_t*)(unit + 96);
            outEffectCode = (uint16_t)outRawCode;
            return true;
        }
    }
    return false;
}

bool ModRightClickBuff::HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (!IsEnabled()) return false;

    // 1. Intercept WM_RBUTTONDOWN on buff icons to prevent game camera rotation / mouse capture
    if (uMsg == WM_RBUTTONDOWN) {
        int mouseX = (int)(short)LOWORD(lParam);
        int mouseY = (int)(short)HIWORD(lParam);

        uint8_t cont = 0;
        int row = 0, count = 0;
        uint32_t rawCode = 0;
        uint16_t effectCode = 0;

        if (HitTestBuff(mouseX, mouseY, cont, row, count, rawCode, effectCode)) {
            m_bBuffRDown = true;
            return true; // Swallowed! Prevents game viewport from capturing right-drag
        }

        m_bBuffRDown = false;
        return false;
    }

    // 2. Intercept WM_RBUTTONUP to execute cancellation
    if (uMsg == WM_RBUTTONUP) {
        if (!m_bBuffRDown) {
            // Drag started in world (camera rotate) -> let native game handle button release
            return false;
        }
        m_bBuffRDown = false;

        // Ensure any residual mouse capture is released
        ReleaseCapture();

        int mouseX = (int)(short)LOWORD(lParam);
        int mouseY = (int)(short)HIWORD(lParam);

        uint8_t cont = 0;
        int row = 0, count = 0;
        uint32_t rawCode = 0;
        uint16_t effectCode = 0;

        if (HitTestBuff(mouseX, mouseY, cont, row, count, rawCode, effectCode)) {
            if (rawCode == 0 && effectCode == 0) return true;

            DWORD now = GetTickCount();
            if (effectCode == m_lastSentCode && (now - m_lastSentTick < 250)) {
                return true; // Consumed, prevent double-send
            }
            m_lastSentCode = effectCode;
            m_lastSentTick = now;

            SendCancel(cont, effectCode, rawCode);
            return true;
        }

        return true;
    }

    return false;
}

} // namespace Mods
