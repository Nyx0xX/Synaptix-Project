#pragma once
#include "core/IClientMod.h"
#include "protocol/ModNames.h"
#include "protocol/ItemLockProtocol.h"
#include <unordered_map>
#include <cstdint>

typedef struct HWND__* HWND;
typedef unsigned int UINT;
typedef unsigned int WPARAM;
typedef long LPARAM;
typedef unsigned long DWORD;

namespace Mods {

class ModItemLock : public IClientMod {
public:
    static ModItemLock& Get();

    const char* Name() const override { return ModNames::ItemLock; }
    void Init() override;
    void Shutdown() override;
    bool CanDisable() const override { return true; }

    ModItemLock() = default;
    ~ModItemLock() = default;

    bool HandleWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    void OnPacket(unsigned short opcode, const char* data, int size) override;

    // Queries
    bool IsSlotLocked(uint8_t storageType, uint8_t slotIndex) const;
    bool IsSlotUnlocking(uint8_t storageType, uint8_t slotIndex, uint32_t& outRemainSec) const;
    bool IsSerialLocked(uint32_t serial) const;
    bool IsSerialUnlocking(uint32_t serial, uint32_t& outRemainSec) const;
    bool ResolveOwnedCItemLock(const void* pCItem, bool& outIsUnlocking, bool& outIsLocked,
                               uint32_t* pOutRemainSec = nullptr,
                               uint8_t* pOutStorage = nullptr,
                               uint8_t* pOutSlot = nullptr,
                               uint32_t* pOutSerial = nullptr) const;
    bool ResolveSlotState(uint8_t storageType, uint8_t uiSlot, uint32_t itemSerial,
                          uint8_t& outCanonicalSlot, bool& outIsUnlocking, bool& outIsLocked,
                          uint32_t* pOutRemainSec = nullptr) const;

    // Server state & error notification handlers
    void HandleStateNotify(const char* payload, int size);
    void HandleErrorNotify(const char* payload, int size);

    // Prompt native CGUIMessagebox confirmation dialog
    void PromptLockDialog(uint8_t storageType, uint8_t slotIndex, uint32_t itemSerial,
                          bool isCurrentlyLocked, bool isCurrentlyUnlocking = false);

    // Send action request packet to server over custom channel
    void SendAction(ItemLockProtocol::SubOpcode subOp, uint8_t storageType, uint8_t slotIndex, uint32_t serial);

    // Explicitly query lock state from server (e.g. on login/map change)
    void QueryServerState();
    void RequestExpirySyncIfDue();
    void ClearAllLocks();

    // Shared with ModMountSystem (0x00476900 equip hook & Slot 15 post-restore sync)
    bool HandleEquipCtrlClick(void* pInvenBoard, uint8_t bag, uint8_t slot);
    void SyncMountSlotLock();

    // Called when user confirms dialog with [OK]
    void OnDialogConfirm();
    // Called when user cancels dialog with [Cancel] or ESC
    void OnDialogCancel();
    // Reset transient dialog/input flags (e.g. on map change / teardown)
    void ResetTransientUiState();

private:
    struct SlotLockInfo {
        uint8_t  lockState;     // 1 = Locked, 2 = Unlocking
        uint32_t remainingSec;
        DWORD    receivedTick;
        uint32_t itemSerial = ItemLockProtocol::InvalidSerial;
    };

    // Key: (storageType << 8) | slotIndex
    std::unordered_map<uint16_t, SlotLockInfo> m_locks;
    // Key: itemSerial
    std::unordered_map<uint32_t, SlotLockInfo> m_serialLocks;

    // Target for pending confirmation dialog
    uint8_t  m_pendingStorage     = 0;
    uint8_t  m_pendingSlot        = 0;
    uint32_t m_pendingSerial      = ItemLockProtocol::InvalidSerial;
    bool     m_pendingIsLocked    = false;
    bool     m_pendingIsUnlocking = false;
    bool     m_dialogActive       = false;
    DWORD    m_lastExpiryQueryTick = 0;

    // Equipment window mouse tracking
    bool     m_bEquipRDown        = false;
    uint8_t  m_equipRDownSlot     = 0xFF;
};

} // namespace Mods
