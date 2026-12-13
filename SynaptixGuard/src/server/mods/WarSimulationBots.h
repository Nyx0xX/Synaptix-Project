#pragma once

struct lua_State;

namespace Mods {
namespace WarSimulationBots {

/// Installs CMainThread::OnRun, CNetworkEX::OtherShapeRequest, and ProcessCheatCommand hooks.
void Install();

/// Reads System_Mod_WarSimulationBots.Config from Lua and updates the C++ runtime policy.
int Lua_ApplyWarSimulationBotsPolicy(lua_State* L);

/// Dispatches an in-game %bot command received from Lua Server_OnCommand.
int Lua_BotCommand(lua_State* L);

} // namespace WarSimulationBots
} // namespace Mods
