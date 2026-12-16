#pragma once

#include <cstdint>
#include <set>
#include <string>

namespace Synaptix {

// Pure, thread-safe-copyable license entitlement snapshot.
// Kept header-only with zero synaptix_engine link dependency so standalone
// unit tests (ServerTests.vcxproj) can test normalization, wildcard, and
// fail-closed entitlement logic directly.
struct LicenseEntitlement {
  bool allowed = false;
  bool guardEnabled = false;
  bool fromCache = false;
  bool modsTruncated = false;
  bool allowAllMods = false;
  uint32_t outcomeCode = 10; // UnreachableNoCache (fail-closed default)
  uint32_t allowedModsCount = 0;
  uint64_t expiresAt = 0;
  uint64_t revision = 0;
  uint64_t cachedAt = 0;
  std::string message;
  std::set<std::string> normalizedAllowedMods;

  static std::string NormalizeModSlug(const std::string &name) {
    std::string out;
    out.reserve(name.size());
    size_t i = 0;
    while (i < name.size() &&
           (name[i] == ' ' || name[i] == '\t' || name[i] == '\r' ||
            name[i] == '\n')) {
      ++i;
    }
    if (i < name.size() && name[i] == '@') {
      ++i;
    }
    for (; i < name.size(); ++i) {
      const char c = name[i];
      if (c == '/') {
        // Strip version suffix from capability strings (e.g. "@UIConfig/1" -> "uiconfig")
        break;
      }
      if (c == '_' || c == '-' || c == ' ' || c == '\t' || c == '\r' ||
          c == '\n') {
        continue;
      }
      if (c >= 'A' && c <= 'Z') {
        out.push_back(static_cast<char>(c - 'A' + 'a'));
      } else {
        out.push_back(c);
      }
    }
    return out;
  }

  void SetAllowedModsList(const char *delimitedMods) {
    normalizedAllowedMods.clear();
    allowAllMods = false;
    if (!delimitedMods || delimitedMods[0] == '\0') {
      return;
    }
    const char *p = delimitedMods;
    while (*p != '\0') {
      while (*p == '\n' || *p == '\r' || *p == ',') {
        ++p;
      }
      if (*p == '\0') {
        break;
      }
      const char *start = p;
      while (*p != '\0' && *p != '\n' && *p != '\r' && *p != ',') {
        ++p;
      }
      const std::string norm =
          NormalizeModSlug(std::string(start, static_cast<size_t>(p - start)));
      if (norm.empty()) {
        continue;
      }
      if (norm == "*" || norm == "all") {
        allowAllMods = true;
      } else {
        normalizedAllowedMods.insert(norm);
      }
    }
  }

  bool IsLicensed() const { return allowed && guardEnabled; }

  bool IsModAllowed(const std::string &modName) const {
    if (!IsLicensed()) {
      return false;
    }
    const std::string norm = NormalizeModSlug(modName);
    if (norm.empty()) {
      return false;
    }
    if (allowAllMods) {
      return true;
    }
    return normalizedAllowedMods.find(norm) != normalizedAllowedMods.end();
  }

  static const char *OutcomeToString(uint32_t code) {
    switch (code) {
    case 0:
      return "Valid";
    case 1:
      return "ValidCached";
    case 2:
      return "Expired";
    case 3:
      return "Revoked";
    case 4:
      return "Suspended";
    case 5:
      return "HwidMismatch";
    case 6:
      return "InvalidKey";
    case 7:
      return "SignatureInvalid";
    case 8:
      return "RollbackDetected";
    case 9:
      return "SchemaUnsupported";
    case 10:
      return "UnreachableNoCache";
    case 11:
      return "InvalidArgument";
    default:
      return "Unknown";
    }
  }
};

class LicenseManager {
public:
  // MUST ONLY be called outside DllMain loader lock (e.g., from SynaptixCore::Start).
  // Runs initial online/offline-cached Ed25519 verification, rebuilds client mod
  // config cache, and starts the periodic background refresh thread.
  static bool InitializeAndVerify();

  // Performs a single verification pass against SynaptixConfig.License and updates
  // the thread-safe entitlement snapshot + client config cache.
  // MUST NOT be called under DllMain loader lock.
  static bool VerifyNow();

  // Spawns the periodic background refresh worker thread (idempotent).
  // MUST NOT be called under DllMain loader lock.
  static void StartRefreshWorker(uint32_t intervalHours = 6);

  // Loader-lock-safe shutdown: signals stop and detaches the worker thread
  // without calling join(). Safe to invoke from DLL_PROCESS_DETACH.
  static void Shutdown();

  // Thread-safe fail-closed entitlement queries (safe to call anytime).
  static bool IsLicensed();
  static bool IsModAllowed(const std::string &modName);
  static LicenseEntitlement GetSnapshot();
  static std::string GetMaskedHwid();
};

} // namespace Synaptix
