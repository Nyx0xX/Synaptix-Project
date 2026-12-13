#pragma once
#include "protocol/Protocol.h"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Global Map Count (read from Map_Data.spt at boot)
extern int g_SynaptixMapCount;
// Discord RPC config cache — populated by Lua, sent to client
extern std::vector<char> g_DiscordRpcConfigCache;

namespace Synaptix {

struct SessionData {
  std::string accountID;
  int grade;
  int subGrade;
  bool isPremium;
  bool isValidated;
};

class ModSyncServer {
public:
  static ModSyncServer &Get();

  void Start(int port);
  void Stop();

  // Mapping IP to SessionData
  bool GetSessionByIP(const std::string &ip, SessionData &outData);
  void UpdateSession(const std::string &ip, const SessionData &data);
  void ClearSession(const std::string &ip);

private:
  ModSyncServer();
  ~ModSyncServer();

  struct Impl;
  std::unique_ptr<Impl> m_pImpl;

  std::map<std::string, SessionData> m_SessionMap;
  std::mutex m_SessionMutex;
};

} // namespace Synaptix
