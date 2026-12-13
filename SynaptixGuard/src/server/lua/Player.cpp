#include "lua/Player.h"
#include "addresses/RVA.h"
#include "lua/Animus.h"
#include "core/Core.h"
#include "core/Globals.h" // MUST BE FIRST
#include "hooks/Hooks.h"
#include "net/Network.h"
#include <iostream>
#include <math.h>
#include <mutex>
#include <stdint.h>


extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// Global L_Main (External)
extern lua_State *L_Main;

const char *SynaptixPlayer::className = "SynaptixPlayer";

// =========================================================
// CLASS IMPLEMENTATION
// =========================================================

SynaptixPlayer::SynaptixPlayer(void *ptr) { m_pPlayer = (CPlayer *)ptr; }

extern std::recursive_mutex g_LuaMutex;

void SynaptixPlayer::OnGameLoop(void *pPlayer) {
  if (!L_Main)
    return;

  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);

  // 1. GLOBAL HEARTBEAT (No Player)
  if (!pPlayer) {
    lua_getglobal(L_Main, "OnLoop");
    if (lua_isfunction(L_Main, -1)) {
      lua_pushnil(L_Main);
      if (lua_pcall(L_Main, 1, 0, 0) != 0) {
        // const char *err = lua_tostring(L_Main, -1);
        // printf("[Lua Error] OnLoop: %s\n", err);
        lua_pop(L_Main, 1);
      }
    } else {
      lua_pop(L_Main, 1);
    }
    return;
  }

  // 2. PLAYER SPECIFIC LOOP
  lua_getglobal(L_Main, "OnLoop");
  if (!lua_isfunction(L_Main, -1)) {
    lua_pop(L_Main, 1);
    return;
  }

  SynaptixPlayer *pLuaPlayer =
      (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
  pLuaPlayer->m_pPlayer = (CPlayer *)pPlayer;

  luaL_getmetatable(L_Main, className);
  lua_setmetatable(L_Main, -2);

  if (lua_pcall(L_Main, 1, 0, 0) != 0) {
    lua_pop(L_Main, 1);
  }
}

// FACTORY: Get Player by Index
CPlayer *SynaptixPlayer::GetNative(int idx) {
  if (idx < 0 || idx >= 2532) {
    return NULL;
  }
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  uintptr_t pPlayerBase = base + RVA::g_Player;
  uintptr_t pPlayerAddr = pPlayerBase + (idx * 0xC6E0);

  if (IsBadReadPtr((void *)pPlayerAddr, 8)) {
    return NULL;
  }
  return (CPlayer *)pPlayerAddr;
}

int SynaptixPlayer::Get(lua_State *L) {
  unsigned int idx = (unsigned int)luaL_checkinteger(L, 1);
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);

  CPlayer *pNative = GetNative((int)idx);
  if (!pNative) {
    return 0;
  }

  uintptr_t pPlayerAddr = (uintptr_t)pNative;
  if (SynaptixCore::IsDebugMode())
    printf("[Synaptix] Player Get: ID=%d | Base=%p | Resolved=%p\n", idx,
           (void *)(base + RVA::g_Player), (void *)pPlayerAddr);

  // Push Userdata
  SynaptixPlayer *pLuaPlayer =
      (SynaptixPlayer *)lua_newuserdata(L, sizeof(SynaptixPlayer));
  pLuaPlayer->m_pPlayer = (CPlayer *)pPlayerAddr;

  luaL_getmetatable(L, className);
  lua_setmetatable(L, -2);

  return 1;
}

SynaptixPlayer *SynaptixPlayer::Check(lua_State *L, int n) {
  return (SynaptixPlayer *)luaL_checkudata(L, n, className);
}

int SynaptixPlayer::HasEffect(lua_State *L) {
  int effID = (int)luaL_checkinteger(L, 2);
  SynaptixPlayer *p = Check(L, 1);
  if (!p || !p->m_pPlayer) {
    lua_pushboolean(L, false);
    return 1;
  }

  // Call native _effect_parameter::GetEff_Have via RVA
  // Returns float: > 0.0f means effect is active
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  typedef float(__fastcall * tGetEff_Have)(void *pEP, unsigned int nParamIndex);
  tGetEff_Have fnGetEff_Have = (tGetEff_Have)(base + RVA::GetEff_Have);

  if (!fnGetEff_Have) {
    // Fallback: old stub behavior if RVA not found
    if (effID == 83 || effID == 81) {
      lua_pushboolean(L, true);
      return 1;
    }
    lua_pushboolean(L, false);
    return 1;
  }

  // CCharacter::m_EP is at offset 0x708 (verified from CCharacter constructor)
  constexpr uintptr_t OFFSET_EP = 0x708;
  void *pEP = (char *)p->m_pPlayer + OFFSET_EP;
  float fHave = fnGetEff_Have(pEP, (unsigned int)effID);

  lua_pushboolean(L, fHave > 0.0f);
  return 1;
}

// AutoLoot Implementation (Local Globals)
typedef void(__fastcall *tTakeItem)(void *pPlayer, CItemBox *pBox,
                                    unsigned __int16 wAddSerial);
static tTakeItem fTakeItem = NULL;
static CItemBox **g_pItemBoxBase = NULL;

int SynaptixPlayer::AutoLoot(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  CPlayer *pNativePlayer = p->m_pPlayer;

  if (!fTakeItem || !g_pItemBoxBase) {
    uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
    fTakeItem = (tTakeItem)(base + 0x7D7E0);
    g_pItemBoxBase = (CItemBox **)(base + 0xEA4130);
  }

  if (!fTakeItem || !g_pItemBoxBase || !*g_pItemBoxBase)
    return 0;

  CItemBox *pItemArray = *g_pItemBoxBase;
  int foundCount = 0;

  // Loop Limit: 5064
  for (int i = 0; i < 5064; i++) {
    CItemBox *pBox = &pItemArray[i];
    if (!pBox->m_bLive)
      continue;

    // Bypass Distance Check
    fTakeItem(pNativePlayer, pBox, 0xFFFF);
    foundCount++;
    if (foundCount > 10)
      break;
  }
  return 0;
}

int SynaptixPlayer::GetName(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    // Check if pointer is valid at all
    if (IsBadReadPtr(p->m_pPlayer, 8)) {
      if (SynaptixCore::IsDebugMode())
        printf("[Synaptix] GetName Error: Bad Player Pointer %p\n",
               p->m_pPlayer);
      lua_pushstring(L, "InvalidPtr");
      return 1;
    }

    // RU Server: Name is inside CPlayerDB (m_kDB) which starts at 0x7A0.
    // m_szName is at 0xA240 inside the DB. Total = 0xA9E0.
    const char *pName = (const char *)((uintptr_t)p->m_pPlayer + 0xA9E0);
    if (IsBadReadPtr(pName, 1)) {
      pName = "Unknown";
    }
    lua_pushstring(L, pName);
    return 1;
  }
  lua_pushstring(L, "NoPlayer");
  return 1;
}

int SynaptixPlayer::GetPosition(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    lua_pushnumber(L, p->m_pPlayer->m_fCurPos[0]);
    lua_pushnumber(L, p->m_pPlayer->m_fCurPos[1]);
    lua_pushnumber(L, p->m_pPlayer->m_fCurPos[2]);
    return 3;
  }
  return 0;
}

int SynaptixPlayer::GetAddress(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    lua_pushnumber(L, (double)(uintptr_t)p->m_pPlayer);
    return 1;
  }
  return 0;
}

// --- Money ---
typedef unsigned long long(__fastcall *tGetDalant)(void *pPlayer);
typedef void(__fastcall *tSetDalant)(void *pPlayer, unsigned long long val);

int SynaptixPlayer::GetMoney(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetDalant fGetDalant = (tGetDalant)(base + RVA::GetDalant);
  lua_pushnumber(L, (double)fGetDalant(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::SetMoney(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  double amount = luaL_checknumber(L, 2);
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tSetDalant fSetDalant = (tSetDalant)(base + RVA::SetDalant);
  fSetDalant(p->m_pPlayer, (unsigned __int64)amount);
  return 0;
}

int SynaptixPlayer::SetGrade(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  int grade = (int)luaL_checkinteger(L, 2);

  // Offset 0x754 (Confirmed via user IDA)
  *(BYTE *)((uintptr_t)p->m_pPlayer + 0x754) = (BYTE)grade;

  if (SynaptixCore::IsDebugMode())
    printf("[Synaptix] Character Grade forced to %d (Offset 0x754)\n", grade);

  return 0;
}

// --- Chat ---
// Uses Packet Injection to send System Notice (Yellow Text)
int SynaptixPlayer::SendSystemMessage(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  const char *msg = luaL_checkstring(L, 2);
  if (!p->m_pPlayer)
    return 0;

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);

  // Calculate Client Index
  // Formula: (pPlayer - g_PlayerBase) / sizeof(CPlayer)
  uintptr_t pPlayerBase = base + RVA::g_Player;
  uintptr_t pCurrent = (uintptr_t)p->m_pPlayer;

  if (pCurrent < pPlayerBase)
    return 0; // Safety

  int idx = (int)((pCurrent - pPlayerBase) / 0xC6E0);

  // Send System Notice Packet (Opcode 0x1102 - Standard Chat)
  SynaptixNetwork::InjectPacket((DWORD)idx, 0x1102, msg,
                                (WORD)(strlen(msg) + 1));

  return 0;
}

// --- Premium ---
int SynaptixPlayer::IsPremium(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  typedef bool(__fastcall * tIsPremium)(void *pPlayer);
  tIsPremium fIsPremium = (tIsPremium)(base + RVA::IsPremium);

  if (fIsPremium) {
    lua_pushboolean(L, fIsPremium(p->m_pPlayer));
    return 1;
  }
  return 0;
}

// --- GM Status ---
int SynaptixPlayer::IsGM(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;

  // Offset 0x751 (m_bOper)
  // If > 0, is GM.
  BYTE bOper = *(BYTE *)((uintptr_t)p->m_pPlayer + Offset::GMFlag);
  lua_pushboolean(L, bOper > 0);
  return 1;
}

int SynaptixPlayer::GetGrade(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;

  // RU Server: Grade is at 0x754 (Confirmed via user IDA)
  BYTE bGrade = *(BYTE *)((uintptr_t)p->m_pPlayer + 0x754);
  lua_pushinteger(L, bGrade);
  return 1;
}

// DIAGNOSTIC TOOL
int SynaptixPlayer::Debug_AnalyzePlayer(lua_State *L) {
  int idx = (int)luaL_checkinteger(L, 1);
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  uintptr_t pPlayerAddr = base + RVA::g_Player + (idx * 0xC6E0);

  printf("=== DEBUG ANALYZE (Client: %d) ===\n", idx);
  printf("Base: %p | RVA::g_Player: %llX\n", (void *)base, RVA::g_Player);
  printf("Calculated CPlayer Address: %p\n", (void *)pPlayerAddr);

  if (IsBadReadPtr((void *)pPlayerAddr, 0xC6E0)) {
    printf("!! CRITICAL: Bad Read Pointer at CPlayer Address !!\n");
    return 0;
  }

  // Read Values
  BYTE bLoad = *(BYTE *)(pPlayerAddr + 0x750);
  BYTE bOper = *(BYTE *)(pPlayerAddr + Offset::GMFlag);
  BYTE bGrade = *(BYTE *)(pPlayerAddr + Offset::UserGrade);
  uint64_t vTable = *(uint64_t *)pPlayerAddr;

  printf(" [0x00] VTable: %llX\n", vTable);
  printf(" [0x750] m_bLoad: %d\n", bLoad);
  printf(" [0x751] m_bOper: %d\n", bOper);
  printf(" [0x754] m_byUserDgr: %d\n", bGrade);

  return 0;
}

// --- Stats ---
int SynaptixPlayer::GetLevel(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    __try {
      if (IsBadReadPtr(p->m_pPlayer, 8)) {
        lua_pushinteger(L, 1);
        return 1;
      }

      // IDA: m_Param (CPlayerDB) is at 0x7A0.
      // CPlayerDB + 0x18 = m_byLevel.
      // Absolute Offset: 0x7A0 + 0x18 = 0x7B8
      int level = *(unsigned char *)((uintptr_t)p->m_pPlayer + 0x7B8);

      if (level > 0 && level < 255) {
        lua_pushinteger(L, level);
        return 1;
      }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
  }
  lua_pushinteger(L, 1);
  return 1;
}

// Wrapper Typedefs used locally
typedef long long(__fastcall *tGetStat)(void *pPlayer);

int SynaptixPlayer::GetHP(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetStat f = (tGetStat)(base + RVA::GetHP);
  lua_pushnumber(L, (double)f(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::GetFP(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetStat f = (tGetStat)(base + RVA::GetFP);
  lua_pushnumber(L, (double)f(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::GetSP(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetStat f = (tGetStat)(base + RVA::GetSP);
  lua_pushnumber(L, (double)f(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::GetDefense(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetStat f = (tGetStat)(base + RVA::GetDP);
  lua_pushnumber(L, (double)f(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::GetMaxHP(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  // Guess 0x48E80
  tGetStat f = (tGetStat)(base + 0x48E80);
  lua_pushnumber(L, (double)f(p->m_pPlayer));
  return 1;
}

int SynaptixPlayer::GetMaxFP(lua_State *L) { return 0; }
int SynaptixPlayer::GetMaxSP(lua_State *L) { return 0; }

int SynaptixPlayer::Debug_DumpStats(lua_State *L) {
  printf("=== PLAYER STATS DUMP (Count: %llu) ===\n",
         SynaptixCore::g_PlayerList.size());

  uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
  tGetStat fpGetHP = (tGetStat)(base + RVA::GetHP);
  tGetStat fpGetFP = (tGetStat)(base + RVA::GetFP);
  tGetStat fpGetSP = (tGetStat)(base + RVA::GetSP);

  // Animus Helper Type
  typedef int(__fastcall * tGetAnimusLevel)(void *pAnimus);
  tGetAnimusLevel fpGetAnimusLevel =
      (tGetAnimusLevel)(base + RVA::GetAnimusLevel);

  // Premium Helper
  typedef bool(__fastcall * tIsPremium)(void *pPlayer);
  tIsPremium fpIsPremium = (tIsPremium)(base + RVA::IsPremium);

  for (void *p : SynaptixCore::g_PlayerList) {
    if (!p)
      continue;
    int lv = SynaptixCore::Native_GetLevel(p);
    long long hp = 0;
    long long fp = 0;
    long long sp = 0;
    int animus_lv = 0;
    bool is_prem = false;

    __try {
      if (fpGetHP)
        hp = fpGetHP(p);
      if (fpGetFP)
        fp = fpGetFP(p);
      if (fpGetSP)
        sp = fpGetSP(p);
      if (fpIsPremium)
        is_prem = fpIsPremium(p);

      // Animus Check
      void *pAnimus = *(void **)((uintptr_t)p + Offset::AnimusPtr);
      if (pAnimus && fpGetAnimusLevel) {
        animus_lv = fpGetAnimusLevel(pAnimus);
      }
    } __except (1) {
      printf("[Stats] Exception reading %p\n", p);
      continue;
    }

    printf("Player: %p | Lvl: %d | HP: %lld | FP: %lld | SP: %lld | Animus: %d "
           "| Prem: %d\n",
           p, lv, hp, fp, sp, animus_lv, is_prem);
  }
  return 0;
}

// =========================================================
// Global Rate Control (Lua Binding)
// =========================================================
int SetGlobalRate(lua_State *L) {
  const char *type = luaL_checkstring(L, 1);
  double val = luaL_checknumber(L, 2);
  SynaptixCore::SetGlobalRate(type, (float)val);
  return 0;
}

// =========================================================
// REGISTRATION
// =========================================================

void SynaptixPlayer::Debug_DumpMemory(int offset, int size) {
  if (!m_pPlayer)
    return;
  uintptr_t start = (uintptr_t)m_pPlayer + offset;

  printf("--- CHAR MEMORY DUMP (Offset: 0x%X, Size: %d) ---\n", offset, size);
  printf("Target Address: %p\n", (void *)start);

  if (IsBadReadPtr((void *)start, size)) {
    printf("!! ERROR: Memory region at %p is unreadable !!\n", (void *)start);
    return;
  }

  const unsigned char *data = (const unsigned char *)start;
  char hex[256], ascii[256];

  for (int i = 0; i < size; i += 16) {
    hex[0] = '\0';
    ascii[0] = '\0';
    for (int j = 0; j < 16; j++) {
      if (i + j < size) {
        char temp[16];
        sprintf_s(temp, "%02X ", data[i + j]);
        strcat_s(hex, temp);

        unsigned char c = data[i + j];
        if (c >= 32 && c <= 126) {
          temp[0] = c;
          temp[1] = '\0';
        } else {
          temp[0] = '.';
          temp[1] = '\0';
        }
        strcat_s(ascii, temp);
      } else {
        strcat_s(hex, "   ");
      }
    }
    printf("  %04X: %s | %s\n", i + offset, hex, ascii);
  }
  printf("-------------------------------------------\n");
}

int SynaptixPlayer::GetSerial(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    lua_pushinteger(L, p->m_pPlayer->m_dwObjSerial);
    return 1;
  }
  return 0;
}

int SynaptixPlayer::GetCharacterSerial(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (p && p->m_pPlayer) {
    // DB Serial in AoP is usually at offset 0x7A0 (Account Serial/Character
    // Serial)
    unsigned int dwCharSerial =
        *(unsigned int *)((uintptr_t)p->m_pPlayer + 0x7A0);
    lua_pushinteger(L, dwCharSerial);
    return 1;
  }
  return 0;
}

int SynaptixPlayer::Lua_DumpMemory(lua_State *L) {
  SynaptixPlayer *p = Check(L, 1);
  if (!p->m_pPlayer)
    return 0;
  int offset = (int)luaL_optinteger(L, 2, 0);
  int size = (int)luaL_optinteger(L, 3, 256);
  p->Debug_DumpMemory(offset, size);
  return 0;
}

void SynaptixPlayer::Register(lua_State *L) {
  // 1. Register Lua API
  luaL_newmetatable(L, className); // Pushes metatable

  luaL_Reg vals[] = {{"HasEffect", HasEffect},
                     {"Get", Get}, // Factory
                     {"AutoLoot", AutoLoot},
                     {"GetName", GetName},
                     {"GetSerial", GetSerial},
                     {"GetCharacterSerial", GetCharacterSerial},
                     {"GetPosition", GetPosition},
                     {"GetAddress", GetAddress},
                     {"GetMoney", GetMoney},
                     {"SetMoney", SetMoney},
                     {"SendSystemMessage", SendSystemMessage},
                     {"GetLevel", GetLevel},
                     {"GetHP", GetHP},
                     {"GetFP", GetFP},
                     {"GetSP", GetSP},
                     {"GetDefense", GetDefense},
                     {"GetAnimusLevel", SynaptixAnimus::GetLevel},
                     {"GetMaxHP", GetMaxHP},
                     {"GetMaxFP", GetMaxFP},
                     {"GetMaxSP", GetMaxSP},
                     {"IsPremium", IsPremium},
                     {"IsGM", IsGM},
                     {"GetGrade", GetGrade},
                     {"SetGrade", SetGrade},
                     {"Debug_AnalyzePlayer", Debug_AnalyzePlayer},
                     {"Debug_DumpStats", Debug_DumpStats},
                     {"DumpMemory", Lua_DumpMemory},
                     {"SetGlobalRate", SetGlobalRate},
                     {NULL, NULL}};
  luaL_register(L, NULL, vals);

  lua_pushvalue(L, -1);
  lua_setfield(L, -2, "__index");

  lua_pushstring(L, className);
  lua_setfield(L, -2, "__metatable");

  lua_pushvalue(L, -1);
  lua_setfield(L, LUA_GLOBALSINDEX, className);

  lua_pop(L, 1);

  if (SynaptixCore::IsDebugMode())
    printf("[Synaptix] API Registered: SynaptixPlayer\n");
}
