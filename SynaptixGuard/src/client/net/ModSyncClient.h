#pragma once
#include <vector>
#include <string>

namespace Core {
namespace Network {

// Initializes connection to Synaptix ModSyncServer (Port 10005)
// Now returns true if connection logic completes, regardless of auth status.
bool Start();

// Closes connection
void Stop();

// Internal Synchronization
bool SendSessionToken(const char *token);

// Sends Command to ModSyncServer (Port 10005)
// Standardized Opcodes: 300 (Credits), 400 (Strings), 500 (Maps), 103 (Auth/Token)
bool SendCommand(int type, long long value,
                 std::vector<char> *outResponse = nullptr);

// -- LEGACY SDK BINDINGS (Kept for Launcher Compatibility) --
struct SDK_ServerInfo {
  int ID;
  char Name[32];
  char IP[16];
  int Port;
  int Status;
};

void SetAuthHost(const char *host, int port);
bool Login(const char *user, const char *pass, char *outToken);
int GetServerList(SDK_ServerInfo *outServers, int maxCount);
bool LaunchGame(int serverID, const char *token, const char *gameExe);

} // namespace Network
} // namespace Core
