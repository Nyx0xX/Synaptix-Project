#pragma once

struct lua_State;

namespace Mods {
namespace WarSimulationBots {

/// Installs CMainThread::OnRun, CNetworkEX::OtherShapeRequest, and ProcessCheatCommand hooks.
void Install();

/// Installs ONLY the shared ProcessCheatCommand (0x20DB80) GM dispatcher hook
/// so licensed GM-command mods operate even when WarSimulationBots is not entitled.
void InstallGmDispatcher();

/// Reads System_Mod_WarSimulationBots.Config from Lua and updates the C++ runtime policy.
int Lua_ApplyWarSimulationBotsPolicy(lua_State* L);

/// Dispatches an in-game %bot command received from Lua Server_OnCommand.
int Lua_BotCommand(lua_State* L);

} // namespace WarSimulationBots
} // namespace Mods
