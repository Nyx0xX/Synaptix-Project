#include "core/LicenseManager.h"
#include "core/Core.h"
#include "core/Globals.h"
#include "lua/LuaManager.h"
#include "nativefix/ZoneEngineABI.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <windows.h>

extern lua_State *L_Main;
extern std::recursive_mutex g_LuaMutex;

namespace Synaptix {
namespace {

constexpr uint32_t kDefaultServerGraceHours = 72;
constexpr const char *kDefaultCacheDir = "Synaptix/Cache";
constexpr const char *kDefaultCacheStem = "guard-license";

struct LicenseStore {
  std::shared_mutex mutex;
  LicenseEntitlement snapshot{};
  std::string maskedHwid = "unavailable";
};

struct RefreshSync {
  std::mutex cvMutex;
  std::condition_variable cv;
};

// Intentionally immortal process-lifetime singletons so a detached refresh
// worker waking near ExitProcess/DLL_PROCESS_DETACH never accesses a destroyed
// mutex, condition_variable, or std::string.
LicenseStore &GetLicenseStore() {
  static LicenseStore *store = new LicenseStore();
  return *store;
}

std::atomic<RefreshSync *> g_RefreshSyncPtr{nullptr};
std::atomic<bool> g_RefreshRunning{false};
std::atomic<bool> g_RefreshStopRequested{false};

RefreshSync &GetOrInitRefreshSync() {
  RefreshSync *sync = g_RefreshSyncPtr.load(std::memory_order_acquire);
  if (sync) {
    return *sync;
  }
  RefreshSync *created = new RefreshSync();
  RefreshSync *expected = nullptr;
  if (g_RefreshSyncPtr.compare_exchange_strong(expected, created,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
    return *created;
  }
  delete created;
  return *expected;
}

struct LicenseConfig {
  std::string customerId;
  std::string cacheDirAbs;
  std::string licenseUrl;
};

std::string TrimAscii(const std::string &s) {
  size_t first = 0;
  while (first < s.size() &&
         (s[first] == ' ' || s[first] == '\t' || s[first] == '\r' ||
          s[first] == '\n')) {
    ++first;
  }
  size_t last = s.size();
  while (last > first &&
         (s[last - 1] == ' ' || s[last - 1] == '\t' || s[last - 1] == '\r' ||
          s[last - 1] == '\n')) {
    --last;
  }
  return s.substr(first, last - first);
}

bool IsAbsolutePath(const std::string &path) {
  if (path.size() >= 2 && path[1] == ':') {
    return true;
  }
  if (path.size() >= 2 &&
      ((path[0] == '\\' && path[1] == '\\') ||
       (path[0] == '/' && path[1] == '/'))) {
    return true;
  }
  return false;
}

std::string ReadEnvString(const char *name) {
  char buf[256] = {};
  const DWORD len = GetEnvironmentVariableA(name, buf, sizeof(buf));
  if (len == 0 || len >= sizeof(buf)) {
    return {};
  }
  return TrimAscii(std::string(buf, len));
}

LicenseConfig LoadLicenseConfig() {
  LicenseConfig cfg;
  std::string cacheDir = kDefaultCacheDir;

  {
    std::lock_guard<std::recursive_mutex> lock(g_LuaMutex);
    lua_State *L = LuaManager::GetState();
    if (!L) {
      L = L_Main;
    }
    if (L) {
      const int top = lua_gettop(L);
      lua_getglobal(L, "SynaptixConfig");
      if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "License");
        if (lua_istable(L, -1)) {
          lua_getfield(L, -1, "CustomerID");
          if (lua_isstring(L, -1)) {
            cfg.customerId = TrimAscii(lua_tostring(L, -1));
          }
          lua_pop(L, 1);

          lua_getfield(L, -1, "CacheDir");
          if (lua_isstring(L, -1)) {
            const std::string val = TrimAscii(lua_tostring(L, -1));
            if (!val.empty()) {
              cacheDir = val;
            }
          }
          lua_pop(L, 1);

          lua_getfield(L, -1, "LicenseUrl");
          if (lua_isstring(L, -1)) {
            cfg.licenseUrl = TrimAscii(lua_tostring(L, -1));
          }
          lua_pop(L, 1);
        }
        lua_pop(L, 1);
      }
      lua_settop(L, top);
    }
  }

  if (cfg.customerId.empty()) {
    cfg.customerId = ReadEnvString("SYNAPTIX_CUSTOMER_ID");
  }

  cfg.cacheDirAbs = IsAbsolutePath(cacheDir)
                        ? cacheDir
                        : SynaptixCore::GetAbsoluteFilePath(cacheDir);
  if (!cfg.cacheDirAbs.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(cfg.cacheDirAbs, ec);
  }

  return cfg;
}

std::string QueryMaskedHwidFromEngine() {
  char maskedBuf[SYNAPTIX_HWID_MAX_BYTES] = {};
  const int32_t rc = synaptix_engine_get_hwid(
      nullptr, 0, maskedBuf, static_cast<uint32_t>(sizeof(maskedBuf)));
  if (rc >= 0 && maskedBuf[0] != '\0') {
    const size_t len = strnlen(maskedBuf, sizeof(maskedBuf) - 1);
    return std::string(maskedBuf, len);
  }
  return "unavailable";
}

std::string FormatExpiryUtc(uint64_t expiresAt) {
  if (expiresAt == 0) {
    return "lifetime";
  }
  const time_t t = static_cast<time_t>(expiresAt);
  struct tm utcTm {};
  if (gmtime_s(&utcTm, &t) == 0) {
    char buf[32] = {};
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02dZ",
             utcTm.tm_year + 1900, utcTm.tm_mon + 1, utcTm.tm_mday,
             utcTm.tm_hour, utcTm.tm_min, utcTm.tm_sec);
    return std::string(buf);
  }
  return std::to_string(expiresAt);
}

void LogLicenseSummary(const LicenseEntitlement &snap,
                       const std::string &customerId,
                       const std::string &maskedHwid) {
  char line[512] = {};
  const std::string expiry = FormatExpiryUtc(snap.expiresAt);
  const char *cacheTag = snap.fromCache ? "offline-cache" : "online";
  const char *stateTag = snap.IsLicensed() ? "ACTIVE" : "DENIED";

  if (snap.allowAllMods) {
    snprintf(line, sizeof(line),
             "[License] Status=%s Outcome=%s(%u) Customer=%s HWID=%s "
             "Source=%s Rev=%llu Expires=%s Mods=* (%u)",
             stateTag, LicenseEntitlement::OutcomeToString(snap.outcomeCode),
             snap.outcomeCode,
             customerId.empty() ? "<unset>" : customerId.c_str(),
             maskedHwid.c_str(), cacheTag,
             static_cast<unsigned long long>(snap.revision), expiry.c_str(),
             snap.allowedModsCount);
  } else {
    snprintf(line, sizeof(line),
             "[License] Status=%s Outcome=%s(%u) Customer=%s HWID=%s "
             "Source=%s Rev=%llu Expires=%s Mods=%u",
             stateTag, LicenseEntitlement::OutcomeToString(snap.outcomeCode),
             snap.outcomeCode,
             customerId.empty() ? "<unset>" : customerId.c_str(),
             maskedHwid.c_str(), cacheTag,
             static_cast<unsigned long long>(snap.revision), expiry.c_str(),
             snap.allowedModsCount);
  }
  SynaptixLog(line);

  if (snap.modsTruncated) {
    SynaptixLog(
        "[License] WARNING: allowed_mods list exceeded ABI buffer and was "
        "truncated; unlisted mods remain fail-closed.");
  }

  if (!snap.IsLicensed() && !snap.message.empty()) {
    char msgLine[384] = {};
    snprintf(msgLine, sizeof(msgLine), "[License] Detail: %s",
             snap.message.c_str());
    SynaptixLog(msgLine);
  }
}

void RefreshWorkerLoop(uint32_t intervalHours) {
  const uint32_t safeHours = (intervalHours == 0) ? 6u : intervalHours;
  const auto waitDuration = std::chrono::hours(safeHours);
  RefreshSync &sync = GetOrInitRefreshSync();

  while (!g_RefreshStopRequested.load(std::memory_order_acquire)) {
    {
      std::unique_lock<std::mutex> lock(sync.cvMutex);
      sync.cv.wait_for(lock, waitDuration, [] {
        return g_RefreshStopRequested.load(std::memory_order_acquire);
      });
    }
    if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
      break;
    }
    LicenseManager::VerifyNow();
  }
}

} // namespace

bool LicenseManager::InitializeAndVerify() {
  (void)GetLicenseStore();
  (void)GetOrInitRefreshSync();
  g_RefreshStopRequested.store(false, std::memory_order_release);
  const bool licensed = VerifyNow();
  StartRefreshWorker(6);
  return licensed;
}

bool LicenseManager::VerifyNow() {
  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  const LicenseConfig cfg = LoadLicenseConfig();
  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  const std::string maskedHwid = QueryMaskedHwidFromEngine();
  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  LicenseEntitlement next{};

  if (cfg.customerId.empty()) {
    next.allowed = false;
    next.guardEnabled = false;
    next.outcomeCode = SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT;
    next.message =
        "CustomerID is not configured (SynaptixConfig.License.CustomerID / "
        "SYNAPTIX_CUSTOMER_ID).";
  } else {
    SynaptixLicenseRequest req{};
    req.abi_version = SYNAPTIX_LICENSE_ABI_VERSION;
    req.grace_override_hours = kDefaultServerGraceHours;
    req.customer_id = cfg.customerId.c_str();
    req.license_url =
        cfg.licenseUrl.empty() ? nullptr : cfg.licenseUrl.c_str();
    req.pubkey_hex = nullptr; // Use official Ed25519 pubkey embedded in Rust
    req.cache_dir =
        cfg.cacheDirAbs.empty() ? nullptr : cfg.cacheDirAbs.c_str();
    req.cache_stem = kDefaultCacheStem;
    req.server_hwid = nullptr; // Auto-detect canonical server HWID in Rust

    SynaptixLicenseResult res{};
    const int32_t rc = synaptix_engine_verify_license(&req, &res);

    // Bail out immediately if Shutdown() fired while network/cache FFI ran.
    if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
      return false;
    }

    if (rc != 0 || res.abi_version != SYNAPTIX_LICENSE_ABI_VERSION) {
      next.allowed = false;
      next.guardEnabled = false;
      next.outcomeCode = SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT;
      char errBuf[128] = {};
      snprintf(errBuf, sizeof(errBuf),
               "License verification ABI call failed (rc=%d, abi=%u).", rc,
               res.abi_version);
      next.message = errBuf;
    } else {
      next.outcomeCode = res.outcome_code;
      next.allowed = (res.allowed != 0);
      next.guardEnabled = (res.guard_enabled != 0);
      next.fromCache = (res.from_cache != 0);
      next.modsTruncated = (res.mods_truncated != 0);
      next.allowedModsCount = res.allowed_mods_count;
      next.expiresAt = res.expires_at;
      next.revision = res.revision;
      next.cachedAt = res.cached_at;

      const size_t msgLen =
          strnlen(res.message, SYNAPTIX_LICENSE_MAX_MSG_BYTES - 1);
      next.message.assign(res.message, msgLen);

      const size_t modsLen =
          strnlen(res.allowed_mods, SYNAPTIX_LICENSE_MAX_MODS_BYTES - 1);
      const std::string modsCopy(res.allowed_mods, modsLen);
      next.SetAllowedModsList(modsCopy.c_str());

      if (next.allowed && !next.guardEnabled && next.message.empty()) {
        next.message = "License valid but guard_server product is disabled.";
      }
    }
  }

  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  {
    LicenseStore &store = GetLicenseStore();
    std::unique_lock<std::shared_mutex> lock(store.mutex);
    store.snapshot = next;
    store.maskedHwid = maskedHwid;
  }

  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  LogLicenseSummary(next, cfg.customerId, maskedHwid);

  if (g_RefreshStopRequested.load(std::memory_order_acquire)) {
    return false;
  }

  // Immediately propagate latest license entitlements to 701 ClientConfigCache.
  LuaManager::ParseClientModConfig();

  return next.IsLicensed();
}

void LicenseManager::StartRefreshWorker(uint32_t intervalHours) {
  if (g_RefreshRunning.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  (void)GetLicenseStore();
  (void)GetOrInitRefreshSync();
  g_RefreshStopRequested.store(false, std::memory_order_release);
  // Detach immediately so DLL_PROCESS_DETACH never needs to acquire a
  // worker-contended mutex or call join() under the Windows loader lock.
  std::thread(RefreshWorkerLoop, intervalHours).detach();
}

void LicenseManager::Shutdown() {
  // Strictly lock-free, allocation-free, and non-blocking under
  // DLL_PROCESS_DETACH loader lock: never acquire worker-held mutexes,
  // allocate heap memory, or join worker threads.
  g_RefreshStopRequested.store(true, std::memory_order_release);
  g_RefreshRunning.store(false, std::memory_order_release);
  if (RefreshSync *sync = g_RefreshSyncPtr.load(std::memory_order_acquire)) {
    sync->cv.notify_all();
  }
}

bool LicenseManager::IsLicensed() {
  LicenseStore &store = GetLicenseStore();
  std::shared_lock<std::shared_mutex> lock(store.mutex);
  return store.snapshot.IsLicensed();
}

bool LicenseManager::IsModAllowed(const std::string &modName) {
  LicenseStore &store = GetLicenseStore();
  std::shared_lock<std::shared_mutex> lock(store.mutex);
  return store.snapshot.IsModAllowed(modName);
}

LicenseEntitlement LicenseManager::GetSnapshot() {
  LicenseStore &store = GetLicenseStore();
  std::shared_lock<std::shared_mutex> lock(store.mutex);
  return store.snapshot;
}

std::string LicenseManager::GetMaskedHwid() {
  LicenseStore &store = GetLicenseStore();
  std::shared_lock<std::shared_mutex> lock(store.mutex);
  return store.maskedHwid;
}

} // namespace Synaptix
