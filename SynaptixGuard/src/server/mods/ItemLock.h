#pragma once
#include <stdint.h>
#include <cstddef>
#include <windows.h>

struct lua_State;

namespace Mods {
namespace ItemLock {

void Install();
int Lua_ApplyItemLockPolicy(lua_State* L);

// Packet interception hook called from ClientLineAnalysis
// Returns true if packet was handled or blocked, false to pass through to native engine
bool OnClientPacket(unsigned int n, const void* pMsgHeader, void* pMsg);

// Queries for transaction validation
bool IsItemLocked(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex);
bool IsSerialLocked(uint32_t charSerial, uint32_t serial);
bool IsItemUnlocking(uint32_t charSerial, uint8_t storageType, uint8_t slotIndex, uint32_t& outRemainSec);

// Policy & transition helpers (called from ZoneServer hooks)
bool IsEnabled();
bool IsEquipToggleAllowed();
bool CheckEquipBagItemAllowed(void* pPlayer, uint16_t bagSerial, bool isMount = false);
bool CheckEmbellishItemAllowed(void* pPlayer, uint16_t bagSerial, uint16_t changeSerial);
bool CheckOffPartItemAllowed(void* pPlayer, uint8_t storageCode, uint16_t itemSerial);
void ReconcilePlayerLocks(void* pPlayer, bool notifyClient = true);
void OnMainLoopTick();

// Lifecycle hooks
void OnPlayerEnterWorld(unsigned int clientIndex, uint32_t charSerial);
void OnPlayerLeaveWorld(unsigned int clientIndex, uint32_t charSerial);
void OnPlayerNetClose(void* pPlayer);

} // namespace ItemLock
} // namespace Mods
