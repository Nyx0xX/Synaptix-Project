#pragma once
// ============================================================================
// SYNAPTIX CLIENT MOD: ITEM COLLECTION
// ============================================================================
// Registers Hooks::NpcButtonHook::ButtonIdItemCollection (158), renders the
// Ether of Heaven ImGui window (UI::ItemCollectionWindow), scans local player
// inventory safely via SafeRead::IsBad, handles native game-socket [85, 18]
// packets and TCP 10005 catalog sync (opcode 1301), and exposes Wave-2 hook
// entrypoints (HandleWndProc, HandleChatCommand, OnPacket, OnCatalogPayload).
//
// ZERO MinHook hooks installed by this module.

#include "core/Globals.h"
#include "core/IClientMod.h"
#include "catalog/ItemCollectionCatalog.h"
#include "protocol/ItemCollectionProtocol.h"
#include "ui/ItemCollectionWindow.h"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Mods {

class ModItemCollection : public IClientMod {
public:
    static ModItemCollection& Get();

    const char* Name() const override { return "ItemCollection"; }

    void Init() override;
    void Update(int gameState) override;
    void Render(int gameState) override;
    void OnPacket(unsigned short opcode, const char* data, int size) override;
    void Shutdown() override;

    bool CanDisable() const override { return true; }
    void SetEnabled(bool enabled) override;

    // Wired into Hooks::Input::hkWndProc in Wave 2 (Ctrl+J toggle + ESC close).
    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    // Wired into client-integrator's shared chat-command hook (/collection, /col).
    bool HandleChatCommand(const char* line);

    // Wired into ModSyncClient TCP 10005 Opcode 1301 (TcpOpcodeCatalogReply).
    // Thread-safe: may be called from the ModSyncClient background thread.
    void OnCatalogPayload(const char* data, int size);

    // Window controls
    void Open();
    void Close();
    void Toggle();
    bool IsWindowOpen() const { return m_state.open; }
    bool IsConfirmModalOpen() const { return m_state.open && m_state.confirmModal.active; }
    bool IsDragActive() const { return m_state.open && m_state.drag.active; }

    // Session lifecycle helpers (callable from packet router or Update)
    void OnWorldEntered();
    void ResetSessionState();
    void RequestSync();
    void ScanLocalBags(bool forceBumpGen = false);
    void PollNativeDragPayload();

    uint32_t GetCatalogCrc32() const;
    const UI::ItemCollectionWindow::State& GetState() const { return m_state; }

    // Pure helpers (unit-testable without live game process)
    static bool IsCollectionChatCommand(const char* line);
    static uint8_t ClientKindToServerTable(uint8_t clientKind);
    static uint8_t ServerTableToClientKind(uint8_t serverTable);

private:
    ModItemCollection() = default;
    ~ModItemCollection() override = default;

    void RefreshNpcButtonRegistration();
    void UnregisterNpcButton();
    void LoadLocalFallbackCatalog();
    void ApplyPendingCatalogIfAny();
    void PopulateGradePalette();

    void SendRegisterRequest(uint16_t collectionIdx, uint8_t slotIdx,
                             uint8_t bagSlot, uint16_t itemSerial);

    void HandleFullSyncChunk(const char* data, int size);
    void HandleRegisterResult(const char* data, int size);
    void HandleStatsSnapshot(const char* data, int size);
    void HandleExpiryNotify(const char* data, int size);
    void HandleConfigPolicy(const char* data, int size);

    void SetNotice(UI::ItemCollectionWindow::NoticeTone tone, const char* msg, float durationSec = 4.5f);
    bool HandleDragDropRelease(float cursorX, float cursorY);
    void OpenConfirmModalFromDrag(const UI::ItemCollectionWindow::SlotDropTarget& target,
                                  const UI::ItemCollectionWindow::NativeDragSnapshot& drag);

    ::ItemCollection::Catalog        m_catalog{};
    UI::ItemCollectionWindow::State  m_state{};

    std::mutex           m_pendingCatalogMutex;
    std::vector<uint8_t> m_pendingCatalogPayload;
    bool                 m_hasPendingCatalog = false;

    std::atomic<bool> m_swallowNextJChar{false};
    std::atomic<bool> m_swallowNextJKeyUp{false};
    std::atomic<bool> m_swallowNextEscKeyUp{false};
    std::atomic<uint32_t> m_cachedCatalogCrc{0};

    bool     m_npcButtonRegistered = false;
    bool     m_syncRequested       = false;
    int      m_lastGameState       = 0;
    uint32_t m_serverSyncBaseUtc   = 0;
    uint64_t m_serverSyncBaseMs    = 0;
    uint64_t m_lastBagScanMs       = 0;
    uint64_t m_lastFrameMs         = 0;
};

using ItemCollection = ModItemCollection;

} // namespace Mods
