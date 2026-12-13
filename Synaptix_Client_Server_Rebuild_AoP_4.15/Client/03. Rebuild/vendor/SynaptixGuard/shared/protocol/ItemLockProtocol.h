#pragma once
#include <cstdint>

namespace ItemLockProtocol {

// Game Channel Packet: [85, 17] = 0x1155
// Under <= 100 threshold (0x64) so native sub_897B40 routes it to sub_553FA0
constexpr uint8_t PacketType0 = 85;
constexpr uint8_t PacketType1 = 17;
constexpr uint16_t MessageType = static_cast<uint16_t>((static_cast<uint16_t>(PacketType1) << 8) | PacketType0);

enum class SubOpcode : uint8_t {
    C2S_LockReq          = 1,
    C2S_UnlockReq        = 2,
    C2S_CancelUnlockReq  = 3,
    S2C_StateNotify      = 4,
    S2C_ErrorNotify      = 5,
    C2S_QueryStateReq    = 6
};

enum class StorageType : uint8_t {
    Inventory = 0, // Bag (slots 0..99)
    Equipment = 1, // Equip (0..7), UI Embellish (8..14), UI Mount (15)
    Embellish = 2  // Embellish internal/DB storage (0..6)
};

enum class LockState : uint8_t {
    Unlocked  = 0,
    Locked    = 1,
    Unlocking = 2
};

// Runtime m_wSerial values 0..0xFFFE are all valid RF item serials (0xFFFF is empty).
static constexpr uint32_t InvalidSerial = 0xFFFFFFFFu;

inline bool IsValidItemSerial(uint32_t serial) {
    return serial != InvalidSerial && serial != 0xFFFFu;
}

// Client CEquipBoard UI slots 0..7 vs ZoneServer CPlayerDB::m_dbEquip[0..7] order:
//   UI 0=Helm   -> Srv 4 | UI 1=Upper  -> Srv 0 | UI 2=Lower  -> Srv 1 | UI 3=Weapon -> Srv 6
//   UI 4=Shoe   -> Srv 3 | UI 5=Cloak  -> Srv 7 | UI 6=Shield -> Srv 5 | UI 7=Gloves -> Srv 2
static constexpr uint8_t ClientEquipToServerSlot[8] = { 4, 0, 1, 6, 3, 7, 5, 2 };
static constexpr uint8_t ServerEquipToClientSlot[8] = { 1, 2, 7, 4, 0, 6, 3, 5 };

inline uint8_t MapClientEquipToServerSlot(uint8_t uiSlot) {
    return (uiSlot < 8) ? ClientEquipToServerSlot[uiSlot] : uiSlot;
}

inline uint8_t MapServerEquipToClientSlot(uint8_t serverSlot) {
    return (serverSlot < 8) ? ServerEquipToClientSlot[serverSlot] : serverSlot;
}

#pragma pack(push, 1)

// C2S Request (Lock, Unlock, or Cancel Unlock)
struct ActionRequest {
    uint8_t  subOpcode;      // SubOpcode (1=Lock, 2=Unlock, 3=CancelUnlock)
    uint8_t  storageType;    // StorageType (0=Inventory, 1=Equipment)
    uint8_t  slotIndex;      // 0..99 for Bag, 0..7 for Equipment
    uint32_t itemSerial;     // Client runtime item serial
};
static_assert(sizeof(ActionRequest) == 7, "ActionRequest wire size must be exactly 7 bytes");

// Single Slot Lock Record
struct LockEntry {
    uint8_t  storageType;    // 0=Inventory, 1=Equipment
    uint8_t  slotIndex;      // Slot index
    uint8_t  lockState;      // 1=Locked, 2=Unlocking
    uint32_t remainingSec;   // Remaining seconds until unlocked (0 if locked)
    uint32_t itemSerial;     // Client runtime item serial / instance key
};
static_assert(sizeof(LockEntry) == 11, "LockEntry wire size must be exactly 11 bytes");

// S2C Full State Notify Payload (Header + entries array)
struct StateNotifyHeader {
    uint8_t  subOpcode;      // SubOpcode::S2C_StateNotify (4)
    uint16_t entryCount;     // Number of active lock entries following
};
static_assert(sizeof(StateNotifyHeader) == 3, "StateNotifyHeader wire size must be exactly 3 bytes");

// S2C Error Notification Payload
struct ErrorNotify {
    uint8_t  subOpcode;      // SubOpcode::S2C_ErrorNotify (5)
    uint32_t stringId;       // NDLanguage string ID (4376, 4380, 4381, 4382, 5012, 5683)
};
static_assert(sizeof(ErrorNotify) == 5, "ErrorNotify wire size must be exactly 5 bytes");

#pragma pack(pop)

} // namespace ItemLockProtocol

