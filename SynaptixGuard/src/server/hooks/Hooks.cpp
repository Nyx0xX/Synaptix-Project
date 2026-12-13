#include "hooks/Hooks.h"
#include "MinHook.h"
#include "mods/AutoLoot.h"
#include "mods/ContEffect.h"
#include "mods/ItemLock.h"
#include "mods/MountSystem.h"
#include "protocol/MountSystemProtocol.h"
#include "addresses/RVA.h"
#include "lua/Animus.h"
#include "core/Context.h"
#include "core/Core.h"
#include "core/Globals.h" // MUST BE FIRST
#include "lua/LuaManager.h"     // [NEW] Required for OnCommand
#include "net/Network.h"
#include "lua/Player.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <list>
#include <mutex>
#include <sql.h>
#include <sqlext.h>
#include <sstream>
#include <vector>

// Forward declarations for Lua cache vectors (defined in
// SynaptixControlPlane.cpp)
namespace Synaptix {
extern std::vector<char> g_CreditsCache;
extern std::vector<char> g_StringOverridesCache;
} // namespace Synaptix
#include <psapi.h>
#include <string>
#pragma comment(lib, "psapi.lib")

// =============================================================
// FONT OVERRIDE (Lua Configurable)
// =============================================================
char g_FontOverride[64] = ""; // Empty = no override

// Globals from SynaptixPlayer (Lua State)
extern lua_State *L_Main;

// Native GM Command Global State
char g_LastGMCommand[128] = ""; // Synchronous tracking for Bridge
char g_ActiveAlias[256] = "";   // Tracking for Notice Translation
void *g_pkCheatData = nullptr;
// Global State
void *g_pNationFactory = nullptr;
std::recursive_mutex g_LuaMutex;
std::vector<void *> g_vecCheatDataContexts;

struct NativeGMCommand {
  std::string name;
  uintptr_t rva;
  int useDeg;
  int mgrDeg;
};
std::vector<NativeGMCommand> g_QueuedGMCommands;
std::list<std::string> g_PersistentGMStrings;

namespace {
enum class CachedRateKind : uint8_t { Exp = 0, Animus, Mastery, DieLoss };

struct RateValuesSnapshot {
  double exp = 1.0;
  double animus = 1.0;
  double mastery = 1.0;
  double dieLoss = 1.0;
};

struct RateBracketSnapshot {
  int maxLevel = 0;
  RateValuesSnapshot normal{};
  RateValuesSnapshot premium{};
};

constexpr size_t kMaxRateBrackets = 16;
struct ServerRatesSnapshot {
  size_t bracketCount = 0;
  RateBracketSnapshot brackets[kMaxRateBrackets]{};
  RateValuesSnapshot defaults{};
};

ServerRatesSnapshot g_RateSnapshots[2]{};
std::atomic<int> g_ActiveRateSlot{-1};
std::atomic<bool> g_UseDynamicLuaRates{false};

void ReadRateValuesFromLua(lua_State *L, RateValuesSnapshot &out) {
  auto readField = [&](const char *name, double fallback) -> double {
    lua_getfield(L, -1, name);
    double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : fallback;
    lua_pop(L, 1);
    return v;
  };
  out.exp = readField("Exp", 1.0);
  out.animus = readField("Animus", 1.0);
  out.mastery = readField("Mastery", 1.0);
  out.dieLoss = readField("DieLoss", 1.0);
}

int SafeGetAnimusLevel(void *pAnimus, uintptr_t base) {
  if (!pAnimus)
    return 0;
  typedef int(__fastcall *tGetAnimusLevel)(void *);
  auto fn = reinterpret_cast<tGetAnimusLevel>(base + RVA::GetAnimusLevel);
  if (!fn)
    return 0;
  __try {
    return fn(pAnimus);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
}

double EvaluateCachedRate(void *pPlayer, CachedRateKind kind,
                          void *pAnimusOverride = nullptr) {
  int slot = g_ActiveRateSlot.load(std::memory_order_acquire);
  if (slot < 0 || slot > 1 || !pPlayer)
    return 1.0;

  const ServerRatesSnapshot &snap = g_RateSnapshots[slot];
  uintptr_t base = SynaptixCore::GetExeBase();

  int level = 1;
  __try {
    level = static_cast<int>(
        *reinterpret_cast<const unsigned char *>(
            reinterpret_cast<uintptr_t>(pPlayer) + 0x7B8));
    if (kind == CachedRateKind::Animus) {
      void *pAnimus = pAnimusOverride
                          ? pAnimusOverride
                          : *reinterpret_cast<void *const *>(
                                reinterpret_cast<uintptr_t>(pPlayer) +
                                Offset::AnimusPtr);
      int animusLv = SafeGetAnimusLevel(pAnimus, base);
      if (animusLv > 0)
        level = animusLv;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    level = 1;
  }
  if (level <= 0)
    level = 1;

  bool isPremium = false;
  typedef bool(__fastcall *tIsPremium)(void *);
  auto fnIsPremium = reinterpret_cast<tIsPremium>(base + RVA::IsPremium);
  if (fnIsPremium) {
    __try {
      isPremium = fnIsPremium(pPlayer);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      isPremium = false;
    }
  }

  const RateValuesSnapshot *selected = &snap.defaults;
  for (size_t i = 0; i < snap.bracketCount; ++i) {
    if (level <= snap.brackets[i].maxLevel) {
      selected = isPremium ? &snap.brackets[i].premium
                           : &snap.brackets[i].normal;
      break;
    }
  }

  switch (kind) {
  case CachedRateKind::Exp:
    return selected->exp;
  case CachedRateKind::Animus:
    return selected->animus;
  case CachedRateKind::Mastery:
    return selected->mastery;
  case CachedRateKind::DieLoss:
    return selected->dieLoss;
  }
  return 1.0;
}

bool ContainsCaseInsensitive(const char *haystack, const char *needle) {
  if (!haystack || !needle || !*needle)
    return false;
  size_t nlen = strlen(needle);
  for (const char *p = haystack; *p; ++p) {
    if (_strnicmp(p, needle, nlen) == 0)
      return true;
  }
  return false;
}
} // namespace

void SynaptixHooks::RefreshCachedRates() {
  if (!L_Main)
    return;
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  int top = lua_gettop(L_Main);

  bool dynamicCallback = false;
  lua_getglobal(L_Main, "GetServerRate");
  if (lua_isfunction(L_Main, -1)) {
    lua_Debug ar{};
    lua_pushvalue(L_Main, -1);
    if (lua_getinfo(L_Main, ">S", &ar) != 0) {
      const char *src = ar.source ? ar.source : "";
      if (!ContainsCaseInsensitive(src, "System_Logic_ServerRates.lua")) {
        dynamicCallback = true;
      }
    }
  }
  lua_pop(L_Main, 1);
  g_UseDynamicLuaRates.store(dynamicCallback, std::memory_order_release);

  int cur = g_ActiveRateSlot.load(std::memory_order_relaxed);
  int next = (cur == 0) ? 1 : 0;
  ServerRatesSnapshot &dst = g_RateSnapshots[next];
  dst = ServerRatesSnapshot{};

  lua_getglobal(L_Main, "ServerRates");
  if (lua_istable(L_Main, -1)) {
    int n = static_cast<int>(lua_objlen(L_Main, -1));
    if (n > static_cast<int>(kMaxRateBrackets))
      n = static_cast<int>(kMaxRateBrackets);
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L_Main, -1, i);
      if (lua_istable(L_Main, -1)) {
        RateBracketSnapshot b{};
        lua_getfield(L_Main, -1, "MaxLevel");
        if (lua_isnumber(L_Main, -1))
          b.maxLevel = static_cast<int>(lua_tonumber(L_Main, -1));
        lua_pop(L_Main, 1);

        lua_getfield(L_Main, -1, "Normal");
        if (lua_istable(L_Main, -1))
          ReadRateValuesFromLua(L_Main, b.normal);
        lua_pop(L_Main, 1);

        lua_getfield(L_Main, -1, "Premium");
        if (lua_istable(L_Main, -1))
          ReadRateValuesFromLua(L_Main, b.premium);
        else
          b.premium = b.normal;
        lua_pop(L_Main, 1);

        dst.brackets[dst.bracketCount++] = b;
      }
      lua_pop(L_Main, 1);
    }

    lua_getfield(L_Main, -1, "Default");
    if (lua_istable(L_Main, -1)) {
      ReadRateValuesFromLua(L_Main, dst.defaults);
    }
    lua_pop(L_Main, 1);
  }
  lua_settop(L_Main, top);
  g_ActiveRateSlot.store(next, std::memory_order_release);
}

// =========================================================
// FUNCTION POINTERS & DETOURS
// =========================================================

// 3. ChatAll
typedef void(__fastcall *tChatAll)(void *pPlayer, char *msg);
tChatAll OriginalChatAll = NULL;

void __fastcall Detour_ChatAll(void *pPlayer, char *msg) {
  bool block = false;

  // [PHASE 3] COMMAND INTERCEPTION
  if (msg && (strncmp(msg, "/syn", 4) == 0 || strncmp(msg, "@", 1) == 0)) {
    char logBuf[256];
    sprintf_s(logBuf, "[CMD] Intercepted: %s", msg);
    SynaptixLog(logBuf);
    return; // Block native processing
  }

  if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_getglobal(L_Main, "OnChat");
    if (lua_isfunction(L_Main, -1)) {
      SynaptixPlayer *pLua =
          (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
      pLua->m_pPlayer = (CPlayer *)pPlayer;
      luaL_getmetatable(L_Main, SynaptixPlayer::className);
      lua_setmetatable(L_Main, -2);

      lua_pushstring(L_Main, msg);

      if (lua_pcall(L_Main, 2, 1, 0) == 0) {
        if (lua_isboolean(L_Main, -1)) {
          block = lua_toboolean(L_Main, -1);
        }
        lua_pop(L_Main, 1);
      } else {
        printf("[Lua Error] OnChat: %s\n", lua_tostring(L_Main, -1));
        lua_pop(L_Main, 1);
      }
    } else {
      lua_pop(L_Main, 1);
    }
  }
  if (!block)
    OriginalChatAll(pPlayer, msg);
}

// 4. CalcExp (Context)
typedef void(__fastcall *tCalcExp)(void *pPlayer, void *pMonster, int nDam,
                                   void *kPartyExpNotify);
tCalcExp OriginalCalcExp = NULL;

void __fastcall Detour_CalcExp(void *pPlayer, void *pMonster, int nDam,
                               void *kPartyExpNotify) {
  void *pTarget = pPlayer;
  uintptr_t addr = (uintptr_t)pPlayer;
  uintptr_t base = SynaptixCore::GetExeBase();
  uintptr_t end = SynaptixCore::GetExeEnd();

  if (addr >= base && addr <= end) {
    for (void *pReal : SynaptixCore::g_PlayerList) {
      if ((uintptr_t)pReal > end) {
        pTarget = pReal;
        break;
      }
    }
  }

  double rate = 1.0;
  if (pTarget) {
    if (!g_UseDynamicLuaRates.load(std::memory_order_acquire)) {
      rate = EvaluateCachedRate(pTarget, CachedRateKind::Exp);
    } else if (L_Main) {
      std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
      lua_getglobal(L_Main, "GetServerRate");
      if (lua_isfunction(L_Main, -1)) {
        SynaptixPlayer *pLua =
            (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
        pLua->m_pPlayer = (CPlayer *)pTarget;
        luaL_getmetatable(L_Main, SynaptixPlayer::className);
        lua_setmetatable(L_Main, -2);
        lua_pushstring(L_Main, "Exp");
        if (lua_pcall(L_Main, 2, 1, 0) == 0) {
          if (lua_isnumber(L_Main, -1))
            rate = lua_tonumber(L_Main, -1);
          lua_pop(L_Main, 1);
        } else {
          lua_pop(L_Main, 1);
        }
      } else {
        lua_pop(L_Main, 1);
      }
    }
  }

  SynaptixContext::ScopedRate ctx(rate);
  OriginalCalcExp(pPlayer, pMonster, nDam, kPartyExpNotify);
}

// 5. AlterExp (Verified 4.15 AoP via IDA)
typedef void(__fastcall *tAlterExp)(void *pPlayer, double dAlterExp,
                                    int bReward, int bUseExpRecoverItem,
                                    int bUseExpAdditionItem);
tAlterExp OriginalAlterExp = NULL;

void __fastcall Detour_AlterExp(void *pPlayer, double dAlterExp, int bReward,
                                int bUseExpRecoverItem,
                                int bUseExpAdditionItem) {
  if (!pPlayer)
    return;

  double multiplier = 1.0;
  if (!g_UseDynamicLuaRates.load(std::memory_order_acquire)) {
    multiplier = EvaluateCachedRate(
        pPlayer, (dAlterExp < 0) ? CachedRateKind::DieLoss : CachedRateKind::Exp);
  } else if (L_Main) {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_getglobal(L_Main, "GetServerRate");
    if (lua_isfunction(L_Main, -1)) {
      SynaptixPlayer *pLua =
          (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
      pLua->m_pPlayer = (CPlayer *)pPlayer;
      luaL_getmetatable(L_Main, SynaptixPlayer::className);
      lua_setmetatable(L_Main, -2);

      // IDA: bReward is passed in R8. If bReward is true, it's usually a quest
      // reward / special.
      lua_pushstring(L_Main, (dAlterExp < 0) ? "DieLoss" : "Exp");
      if (lua_pcall(L_Main, 2, 1, 0) == 0) {
        if (lua_isnumber(L_Main, -1))
          multiplier = lua_tonumber(L_Main, -1);
        lua_pop(L_Main, 1);
      } else {
        lua_pop(L_Main, 1);
      }
    } else {
      lua_pop(L_Main, 1);
    }
  }

  OriginalAlterExp(pPlayer, dAlterExp * multiplier, bReward, bUseExpRecoverItem,
                   bUseExpAdditionItem);
}

// 6. CAnimus::AlterExp (0xDA790)
typedef void(__fastcall *tAlterExp_Animus)(void *pAnimus, __int64 nAddExp);
tAlterExp_Animus OriginalAlterExp_Animus_Hook = NULL;

void __fastcall Detour_AlterExp_Animus(void *pAnimus, __int64 nAddExp) {
  if (!pAnimus)
    return;

  double rate = 1.0;
  // Animus object at 0x10 usually has a pointer to the owner (CPlayer*)
  void *pPlayer = *(void **)((uintptr_t)pAnimus + 0x10);

  // Safety: Verify if pPlayer is actually one of our active players
  bool bValid = false;
  if (pPlayer) {
    for (void *pActive : SynaptixCore::g_PlayerList) {
      if (pActive == pPlayer) {
        bValid = true;
        break;
      }
    }
  }

  if (bValid) {
    if (!g_UseDynamicLuaRates.load(std::memory_order_acquire)) {
      rate = EvaluateCachedRate(pPlayer, CachedRateKind::Animus, pAnimus);
    } else if (L_Main) {
      std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
      lua_getglobal(L_Main, "GetServerRate");
      if (lua_isfunction(L_Main, -1)) {
        SynaptixPlayer *pLua =
            (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
        pLua->m_pPlayer = (CPlayer *)pPlayer;
        luaL_getmetatable(L_Main, SynaptixPlayer::className);
        lua_setmetatable(L_Main, -2);
        lua_pushstring(L_Main, "Animus");
        if (lua_pcall(L_Main, 2, 1, 0) == 0) {
          if (lua_isnumber(L_Main, -1))
            rate = lua_tonumber(L_Main, -1);
          lua_pop(L_Main, 1);
        } else {
          lua_pop(L_Main, 1);
        }
      } else {
        lua_pop(L_Main, 1);
      }
    }
  }

  OriginalAlterExp_Animus_Hook(pAnimus, (__int64)((double)nAddExp * rate));
}

// 7. CPlayer::Emb_AlterStat (Verified 4.15 AoP via IDA)
typedef void(__fastcall *tEmb_AlterStat)(void *pPlayer,
                                         unsigned char byMasteryClass,
                                         unsigned char byIndex, int dwAlter,
                                         unsigned char byReason,
                                         const char *strErrorCodePos, int bUnk);
tEmb_AlterStat OriginalEmb_AlterStat = NULL;

void __fastcall Detour_Emb_AlterStat(void *pPlayer,
                                     unsigned char byMasteryClass,
                                     unsigned char byIndex, int dwAlter,
                                     unsigned char byReason,
                                     const char *strErrorCodePos, int bUnk) {
  if (!pPlayer || dwAlter == 0)
    return OriginalEmb_AlterStat(pPlayer, byMasteryClass, byIndex, dwAlter,
                                 byReason, strErrorCodePos, bUnk);

  // Only apply rate to Mastery (Usually byMasteryClass < 6 for PTs)
  if (byMasteryClass < 6) {
    double rate = 1.0;
    if (!g_UseDynamicLuaRates.load(std::memory_order_acquire)) {
      rate = EvaluateCachedRate(pPlayer, CachedRateKind::Mastery);
    } else if (L_Main) {
      std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
      lua_getglobal(L_Main, "GetServerRate");
      if (lua_isfunction(L_Main, -1)) {
        SynaptixPlayer *pLua =
            (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
        pLua->m_pPlayer = (CPlayer *)pPlayer;
        luaL_getmetatable(L_Main, SynaptixPlayer::className);
        lua_setmetatable(L_Main, -2);
        lua_pushstring(L_Main, "Mastery");
        if (lua_pcall(L_Main, 2, 1, 0) == 0) {
          if (lua_isnumber(L_Main, -1))
            rate = lua_tonumber(L_Main, -1);
          lua_pop(L_Main, 1);
        } else {
          lua_pop(L_Main, 1);
        }
      } else {
        lua_pop(L_Main, 1);
      }
    }
    dwAlter = (int)((double)dwAlter * rate);
  }

  OriginalEmb_AlterStat(pPlayer, byMasteryClass, byIndex, dwAlter, byReason,
                        strErrorCodePos, bUnk);
}

// 9. AlterExp_Pvp (Handled via Global Rate Overwrite)
// 10. AlterExp_Force (Handled via Global Rate Overwrite)

typedef void(__fastcall *tSetServerRate)(void *pThis);
tSetServerRate OriginalSetServerRate = NULL;

typedef void(__fastcall *tReflectState)(void *pOne, int nState,
                                        bool bSetOrUnset);
tReflectState OriginalReflectState = NULL;

typedef void(__fastcall *tChatAllRequest)(void *pThis, void *pOther, char *msg,
                                          int a4);
tChatAllRequest OriginalChatAllRequest = NULL;

// Helper to define packet struct layout
struct Packet_ChatAll {
  unsigned char bySize;
  char wszChatData[1];
};

void __fastcall Detour_ChatAllRequest(void *pThis, int nClientIndex,
                                      void *pPacketStruct) {
  if (pPacketStruct) {
    Packet_ChatAll *pPacket = (Packet_ChatAll *)pPacketStruct;
    if (!IsBadReadPtr(pPacket, 2) && pPacket->bySize > 0) {
      size_t size = (size_t)pPacket->bySize;
      if (size > 127)
        size = 127;
      if (!IsBadReadPtr(pPacket->wszChatData, size)) {
        char cleanMsg[128];
        memcpy(cleanMsg, pPacket->wszChatData, size);
        cleanMsg[size] = '\0';
        if (cleanMsg[0] == '!' || cleanMsg[0] == '%') {
          if (Synaptix::LuaManager::OnCommand(
                  SynaptixPlayer::GetNative(nClientIndex), cleanMsg)) {
            return;
          }
        }
      }
    }
  }
  typedef void(__fastcall * tRealChat)(void *, int, void *);
  ((tRealChat)OriginalChatAllRequest)(pThis, nClientIndex, pPacketStruct);
}

typedef void(__fastcall *tChatCircleRequest)(void *pThis, int n, void *pBuf);
tChatCircleRequest OriginalChatCircleRequest = NULL;

void __fastcall Detour_ChatCircleRequest(void *pThis, int nClientIndex,
                                         void *pPacketStruct) {
  if (pPacketStruct) {
    Packet_ChatAll *pPacket = (Packet_ChatAll *)pPacketStruct;
    if (!IsBadReadPtr(pPacket, 2) && pPacket->bySize > 0) {
      size_t size = (size_t)pPacket->bySize;
      if (size > 127)
        size = 127;
      if (!IsBadReadPtr(pPacket->wszChatData, size)) {
        char cleanMsg[128];
        memcpy(cleanMsg, pPacket->wszChatData, size);
        cleanMsg[size] = '\0';
        if (cleanMsg[0] == '!' || cleanMsg[0] == '%') {
          if (Synaptix::LuaManager::OnCommand(
                  SynaptixPlayer::GetNative(nClientIndex), cleanMsg)) {
            return;
          }
        }
      }
    }
  }
  OriginalChatCircleRequest(pThis, nClientIndex, pPacketStruct);
}

typedef void(__fastcall *tChatMapRequest)(void *pThis, int n, void *pBuf);
tChatMapRequest OriginalChatMapRequest = NULL;

void __fastcall Detour_ChatMapRequest(void *pThis, int nClientIndex,
                                      void *pPacketStruct) {
  if (pPacketStruct) {
    Packet_ChatAll *pPacket = (Packet_ChatAll *)pPacketStruct;
    if (!IsBadReadPtr(pPacket, 2) && pPacket->bySize > 0) {
      size_t size = (size_t)pPacket->bySize;
      if (size > 127)
        size = 127;
      if (!IsBadReadPtr(pPacket->wszChatData, size)) {
        char cleanMsg[128];
        memcpy(cleanMsg, pPacket->wszChatData, size);
        cleanMsg[size] = '\0';
        if (cleanMsg[0] == '!' || cleanMsg[0] == '%') {
          if (Synaptix::LuaManager::OnCommand(
                  SynaptixPlayer::GetNative(nClientIndex), cleanMsg)) {
            return;
          }
        }
      }
    }
  }
  OriginalChatMapRequest(pThis, nClientIndex, pPacketStruct);
}

typedef char(__fastcall *tChatCheatRequest)(void *pThis, int n, void *pBuf);
tChatCheatRequest OriginalChatCheatRequest = NULL;

// Stores context from Detour_ChatCheatRequest for Lua_ExecuteNative
static void *g_CurrentCheatMgr = nullptr;
static int g_CurrentClientIndex = -1;

char __fastcall Detour_ChatCheatRequest(void *pThis, int nClientIndex,
                                        void *pPacketStruct) {
  g_CurrentCheatMgr = pThis;
  g_CurrentClientIndex = nClientIndex;
  if (pPacketStruct && pThis) {
    Packet_ChatAll *pPacket = (Packet_ChatAll *)pPacketStruct;
    if (!IsBadReadPtr(pPacket, 2) && pPacket->bySize > 0) {
      // Network payload is NOT guaranteed to be null-terminated!
      unsigned char size = pPacket->bySize;
      if (size > 127)
        size = 127; // Cap size

      char cleanMsg[128] = {0};
      memcpy(cleanMsg, pPacket->wszChatData, size);
      cleanMsg[size] = '\0';

      char fullCmd[256];
      // The client explicitly STRIPS the prefix for 0x03 ChatCheat packets
      // before sending. We prepend '%' so the Lua Unified Command system sees
      // it naturally.
      snprintf(fullCmd, sizeof(fullCmd), "%%%s", cleanMsg);

      // Keep track of last command for security logging
      strncpy_s(g_LastGMCommand, fullCmd, 127);

      // =========================================================
      // [SYNAPTIX BUILT-IN COMMANDS] — Handled in C++ directly
      // These MUST NOT go through Lua (e.g. luareload destroys Lua state)
      // =========================================================
      if (_stricmp(cleanMsg, "luareload") == 0 ||
          _stricmp(cleanMsg, "luarestart") == 0) {
        void *pPlayer = SynaptixPlayer::GetNative(nClientIndex);
        if (pPlayer) {
          // Grade check: GM only (grade >= 2)
          BYTE bGrade = *(BYTE *)((uintptr_t)pPlayer + Offset::UserGrade);
          if (bGrade >= 2) {
            // Send native-style ">> OK" response
            uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
            typedef void(__fastcall * tSendChatTrans)(void *, int, unsigned int,
                                                      unsigned int, int, char *,
                                                      unsigned int, void *);
            tSendChatTrans fnSendChat =
                (tSendChatTrans)(base + RVA::SendData_ChatTrans);

            char wszRespon[256];
            snprintf(wszRespon, sizeof(wszRespon),
                     "luareload >> OK (Synaptix Lua Engine Reloaded)");
            fnSendChat(pPlayer, 0, 0xFFFFFFFF, 0xFF, 0, wszRespon, 0xFF,
                       nullptr);

            // Log to server console (with character name, colored)
            const char *pCharName = (const char *)((uintptr_t)pPlayer + 0xA9E0);
            if (IsBadReadPtr(pCharName, 1))
              pCharName = "Unknown";
            printf("%-20s Lua Engine Reload triggered by \033[1;33m%s\033[0m "
                   "(ClientIdx: %d)\n",
                   "[Synaptix::Core]", pCharName, nClientIndex);

            // Clear caches and hot-reload scripts via LuaManager
            printf("%-20s Lua Hot-Reload starting...\n", "[Synaptix::Core]");
            Synaptix::LuaManager::Reload();
            SynaptixCore::ReapplyRates();
            printf("%-20s Lua Engine Reloaded Successfully.\n",
                   "[Synaptix::Core]");
          } else {
            uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
            typedef void(__fastcall * tSendChatTrans)(void *, int, unsigned int,
                                                      unsigned int, int, char *,
                                                      unsigned int, void *);
            tSendChatTrans fnSendChat =
                (tSendChatTrans)(base + RVA::SendData_ChatTrans);

            char wszRespon[256];
            snprintf(wszRespon, sizeof(wszRespon),
                     "luareload >> ERROR (authority)");
            fnSendChat(pPlayer, 0, 0xFFFFFFFF, 0xFF, 0, wszRespon, 0xFF,
                       nullptr);
          }
        }
        return 1;
      }

      // [INTERCEPTOR] Check if Lua wants to handle this command entirely
      // Pass actual CPlayer* pointer resolved via GetNative
      if (Synaptix::LuaManager::OnCommand(
              SynaptixPlayer::GetNative(nClientIndex), fullCmd)) {
        return 1; // Success/Intercepted
      }
    }
  }
  return OriginalChatCheatRequest(pThis, nClientIndex, pPacketStruct);
}

// ---------------------------------------------------------
// SendData_ChatTrans Detour (Notice Intercept)
// ---------------------------------------------------------
typedef void(__fastcall *tSendData_ChatTrans)(void *pPlayer, int a2,
                                              unsigned int a3, unsigned int a4,
                                              int a5, char *msg,
                                              unsigned int a7, void *a8);
tSendData_ChatTrans OriginalSendData_ChatTrans = NULL;

void __fastcall Detour_SendData_ChatTrans(void *pPlayer, int a2,
                                          unsigned int a3, unsigned int a4,
                                          int a5, char *msg, unsigned int a7,
                                          void *a8) {
  // If we are currently holding an active alias, check if this is its
  // confirmation message
  if (msg && g_ActiveAlias[0] != '\0') {
    if (strstr(msg, " >> OK") || strstr(msg, " >> FAIL") ||
        strstr(msg, " >> ERROR")) {
      char newMsg[512];
      const char *suffix = strstr(msg, " >>");
      if (suffix) {
        snprintf(newMsg, sizeof(newMsg), "%s%s", g_ActiveAlias, suffix);
        OriginalSendData_ChatTrans(pPlayer, a2, a3, a4, a5, newMsg, a7, a8);
        return;
      }
    }
  }
  OriginalSendData_ChatTrans(pPlayer, a2, a3, a4, a5, msg, a7, a8);
}

// [CLEANED] Detour_CmdBeliItem removed (unused/dead code)

void __fastcall Detour_SetServerRate(void *pThis) {
  OriginalSetServerRate(pThis);
  SynaptixCore::ReapplyRates();
}

void __fastcall Detour_ReflectState(void *pOne, int nState, bool bSetOrUnset) {
  OriginalReflectState(pOne, nState, bSetOrUnset);
}

// ---------------------------------------------------------
// [HOOK] CPlayer::pc_CanSelectClassRequest
// ---------------------------------------------------------
typedef unsigned char(__fastcall *tpc_CanSelectClassRequest)(
    void *pThis, bool *pbIsRealClassUp);
static tpc_CanSelectClassRequest Originalpc_CanSelectClassRequest = nullptr;

unsigned char __fastcall
Detour_pc_CanSelectClassRequest(void *pThis, bool *pbIsRealClassUp) {
  if (!pThis)
    return 2;

  __try {
    unsigned char res =
        Originalpc_CanSelectClassRequest(pThis, pbIsRealClassUp);

    if (res == 1) {
      void *pParam = (void *)((uintptr_t)pThis + 0x78);
      int currentLevel = SynaptixCore::Native_GetLevel(pParam);
      int targetLevel = SynaptixCore::GetMinLevel_3rdClass();

      if (SynaptixCore::IsDebugMode()) {
        char log[128];
        sprintf_s(
            log,
            "[Debug] pc_CanSelectClassRequest | Level: %d/%d | OrigRes: %d",
            currentLevel, targetLevel, res);
        SynaptixLog(log);
      }

      if (currentLevel >= targetLevel) {
        return 0;
      }
    }
    return res;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    SynaptixLog("[Nuclear] Exception caught in pc_CanSelectClassRequest hook!");
    return 2;
  }
}

// ---------------------------------------------------------
// [HOOK] CPlayer::SendMsg_SelectClassResult
// ---------------------------------------------------------
typedef void(__fastcall *tSendMsg_SelectClassResult)(
    void *pThis, unsigned char byErrCode, unsigned short wSelClassIndex);
static tSendMsg_SelectClassResult OriginalSendMsg_SelectClassResult = nullptr;

void __fastcall
Detour_SendMsg_SelectClassResult(void *pThis, unsigned char byErrCode,
                                 unsigned short wSelClassIndex) {
  if (!pThis)
    return;

  __try {
    // JIKA Server mau kirim Error Level (1)...
    if (byErrCode == 1) {
      // Cek level sekali lagi via offset aman (CPlayer + 0x78 = CPlayerDB, +
      // 0x18 = Level)
      void *pParam = (void *)((uintptr_t)pThis + 0x78);
      int currentLevel = SynaptixCore::Native_GetLevel(pParam);
      int targetLevel = SynaptixCore::GetMinLevel_3rdClass();

      if (currentLevel >= targetLevel) {
        if (SynaptixCore::IsDebugMode()) {
          char log[128];
          sprintf_s(log,
                    "[Nuclear] INTERCEPTED: Overwriting byErrCode 1 -> 0 "
                    "(Level %d >= %d)",
                    currentLevel, targetLevel);
          SynaptixLog(log);
        }
        byErrCode = 0; // PAKSA JADI SUKSES!
      }
    }

    OriginalSendMsg_SelectClassResult(pThis, byErrCode, wSelClassIndex);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    SynaptixLog(
        "[Nuclear] Exception caught in SendMsg_SelectClassResult hook!");
  }
}

// ---------------------------------------------------------
// [HOOK] CPlayer::pc_SelectClassRequest
// ---------------------------------------------------------
typedef void(__fastcall *tpc_SelectClassRequest)(
    void *pThis, unsigned short wSelClassIndex,
    unsigned char bySelectRewardItem);
static tpc_SelectClassRequest Originalpc_SelectClassRequest = nullptr;

void __fastcall Detour_pc_SelectClassRequest(void *pThis,
                                             unsigned short wSelClassIndex,
                                             unsigned char bySelectRewardItem) {
  if (!pThis)
    return;

  __try {
    // Ambil level player
    void *pParam = (void *)((uintptr_t)pThis + 0x78);
    int currentLevel = SynaptixCore::Native_GetLevel(pParam);

    if (SynaptixCore::IsDebugMode()) {
      char log[256];
      sprintf_s(log, "[Debug] pc_SelectClassRequest | Level: %d | ClassIdx: %d",
                currentLevel, wSelClassIndex);
      SynaptixLog(log);
    }

    Originalpc_SelectClassRequest(pThis, wSelClassIndex, bySelectRewardItem);

  } __except (EXCEPTION_EXECUTE_HANDLER) {
    SynaptixLog("[Nuclear] Exception caught in pc_SelectClassRequest hook!");
  }
}

// ---------------------------------------------------------
// [HOOK] CPlayerDB::IsClassChangeableLv
// ---------------------------------------------------------
typedef bool(__fastcall *tIsClassChangeableLv)(void *pThis);
static tIsClassChangeableLv OriginalIsClassChangeableLv = nullptr;

bool __fastcall Detour_IsClassChangeableLv(void *pThis) {
  if (!pThis)
    return false;

  __try {
    int currentLevel = SynaptixCore::Native_GetLevel(pThis);
    int targetLevel = SynaptixCore::GetMinLevel_3rdClass();

    if (SynaptixCore::IsDebugMode()) {
      char log[128];
      sprintf_s(log, "[Debug] IsClassChangeableLv | Level: %d/%d", currentLevel,
                targetLevel);
      SynaptixLog(log);
    }

    // CLEAN BYPASS: Izinkan ganti job jika level sesuai Config Lua.
    if (currentLevel >= targetLevel) {
      return true;
    }

    return OriginalIsClassChangeableLv(pThis);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    SynaptixLog("[Nuclear] Exception caught in IsClassChangeableLv hook!");
    return false;
  }
}

// =============================================================
// NATIVE GM COMMAND INTEGRATION
// =============================================================
typedef char(__fastcall *tRegistCheat)(
    void *pThis, void *pkData, const char *szCheat,
    __int64(__fastcall *pCheatCommandFn)(void *), int iUseDegree,
    int iMgrDegree);
tRegistCheat OriginalRegistCheat = NULL;

typedef bool(__fastcall *tRegistCheatTableUnion)(void *pThis, void *pkData);
tRegistCheatTableUnion OriginalRegistCheatTableUnion = NULL;

typedef bool(__fastcall *tRegistCheatTableOnlyInternal)(void *pThis,
                                                        void *pkData);
tRegistCheatTableOnlyInternal OriginalRegistCheatTableOnlyInternal = NULL;

typedef bool(__fastcall *tRegistCheatTable)(void *pThis, void *pkData);
tRegistCheatTable OriginalRegistCheatTable = NULL;

bool __fastcall Detour_RegistCheatTable(void *pThis, void *pkData) {
  g_pNationFactory = pThis;
  bool found = false;
  for (void *p : g_vecCheatDataContexts)
    if (p == pkData) {
      found = true;
      break;
    }
  if (!found)
    g_vecCheatDataContexts.push_back(pkData);
  SynaptixHooks::ProcessQueuedCommands();
  return OriginalRegistCheatTable(pThis, pkData);
}

__int64 __fastcall SynaptixHooks::NativeGMCommandBridge(void *pPlayer) {
  if (!L_Main || !pPlayer)
    return 1LL;

  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  int top = lua_gettop(L_Main);
  lua_getglobal(L_Main, "Synaptix");
  if (lua_istable(L_Main, -1)) {
    lua_getfield(L_Main, -1, "OnNativeGMCommand");
    if (lua_isfunction(L_Main, -1)) {
      SynaptixPlayer *pLua =
          (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
      pLua->m_pPlayer = (CPlayer *)pPlayer;
      luaL_getmetatable(L_Main, SynaptixPlayer::className);
      lua_setmetatable(L_Main, -2);
      lua_pushstring(L_Main, g_LastGMCommand);

      if (lua_pcall(L_Main, 2, 0, 0) != 0) {
        printf("[Lua Error] OnNativeGMCommand: %s\n", lua_tostring(L_Main, -1));
      }
    }
  }
  lua_settop(L_Main, top);
  return 1LL;
}

// =========================================================
// MEMORY DISCOVERY (VTABLE SCAN)
// =========================================================

void SynaptixHooks::DiscoverNationContext() {
  if (g_pNationFactory && !g_vecCheatDataContexts.empty())
    return;

  if (SynaptixCore::IsDebugMode()) {
    SynaptixLog("[DISCOVERY] Scanning memory for RU Nation Context (VTable: "
                "0x1401B6D60)...");
  }

  HMODULE hModule = GetModuleHandle(NULL);
  MODULEINFO mi;
  if (!GetModuleInformation(GetCurrentProcess(), hModule, &mi, sizeof(mi)))
    return;

  uintptr_t start = (uintptr_t)mi.lpBaseOfDll;
  uintptr_t end = start + mi.SizeOfImage;

  // Search for Factory VTable Pointer in Data/BSS regions
  // RVA: 0x1B6D60 -> 0x1401B6D60
  uintptr_t targetVTable = start + 0x1B6D60;

  for (uintptr_t p = start; p < end - 8; p += 8) {
    if (*(uintptr_t *)p == targetVTable) {
      void *pInstance = (void *)p;
      // Validate if pInstance is likely the object (first member is VTable)
      // In many cases, we find the global pointer itself.
      g_pNationFactory = pInstance;

      // Once found, we check if we can find pkData nearby or via further scan
      // For now, if we found it, we process queues
      SynaptixHooks::ProcessQueuedCommands();
      if (g_pNationFactory)
        break;
    }
  }
}

void SynaptixHooks::SetCheatTableContext(void *pkData) {
  g_pkCheatData = pkData;
}
void *SynaptixHooks::GetCheatTableContext() { return g_pkCheatData; }

bool __fastcall Detour_RegistCheatTableUnion(void *pThis, void *pkData) {
  g_pNationFactory = pThis;

  // Add to unique nation contexts
  bool found = false;
  for (void *p : g_vecCheatDataContexts)
    if (p == pkData) {
      found = true;
      break;
    }
  if (!found)
    g_vecCheatDataContexts.push_back(pkData);

  g_pkCheatData = pkData; // Keep last for legacy if needed
  SynaptixHooks::ProcessQueuedCommands();
  return OriginalRegistCheatTableUnion(pThis, pkData);
}

bool __fastcall Detour_RegistCheatTableOnlyInternal(void *pThis, void *pkData) {
  g_pNationFactory = pThis;

  // Add to unique nation contexts
  bool found = false;
  for (void *p : g_vecCheatDataContexts)
    if (p == pkData) {
      found = true;
      break;
    }
  if (!found)
    g_vecCheatDataContexts.push_back(pkData);

  g_pkCheatData = pkData;
  SynaptixHooks::ProcessQueuedCommands();
  return OriginalRegistCheatTableOnlyInternal(pThis, pkData);
}

void SynaptixHooks::ProcessQueuedCommands() {
  if (!g_pNationFactory || g_vecCheatDataContexts.empty() ||
      !OriginalRegistCheat)
    return;

  if (!g_QueuedGMCommands.empty()) {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    if (SynaptixCore::IsDebugMode())
      printf("[Synaptix] Processing %llu Queued Native GM Commands...\n",
             g_QueuedGMCommands.size());

    for (auto &cmd : g_QueuedGMCommands) {
      g_PersistentGMStrings.push_back(cmd.name);
      const char *pName = g_PersistentGMStrings.back().c_str();
      void *pFn = (void *)(base + cmd.rva);

      for (void *pkData : g_vecCheatDataContexts) {
        OriginalRegistCheat(g_pNationFactory, pkData, pName,
                            (__int64(__fastcall *)(void *))pFn, cmd.useDeg,
                            cmd.mgrDeg);
      }
    }
    g_QueuedGMCommands.clear();
  }
}

// =========================================================
// FONT OVERRIDE DETOUR
// =========================================================
typedef HFONT(WINAPI *tCreateFontA)(int cHeight, int cWidth, int cEscapement,
                                    int cOrientation, int cWeight,
                                    DWORD bItalic, DWORD bUnderline,
                                    DWORD bStrikeOut, DWORD iCharSet,
                                    DWORD iOutPrecision, DWORD iClipPrecision,
                                    DWORD iQuality, DWORD iPitchAndFamily,
                                    LPCSTR pszFaceName);
tCreateFontA OriginalCreateFontA = NULL;

HFONT WINAPI Detour_CreateFontA(int cHeight, int cWidth, int cEscapement,
                                int cOrientation, int cWeight, DWORD bItalic,
                                DWORD bUnderline, DWORD bStrikeOut,
                                DWORD iCharSet, DWORD iOutPrecision,
                                DWORD iClipPrecision, DWORD iQuality,
                                DWORD iPitchAndFamily, LPCSTR pszFaceName) {
  LPCSTR finalFont = pszFaceName;
  if (g_FontOverride[0] != '\0') {
    finalFont = g_FontOverride;
  }
  return OriginalCreateFontA(cHeight, cWidth, cEscapement, cOrientation,
                             cWeight, bItalic, bUnderline, bStrikeOut, iCharSet,
                             iOutPrecision, iClipPrecision, iQuality,
                             iPitchAndFamily, finalFont);
}

int SynaptixHooks::Lua_SetFontOverride(lua_State *L) {
  const char *fontName = lua_tostring(L, 1);
  if (fontName) {
    strncpy_s(g_FontOverride, fontName, 63);
  } else {
    g_FontOverride[0] = '\0';
  }
  return 0;
}

int SynaptixHooks::Lua_AddNativeGMCommand(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  uintptr_t rva = (uintptr_t)luaL_checkinteger(L, 2);
  int useDeg = (int)luaL_checkinteger(L, 3);
  int mgrDeg = (int)luaL_checkinteger(L, 4);

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  void *pFn = (void *)(base + rva);

  if (g_pNationFactory && !g_vecCheatDataContexts.empty() &&
      OriginalRegistCheat) {
    g_PersistentGMStrings.push_back(name);
    const char *pName = g_PersistentGMStrings.back().c_str();

    for (void *pkData : g_vecCheatDataContexts) {
      OriginalRegistCheat(g_pNationFactory, pkData, pName,
                          (__int64(__fastcall *)(void *))pFn, useDeg, mgrDeg);
    }
    if (SynaptixCore::IsDebugMode())
      printf("[Synaptix] Registered Native (Immediate): %s\n", name);
    lua_pushboolean(L, true);
  } else {
    // Queue for later when factory is found
    g_QueuedGMCommands.push_back({name, rva, useDeg, mgrDeg});
    if (SynaptixCore::IsDebugMode())
      printf("[Synaptix] Registered Native (Queued): %s\n", name);
    lua_pushboolean(L, true);
  }
  return 1;
}

int SynaptixHooks::Lua_ExecuteNative(lua_State *L) {
  SynaptixPlayer *pLua =
      (SynaptixPlayer *)luaL_checkudata(L, 1, SynaptixPlayer::className);
  const char *cmd = luaL_checkstring(L, 2);
  const char *alias = lua_gettop(L) >= 3 ? lua_tostring(L, 3) : nullptr;

  if (pLua && pLua->m_pPlayer && OriginalChatCheatRequest && g_CurrentCheatMgr) {
    struct {
      unsigned char bySize;
      char msg[128];
    } fakePacket;

    // RF Online's CCheatMgr explicitly FORBIDS the '%' character in the network
    // payload. It triggers `strchr(cmd, '%') -> FAIL(grammar or logic)`.
    const char *finalCmd = (cmd[0] == '%') ? &cmd[1] : cmd;

    size_t cmdLen = strlen(finalCmd);
    if (cmdLen >= sizeof(fakePacket.msg)) {
      cmdLen = sizeof(fakePacket.msg) - 1;
    }
    fakePacket.bySize =
        (unsigned char)(cmdLen + 1); // +1 to safely transmit null terminator
    strncpy_s(fakePacket.msg, finalCmd, cmdLen);

    // Use context from detour; fallback to player offset if invalid
    int nIndex = (g_CurrentClientIndex >= 0)
                     ? g_CurrentClientIndex
                     : *(int *)((uintptr_t)pLua->m_pPlayer + 0x10);
    void *pCheatMgr = g_CurrentCheatMgr;

    // Set Active Alias for Notice intercept
    if (alias) {
      strncpy_s(g_ActiveAlias, alias, 255);
    }

    OriginalChatCheatRequest(pCheatMgr, nIndex, (void *)&fakePacket);

    // Clear Active Alias immediately after synchronous execution
    g_ActiveAlias[0] = '\0';

    lua_pushboolean(L, true);
  } else {
    lua_pushboolean(L, false);
  }
  return 1;
}

// ---------------------------------------------------------
// [HOOK] CPlayer::pc_EquipPart & CPlayer::pc_OffPart (Mount redirection)
// ---------------------------------------------------------
#pragma pack(push, 1)
struct _STORAGE_POS_INDIV {
  unsigned char byStorageCode;
  unsigned short wItemSerial;
};
#pragma pack(pop)

using Synaptix::PlayerMountData;
constexpr uintptr_t kMountPlayerStride = 0xC6E0;
static Synaptix::FlatMountTable<2532> g_MountTable;

static bool TryGetMountSlot(const void *player, size_t &outSlot) {
  uintptr_t base = SynaptixCore::GetExeBase();
  return Synaptix::FlatMountTable<2532>::TryGetSlot(
      player, base ? (base + RVA::g_Player) : 0, kMountPlayerStride, outSlot);
}

static PlayerMountData *FindMountData(void *player) {
  size_t slot = 0;
  if (!TryGetMountSlot(player, slot))
    return nullptr;
  return g_MountTable.FindActive(slot);
}

static uint32_t MountCharacterSerial(void* player) {
  // CPlayer::m_Param +0x7A0; CPlayerDB::m_dbChar.m_dwSerial +0x12.
  uint32_t serial;
  memcpy(&serial, (char*)player + 0x7B2, sizeof(serial));
  return serial;
}

static void AbortMountTransfer(void* player) {
  MountSystem::RejectSave(MountCharacterSerial(player));
  SynaptixLog("[MountSystem] Transfer/save failed; disconnecting socket and fencing partial ownership.");
  // Match native Cont_UserSave_Complete failure handling. NetClose only tears
  // down the player and can leave its socket waiting for the equip response.
  // CMainThread::Cont_UserSave_Complete ASM @0x188982 resolves g_Network+0xE3BD50.
  uintptr_t base = (uintptr_t)GetModuleHandle(nullptr);
  uint16_t index;
  memcpy(&index, (char*)player+0x12, 2);
  typedef void(__fastcall *Close)(void*, uint32_t, uint32_t, bool, const char*);
  ((Close)(base+0x16EA00))((void*)(base+0xE3BD50), 0, index, false,
      "MountSystem transfer/save failure");
}

static bool MountNativeSaveBusy(void* player) {
  void* user = *(void**)((char*)player+0x790);
  // CUserDB::UpdateContUserSave checks +0x1361B before constructing a snapshot.
  return !user || *((unsigned char*)user+0x1361B) != 0;
}

static bool RequestMountSave(void* player, bool /*waitForCommit*/ = false) {
  uint32_t serial = MountCharacterSerial(player);
  if (MountSystem::NeedsSave(serial)) {
    if (MountNativeSaveBusy(player)) return false;
    void* user = *(void**)((char*)player+0x790);
    typedef char(__fastcall *Save)(void*, bool);
    if (!((Save)((uintptr_t)GetModuleHandle(nullptr)+0xCBE80))(user, true)) return false;
  }
  return true;
}

static void HandleMountTransferCompletion(const MountSystem::TransferCompletion &c) {
  uintptr_t B = SynaptixCore::GetExeBase();
  if (!B || c.clientIndex >= 2532)
    return;
  void *pPlayer = reinterpret_cast<void *>(B + RVA::g_Player +
                                          static_cast<uintptr_t>(c.clientIndex) * kMountPlayerStride);
  if (*reinterpret_cast<const uint8_t *>(reinterpret_cast<const char *>(pPlayer) + 0x750) == 0)
    return;
  if (MountCharacterSerial(pPlayer) != c.serial)
    return;

  if (c.ok) {
    if (c.isEquip) {
      typedef void(__fastcall *tSendMsg_EquipPartResult)(void *, unsigned char);
      ((tSendMsg_EquipPartResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 0);
    } else {
      typedef void(__fastcall *tSendMsg_OffPartResult)(void *, unsigned char);
      ((tSendMsg_OffPartResult)(B + RVA::SendMsg_OffPartResult))(pPlayer, 0);
      SynaptixLog("[Synaptix] Detour_pc_OffPart: Mount successfully unequipped from Slot 15.");
    }
    Mods::ItemLock::ReconcilePlayerLocks(pPlayer, true);
    return;
  }

  // Roll back mount table state and fence session on DB save failure/timeout
  if (c.isEquip && !c.hadOldMount) {
    g_MountTable.ClearSlot(c.clientIndex);
    MountSystem::SetEquippedItem(c.serial, nullptr);
  } else if (c.hadOldMount) {
    PlayerMountData &pData = g_MountTable.GetOrActivate(c.clientIndex);
    pData = PlayerMountData{};
    pData.hasMount = true;
    pData.tableCode = static_cast<unsigned char>(c.oldMount[1]);
    memcpy(&pData.itemIndex, c.oldMount.data() + 3, 2);
    memcpy(&pData.wSerial, c.oldMount.data() + 17, 2);
    memcpy(pData.itemData, c.oldMount.data(), 50);
    MountSystem::SetEquippedItem(c.serial, c.oldMount.data());
  }
  AbortMountTransfer(pPlayer);
}

static void SendMountState(void* player, const PlayerMountData& data) {
  MountSystemProtocol::State packet{};
  packet.characterSerial = MountCharacterSerial(player);
  memcpy(&packet.zoneIndex, (char*)player + 0x12, 2);
  packet.equipped = data.hasMount;
  if (data.hasMount) {
    packet.tableCode = data.tableCode;
    packet.itemIndex = data.itemIndex;
    packet.itemSerial = data.wSerial;
    memcpy(&packet.durability, data.itemData + 5, 8);
    memcpy(&packet.upgrade, data.itemData + 13, 4);
    packet.cashMethod = (uint8_t)data.itemData[32];
    memcpy(&packet.itemTime, data.itemData + 33, 4);
  }
  uint16_t index;
  memcpy(&index, (char*)player + 0x12, 2);
  SynaptixNetwork::InjectPacket(index, MountSystemProtocol::StateMessage,
      (const char*)&packet, sizeof(packet));
  // [Aether] Disabled noisy [MountSystem] Slot state sent log on ZoneServer console.
  // char message[160];
  // sprintf_s(message, "[MountSystem] Slot state sent: character=%u zone=%u equipped=%u item=%u serial=%u",
  //     packet.characterSerial, packet.zoneIndex, packet.equipped, packet.itemIndex, packet.itemSerial);
  // SynaptixLog(message);
}

static bool IsServerMountItem(uintptr_t B, unsigned char tableCode, unsigned short itemIndex) {
  if (tableCode != 7)
    return false;

  void* pTable7 = (void*)(B + RVA::ItemRecordTables + (7 * RVA::RecordDataStride));
  typedef void* (__fastcall *tGetRecord)(void* pTable, int index);
  tGetRecord fnGetRecord = (tGetRecord)(B + RVA::GetRecord);
  void* pRec = fnGetRecord(pTable7, itemIndex);
  if (pRec) {
    const char* strCode = (const char*)pRec + 4;
    int fixPart = *(int*)((const char*)pRec + 212); // _DfnEquipItem_fld::m_nFixPart
    // Keep existing legacy identities, but only for a real cloak-table record.
    if (fixPart == 200 || (itemIndex >= 2040 && itemIndex <= 2069) ||
        _strnicmp(strCode, "ikev", 4) == 0 || _strnicmp(strCode, "iv", 2) == 0)
      return true;
  }
  return false;
}

static float GetMountBoosterSpeed(uintptr_t B, unsigned char tableCode, unsigned short itemIndex) {
  if (tableCode != 7)
    return 0.0f;
  void* pTable7 = (void*)(B + RVA::ItemRecordTables + (7 * RVA::RecordDataStride));
  typedef void* (__fastcall *tGetRecord)(void* pTable, int index);
  tGetRecord fnGetRecord = (tGetRecord)(B + RVA::GetRecord);
  void* pRec = fnGetRecord(pTable7, itemIndex);
  if (pRec && !IsBadReadPtr(pRec, 544)) {
    return *(float*)((const char*)pRec + 540); // Native GetBoosterAddSpeed: [record+0x21C]
  }
  return 0.0f;
}

// =========================================================================
// [CCR 4.55 NATIVE ARCHITECTURE - MOUNT SKILL & CONDITIONAL EQUIP EFFECTS]
// In CCR 4.55:
// 1. Equipping a Mount into Slot 15 does NOT immediately apply SetEquipEffect
//    or BoosterSpeed.
// 2. Effects (movement speed EffCode 12 / BoostSpd, attack/defense, etc.) are
//    applied ONLY when the Ride Mount skill (Class 2, AF1F2) continuous buff
//    starts in CEquipItemSFAgent::StartContSF, and removed when the buff ends
//    in CEquipItemSFAgent::EndContSF or when the Mount is unequipped.
// =========================================================================
static void ApplyMountRidingEffects(uintptr_t B, void *pPlayer, PlayerMountData &pData) {
  if (!pPlayer || !pData.hasMount || pData.isRiding)
    return;

  pData.isRiding = true;

  typedef void (__fastcall* tSetEquipEffect)(void*, void*, bool);
  ((tSetEquipEffect)(B + RVA::SetEquipEffect))(pPlayer, pData.itemData, true);

  float fBoostSpd = GetMountBoosterSpeed(B, pData.tableCode, pData.itemIndex);
  if (fBoostSpd > 0.0f) {
    typedef bool (__fastcall* tSetEff_Plus)(void*, int, float, bool);
    ((tSetEff_Plus)(B + RVA::SetEff_Plus))((char*)pPlayer + 0x708, 20, fBoostSpd, true);
    pData.appliedBoosterSpeed = fBoostSpd;
  } else {
    pData.appliedBoosterSpeed = 0.0f;
  }

  typedef void (__fastcall* tCalcEquipSpeed)(void*);
  ((tCalcEquipSpeed)(B + RVA::CalcEquipSpeed))(pPlayer);

  typedef void (__fastcall* tSenseState)(void*);
  ((tSenseState)(B + RVA::SenseState))(pPlayer);
}

static void RemoveMountRidingEffects(uintptr_t B, void *pPlayer, PlayerMountData &pData, bool bCancelBuffSlot) {
  if (!pPlayer)
    return;

  pData.pMountContSF = nullptr;

  if (pData.isRiding) {
    pData.isRiding = false;

    if (pData.hasMount) {
      typedef void (__fastcall* tSetEquipEffect)(void*, void*, bool);
      ((tSetEquipEffect)(B + RVA::SetEquipEffect))(pPlayer, pData.itemData, false);
    }

    if (pData.appliedBoosterSpeed > 0.0f) {
      typedef bool (__fastcall* tSetEff_Plus)(void*, int, float, bool);
      ((tSetEff_Plus)(B + RVA::SetEff_Plus))((char*)pPlayer + 0x708, 20, pData.appliedBoosterSpeed, false);
      pData.appliedBoosterSpeed = 0.0f;
    }

    typedef void (__fastcall* tCalcEquipSpeed)(void*);
    ((tCalcEquipSpeed)(B + RVA::CalcEquipSpeed))(pPlayer);

    typedef void (__fastcall* tSenseState)(void*);
    ((tSenseState)(B + RVA::SenseState))(pPlayer);
  }

  if (bCancelBuffSlot) {
    typedef void (__fastcall *tRemoveSFContEffect)(void *pChar, unsigned char byContCode, unsigned short wListIndex, bool bInit, bool bAura);
    tRemoveSFContEffect fnRemoveSFContEffect = (tRemoveSFContEffect)(B + RVA::RemoveSFContEffect);
    // Use the actual server category. HUD classification can differ from Skill.dat.
    // Native removal owns DelEffect and EndContSF; do not dispatch them again.
    for (unsigned char contType = 0; contType < 2; ++contType) {
      uintptr_t baseCont = (uintptr_t)pPlayer + 0xFC + contType * 0x180;
      for (unsigned short slot = 0; slot < 8; ++slot) {
        uintptr_t pSlot = baseCont + (slot * 0x30);
        if (*(unsigned char*)pSlot != 0 &&
            *(unsigned char*)(pSlot + 1) == 0 &&
            *(unsigned short*)(pSlot + 2) == 48) {
          fnRemoveSFContEffect(pPlayer, contType, slot, false, false);
        }
      }
    }
  }
}

// [CCR 4.55] _MASTERY_PARAM::GetSkillLv (RVA 0x0F7F0):
// Item skills (Class 2: AF1F1 Booster at index 47, AF1F2 Ride Mount at index 48)
// do not use m_lvSkill[0..46] mastery progression; they always execute at Level 1.
typedef int (__fastcall *tGetSkillLv)(void *pMasteryParam, unsigned char bySkillIndex);
static tGetSkillLv OriginalGetSkillLv = nullptr;

int __fastcall Detour_GetSkillLv(void *pMasteryParam, unsigned char bySkillIndex) {
  if (bySkillIndex >= 47) {
    return 1;
  }
  return OriginalGetSkillLv(pMasteryParam, bySkillIndex);
}

static bool IsServerMountSkillRecord(const void *pSkillFld) {
  if (!pSkillFld)
    return false;
  uint32_t dwIndex = *(const uint32_t*)((const char*)pSkillFld + 0x00);
  const char *strCode = (const char*)pSkillFld + 0x04;
  int32_t nClass = *(const int32_t*)((const char*)pSkillFld + 0x44);
  return (nClass == 2 && dwIndex == 48 && _stricmp(strCode, "AF1F2") == 0);
}

// [CCR 4.55] CEquipItemSFAgent::IsEnableSkill (RVA 0xD5EF0):
// Validates whether an item skill (m_nClass == 2) can be cast:
// - Index 47 (AF1F1 Booster) delegates to native Cloak Slot 7 check.
// - Index 48 / code "AF1F2" (Ride Mount) checks whether Mount Slot 15 is occupied.
typedef unsigned char (__fastcall *tEquipSF_IsEnableSkill)(void *pAgent, void *pSkillFld);
static tEquipSF_IsEnableSkill OriginalEquipSF_IsEnableSkill = nullptr;

unsigned char __fastcall Detour_EquipSF_IsEnableSkill(void *pAgent, void *pSkillFld) {
  if (pAgent && pSkillFld) {
    if (IsServerMountSkillRecord(pSkillFld)) {
      void *pMaster = *(void**)pAgent;
      if (!pMaster)
        return 22;

      PlayerMountData *pData = FindMountData(pMaster);
      if (!pData || !pData->hasMount ||
          !IsServerMountItem((uintptr_t)GetModuleHandle(NULL), pData->tableCode, pData->itemIndex)) {
        return 22; // Missing required Mount equipment in Slot 15
      }

      // Native IsEnableSkill overload at RVA 0xD5F70 reads [master+0xA9FF].
      if (*(unsigned char*)((char*)pMaster + 0xA9FF) != 0) {
        return 13;
      }
      return 0; // Allowed!
    }
  }
  return OriginalEquipSF_IsEnableSkill(pAgent, pSkillFld);
}

// [CCR 4.55] CEquipItemSFAgent::StartContSF (RVA 0xD6200):
// Called by CCharacter::InsertSFContEffect when a continuous buff starts.
// When the Ride Mount skill (effectCode 0, skillIndex == 48 / AF1F2) starts, apply Mount
// equip effects & movement speed instead of setting Cloak Booster flight mode.
typedef void (__fastcall *tEquipSF_StartContSF)(void *pAgent, void *pSF_Cont);
static tEquipSF_StartContSF OriginalEquipSF_StartContSF = nullptr;

void __fastcall Detour_EquipSF_StartContSF(void *pAgent, void *pSF_Cont) {
  if (pAgent && pSF_Cont) {
    unsigned char byEffectCode = *(unsigned char*)((char*)pSF_Cont + 1);
    unsigned short wEffectIndex = *(unsigned short*)((char*)pSF_Cont + 2);
    if (byEffectCode == 0 && wEffectIndex == 48) {
      void *pMaster = *(void**)pAgent;
      if (pMaster) {
        uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
        PlayerMountData *pData = FindMountData(pMaster);
        if (pData && pData->hasMount) {
          pData->pMountContSF = pSF_Cont;
          ApplyMountRidingEffects(B, pMaster, *pData);
        }
      }
      return; // Do not run native Cloak Booster m_byMoveType = 2 logic
    }
  }
  OriginalEquipSF_StartContSF(pAgent, pSF_Cont);
}

// [CCR 4.55] CEquipItemSFAgent::EndContSF (RVA 0xD6350):
// Called when a continuous buff expires or is cancelled (e.g. right-click buff remove).
// Removes Mount equip effects & movement speed when the Ride Mount skill ends.
typedef void (__fastcall *tEquipSF_EndContSF)(void *pAgent, void *pSF_Cont);
static tEquipSF_EndContSF OriginalEquipSF_EndContSF = nullptr;

void __fastcall Detour_EquipSF_EndContSF(void *pAgent, void *pSF_Cont) {
  if (pAgent && pSF_Cont) {
    unsigned char byEffectCode = *(unsigned char*)((char*)pSF_Cont + 1);
    unsigned short wEffectIndex = *(unsigned short*)((char*)pSF_Cont + 2);
    void *pMaster = *(void**)pAgent;
    if (pMaster) {
      PlayerMountData *pData = FindMountData(pMaster);
      if (pData &&
          (pData->pMountContSF == pSF_Cont || (byEffectCode == 0 && wEffectIndex == 48))) {
        uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
        RemoveMountRidingEffects(B, pMaster, *pData, false);
        return;
      }
    }
  }
  OriginalEquipSF_EndContSF(pAgent, pSF_Cont);
}

// [CCR 4.55] CPlayer::BreakCloakBooster (RVA 0x3D8A0):
// Called natively by ZoneServer on SetDamage (taking damage), attack, and move mode change (walk/run).
// Dismounts player and cancels Ride Mount buff.
typedef void (__fastcall *tBreakCloakBooster)(void *pPlayer);
static tBreakCloakBooster OriginalBreakCloakBooster = nullptr;

void __fastcall Detour_BreakCloakBooster(void *pPlayer) {
  if (OriginalBreakCloakBooster)
    OriginalBreakCloakBooster(pPlayer);

  if (pPlayer) {
    uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
    PlayerMountData *pData = FindMountData(pPlayer);
    if (pData && pData->hasMount) {
      RemoveMountRidingEffects(B, pPlayer, *pData, true);
    }
  }
}

// CPlayer::SendMsg_AddEffect (RVA 0xA4410):
// Sends _effect_add_inform_zocl to client. Keeps natural duration for continuous effects.
// Timer suppression on HUD is cleanly managed client-side in CGUIEffectWindow.
typedef void (__fastcall *tSendMsg_AddEffect)(void *pPlayer, unsigned short wEffectCode, unsigned char byLv, unsigned short wDurSec, unsigned int dwPlayerSerial, char *wszPlayerName);
static tSendMsg_AddEffect OriginalSendMsg_AddEffect = nullptr;

void __fastcall Detour_SendMsg_AddEffect(void *pPlayer, unsigned short wEffectCode, unsigned char byLv, unsigned short wDurSec, unsigned int dwPlayerSerial, char *wszPlayerName) {
  if (OriginalSendMsg_AddEffect) {
    OriginalSendMsg_AddEffect(pPlayer, wEffectCode, byLv, wDurSec, dwPlayerSerial, wszPlayerName);
  }
}

// CCharacter::UpdateSFCont (RVA 0x11B800):
// Refreshes start time of Mount buff (effCode 0, effIdx 48) so it stays indefinite until cancelled.
typedef void (__fastcall *tUpdateSFCont)(void *pChar);
static tUpdateSFCont OriginalUpdateSFCont = nullptr;

void __fastcall Detour_UpdateSFCont(void *pChar) {
  if (pChar) {
    uintptr_t baseHelp = (uintptr_t)pChar + 0xFC + 0x180; // Help buffs (contType 1)
    for (int i = 0; i < 8; i++) {
      uintptr_t pSlot = baseHelp + (i * 0x30);
      if (*(unsigned char*)pSlot != 0) {
        unsigned char sEffectCode = *(unsigned char*)(pSlot + 1);
        unsigned short sEffectIndex = *(unsigned short*)(pSlot + 2);
        if (sEffectCode == 0 && sEffectIndex == 48) {
          uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
          typedef unsigned int (__fastcall *tGetCurTime)();
          tGetCurTime fnCurTime = (tGetCurTime)(B + RVA::GetSFContCurTime);
          unsigned int now = fnCurTime ? fnCurTime() : (unsigned int)time(NULL);
          *(unsigned int*)(pSlot + 8) = now;
        }
      }
    }
  }
  if (OriginalUpdateSFCont) {
    OriginalUpdateSFCont(pChar);
  }
}

typedef void(__fastcall *tpc_EquipPart)(void *pPlayer, _STORAGE_POS_INDIV *pItem);
tpc_EquipPart Originalpc_EquipPart = NULL;

typedef void(__fastcall *tpc_EmbellishPart)(void *pPlayer, _STORAGE_POS_INDIV *pItem, unsigned short wChangeSerial);
tpc_EmbellishPart Originalpc_EmbellishPart = NULL;

typedef void(__fastcall *tpc_OffPart)(void *pPlayer, _STORAGE_POS_INDIV *pItem);
tpc_OffPart Originalpc_OffPart = NULL;

typedef void(__fastcall *tpc_AlterItemSlotRequest)(void *pPlayer, unsigned char byNum, void *pList);
tpc_AlterItemSlotRequest Originalpc_AlterItemSlotRequest = NULL;

typedef void(__fastcall *tpc_AlterLinkBoardSlotRequest)(void *pPlayer, uint8_t byNum, void *pList, uint8_t byLBLock);
tpc_AlterLinkBoardSlotRequest Originalpc_AlterLinkBoardSlotRequest = NULL;

typedef void(__fastcall *tEmb_EquipLink)(void *pPlayer);
tEmb_EquipLink OriginalEmb_EquipLink = NULL;

typedef void(__fastcall *tSendMsg_LinkBoardDownloadResult)(void *pPlayer);
tSendMsg_LinkBoardDownloadResult OriginalSendMsg_LinkBoardDownloadResult = NULL;

typedef void(__fastcall *tNetClose)(void *pPlayer, bool bMoveOutLobby);
tNetClose OriginalNetClose = NULL;

typedef void(__fastcall *tExitUpdateDataToWorld)(void *pPlayer);
tExitUpdateDataToWorld OriginalExitUpdateDataToWorld = NULL;

typedef char(__fastcall *tMountPlayerLoad)(void*, void*, bool);
static tMountPlayerLoad OriginalMountPlayerLoad = nullptr;
static void(__fastcall *OriginalMountBaseDownload)(void*) = nullptr;
static void(__fastcall *OriginalMountPlayerLoop)(void*) = nullptr;

namespace {
constexpr uint16_t kMountLinkDbKey = 0x410F; // code=4, storage=1 (Equip), slot=15

#pragma pack(push, 1)
struct AlterLinkSlotEntry {
  uint8_t bySlotIndex;
  uint8_t byLinkCode;
  uint16_t wIndex;
};

struct LinkBoardDownloadPacket {
  uint16_t wLinkBoard[50];
  uint8_t byLinkLock;
  uint32_t dwSkill[2];
  uint32_t dwForce[2];
  uint32_t dwCharacter[2];
  uint32_t dwAnimus[2];
  uint32_t dwInven;
  uint32_t dwInvenWindow[5];
};
#pragma pack(pop)
static_assert(sizeof(AlterLinkSlotEntry) == 4, "AlterLinkSlotEntry size mismatch");
static_assert(sizeof(LinkBoardDownloadPacket) == 0x9D, "LinkBoardDownloadPacket size mismatch");

static bool GetActiveMountSerial(void* player, uint16_t& outSerial) {
  outSerial = 0;
  PlayerMountData *pData = FindMountData(player);
  if (!pData || !pData->hasMount || pData->wSerial == 0)
    return false;
  outSerial = pData->wSerial;
  return true;
}

static bool IsNativeStorageRange(uint8_t byStorageCode, uint8_t byStorageIndex) {
  switch (byStorageCode) {
  case 0: return byStorageIndex < 0x64;
  case 1: return byStorageIndex < 8;
  case 2: return byStorageIndex < 7;
  case 3: return byStorageIndex < 0x58;
  case 4: return byStorageIndex < 4;
  case 5: return byStorageIndex < 0x64;
  case 6: return byStorageIndex < 0x28;
  case 7: return byStorageIndex < 0x28;
  default: return false;
  }
}

static void RestoreMountLinksOnLoad(uintptr_t B, void* player, void* userDB,
                                    bool hasMount, uint16_t mountSerial) {
  if (!player || !userDB) return;
  typedef char(__fastcall *tPushLink)(void*, int, uint16_t, bool);
  typedef char(__fastcall *tUpdateLinkSlot)(void*, uint8_t, uint8_t, uint16_t);
  auto fnPushLink = (tPushLink)(B + RVA::CPlayerDB_PushLink);
  auto fnUpdateLinkSlot = (tUpdateLinkSlot)(B + RVA::CUserDB_Update_LinkBoardSlot);
  void* pParam = (char*)player + 0x7A0;
  uint16_t* pDbLinks = (uint16_t*)((char*)userDB + 0x586);
  for (int i = 0; i < 50; ++i) {
    if (pDbLinks[i] != kMountLinkDbKey) continue;
    if (hasMount && mountSerial != 0)
      fnPushLink(pParam, i, mountSerial, false);
    else
      fnUpdateLinkSlot(userDB, (uint8_t)i, 0xFF, 0xFFFF);
  }
}

static void ClearMountLinksOnExpire(uintptr_t B, void* player, uint16_t mountSerial) {
  if (!player || mountSerial == 0) return;
  typedef void(__fastcall *tPopLink)(void*, int);
  typedef char(__fastcall *tUpdateLinkSlot)(void*, uint8_t, uint8_t, uint16_t);
  auto fnPopLink = (tPopLink)(B + RVA::CPlayerDB_PopLink);
  auto fnUpdateLinkSlot = (tUpdateLinkSlot)(B + RVA::CUserDB_Update_LinkBoardSlot);
  void* pParam = (char*)player + 0x7A0;
  void* pUserDB = *(void**)((char*)player + 0x790);
  uint16_t* pDbLinks = pUserDB ? (uint16_t*)((char*)pUserDB + 0x586) : nullptr;
  for (int i = 0; i < 50; ++i) {
    uint8_t* pLink = (uint8_t*)player + 0xA890 + i * 4;
    if (pLink[0] != 0xFF && *(uint16_t*)(pLink + 2) == mountSerial)
      fnPopLink(pParam, i);
    if (pDbLinks && pDbLinks[i] == kMountLinkDbKey)
      fnUpdateLinkSlot(pUserDB, (uint8_t)i, 0xFF, 0xFFFF);
  }
}
} // namespace

static void __fastcall Detour_MountPlayerLoop(void* player) {
  OriginalMountPlayerLoop(player);
  size_t slot = 0;
  if (!TryGetMountSlot(player, slot) || !g_MountTable.HasActive(slot)) {
    return;
  }

  bool mountExpired = false;
  PlayerMountData& data = g_MountTable.GetOrActivate(slot);
  uint32_t serial = MountCharacterSerial(player);
  uint32_t nowSec = SynaptixCore::GetTickUnixTime();
  uint32_t expires = 0;
  memcpy(&expires, data.itemData + 33, 4);
  if (data.hasMount && data.itemData[32] && expires <= nowSec) {
    uintptr_t B = SynaptixCore::GetExeBase();
    uint16_t expiredSerial = data.wSerial;
    RemoveMountRidingEffects(B, player, data, true);
    data = PlayerMountData{};
    ClearMountLinksOnExpire(B, player, expiredSerial);
    MountSystem::SetEquippedItem(serial, nullptr);
    SendMountState(player, data);
    SynaptixLog("[MountSystem] Equipped timed mount expired.");
    mountExpired = true;
  }

  if (!MountSystem::HasPendingTransfer(serial)) {
    RequestMountSave(player, false); // Retry once a pending native save has completed.
  }

  if (!data.hasMount && !MountSystem::NeedsSave(serial)) {
    g_MountTable.ClearSlot(slot);
  }

  if (mountExpired && player) {
    Mods::ItemLock::ReconcilePlayerLocks(player, true);
  }
}

static void __fastcall Detour_MountBaseDownload(void* player) {
  OriginalMountBaseDownload(player);
  if (PlayerMountData *pData = FindMountData(player)) {
    SendMountState(player, *pData);
  } else {
    size_t slot = 0;
    if (TryGetMountSlot(player, slot)) {
      SendMountState(player, PlayerMountData{});
    }
  }
}

static bool MountUIDInNativeStorage(void* player, const char* item) {
  uint64_t uid;
  memcpy(&uid, item + 24, 8);
  if (!uid) return true;
  // CPlayerDB::m_pStoragePtr[8] +0x4550, verified GetPtrItemStorage ASM.
  for (int storage=0; storage<8; ++storage) {
    char* list = *(char**)((char*)player + 0x7A0 + 0x4550 + storage*8);
    if (!list) continue;
    int count;
    memcpy(&count, list, 4);
    if (count < 0 || count > 100) return true;
    char* entries = *(char**)(list + 12);
    if (!entries) continue;
    for (int i=0; i<count; ++i) {
      uint64_t other;
      memcpy(&other, entries + i*50 + 24, 8);
      if (entries[i*50] && uid == other) return true;
    }
  }
  return false;
}

static char __fastcall Detour_MountPlayerLoad(void* player, void* user, bool first) {
  size_t slot = 0;
  bool validSlot = TryGetMountSlot(player, slot);
  if (validSlot) {
    g_MountTable.ClearSlot(slot); // A player array entry can belong to a new character.
  }
  char result = OriginalMountPlayerLoad(player, user, first);
  if (!result) return result;
  char item[50]{};
  bool equipped = false;
  uint32_t serial = MountCharacterSerial(player);
  if (!MountSystem::GetLoadedItem(serial, item, equipped)) return 0;
  uintptr_t B = (uintptr_t)GetModuleHandle(nullptr);
  if (equipped && (!IsServerMountItem(B, (uint8_t)item[1], *(uint16_t*)(item+3))
      || MountUIDInNativeStorage(player, item))) {
    SynaptixLog("[MountSystem] Invalid or duplicate equipped UID; login rejected for recovery.");
    MountSystem::RejectSave(serial);
    return 0;
  }
  PlayerMountData localEmpty{};
  PlayerMountData &data = (equipped && validSlot) ? g_MountTable.GetOrActivate(slot) : localEmpty;
  if (equipped) {
    typedef void(__fastcall *SetETSerial)(void*, uint32_t);
    uint32_t etSerial;
    memcpy(&etSerial, item+20, 4);
    ((SetETSerial)(B+0xC6AF0))(item, etSerial);
    // Fresh session serial follows the native inventory/equipment assignment.
    typedef uint16_t(__fastcall *NewSerial)(void*);
    uint16_t itemSerial = ((NewSerial)(B+0xC5C60))((char*)player+0x7A0);
    memcpy(item+17, &itemSerial, 2);
    data.hasMount = true;
    data.tableCode = (uint8_t)item[1];
    memcpy(&data.itemIndex, item+3, 2);
    data.wSerial = itemSerial;
    memcpy(data.itemData, item, 50);
  }
  // A saved AF1F2 must never resume riding automatically at login.
  RemoveMountRidingEffects(B, player, data, true);
  MountSystem::SetEquippedItem(serial, equipped ? item : nullptr);
  RestoreMountLinksOnLoad(B, player, user, data.hasMount, data.wSerial);
  SendMountState(player, data);
  return result;
}

void __fastcall Detour_pc_EquipPart(void *pPlayer, _STORAGE_POS_INDIV *pItem) {
  if (pPlayer && pItem && pItem->byStorageCode == 0) {
    uintptr_t B = (uintptr_t)GetModuleHandle(NULL);

    // In native ZoneServer: pBagList is &pPlayer->m_Param.m_dbInven at offset +0x80B
    void* pBagList = (void*)((char*)pPlayer + 0x80B);
    
    typedef void* (__fastcall *tGetPtrFromSerial)(void* pStorageList, unsigned short wSerial);
    tGetPtrFromSerial fnGetPtrFromSerial = (tGetPtrFromSerial)(B + 0xC75E0);
    
    void* pFixingItem = fnGetPtrFromSerial(pBagList, pItem->wItemSerial);
    bool isMount = false;
    unsigned char tableCode = 0;
    unsigned short itemIndex = 0;
    unsigned char bagStorageIndex = 0;
    if (pFixingItem) {
      tableCode = *(unsigned char*)((char*)pFixingItem + 1);
      itemIndex = *(unsigned short*)((char*)pFixingItem + 3);
      bagStorageIndex = *(unsigned char*)((char*)pFixingItem + 49); // offset 0x31
      isMount = IsServerMountItem(B, tableCode, itemIndex);
    }

    // Pass isMount so Mount items (tableCode == 7) do not falsely check Cloak slot m_dbEquip[7];
    // currently equipped Mount Slot 15 is checked below under g_PlayerMountsMutex.
    if (!Mods::ItemLock::CheckEquipBagItemAllowed(pPlayer, pItem->wItemSerial, isMount)) {
      typedef void (__fastcall* tSendMsg_EquipPartResult)(void*, unsigned char);
      ((tSendMsg_EquipPartResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 10);
      return;
    }

    if (pFixingItem && isMount) {
        if (!MountSystem::CanTransfer(MountCharacterSerial(pPlayer)) ||
            MountNativeSaveBusy(pPlayer) || *(unsigned char*)((char*)pFixingItem+19)) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 2);
          return;
        }
        typedef char (__fastcall* tIsEffectableEquip)(void*, void*);
        if (!((tIsEffectableEquip)(B + RVA::IsEffectableEquip))(pPlayer, pFixingItem)) {
          typedef void (__fastcall* tSendMsg_EquipPartResult)(void*, unsigned char);
          ((tSendMsg_EquipPartResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 2); // Cannot equip (level/mastery)
          return;
        }

        size_t slot = 0;
        if (!TryGetMountSlot(pPlayer, slot)) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 2);
          return;
        }

        PlayerMountData& pData = g_MountTable.GetOrActivate(slot);
        if (pData.hasMount && !Mods::ItemLock::CheckOffPartItemAllowed(pPlayer, 1, pData.wSerial)) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 10);
          return;
        }
        if (pData.hasMount && pData.itemData[19]) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 2);
          return;
        }

        typedef bool (__fastcall* tEmb_DelStorage)(void*, unsigned char, unsigned char, bool, bool, const char*);
        tEmb_DelStorage fnEmb_DelStorage = (tEmb_DelStorage)(B + 0x2FBF0);
        
        typedef void* (__fastcall* tEmb_AddStorage)(void*, unsigned char, void*, bool, int);
        tEmb_AddStorage fnEmb_AddStorage = (tEmb_AddStorage)(B + 0x2F410);

        char newMount[50];
        memcpy(newMount, pFixingItem, 50);

        bool hadOldMount = pData.hasMount;
        char oldMount[50] = {0};
        if (hadOldMount) {
          memcpy(oldMount, pData.itemData, 50);
        } else {
          g_MountTable.ClearSlot(slot);
        }
        
        if (!fnEmb_DelStorage(pPlayer, 0, bagStorageIndex, false, false, "CPlayer::pc_EquipPart() Mount")) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B + RVA::SendMsg_EquipPartResult))(pPlayer, 2);
          return;
        }
        
        if (hadOldMount) {
          if (!fnEmb_AddStorage(pPlayer, 0, oldMount, false, 0)) {
            AbortMountTransfer(pPlayer);
            return;
          }
          RemoveMountRidingEffects(B, pPlayer, pData, true);
        }
        
        *(unsigned char*)(newMount + 49) = 15;
        PlayerMountData& activeData = g_MountTable.GetOrActivate(slot);
        activeData.hasMount = true;
        activeData.isRiding = false;
        activeData.pMountContSF = nullptr;
        activeData.appliedBoosterSpeed = 0.0f;
        activeData.tableCode = tableCode;
        activeData.itemIndex = itemIndex;
        activeData.wSerial = *(unsigned short*)(newMount + 17);
        memcpy(activeData.itemData, newMount, 50);

        uint32_t charSerial = MountCharacterSerial(pPlayer);
        MountSystem::SetEquippedItem(charSerial, newMount);

        typedef void (__fastcall* tEmb_EquipLink)(void*);
        ((tEmb_EquipLink)(B + 0x31DC0))(pPlayer);

        uint16_t clientIndex = 0;
        memcpy(&clientIndex, (char*)pPlayer + 0x12, 2);
        if (!MountSystem::BeginAsyncTransfer(charSerial, clientIndex, true, hadOldMount,
                                             hadOldMount ? oldMount : nullptr, newMount) ||
            !RequestMountSave(pPlayer, false)) {
          MountSystem::CancelAsyncTransfer(charSerial);
          AbortMountTransfer(pPlayer);
          return;
        }
        return;
    }
  }
  Originalpc_EquipPart(pPlayer, pItem);
  if (pPlayer) {
    Mods::ItemLock::ReconcilePlayerLocks(pPlayer, true);
  }
}

void __fastcall Detour_pc_EmbellishPart(void *pPlayer, _STORAGE_POS_INDIV *pItem, unsigned short wChangeSerial) {
  if (pPlayer && pItem) {
    uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
    if (!Mods::ItemLock::CheckEmbellishItemAllowed(pPlayer, pItem->wItemSerial, wChangeSerial)) {
      typedef void (__fastcall* tSendMsg_EmbellishResult)(void*, unsigned char);
      ((tSendMsg_EmbellishResult)(B + RVA::SendMsg_EmbellishResult))(pPlayer, 10);
      return;
    }
  }
  Originalpc_EmbellishPart(pPlayer, pItem, wChangeSerial);
  if (pPlayer) {
    Mods::ItemLock::ReconcilePlayerLocks(pPlayer, true);
  }
}

void __fastcall Detour_pc_OffPart(void *pPlayer, _STORAGE_POS_INDIV *pItem) {
  if (pPlayer && pItem) {
    uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
    if (!Mods::ItemLock::CheckOffPartItemAllowed(pPlayer, pItem->byStorageCode, pItem->wItemSerial)) {
      typedef void (__fastcall* tSendMsg_OffPartResult)(void*, unsigned char);
      ((tSendMsg_OffPartResult)(B + RVA::SendMsg_OffPartResult))(pPlayer, 11);
      return;
    }

    size_t slot = 0;
    PlayerMountData *pDataPtr = TryGetMountSlot(pPlayer, slot) ? g_MountTable.FindActive(slot) : nullptr;
    if (pDataPtr && pDataPtr->hasMount) {
      PlayerMountData& pData = *pDataPtr;
      bool isMountUnequip =
          (pItem->byStorageCode == 1 || pItem->byStorageCode == 2) &&
          pItem->wItemSerial == pData.wSerial;

      if (isMountUnequip) {
        uint32_t charSerial = MountCharacterSerial(pPlayer);
        if (!MountSystem::CanTransfer(charSerial) || MountNativeSaveBusy(pPlayer) || pData.itemData[19]) {
          typedef void (__fastcall* SendResult)(void*, unsigned char);
          ((SendResult)(B+RVA::SendMsg_OffPartResult))(pPlayer, 5);
          return;
        }
        char oldMount[50];
        memcpy(oldMount, pData.itemData, 50);
        
        void* pBagList = (void*)((char*)pPlayer + 0x80B);
        typedef int (__fastcall* tGetIndexEmptyCon)(void*);
        tGetIndexEmptyCon fnGetIndexEmptyCon = (tGetIndexEmptyCon)(B + 0xC7490);
        int emptyIdx = fnGetIndexEmptyCon(pBagList);
        if (emptyIdx == 255) {
          typedef void (__fastcall* tSendMsg_OffPartResult)(void*, unsigned char);
          ((tSendMsg_OffPartResult)(B + RVA::SendMsg_OffPartResult))(pPlayer, 5); // Bag full
          return;
        }
        
        RemoveMountRidingEffects(B, pPlayer, pData, true);

        typedef void* (__fastcall* tEmb_AddStorage)(void*, unsigned char, void*, bool, int);
        tEmb_AddStorage fnEmb_AddStorage = (tEmb_AddStorage)(B + 0x2F410);
        if (!fnEmb_AddStorage(pPlayer, 0, oldMount, false, 0)) {
          AbortMountTransfer(pPlayer);
          return;
        }

        pData.hasMount = false;
        pData.tableCode = 0;
        pData.itemIndex = 0;
        pData.wSerial = 0;
        memset(pData.itemData, 0, 50);
        MountSystem::SetEquippedItem(charSerial, nullptr);
        
        typedef void (__fastcall* tCalcEquipSpeed)(void*);
        ((tCalcEquipSpeed)(B + RVA::CalcEquipSpeed))(pPlayer);

        typedef void (__fastcall* tEmb_EquipLink)(void*);
        ((tEmb_EquipLink)(B + 0x31DC0))(pPlayer);

        uint16_t clientIndex = 0;
        memcpy(&clientIndex, (char*)pPlayer + 0x12, 2);
        if (!MountSystem::BeginAsyncTransfer(charSerial, clientIndex, false, true, oldMount, nullptr) ||
            !RequestMountSave(pPlayer, false)) {
          MountSystem::CancelAsyncTransfer(charSerial);
          AbortMountTransfer(pPlayer);
          return;
        }
        return;
      }
    }
  }
  Originalpc_OffPart(pPlayer, pItem);
  if (pPlayer) {
    Mods::ItemLock::ReconcilePlayerLocks(pPlayer, true);
  }
}

void __fastcall Detour_pc_AlterItemSlotRequest(void *pPlayer, unsigned char byNum, void *pList) {
  Originalpc_AlterItemSlotRequest(pPlayer, byNum, pList);
  if (pPlayer) {
    Mods::ItemLock::ReconcilePlayerLocks(pPlayer, true);
  }
}

void __fastcall Detour_Emb_EquipLink(void *pPlayer) {
  if (!pPlayer) {
    if (OriginalEmb_EquipLink) OriginalEmb_EquipLink(pPlayer);
    return;
  }

  uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
  void* pUserDB = *(void**)((char*)pPlayer + 0x790);
  void* pParam = (char*)pPlayer + 0x7A0;
  uint16_t mountSerial = 0;
  bool hasMount = GetActiveMountSerial(pPlayer, mountSerial);

  int savedSlots[50];
  int savedCount = 0;
  if (hasMount && pUserDB) {
    typedef void*(__fastcall *tGetPtrItemStorage)(void*, uint16_t, uint8_t*);
    auto fnGetPtrItemStorage = (tGetPtrItemStorage)(B + RVA::CPlayerDB_GetPtrItemStorage);
    for (int i = 0; i < 50; ++i) {
      uint8_t* pLink = (uint8_t*)pPlayer + 0xA890 + i * 4;
      if (pLink[0] != 0xFF && *(uint16_t*)(pLink + 2) == mountSerial) {
        uint8_t storageCode = 0;
        if (!fnGetPtrItemStorage(pParam, mountSerial, &storageCode)) {
          savedSlots[savedCount++] = i;
          pLink[0] = 0xFF; // Temporarily hide from native Emb_EquipLink so it isn't popped.
        }
      }
    }
  }

  OriginalEmb_EquipLink(pPlayer);

  if (savedCount > 0 && pUserDB) {
    typedef char(__fastcall *tPushLink)(void*, int, uint16_t, bool);
    typedef char(__fastcall *tUpdateLinkSlot)(void*, uint8_t, uint8_t, uint16_t);
    auto fnPushLink = (tPushLink)(B + RVA::CPlayerDB_PushLink);
    auto fnUpdateLinkSlot = (tUpdateLinkSlot)(B + RVA::CUserDB_Update_LinkBoardSlot);
    for (int k = 0; k < savedCount; ++k) {
      int slot = savedSlots[k];
      fnPushLink(pParam, slot, mountSerial, false);
      fnUpdateLinkSlot(pUserDB, (uint8_t)slot, 4, kMountLinkDbKey);
    }
  }
}

void __fastcall Detour_pc_AlterLinkBoardSlotRequest(void *pPlayer, uint8_t byNum, void *pList, uint8_t byLBLock) {
  void* pUserDB = pPlayer ? *(void**)((char*)pPlayer + 0x790) : nullptr;
  uint16_t mountSerial = 0;
  if (!pPlayer || !pUserDB || !pList || byNum == 0 || !GetActiveMountSerial(pPlayer, mountSerial)) {
    Originalpc_AlterLinkBoardSlotRequest(pPlayer, byNum, pList, byLBLock);
    return;
  }

  uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
  void* pParam = (char*)pPlayer + 0x7A0;
  typedef void*(__fastcall *tGetPtrItemStorage)(void*, uint16_t, uint8_t*);
  typedef char(__fastcall *tPushLink)(void*, int, uint16_t, bool);
  typedef char(__fastcall *tUpdateLinkSlot)(void*, uint8_t, uint8_t, uint16_t);
  auto fnGetPtrItemStorage = (tGetPtrItemStorage)(B + RVA::CPlayerDB_GetPtrItemStorage);
  auto fnPushLink = (tPushLink)(B + RVA::CPlayerDB_PushLink);
  auto fnUpdateLinkSlot = (tUpdateLinkSlot)(B + RVA::CUserDB_Update_LinkBoardSlot);

  const AlterLinkSlotEntry* entries = reinterpret_cast<const AlterLinkSlotEntry*>(pList);
  AlterLinkSlotEntry filtered[50]{};
  uint8_t filteredCount = 0;
  uint8_t count = byNum <= 50 ? byNum : 50;

  for (uint8_t i = 0; i < count; ++i) {
    const AlterLinkSlotEntry& entry = entries[i];
    if (entry.byLinkCode == 4 && entry.wIndex == mountSerial && entry.bySlotIndex < 50) {
      uint8_t storageCode = 0;
      if (!fnGetPtrItemStorage(pParam, entry.wIndex, &storageCode)) {
        fnPushLink(pParam, entry.bySlotIndex, mountSerial, false);
        fnUpdateLinkSlot(pUserDB, entry.bySlotIndex, 4, kMountLinkDbKey);
        continue;
      }
    }
    filtered[filteredCount++] = entry;
  }

  Originalpc_AlterLinkBoardSlotRequest(pPlayer, filteredCount, filtered, byLBLock);
}

void __fastcall Detour_SendMsg_LinkBoardDownloadResult(void *pPlayer) {
  if (!pPlayer) return;
  void* pUserDB = *(void**)((char*)pPlayer + 0x790);
  if (!pUserDB) return;

  const uint16_t* pDbLinks = (const uint16_t*)((char*)pUserDB + 0x586);
  bool hasMountKey = false;
  for (int i = 0; i < 50; ++i) {
    if (pDbLinks[i] == kMountLinkDbKey) {
      hasMountKey = true;
      break;
    }
  }
  if (!hasMountKey) {
    OriginalSendMsg_LinkBoardDownloadResult(pPlayer);
    return;
  }

  uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
  typedef char(__fastcall *tUpdateLinkSlot)(void*, uint8_t, uint8_t, uint16_t);
  auto fnUpdateLinkSlot = (tUpdateLinkSlot)(B + RVA::CUserDB_Update_LinkBoardSlot);

  uint16_t mountSerial = 0;
  bool hasMount = GetActiveMountSerial(pPlayer, mountSerial);

  LinkBoardDownloadPacket sendPkt{};
  for (int i = 0; i < 50; ++i) {
    uint16_t raw = pDbLinks[i];
    sendPkt.wLinkBoard[i] = raw;
    if (raw == 0xFFFF) continue;
    uint16_t wCode = (raw >> 12) & 0x0F;
    if (wCode != 4) continue;
    if (raw == kMountLinkDbKey) {
      if (hasMount && mountSerial != 0) {
        sendPkt.wLinkBoard[i] = (uint16_t)((4u << 12) | (mountSerial & 0x0FFFu));
      } else {
        fnUpdateLinkSlot(pUserDB, (uint8_t)i, 0xFF, 0xFFFF);
        sendPkt.wLinkBoard[i] = 0xFFFF;
      }
      continue;
    }
    uint16_t wIndex = raw & 0x0FFF;
    uint8_t storageCode = (uint8_t)(wIndex >> 8);
    uint8_t storageIndex = (uint8_t)(wIndex & 0xFF);
    if (IsNativeStorageRange(storageCode, storageIndex)) {
      char* pStorage = *(char**)((char*)pPlayer + 0x4CF0 + (size_t)storageCode * 8);
      if (pStorage) {
        char* pListBase = *(char**)(pStorage + 0xC);
        if (pListBase) {
          char* pItem = pListBase + (size_t)storageIndex * 0x32;
          uint16_t itemSerial = *(uint16_t*)(pItem + 0x11);
          sendPkt.wLinkBoard[i] = (uint16_t)((4u << 12) | (itemSerial & 0x0FFFu));
        }
      }
    }
  }

  sendPkt.byLinkLock = *(uint8_t*)((char*)pUserDB + 0x5EA);
  memcpy(sendPkt.dwSkill, (char*)pUserDB + 0x5EB, sizeof(sendPkt.dwSkill));
  memcpy(sendPkt.dwForce, (char*)pUserDB + 0x5F3, sizeof(sendPkt.dwForce));
  memcpy(sendPkt.dwCharacter, (char*)pUserDB + 0x5FB, sizeof(sendPkt.dwCharacter));
  memcpy(sendPkt.dwAnimus, (char*)pUserDB + 0x603, sizeof(sendPkt.dwAnimus));
  sendPkt.dwInven = *(uint32_t*)((char*)pUserDB + 0x60B);
  memcpy(sendPkt.dwInvenWindow, (char*)pUserDB + 0x60F, sizeof(sendPkt.dwInvenWindow));

  void* pNetProcess = *(void**)(B + RVA::g_NetProcess);
  typedef int(__fastcall *tLoadSendMsg)(void*, unsigned int, const uint8_t*, const char*, uint16_t);
  auto fnLoadSendMsg = (tLoadSendMsg)(B + RVA::LoadSendMsg_Raw);
  if (pNetProcess && fnLoadSendMsg) {
    uint8_t byType[2] = {3, 45};
    uint16_t clientIndex = *(uint16_t*)((char*)pPlayer + 0x12);
    fnLoadSendMsg(pNetProcess, (unsigned int)clientIndex, byType,
                  reinterpret_cast<const char*>(&sendPkt), (uint16_t)sizeof(sendPkt));
  }
}

void __fastcall Detour_NetClose(void *pPlayer, bool bMoveOutLobby) {
  if (pPlayer) {
    Mods::ItemLock::OnPlayerNetClose(pPlayer);
    uintptr_t B = (uintptr_t)GetModuleHandle(NULL);
    PlayerMountData *pData = FindMountData(pPlayer);
    if (pData && pData->hasMount) {
      // Remove riding stats/booster and AF1F2 buff before CCharacter::Destroy
      // calls InitEffParam(&m_EP) and zeroes m_SFCont inside NetClose.
      RemoveMountRidingEffects(B, pPlayer, *pData, true);
    }
  }
  OriginalNetClose(pPlayer, bMoveOutLobby);
}

void __fastcall Detour_ExitUpdateDataToWorld(void *pPlayer) {
  if (pPlayer) {
    size_t slot = 0;
    if (TryGetMountSlot(pPlayer, slot)) {
      PlayerMountData *pData = g_MountTable.FindActive(slot);
      if (pData && pData->hasMount) {
        MountSystem::SetEquippedItem(MountCharacterSerial(pPlayer), pData->itemData);
        // NetClose already tore down riding effects before CCharacter::Destroy;
        // the later native logout snapshot owns both inventory and this mount.
      }
      g_MountTable.ClearSlot(slot);
    }
  }
  OriginalExitUpdateDataToWorld(pPlayer);
}

namespace {
struct ContEffectLoadResult {
  uint32_t serial = 0;
  uint16_t clientIndex = 0;
  bool hasRow = false;
  uint32_t hcf[5]{};
  uint32_t dcf[5]{};
};

Synaptix::BoundedMpscQueue<ContEffectLoadResult, 2048> g_ContEffectResults;

bool CheckContEffectOdbcDiag(SQLHSTMT stmt) {
  SQLCHAR state[8]{};
  SQLCHAR msg[512]{};
  SQLINTEGER native = 0;
  SQLSMALLINT msgLen = 0;
  bool connLost = false;
  for (SQLSMALLINT i = 1;; ++i) {
    SQLRETURN r = SQLGetDiagRecA(SQL_HANDLE_STMT, stmt, i, state, &native,
                                 msg, sizeof(msg), &msgLen);
    if (r == SQL_NO_DATA || !SQL_SUCCEEDED(r))
      break;
    if ((strcmp(reinterpret_cast<const char *>(state), "01000") == 0 &&
         native == 0) ||
        strcmp(reinterpret_cast<const char *>(state), "01003") == 0) {
      continue;
    }
    if (strncmp(reinterpret_cast<const char *>(state), "08", 2) == 0) {
      connLost = true;
    }
    char buf[640];
    sprintf_s(buf, "[ContEffect::AsyncDB] SQLSTATE=%s native=%ld: %s",
              reinterpret_cast<const char *>(state), (long)native,
              reinterpret_cast<const char *>(msg));
    SynaptixLog(buf);
  }
  return connLost;
}
} // namespace

int SynaptixHooks::Lua_ContEffectAsyncLoad(lua_State *L) {
  SynaptixPlayer *p = SynaptixPlayer::Check(L, 1);
  if (!p || !p->m_pPlayer) {
    lua_pushboolean(L, false);
    return 1;
  }

  size_t slot = 0;
  if (!TryGetMountSlot(p->m_pPlayer, slot)) {
    lua_pushboolean(L, false);
    return 1;
  }

  uint32_t serial = 0;
  memcpy(&serial, reinterpret_cast<const char *>(p->m_pPlayer) + 0x14,
         sizeof(serial));
  if (serial == 0 || serial == 0xFFFFFFFF) {
    lua_pushboolean(L, false);
    return 1;
  }

  uint16_t clientIndex = static_cast<uint16_t>(slot);
  bool queued = SynaptixCore::SubmitAsyncDbTask(
      [serial, clientIndex](void *rawHdbc) {
        ContEffectLoadResult res{};
        res.serial = serial;
        res.clientIndex = clientIndex;
        if (!rawHdbc) {
          g_ContEffectResults.TryPush(res);
          return;
        }
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawHdbc);
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
          g_ContEffectResults.TryPush(res);
          return;
        }
        SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);

        char sql[256];
        sprintf_s(sql,
                  "SELECT HCF8,HCF9,HCF10,HCF11,HCF12,DCF8,DCF9,DCF10,DCF11,"
                  "DCF12 FROM dbo.tbl_Synaptix_DB_ModContEffect WITH (NOLOCK) "
                  "WHERE Serial=%d",
                  static_cast<int32_t>(serial));
        SQLRETURN ret = SQLExecDirectA(
            stmt, reinterpret_cast<SQLCHAR *>(sql), SQL_NTS);
        bool resetConn = false;
        if (!SQL_SUCCEEDED(ret) && ret != SQL_NO_DATA) {
          resetConn = CheckContEffectOdbcDiag(stmt);
        } else if (SQL_SUCCEEDED(ret) && SQL_SUCCEEDED(SQLFetch(stmt))) {
          res.hasRow = true;
          for (int i = 0; i < 5; ++i) {
            SQLLEN ind = 0;
            uint32_t val = 0;
            if (SQL_SUCCEEDED(SQLGetData(stmt, (SQLUSMALLINT)(1 + i),
                                         SQL_C_ULONG, &val, sizeof(val),
                                         &ind)) &&
                ind != SQL_NULL_DATA) {
              res.hcf[i] = val;
            }
          }
          for (int i = 0; i < 5; ++i) {
            SQLLEN ind = 0;
            uint32_t val = 0;
            if (SQL_SUCCEEDED(SQLGetData(stmt, (SQLUSMALLINT)(6 + i),
                                         SQL_C_ULONG, &val, sizeof(val),
                                         &ind)) &&
                ind != SQL_NULL_DATA) {
              res.dcf[i] = val;
            }
          }
        }
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        if (resetConn) {
          SynaptixCore::ResetAsyncDbConnection();
        }
        g_ContEffectResults.TryPush(res);
      });

  lua_pushboolean(L, queued);
  return 1;
}

int SynaptixHooks::Lua_ContEffectAsyncSave(lua_State *L) {
  uint32_t serial = static_cast<uint32_t>(luaL_checkinteger(L, 1));
  if (serial == 0 || serial == 0xFFFFFFFF) {
    lua_pushboolean(L, false);
    return 1;
  }

  uint32_t hcf[5]{};
  uint32_t dcf[5]{};
  for (int i = 0; i < 5; ++i) {
    hcf[i] = static_cast<uint32_t>(luaL_optinteger(L, 2 + i, 0));
    dcf[i] = static_cast<uint32_t>(luaL_optinteger(L, 7 + i, 0));
  }

  bool queued = SynaptixCore::SubmitAsyncDbTask(
      [serial, hcf, dcf](void *rawHdbc) {
        if (!rawHdbc) {
          SynaptixLog("[ContEffect::AsyncDB] Save skipped: DB disconnected.");
          return;
        }
        SQLHDBC hdbc = static_cast<SQLHDBC>(rawHdbc);
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, hdbc, &stmt))) {
          return;
        }
        SQLSetStmtAttr(stmt, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);

        int32_t sSerial = static_cast<int32_t>(serial);
        std::ostringstream sql;
        sql << "IF EXISTS (SELECT 1 FROM dbo.tbl_Synaptix_DB_ModContEffect WHERE Serial="
            << sSerial << ") "
            << "UPDATE dbo.tbl_Synaptix_DB_ModContEffect SET "
            << "HCF8=" << hcf[0] << ",HCF9=" << hcf[1] << ",HCF10=" << hcf[2]
            << ",HCF11=" << hcf[3] << ",HCF12=" << hcf[4]
            << ",DCF8=" << dcf[0] << ",DCF9=" << dcf[1] << ",DCF10=" << dcf[2]
            << ",DCF11=" << dcf[3] << ",DCF12=" << dcf[4]
            << ",UpdateDate=GETDATE() WHERE Serial=" << sSerial
            << " ELSE INSERT INTO dbo.tbl_Synaptix_DB_ModContEffect "
               "(Serial,HCF8,HCF9,HCF10,HCF11,HCF12,DCF8,DCF9,DCF10,DCF11,DCF12) "
               "VALUES ("
            << sSerial << "," << hcf[0] << "," << hcf[1] << "," << hcf[2] << ","
            << hcf[3] << "," << hcf[4] << "," << dcf[0] << "," << dcf[1] << ","
            << dcf[2] << "," << dcf[3] << "," << dcf[4] << ")";

        std::string queryStr = sql.str();
        SQLRETURN ret = SQLExecDirectA(
            stmt, reinterpret_cast<SQLCHAR *>(const_cast<char *>(queryStr.c_str())),
            SQL_NTS);
        bool resetConn = false;
        if (!SQL_SUCCEEDED(ret) && ret != SQL_NO_DATA) {
          resetConn = CheckContEffectOdbcDiag(stmt);
        }
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        if (resetConn) {
          SynaptixCore::ResetAsyncDbConnection();
        }
      });

  lua_pushboolean(L, queued);
  return 1;
}

void SynaptixHooks::ProcessAsyncContEffects() {
  if (g_ContEffectResults.Empty())
    return;

  std::vector<ContEffectLoadResult> results;
  results.reserve(32);
  g_ContEffectResults.Drain(results, 64);
  if (results.empty() || !L_Main)
    return;

  uintptr_t base = SynaptixCore::GetExeBase();
  if (!base)
    return;

  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  if (!L_Main)
    return;

  for (const auto &res : results) {
    if (!res.hasRow || res.clientIndex >= 2532)
      continue;
    void *pPlayer = reinterpret_cast<void *>(
        base + RVA::g_Player +
        static_cast<uintptr_t>(res.clientIndex) * kMountPlayerStride);
    if (*reinterpret_cast<const uint8_t *>(reinterpret_cast<const char *>(pPlayer) + 0x750) == 0)
      continue;
    uint32_t liveSerial = 0;
    memcpy(&liveSerial, reinterpret_cast<const char *>(pPlayer) + 0x14,
           sizeof(liveSerial));
    if (liveSerial != res.serial)
      continue;

    int top = lua_gettop(L_Main);
    lua_getglobal(L_Main, "Synaptix_ContEffect_ApplyLoaded");
    if (lua_isfunction(L_Main, -1)) {
      SynaptixPlayer *pLua = static_cast<SynaptixPlayer *>(
          lua_newuserdata(L_Main, sizeof(SynaptixPlayer)));
      pLua->m_pPlayer = static_cast<CPlayer *>(pPlayer);
      luaL_getmetatable(L_Main, SynaptixPlayer::className);
      lua_setmetatable(L_Main, -2);
      for (int i = 0; i < 5; ++i)
        lua_pushinteger(L_Main, static_cast<lua_Integer>(res.hcf[i]));
      for (int i = 0; i < 5; ++i)
        lua_pushinteger(L_Main, static_cast<lua_Integer>(res.dcf[i]));
      if (lua_pcall(L_Main, 11, 0, 0) != 0) {
        const char *err = lua_tostring(L_Main, -1);
        printf("[Lua Error] Synaptix_ContEffect_ApplyLoaded: %s\n",
               err ? err : "unknown");
      }
    }
    lua_settop(L_Main, top);
  }
}

void SynaptixHooks::Register(lua_State *L) {
  if (!L)
    return;
  lua_getglobal(L, "Synaptix");
  if (lua_isnil(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "Synaptix");
  }
  static const luaL_Reg hooks_funcs[] = {
      {"SetFontOverride", SynaptixHooks::Lua_SetFontOverride},
      {"AddNativeGMCommand", SynaptixHooks::Lua_AddNativeGMCommand},
      {"ExecuteNative", SynaptixHooks::Lua_ExecuteNative},
      {"ContEffectAsyncLoad", SynaptixHooks::Lua_ContEffectAsyncLoad},
      {"ContEffectAsyncSave", SynaptixHooks::Lua_ContEffectAsyncSave},
      {NULL, NULL}};
  luaL_register(L, NULL, hooks_funcs);
  lua_pop(L, 1);

  // Synaptix::SynaptixContEffect::Register(L);
}

void SynaptixHooks::Install() {
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);

#define CHECK_HOOK(name, rva)                                                  \
  {                                                                            \
    MH_STATUS status =                                                         \
        MH_CreateHook((LPVOID)(base + rva), (LPVOID) & Detour_##name,          \
                      (LPVOID *)&Original##name);                              \
    if (status == MH_OK) {                                                     \
      status = MH_EnableHook((LPVOID)(base + rva));                            \
    }                                                                          \
    if (status != MH_OK) {                                                     \
      printf("[HOOKS] Hook " #name " FAILED at %p (Error: %d)\n",              \
             (void *)(base + rva), (int)status);                               \
    }                                                                          \
  }

#define CHECK_HOOK_EX(name, rva, detour, original)                             \
  {                                                                            \
    MH_STATUS status = MH_CreateHook((LPVOID)(base + rva), (LPVOID)detour,     \
                                     (LPVOID *)original);                      \
    if (status == MH_OK) {                                                     \
      status = MH_EnableHook((LPVOID)(base + rva));                            \
    }                                                                          \
    if (status != MH_OK) {                                                     \
      printf("[HOOKS] Hook " #name " FAILED at %p (Error: %d)\n",              \
             (void *)(base + rva), (int)status);                               \
    }                                                                          \
  }

  CHECK_HOOK(ChatAllRequest, RVA::ChatAllRequest);
  CHECK_HOOK(ChatCircleRequest, RVA::ChatCircleRequest);
  CHECK_HOOK(ChatMapRequest, RVA::ChatMapRequest);
  CHECK_HOOK(ChatCheatRequest, RVA::ChatCheatRequest);
  CHECK_HOOK(SendData_ChatTrans, RVA::SendData_ChatTrans); // Notice Interceptor
  CHECK_HOOK(CalcExp, RVA::CalcExp);
  CHECK_HOOK(AlterExp, RVA::AlterExp);
  CHECK_HOOK_EX(AlterExp_Animus, RVA::AlterExp_Animus, &Detour_AlterExp_Animus,
                &OriginalAlterExp_Animus_Hook);
  CHECK_HOOK(Emb_AlterStat, RVA::Emb_AlterStat);
  CHECK_HOOK(SetServerRate, RVA::SetServerRate);
  CHECK_HOOK(RegistCheatTableUnion, RVA::RegistCheatTableUnion);
  CHECK_HOOK(RegistCheatTableOnlyInternal, RVA::RegistCheatTableOnlyInternal);
  CHECK_HOOK(RegistCheatTable, RVA::RegistCheatTable);
  CHECK_HOOK(IsClassChangeableLv, RVA::IsClassChangeableLv);
  CHECK_HOOK(pc_CanSelectClassRequest, RVA::pc_CanSelectClassRequest);
  CHECK_HOOK(pc_SelectClassRequest, RVA::pc_SelectClassRequest);
  CHECK_HOOK(SendMsg_SelectClassResult, RVA::SendMsg_SelectClassResult);
  CHECK_HOOK(pc_EquipPart, RVA::pc_EquipPart);
  CHECK_HOOK(pc_EmbellishPart, RVA::pc_EmbellishPart);
  CHECK_HOOK(pc_OffPart, RVA::pc_OffPart);
  CHECK_HOOK(pc_AlterItemSlotRequest, RVA::pc_AlterItemSlotRequest);
  CHECK_HOOK(Emb_EquipLink, RVA::Emb_EquipLink);
  CHECK_HOOK(pc_AlterLinkBoardSlotRequest, RVA::pc_AlterLinkBoardSlotRequest);
  CHECK_HOOK(SendMsg_LinkBoardDownloadResult, RVA::SendMsg_LinkBoardDownloadResult);
  CHECK_HOOK(NetClose, RVA::NetClose);
  CHECK_HOOK(ExitUpdateDataToWorld, RVA::ExitUpdateDataToWorld);
  MountSystem::RegisterTransferCallback(&HandleMountTransferCompletion);
  if (MountSystem::InstallPersistence()) {
    struct MountBridge { uintptr_t rva; LPVOID detour; LPVOID* original; } bridges[] = {
      {0x1FD30, (LPVOID)&Detour_MountPlayerLoad, (LPVOID*)&OriginalMountPlayerLoad},
      {0x9C0C0, (LPVOID)&Detour_MountBaseDownload, (LPVOID*)&OriginalMountBaseDownload},
      {0x2B7D0, (LPVOID)&Detour_MountPlayerLoop, (LPVOID*)&OriginalMountPlayerLoop}
    };
    bool ready = true;
    for (auto& bridge : bridges) {
      if (MH_CreateHook((LPVOID)(base+bridge.rva), bridge.detour, bridge.original) != MH_OK) { ready = false; break; }
    }
    if (ready) for (auto& bridge : bridges) {
      if (MH_EnableHook((LPVOID)(base+bridge.rva)) != MH_OK) { ready = false; break; }
    }
    if (!ready) {
      for (auto& bridge : bridges) if (*bridge.original) {
        MH_DisableHook((LPVOID)(base+bridge.rva)); MH_RemoveHook((LPVOID)(base+bridge.rva));
      }
      MountSystem::UninstallPersistence();
      SynaptixLog("[MountSystem] Persistence bridge installation failed; mount transfers disabled.");
    }
  }
  CHECK_HOOK(GetSkillLv, RVA::GetSkillLv);
  CHECK_HOOK(EquipSF_IsEnableSkill, RVA::EquipSF_IsEnableSkill);
  CHECK_HOOK(EquipSF_StartContSF, RVA::EquipSF_StartContSF);
  CHECK_HOOK(EquipSF_EndContSF, RVA::EquipSF_EndContSF);
  CHECK_HOOK(BreakCloakBooster, RVA::BreakCloakBooster);
  CHECK_HOOK(SendMsg_AddEffect, RVA::SendMsg_AddEffect);
  CHECK_HOOK(UpdateSFCont, RVA::UpdateSFCont);

  // Install ContEffect Mod Hooks (Moved to SynaptixExtension)
  // SynaptixContEffect::Install();

  HMODULE hGdi32 = GetModuleHandleA("gdi32.dll");
  if (hGdi32) {
    MH_CreateHook(GetProcAddress(hGdi32, "CreateFontA"), &Detour_CreateFontA,
                  (LPVOID *)&OriginalCreateFontA);
    MH_EnableHook(GetProcAddress(hGdi32, "CreateFontA"));
  }

  // Use Direct Assignment instead of Hook if no detour needed
  OriginalRegistCheat =
      (tRegistCheat)((uintptr_t)GetModuleHandle(NULL) + RVA::RegistCheat);

  // Initial Discovery
  // Removed DiscoverNationContext(); to prevent double registration error
}
