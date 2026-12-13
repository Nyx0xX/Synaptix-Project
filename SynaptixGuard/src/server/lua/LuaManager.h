#pragma once
#include "core/Globals.h"
#include <string>

// LuaManager class handles state initialization
// Note: lua_State definitions were moved to SynaptixGlobals.h
namespace Synaptix {
class LuaManager {
public:
  static void Init();
  static void Shutdown();
  static void Reload();
  static void RequestReload();
  static bool IsReloadPending();
  static void ClearCaches();
  static void ParseClientModConfig();
  static void ParseUIConfig();
  static lua_State *GetState();

  // Helper to execute file
  static bool ExecuteFile(const std::string &filepath);

  // Helper to trigger OnCommand event
  static bool OnCommand(void* pPlayer, const char *msg);

private:
  static lua_State *L;
  static bool m_bReloadPending;
  static void RegisterGlobals();
};
} // namespace Synaptix
