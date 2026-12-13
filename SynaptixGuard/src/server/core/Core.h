#pragma once
#include "core/Globals.h"
#include <vector>
#include <string>

class SynaptixCore {
public:
  // Global Player Registry (for Ghost/Proxy logic)
  static std::vector<void *> g_PlayerList;
  static void AddPlayer(void *pPlayer);
  static void RemovePlayer(void *pPlayer);
  static void *GetPlayerBySerial(unsigned int dwSerial);

  // Core Functionality
  static void Start();
  static void Install();
  static int Native_GetLevel(void *pPlayer);
  static int GetMinLevel_3rdClass();
  static int GetMinLevel_MasterSkill();
  static void ResolveRates(); // Dynamic Resolution of Rate Globals
  static void DeployDatabaseConfig(); // Synchronous Data Source setup
  static int GetCoreMode();     // Checks Synaptix.CoreMode (1=Release, 2=Dev)
  static bool IsDebugMode();    // Wrapper for CoreMode == 2
  static void SetDebugMode(bool enable);
  static void SetGlobalRate(const char *type, float value); // Setter for Lua
  static void ReapplyRates(); // Re-apply cached rates (Post-Native Call)

  // Memory Bounds
  static uintptr_t GetExeBase();
  static uintptr_t GetExeEnd();

  // Session Token (from Command Line /synx:)
  static void SetSessionToken(const char *token);
  static const char *GetSessionToken();
  static void ClearSessionToken();

  // Lazy Initialization
  static void SetupTriggerHook();
  
  // File Path Utilities
  static std::string GetAbsoluteFilePath(const std::string& relativePath);
};
