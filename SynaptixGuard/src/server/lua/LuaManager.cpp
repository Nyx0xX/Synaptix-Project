#include "lua/LuaManager.h"
#include "lua/UIConfig.h"
#include "protocol/UIConfigProtocol.h"
#include "mods/UpgradeRateAndProtection.h"
#include "mods/RightClickBuff.h"
#include "mods/ItemLock.h"
#include "mods/WarSimulationBots.h"
#include "mods/BuffExtension.h"
#include "mods/NpcBuffer.h"
#include "mods/ItemCollection.h"
#include "mods/AuctionHouse.h"
#include "mods/AutoReconnect.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "core/LicenseManager.h"
#include "hooks/Hooks.h"
#include "core/Logger.h" // [NEW] Required for Synaptix.Log
#include "lua/Memory.h"
#include "lua/Player.h"
#include "net/ModSyncServer.h"
#include <cstdio>
#include <mutex>

extern char g_FontOverride[64]; // Defined in SynaptixHooks.cpp (global scope)

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Synaptix {

extern std::vector<char> g_CreditsCache;
extern std::vector<char> g_StringOverridesCache;
extern std::vector<char> g_AnimusRankCache;
extern std::vector<char> g_ClientConfigCache;
extern std::vector<char> g_DiscordRpcConfigCache;

// Lua Binding: reload_upgrade_rates()
int Lua_ReloadUpgradeRates(lua_State *L) {
  Mods::UpgradeRateAndProtection::Install();
  return 0;
}

// Lua Binding: set_font("Consolas")
int Lua_SetFont(lua_State *L) {
  const char *fontName = luaL_checkstring(L, 1);
  strncpy_s(g_FontOverride, sizeof(g_FontOverride), fontName, 63);
  printf("[Synaptix] Font Override Set: %s\n", g_FontOverride);
  return 0;
}

int Lua_AddCredit(lua_State *L) {
  const char *role = luaL_checkstring(L, 1);
  const char *name = lua_tostring(L, 2);
  if (!name)
    name = "";

  size_t roleLen = strlen(role);
  size_t nameLen = strlen(name);
  if (roleLen > 255)
    roleLen = 255;
  if (nameLen > 255)
    nameLen = 255;

  if (g_CreditsCache.empty()) {
    g_CreditsCache.resize(4, 0); // 4-byte count header
  }

  g_CreditsCache.push_back((char)roleLen);
  g_CreditsCache.insert(g_CreditsCache.end(), role, role + roleLen);
  g_CreditsCache.push_back((char)nameLen);
  g_CreditsCache.insert(g_CreditsCache.end(), name, name + nameLen);

  (*(int *)g_CreditsCache.data()) += 1;

  return 0;
}

// Lua Binding: set_client_string(41, "Pyromancy")
int Lua_SetClientString(lua_State *L) {
  int stringID = (int)luaL_checkinteger(L, 1);
  const char *text = luaL_checkstring(L, 2);
  if (!text)
    text = "";

  size_t textLen = strlen(text);

  if (g_StringOverridesCache.empty()) {
    g_StringOverridesCache.resize(4, 0); // 4-byte count header
  }

  // Packet format per string: [stringID: 4 bytes] [len: 2 bytes] [string data]
  g_StringOverridesCache.insert(g_StringOverridesCache.end(), (char *)&stringID,
                                (char *)&stringID + 4);

  unsigned short sLen = (unsigned short)textLen;
  g_StringOverridesCache.insert(g_StringOverridesCache.end(), (char *)&sLen,
                                (char *)&sLen + 2);
  g_StringOverridesCache.insert(g_StringOverridesCache.end(), text,
                                text + textLen);

  // Increment count header
  (*(int *)g_StringOverridesCache.data()) += 1;

  // printf("[Synaptix] String Override Registered: 0x%X = %s\n", stringID,
  // text);
  return 0;
}

// Lua Binding: set_animus_rank(rank, level)
int Lua_SetAnimusRank(lua_State *L) {
  int rankID = (int)luaL_checkinteger(L, 1);
  int level = (int)luaL_checkinteger(L, 2);

  if (g_AnimusRankCache.empty()) {
    g_AnimusRankCache.resize(4, 0); // 4-byte count header
  }

  g_AnimusRankCache.push_back((char)rankID);
  g_AnimusRankCache.push_back((char)level);

  // Increment count header
  (*(int *)g_AnimusRankCache.data()) += 1;

  return 0;
}

// Lua Binding: set_discord_rpc_config("1336038725578395668")
int Lua_SetDiscordRpcConfig(lua_State *L) {
  const char *appId = luaL_checkstring(L, 1);
  if (!appId)
    return 0;

  g_DiscordRpcConfigCache.clear();
  g_DiscordRpcConfigCache.assign(appId, appId + strlen(appId) +
                                            1); // include null terminator

  if (SynaptixCore::IsDebugMode()) {
    printf("[Synaptix::DiscordRPC] Config cached: AppID = %s\n", appId);
  }
  return 0;
}

// Error Handler for Traceback
static int GlobalErrorHandler(lua_State *L) {
  if (!lua_isstring(L, 1))
    return 1;

  // Get debug.traceback
  lua_getglobal(L, "debug");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    return 1;
  }

  lua_getfield(L, -1, "traceback");
  if (!lua_isfunction(L, -1)) {
    lua_pop(L, 2);
    return 1;
  }

  lua_pushvalue(L, 1);   // error message
  lua_pushinteger(L, 2); // skip this handler frame
  lua_call(L, 2, 1);

  return 1;
}

// Synaptix.Log(msg, category) -> Binding
int Lua_SynaptixLog(lua_State *L) {
  const char *msg = luaL_checkstring(L, 1);
  const char *category = (lua_gettop(L) >= 2) ? lua_tostring(L, 2) : nullptr;

  bool validCategory = (category != nullptr && category[0] != '\0');
  if (validCategory) {
    for (const char *p = category; *p != '\0'; ++p) {
      unsigned char c = (unsigned char)*p;
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-')) {
        validCategory = false;
        break;
      }
    }
  }

  char logPath[256];
  if (validCategory) {
    snprintf(logPath, sizeof(logPath), "Synaptix\\Log_%s.log", category);
  } else {
    snprintf(logPath, sizeof(logPath), "Synaptix\\Synaptix_Async.log");
  }

  SynaptixLogger::AsyncLog(msg, logPath);

  // Also print to console in Debug Mode
  if (SynaptixCore::IsDebugMode())
    printf("[LUA::LOG] %s\n", msg);

  return 0;
}

lua_State *LuaManager::L = nullptr;
bool LuaManager::m_bReloadPending = false;

void LuaManager::Init() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  if (L)
    return; // Already initialized

  L = luaL_newstate();
  luaL_openlibs(L);

  // [PERFORMANCE] LuaJIT Incremental Garbage Collection Tuning
  // pause = 110: start collection when memory exceeds 110% of baseline (prevents GC backlog)
  // stepmul = 250: execute incremental GC steps 2.5x faster than allocation (eliminates stop-the-world spikes)
  lua_gc(L, LUA_GCSETPAUSE, 110);
  lua_gc(L, LUA_GCSETSTEPMUL, 250);

  RegisterGlobals();

  // Register Game Credits binding before loading Init.lua
  lua_register(L, "add_credit", Lua_AddCredit);
  lua_register(L, "set_font", Lua_SetFont);
  lua_register(L, "set_client_string", Lua_SetClientString);
  lua_register(L, "set_animus_rank", Lua_SetAnimusRank);
  lua_register(L, "set_discord_rpc_config", Lua_SetDiscordRpcConfig);
  lua_register(L, "reload_upgrade_rates", Lua_ReloadUpgradeRates);
  lua_register(L, "apply_right_click_buff_policy", Mods::RightClickBuff::Lua_ApplyRightClickBuffPolicy);
  lua_register(L, "apply_item_lock_policy", Mods::ItemLock::Lua_ApplyItemLockPolicy);
  lua_register(L, "apply_war_simulation_bots_policy", Mods::WarSimulationBots::Lua_ApplyWarSimulationBotsPolicy);
  lua_register(L, "synaptix_bot_command", Mods::WarSimulationBots::Lua_BotCommand);
  lua_register(L, "apply_buff_extension_policy", Mods::BuffExtension::Lua_ApplyBuffExtensionPolicy);
  lua_register(L, "apply_npc_buffer_policy", Mods::NpcBuffer::Lua_ApplyNpcBufferPolicy);
  lua_register(L, "npc_buffer_command", Mods::NpcBuffer::Lua_NpcBufferCommand);
  lua_register(L, "apply_item_collection_policy", Mods::ItemCollection::Lua_ApplyItemCollectionPolicy);
  lua_register(L, "apply_auction_house_policy", Mods::AuctionHouse::Lua_ApplyAuctionHousePolicy);
  lua_register(L, "apply_auto_reconnect_policy", Mods::AutoReconnect::Lua_ApplyAutoReconnectPolicy);
}

void LuaManager::Shutdown() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  UIConfig::Reset();
  if (L) {
    lua_close(L);
    L = nullptr;
  }
}

void LuaManager::ClearCaches() {
  g_CreditsCache.clear();
  g_StringOverridesCache.clear();
  g_AnimusRankCache.clear();
  g_ClientConfigCache.clear();
  g_DiscordRpcConfigCache.clear();
}

void LuaManager::ParseClientModConfig() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  const bool licensed = LicenseManager::IsLicensed();
  if (!L) {
    g_ClientConfigCache = licensed ? std::vector<char>{}
                                   : ModSyncServer::BuildDisabledClientConfigPayload();
    return;
  }

  g_ClientConfigCache.clear();
  g_ClientConfigCache.resize(4, 0); // 4-byte count header

  int count = 0;
  int top = lua_gettop(L);
  lua_getglobal(L, "ClientModConfig");
  if (lua_istable(L, -1)) {
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
      if (lua_isstring(L, -2)) {
        if (lua_tostring(L, -2)[0] == '@') { lua_pop(L, 1); continue; }
        const char *key = lua_tostring(L, -2);
        bool enabled = false;
        if (lua_isboolean(L, -1)) {
          enabled = lua_toboolean(L, -1) != 0;
        } else if (lua_isstring(L, -1)) {
          const char *val = lua_tostring(L, -1);
          enabled = (strcmp(val, "enable") == 0);
        }

        // Fail-closed intersection with active SynaptixLicense entitlements.
        enabled = enabled && licensed && LicenseManager::IsModAllowed(key);

        char nameBuf[32] = {0};
        strncpy_s(nameBuf, sizeof(nameBuf), key, _TRUNCATE);

        g_ClientConfigCache.insert(g_ClientConfigCache.end(), nameBuf,
                                   nameBuf + 32);
        g_ClientConfigCache.push_back(enabled ? 1 : 0);
        count++;
      }
      lua_pop(L, 1);
    }
    if (licensed && LicenseManager::IsModAllowed(UIConfigProtocol::Capability)) {
      char capability[32] = {};
      memcpy(capability, UIConfigProtocol::Capability, sizeof(UIConfigProtocol::Capability));
      g_ClientConfigCache.insert(g_ClientConfigCache.end(), capability, capability + 32);
      g_ClientConfigCache.push_back(1);
      count++;
    }
    *(int *)g_ClientConfigCache.data() = count;
  }
  lua_settop(L, top);

  if (count == 0 && !licensed) {
    g_ClientConfigCache = ModSyncServer::BuildDisabledClientConfigPayload();
  }
}

void LuaManager::ParseUIConfig() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  bool loaded = false;
  if (L) { lua_getglobal(L, "UIConfigLoadSucceeded"); loaded = lua_toboolean(L, -1) != 0; lua_pop(L, 1); }
  UIConfig::Parse(L, loaded);
}

void LuaManager::Reload() {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  // SAFE HOT-RELOAD: Keep the Lua VM alive.
  // We only clear runtime caches and re-execute scripts.
  // This is the standard approach used by production game servers
  // because destroying the VM while other threads use L_Main = crash.

  // 1. Clear Data Caches (Prevent duplicates on re-execution)
  ClearCaches();

  // 2. Re-execute boot scripts on the EXISTING Lua state.
  // All C++ bindings, metatables, and native registrations are preserved.
  ExecuteFile(
      SynaptixCore::GetAbsoluteFilePath("Synaptix/System/CoreConfig.lua"));
  ExecuteFile(SynaptixCore::GetAbsoluteFilePath("Synaptix/System/Init.lua"));

  // Re-parse client configuration after reload
  ParseClientModConfig();
  ParseUIConfig();

  m_bReloadPending = false;
}

void LuaManager::RequestReload() { m_bReloadPending = true; }

bool LuaManager::IsReloadPending() { return m_bReloadPending; }

lua_State *LuaManager::GetState() { return L; }

bool LuaManager::ExecuteFile(const std::string &filepath) {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  if (!L)
    return false;

  int top = lua_gettop(L);

  // 1. Push Error Handler
  lua_pushcfunction(L, GlobalErrorHandler);
  int msgh = lua_gettop(L);

  // 2. Load File (Syntax Check)
  if (luaL_loadfile(L, filepath.c_str()) != 0) {
    std::string err = lua_tostring(L, -1);
    // ANSI Red Bold for immediate console visibility
    printf("\033[1;31m[LUA::SYNTAX] ERROR in %s: %s\033[0m\n", filepath.c_str(),
           err.c_str());
    SynaptixLog(("[LUA::SYNTAX] ERROR in " + filepath + ": " + err).c_str());
    lua_settop(L, top);
    return false;
  }

  // 3. Protected Call
  if (lua_pcall(L, 0, LUA_MULTRET, msgh) != 0) {
    std::string err = lua_tostring(L, -1);
    printf("\033[1;31m[LUA::EXEC] ERROR in %s: %s\033[0m\n", filepath.c_str(),
           err.c_str());
    SynaptixLog(("[LUA::EXEC] ERROR in " + filepath + ": " + err).c_str());
    lua_settop(L, top);
    return false;
  }

  lua_settop(L, top);
  return true;
}

bool LuaManager::OnCommand(void *pPlayer, const char *msg) {
  std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
  if (!L || !pPlayer)
    return false;

  int top = lua_gettop(L);

  // 1. Push Error Handler
  lua_pushcfunction(L, GlobalErrorHandler);
  int msgh = lua_gettop(L);

  lua_getglobal(L, "Server_OnCommand");
  if (lua_isfunction(L, -1)) {
    // Push Player Userdata
    SynaptixPlayer *pLua =
        (SynaptixPlayer *)lua_newuserdata(L, sizeof(SynaptixPlayer));
    pLua->m_pPlayer = (CPlayer *)pPlayer;
    luaL_getmetatable(L, SynaptixPlayer::className);
    lua_setmetatable(L, -2);

    lua_pushstring(L, msg);

    // Call function with 2 arguments (Player object, msg string)
    // and use msgh for traceback
    if (lua_pcall(L, 2, 1, msgh) != 0) {
      std::string err = lua_tostring(L, -1);
      SynaptixLog(("[LUA::LOGIC] Server_OnCommand Error:\n" + err).c_str());
      lua_settop(L, top);
      return false; // Error, pass through
    }

    // Get result
    bool bHandled = false;
    if (lua_isboolean(L, -1)) {
      bHandled = lua_toboolean(L, -1);
    }
    lua_settop(L, top);
    return bHandled;
  } else {
    lua_settop(L, top);
  }
  return false;
}

void LuaManager::RegisterGlobals() {
  if (!L)
    return;

  // 1. Register GLOBAL Synaptix TABLE
  lua_newtable(L);

  // Bind Synaptix.RawLog (Avoid collision with Lua-side Synaptix.Log)
  lua_pushcfunction(L, Lua_SynaptixLog);
  lua_setfield(L, -2, "RawLog");

  lua_setglobal(L, "Synaptix");

  // 2. Register Sub-Modules
  // Synaptix.Memory
  lua_getglobal(L, "Synaptix");
  SynaptixMemory::Register(L);
  lua_pop(L, 1); // Pop Synaptix

  // 3. Register Player Binding (Core)
  SynaptixPlayer::Register(L);

  // 5. Register Hooks Binding (Commands/Font)
  SynaptixHooks::Register(L);

  // 6. Register ContEffect Mod (Shadow Buff Engine)
  // SynaptixContEffect::Register(L);

  if (SynaptixCore::IsDebugMode())
    printf("[Synaptix] API Registered: Synaptix.Log, Synaptix.Memory, "
           "SynaptixPlayer, SynaptixHooks\n");
}
} // namespace Synaptix
