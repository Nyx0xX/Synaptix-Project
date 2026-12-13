#pragma once
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// Function Pointer Definition
typedef void(__fastcall *tAlterExp_Animus)(void *pPlayer, long long exp);
extern tAlterExp_Animus OriginalAlterExp_Animus;

class SynaptixAnimus {
public:
  // Hooks
  static void __fastcall Detour_AlterExp(void *pPlayer, long long exp);

  // Lua Bindings (Methods for 'player' object related to Animus)
  static int GetLevel(lua_State *L); // player:GetAnimusLevel()
};
