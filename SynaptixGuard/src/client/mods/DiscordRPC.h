#pragma once

// =========================================================
// CLIENT-SIDE DISCORD RICH PRESENCE
// =========================================================
// Communicates with the local Discord client via named pipe
// (IPC protocol) to show "Playing RF Online by Synaptix"
// on the PLAYER's Discord profile.
//
// Activated when RF_Online.bin runs (Synaptix.dll injected).
// NOT on the ZoneServer — so the operator's Discord stays
// clean.
// =========================================================

namespace Mods {
namespace DiscordRPC {

// -- Public API --------------------------------------------
// Init: spawns a background thread that connects to Discord
//        and sends SET_ACTIVITY every 15 seconds.
void Init(const char *applicationId);

// Shutdown: signals the thread to stop and closes the pipe.
void Shutdown();

} // namespace DiscordRPC
} // namespace Mods
