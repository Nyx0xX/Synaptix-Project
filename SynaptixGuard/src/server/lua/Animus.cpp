#include "lua/Animus.h"
#include "addresses/RVA.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "lua/Player.h"

// External Global Lua State
extern lua_State *L_Main;

#include <mutex>
extern std::recursive_mutex g_LuaMutex;
tAlterExp_Animus OriginalAlterExp_Animus = NULL;

void __fastcall SynaptixAnimus::Detour_AlterExp(void *pPlayer, long long exp) {

  if (exp > 0) {
    // 1. Resolve Real Player (Proxy Link) - Ghost Protection
    void *pTarget = pPlayer;
    uintptr_t addr = (uintptr_t)pPlayer;
    uintptr_t base = SynaptixCore::GetExeBase();
    uintptr_t end = SynaptixCore::GetExeEnd();

    if (addr >= base && addr <= end) {
      // Accessing SynaptixCore::g_PlayerList
      for (void *pReal : SynaptixCore::g_PlayerList) {
        if ((uintptr_t)pReal > end) {
          pTarget = pReal;
          break;
        }
      }
    }

    // 2. Calculate Rate using Real Player (or Proxy)
    if (L_Main && pTarget) {
      std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
      lua_getglobal(L_Main, "GetServerRate");
      if (lua_isfunction(L_Main, -1)) {
        SynaptixPlayer *pLua =
            (SynaptixPlayer *)lua_newuserdata(L_Main, sizeof(SynaptixPlayer));
        pLua->m_pPlayer = (CPlayer *)pTarget;
        luaL_getmetatable(L_Main, SynaptixPlayer::className);
        lua_setmetatable(L_Main, -2);

        lua_pushstring(L_Main, "Animus"); // Type

        if (lua_pcall(L_Main, 2, 1, 0) == 0) {
          if (lua_isnumber(L_Main, -1)) {
            double multiplier = lua_tonumber(L_Main, -1);
            exp = (long long)((double)exp * multiplier);
          }
        }
        lua_pop(L_Main, 1); // Pop result or error
      } else {
        lua_pop(L_Main, 1);
      }
    }
  }

  if (OriginalAlterExp_Animus)
    OriginalAlterExp_Animus(pPlayer, exp);
}

int SynaptixAnimus::GetLevel(lua_State *L) {
  SynaptixPlayer *p = (SynaptixPlayer *)luaL_checkudata(L, 1, "SynaptixPlayer");
  if (!p || !p->m_pPlayer)
    return 0;

  __try {
      if (IsBadReadPtr(p->m_pPlayer, 8)) return 0;

      // Dereference CPlayer + Offset::AnimusPtr to get CAnimus*
      void *pAnimus = *(void **)((uintptr_t)p->m_pPlayer + Offset::AnimusPtr);
      if (!pAnimus || IsBadReadPtr(pAnimus, 8)) {
        lua_pushinteger(L, 0); // No Animus
        return 1;
      }

      uintptr_t base = (uintptr_t)GetModuleHandle(NULL);
      typedef int(__fastcall * tGetAnimusLevel)(void *pAnimus);
      tGetAnimusLevel fpGetAnimusLevel = (tGetAnimusLevel)(base + RVA::GetAnimusLevel);

      if (fpGetAnimusLevel) {
          lua_pushinteger(L, fpGetAnimusLevel(pAnimus));
          return 1;
      }
  } __except(EXCEPTION_EXECUTE_HANDLER) {
      // Return 0 on crash
  }

  lua_pushinteger(L, 0);
  return 1;
}
