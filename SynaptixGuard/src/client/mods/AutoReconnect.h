#pragma once
// Client-side AutoReconnect mod (Mods::AutoReconnect : IClientMod).
// Intercepts only explicitly configured IPv4 ZoneServer endpoints via Hooks::WinsockBridge into a
// private exclusive loopback bridge, establishing a pinned Schannel TLS 1.2+ transport to the server.
// Renders the Severed Signal recovery overlay 100% through ImDrawList + EtherKit.h inside
// ModRegistry::RenderAll (zero custom D3D9 render targets, zero UserCallbacks, zero WIC/PNG deps ->
// 100% compatible with RenderBridgeImGuiDrawDataFast on both native D3D9 and D3D11 bridge).

#include "core/IClientMod.h"
#include <atomic>
#include <cstdint>

typedef struct HWND__* HWND;
typedef unsigned int UINT;
typedef unsigned int WPARAM;
typedef long LPARAM;

namespace Mods {

class AutoReconnect : public IClientMod {
public:
    static AutoReconnect& Get();

    const char* Name() const override { return "AutoReconnect"; }
    void Init() override;
    void Update(int gameState) override;
    void Render(int gameState) override;
    void Shutdown() override;

    // Live stream interception hooks cannot be safely toggled off once active.
    bool CanDisable() const override { return !m_active.load(std::memory_order_acquire); }

    // Called from Hooks::Input::hkWndProc (returns true to consume gameplay input while gated).
    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    // Signal-only cancellation safe under DLL_PROCESS_DETACH.
    void SignalShutdown();

    bool IsInputBlocked() const { return m_inputBlocked.load(std::memory_order_acquire); }

private:
    AutoReconnect() = default;
    ~AutoReconnect() override = default;

    std::atomic<bool> m_active{false};
    std::atomic<bool> m_inputBlocked{false};
    std::atomic<bool> m_userExitRequested{false};
    bool m_reducedMotion = false;
    bool m_wasInGame = false;
    bool m_sentCancelMode = false;
    float m_readyFadeAlpha = 0.0f;
    uint64_t m_lastRenderMs = 0;
#ifdef SYNAPTIX_AUTORECONNECT_TEST
    bool m_showTestPanel = false;
#endif
};

} // namespace Mods
