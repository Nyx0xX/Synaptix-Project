#pragma once
#include "core/Core.h"
#include <cstddef>
#include <cstdint>
#include <windows.h>

struct lua_State;

namespace Mods {
namespace ItemLock {

enum class AsyncOpKind : uint8_t {
  SaveLock = 0,
  RemoveLockByKey = 1,
  RemoveExpiredUnlock = 2,
};

struct AsyncLockRecord {
  uint8_t storageType = 0;
  uint8_t slotIndex = 0;
  uint64_t itemKey = 0;
  uint16_t liveSerial = 0xFFFF;
  uint8_t lockState = 0;
  int64_t unlockEpoch = 0;
};

struct AsyncDbResult {
  AsyncOpKind op = AsyncOpKind::SaveLock;
  unsigned int clientIndex = 0;
  uint32_t charSerial = 0;
  bool dbOk = false;
  bool isNewInsert = false;
  AsyncLockRecord record{};
  int64_t nowUtc = 0;
};

using AsyncResultQueue = Synaptix::BoundedMpscQueue<AsyncDbResult, 4096>;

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
