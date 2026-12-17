#pragma once
// Server-side AutoReconnect mod (Mods::AutoReconnect).
// Runs an in-process Schannel TLS 1.2+ bridge listener feeding the local ZoneServer native
// game gate (127.0.0.1:<NativeBackendPort>) with retained native sockets, bounded replay journals,
// ZoneEngine ring/dispatch observers, and native DTradeInit safety.
//
// Shutdown safety:
//   * Start() / Stop() run strictly OUTSIDE DllMain loader lock.
//   * SignalShutdown() is signal-only (no thread join) and safe inside DLL_PROCESS_DETACH.

#include <cstdint>

struct lua_State;

namespace Mods {
namespace AutoReconnect {

// Installs hooks/observers and starts the TLS listener when policy is enabled and valid.
// Fail-closed: if policy is disabled or certificate loading fails, installs zero hooks and
// leaves native ZoneServer networking 100% unchanged.
void Install();

// Graceful shutdown outside loader lock (cancels I/O, joins reactor worker, clears observers).
void Stop();

// Signal-only shutdown for DLL_PROCESS_DETACH (NEVER joins threads or initializes SSPI).
void SignalShutdown();

bool IsEnabled();
bool IsRunning();

// Lua C binding: apply_auto_reconnect_policy() reads System_Mod_AutoReconnect.Config.
int Lua_ApplyAutoReconnectPolicy(lua_State* L);

// Non-consuming ClientLineAnalysis observer wired in RightClickBuff.cpp::Detour_ClientLineAnalysis.
// Observes [1, 6] MoveLobbyRequest and [3, 41] ExitWorldRequest to disarm field recovery.
// Always returns false (never swallows native packets).
bool ObserveClientLinePacket(unsigned int clientIndex, uint8_t byType0, uint8_t byType1);

// Standardized signature matching Contract Freeze v1 addendum (#175).
bool OnClientPacket(void* pPlayer, uint8_t byType, uint8_t bySubType,
                    const uint8_t* body, uint32_t bodyLen);

} // namespace AutoReconnect
} // namespace Mods
