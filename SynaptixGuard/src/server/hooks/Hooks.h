#pragma once
#include <stdint.h>
#pragma once
#include <stdint.h>
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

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
  static void DiscoverNationContext();

  // Universal Bridge (Native -> Synaptix -> Lua)
  static __int64 __fastcall NativeGMCommandBridge(void *pPlayer);
  
  // Internal Helper
  static void ProcessQueuedCommands();
};
