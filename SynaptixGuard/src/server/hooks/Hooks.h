#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#ifdef _MSC_VER
#include <intrin.h>
#endif

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace Synaptix {

struct PlayerMountData {
  bool hasMount = false;
  bool isRiding = false;
  void *pMountContSF = nullptr;
  float appliedBoosterSpeed = 0.0f;
  unsigned char tableCode = 0;
  unsigned short itemIndex = 0;
  unsigned short wSerial = 0;
  char itemData[50] = {0};
};

template <size_t MaxPlayers = 2532>
class FlatMountTable {
public:
  static constexpr size_t kMaxPlayers = MaxPlayers;
  static constexpr size_t kBitsetWords = (MaxPlayers + 63) / 64;

  static bool TryGetSlot(const void *player, uintptr_t playerArrayBase,
                         size_t stride, size_t &outSlot) {
    if (!player || playerArrayBase == 0 || stride == 0) {
      return false;
    }
    uintptr_t ptr = reinterpret_cast<uintptr_t>(player);
    if (ptr < playerArrayBase) {
      return false;
    }
    uintptr_t diff = ptr - playerArrayBase;
    if ((diff % stride) != 0) {
      return false;
    }
    size_t idx = static_cast<size_t>(diff / stride);
    if (idx >= MaxPlayers) {
      return false;
    }
    outSlot = idx;
    return true;
  }

  bool HasActive(size_t slot) const {
    if (slot >= MaxPlayers) {
      return false;
    }
    return (activeBits_[slot >> 6] & (uint64_t{1} << (slot & 63))) != 0;
  }

  PlayerMountData *FindActive(size_t slot) {
    if (!HasActive(slot)) {
      return nullptr;
    }
    return &slots_[slot];
  }

  const PlayerMountData *FindActive(size_t slot) const {
    if (!HasActive(slot)) {
      return nullptr;
    }
    return &slots_[slot];
  }

  PlayerMountData &GetOrActivate(size_t slot) {
    activeBits_[slot >> 6] |= (uint64_t{1} << (slot & 63));
    return slots_[slot];
  }

  void ClearSlot(size_t slot) {
    if (slot >= MaxPlayers) {
      return;
    }
    slots_[slot] = PlayerMountData{};
    activeBits_[slot >> 6] &= ~(uint64_t{1} << (slot & 63));
  }

  void ClearAll() {
    for (size_t w = 0; w < kBitsetWords; ++w) {
      uint64_t bits = activeBits_[w];
      while (bits != 0) {
        unsigned long bit = 0;
#ifdef _MSC_VER
        _BitScanForward64(&bit, bits);
#else
        bit = static_cast<unsigned long>(__builtin_ctzll(bits));
#endif
        size_t slot = (w << 6) + static_cast<size_t>(bit);
        if (slot < MaxPlayers) {
          slots_[slot] = PlayerMountData{};
        }
        bits &= (bits - 1);
      }
      activeBits_[w] = 0;
    }
  }

  size_t ActiveCount() const {
    size_t total = 0;
    for (size_t w = 0; w < kBitsetWords; ++w) {
      uint64_t bits = activeBits_[w];
      while (bits != 0) {
        ++total;
        bits &= (bits - 1);
      }
    }
    return total;
  }

  template <typename Fn>
  void ForEachActive(Fn &&fn) {
    for (size_t w = 0; w < kBitsetWords; ++w) {
      uint64_t bits = activeBits_[w];
      while (bits != 0) {
        unsigned long bit = 0;
#ifdef _MSC_VER
        _BitScanForward64(&bit, bits);
#else
        bit = static_cast<unsigned long>(__builtin_ctzll(bits));
#endif
        size_t slot = (w << 6) + static_cast<size_t>(bit);
        if (slot < MaxPlayers) {
          fn(slot, slots_[slot]);
        }
        bits &= (bits - 1);
      }
    }
  }

private:
  std::array<PlayerMountData, MaxPlayers> slots_{};
  std::array<uint64_t, kBitsetWords> activeBits_{};
};

} // namespace Synaptix

class SynaptixHooks {
public:
  static void Install();
  static void Register(lua_State *L);

  // ---------------------------------------------------------
  // Core Management
  // ---------------------------------------------------------
  static void SetCheatTableContext(void *pkData);
  static void *GetCheatTableContext();

  // Lua API
  static int Lua_SetFontOverride(lua_State *L);
  static int Lua_AddNativeGMCommand(lua_State *L);
  static int Lua_ExecuteNative(lua_State *L);
  static int Lua_ContEffectAsyncLoad(lua_State *L);
  static int Lua_ContEffectAsyncSave(lua_State *L);
  static void DiscoverNationContext();

  // Cached Hot-Path Rates & Async ContEffect Tick Drain
  static void RefreshCachedRates();
  static void ProcessAsyncContEffects();

  // Universal Bridge (Native -> Synaptix -> Lua)
  static __int64 __fastcall NativeGMCommandBridge(void *pPlayer);

  // Internal Helper
  static void ProcessQueuedCommands();
};
