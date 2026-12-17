#pragma once
// ============================================================================
// SYNAPTIX CLIENT MOD: NPC BUFFER
// ============================================================================
// Registers Hooks::NpcButtonHook ID 156, renders the Ether of Heaven ImGui
// window (UI::NpcBufferWindow), sends authenticated native [17, 115] requests,
// and consumes native [17, 116] catalog/result replies.

#include "core/IClientMod.h"
#include "protocol/NpcBufferProtocol.h"
#include "ui/NpcBufferWindow.h"
#include <cstdint>
#include <string>
#include <windows.h>

namespace Mods {

class NpcBuffer : public IClientMod {
public:
    static NpcBuffer& Get();

    const char* Name() const override { return "NpcBuffer"; }
    void Init() override;
    void Render(int gameState) override;
    void Shutdown() override;
    bool CanDisable() const override { return true; }
    void SetEnabled(bool enabled) override;

    // Open UI from NpcButtonHook ID 156 or test command.
    bool OpenFromNpc(uint32_t npcSerial, uint16_t npcIndex = NpcBufferProtocol::UnknownNpcIndex);
    bool OpenSlashTest();
    void Close();
    bool IsWindowOpen() const { return m_state.open; }

    // Wire hooks (called from ItemLock.cpp Detour_sub_553FA0 & Detour_SendNetMessage).
    // Returns true when packet was consumed and must be swallowed.
    bool OnIncomingPacket(uint8_t type0, uint8_t type1, const char* payload, int payloadSize);
    bool OnOutgoingPacket(int channel, const unsigned char* hdr2, const char* payload, int size);

    // Input hook (called from Hooks::Input::hkWndProc). Closes window on VK_ESCAPE.
    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    // Pure helpers (unit-testable without live game process).
    static bool IsSlashBufferCommand(const char* chatText);
    static std::string SanitizeNativeDescription(const char* raw);
    static std::string ResolveNativeBuffDescription(uint8_t effectCode, uint16_t effectIndex);

private:
    NpcBuffer() = default;
    ~NpcBuffer() = default;

    void RegisterButtonHandler();
    void UnregisterButtonHandler();
    void SendRequest(NpcBufferProtocol::Op op, uint16_t buffKey, uint8_t level);
    void HandleCatalogReply(const NpcBufferProtocol::ReplyHeader& hdr,
                            const NpcBufferProtocol::CatalogEntry* entries);
    void HandleBuyReply(const NpcBufferProtocol::ReplyHeader& hdr);
    void SetNotice(UI::NpcBufferWindow::NoticeTone tone, const char* msg, float durationSec = 4.0f);
    static uint8_t ReadLocalPlayerRace();
    static void PrintSystemNotice(const char* msg);

    UI::NpcBufferWindow::State m_state{};
    uint16_t                   m_npcIndex = NpcBufferProtocol::UnknownNpcIndex;
    bool                       m_registered = false;
    bool                       m_swallowNextEscUp = false;
    uint64_t                   m_lastFrameMs = 0;
};

} // namespace Mods
