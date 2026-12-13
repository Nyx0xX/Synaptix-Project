#pragma once

namespace Mods {
namespace DiscordRPC {

void Init(const char *applicationId, const char *serverName);
void UpdatePlayers(int count, int maxCount);
void UpdateState(const char *state);
void Shutdown();

} // namespace DiscordRPC
} // namespace Mods
