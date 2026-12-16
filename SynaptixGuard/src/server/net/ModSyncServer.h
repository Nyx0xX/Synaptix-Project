#pragma once
#include "protocol/Protocol.h"
#include <functional>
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
  using ModEntitlementFn = std::function<bool(const std::string &)>;
  using LicenseActiveFn = std::function<bool()>;

  static ModSyncServer &Get();

  void Start(int port);
  void Stop();

  // Decoupled license entitlement hooks (defaults to allow-all when unset
  // so standalone ServerTests can run without linking synaptix_engine.lib).
  void SetEntitlementChecker(ModEntitlementFn modAllowedFn,
                             LicenseActiveFn licenseActiveFn = nullptr);
  void ClearEntitlementChecker();
  bool IsLicenseActive() const;
  bool IsFeatureEntitled(const std::string &modName) const;
  std::vector<char>
  ApplyClientConfigEntitlements(const std::vector<char> &rawConfig) const;

  static std::vector<char> BuildDisabledClientConfigPayload();
  static std::vector<char>
  FilterClientConfigPayload(const std::vector<char> &rawConfig,
                            bool licenseActive,
                            const ModEntitlementFn &modAllowedFn);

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

  mutable std::mutex m_EntitlementMutex;
  ModEntitlementFn m_ModAllowedFn;
  LicenseActiveFn m_LicenseActiveFn;
};

} // namespace Synaptix
