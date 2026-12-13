#ifndef SYNAPTIX_MEMORY_H
#define SYNAPTIX_MEMORY_H

#include "core/Globals.h"
#include <vector>


extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

class SynaptixMemory {
public:
  static void Register(lua_State *L);
  static void InstallHooks(); // Memory Optimization Hooks

public:
  static int Lua_WriteInt(lua_State *L);
  static int Lua_ReadInt(lua_State *L);
  static int Lua_ReadByte(lua_State *L);
  static int Lua_WriteByte(lua_State *L);
  static int Lua_WriteBytes(lua_State *L);  // Helper for byte arrays
  static int Lua_WriteDouble(lua_State *L); // Support for 8-byte doubles
};

#endif // SYNAPTIX_MEMORY_H
